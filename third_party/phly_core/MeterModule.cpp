#include "MeterModule.h"

#include <cmath>

namespace phly::core
{
namespace
{
    float parseNumber (const juce::String& text, float start, float end)
    {
        return juce::jlimit (start, end, text.retainCharacters ("0123456789.-").getFloatValue());
    }

    float gainToDb (float gain) noexcept
    {
        return gain > 1.0e-6f ? 20.0f * std::log10 (gain) : -120.0f;
    }

    MeterModule::BiquadCoefficients makeHighShelf (double sampleRate, double frequency,
                                                   double gainDb, double q)
    {
        MeterModule::BiquadCoefficients c;

        const auto a = std::pow (10.0, gainDb / 40.0);
        const auto w0 = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate;
        const auto cosw = std::cos (w0);
        const auto sinw = std::sin (w0);
        const auto alpha = sinw / (2.0 * q);

        const auto b0 = a * ((a + 1.0) + (a - 1.0) * cosw + 2.0 * std::sqrt (a) * alpha);
        const auto b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cosw);
        const auto b2 = a * ((a + 1.0) + (a - 1.0) * cosw - 2.0 * std::sqrt (a) * alpha);
        const auto a0 = (a + 1.0) - (a - 1.0) * cosw + 2.0 * std::sqrt (a) * alpha;
        const auto a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cosw);
        const auto a2 = (a + 1.0) - (a - 1.0) * cosw - 2.0 * std::sqrt (a) * alpha;

        c.b0 = (float) (b0 / a0);
        c.b1 = (float) (b1 / a0);
        c.b2 = (float) (b2 / a0);
        c.a1 = (float) (a1 / a0);
        c.a2 = (float) (a2 / a0);
        return c;
    }

    MeterModule::BiquadCoefficients makeHighPass (double sampleRate, double frequency, double q)
    {
        MeterModule::BiquadCoefficients c;

        const auto w0 = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate;
        const auto cosw = std::cos (w0);
        const auto sinw = std::sin (w0);
        const auto alpha = sinw / (2.0 * q);

        const auto b0 = (1.0 + cosw) / 2.0;
        const auto b1 = -(1.0 + cosw);
        const auto b2 = (1.0 + cosw) / 2.0;
        const auto a0 = 1.0 + alpha;
        const auto a1 = -2.0 * cosw;
        const auto a2 = 1.0 - alpha;

        c.b0 = (float) (b0 / a0);
        c.b1 = (float) (b1 / a0);
        c.b2 = (float) (b2 / a0);
        c.a1 = (float) (a1 / a0);
        c.a2 = (float) (a2 / a0);
        return c;
    }
}

//==============================================================================
const ModuleType& MeterModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "meter";
        result.displayName = "Meter";
        result.cardColumns = 1;

        ParamDescriptor targetParam;
        targetParam.id           = "target";
        targetParam.name         = "Target";
        targetParam.kind         = ParamKind::Knob;
        targetParam.range        = { -30.0f, -6.0f, 0.1f };
        targetParam.defaultValue = -14.0f;
        targetParam.unitLabel    = "LUFS";
        targetParam.textFromValue = [] (float v)
        {
            return juce::String (std::round (v * 10.0f) / 10.0f + 0.0f, 1) + " LUFS";
        };
        targetParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, -30.0f, -6.0f);
        };
        targetParam.displayValueFromValue = [] (float v)
        {
            return juce::String (std::round (v * 10.0f) / 10.0f + 0.0f, 1);
        };
        targetParam.displayUnitFromValue = [] (float) { return juce::String ("LUFS"); };
        result.params.push_back (std::move (targetParam));

        return result;
    }();

    return type;
}

//==============================================================================
MeterModule::MeterModule()
    : Module (getStaticType())
{
}

void MeterModule::prepare (double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    segmentLength = juce::jmax (1, (int) std::round (0.1 * currentSampleRate));

    shelfCoefficients    = makeHighShelf (currentSampleRate, 1681.974450955533, 3.999843853973347, 0.7071752369554196);
    highPassCoefficients = makeHighPass (currentSampleRate, 38.13547087602444, 0.5003270373238773);

    correlationCoefficient = (float) (1.0 - std::exp (-1.0 / (0.3 * currentSampleRate)));

    clearMetering();
}

void MeterModule::reset()
{
    clearMetering();
}

void MeterModule::clearMetering()
{
    for (auto& state : shelfState)
        state.reset();

    for (auto& state : highPassState)
        state.reset();

    segmentCount = 0;
    segmentLeft = 0.0;
    segmentRight = 0.0;

    recentSegments.fill (0.0);
    recentIndex = 0;
    recentCount = 0;

    shortTermEnergies.fill (0.0);
    shortTermIndex = 0;
    shortTermCount = 0;

    binEnergy.fill (0.0);
    binCount.fill (0);

    corrLL = 0.0;
    corrRR = 0.0;
    corrLR = 0.0;

    publishedIntegrated.store (-120.0f, std::memory_order_relaxed);
    publishedShortTerm.store (-120.0f, std::memory_order_relaxed);
    publishedMomentary.store (-120.0f, std::memory_order_relaxed);
    publishedPeak.store (-120.0f, std::memory_order_relaxed);
    publishedCorrelation.store (0.0f, std::memory_order_relaxed);

    resetRequested.store (false, std::memory_order_relaxed);
}

void MeterModule::resetMetering() noexcept
{
    resetRequested.store (true, std::memory_order_release);
}

MeterModule::Readings MeterModule::getReadings() const noexcept
{
    Readings readings;
    readings.integratedLufs = publishedIntegrated.load (std::memory_order_relaxed);
    readings.shortTermLufs  = publishedShortTerm.load (std::memory_order_relaxed);
    readings.momentaryLufs  = publishedMomentary.load (std::memory_order_relaxed);
    readings.peakDb         = publishedPeak.load (std::memory_order_relaxed);
    readings.correlation    = publishedCorrelation.load (std::memory_order_relaxed);
    return readings;
}

//==============================================================================
void MeterModule::updateIntegrated (double blockEnergy)
{
    const auto loudness = -0.691 + 10.0 * std::log10 (juce::jmax (blockEnergy, 1.0e-12));

    // -70 LUFS mutlak kapı: altındaki blokları hiç sayma.
    if (loudness < -70.0)
        return;

    const auto bin = juce::jlimit (0, 699, (int) std::floor ((loudness + 70.0) * 10.0));
    binEnergy[(size_t) bin] += blockEnergy;
    binCount[(size_t) bin] += 1;

    double energySum = 0.0;
    double countSum = 0.0;

    for (size_t b = 0; b < binCount.size(); ++b)
    {
        if (binCount[b] > 0)
        {
            energySum += binEnergy[b];
            countSum += (double) binCount[b];
        }
    }

    if (countSum <= 0.0)
        return;

    const auto meanLoudness = -0.691 + 10.0 * std::log10 (juce::jmax (energySum / countSum, 1.0e-12));
    const auto relativeGate = meanLoudness - 10.0;

    double gatedEnergy = 0.0;
    double gatedCount = 0.0;

    for (size_t b = 0; b < binCount.size(); ++b)
    {
        if (binCount[b] > 0)
        {
            const auto binLoudness = -70.0 + (double) b * 0.1;

            if (binLoudness >= relativeGate)
            {
                gatedEnergy += binEnergy[b];
                gatedCount += (double) binCount[b];
            }
        }
    }

    const auto integrated = gatedCount > 0.0
                                ? -0.691 + 10.0 * std::log10 (juce::jmax (gatedEnergy / gatedCount, 1.0e-12))
                                : meanLoudness;

    publishedIntegrated.store ((float) integrated, std::memory_order_relaxed);
}

void MeterModule::finishSegment()
{
    const auto recip = 1.0 / (double) juce::jmax (1, segmentCount);
    const auto energy = 0.5 * (segmentLeft + segmentRight) * recip;

    segmentLeft = 0.0;
    segmentRight = 0.0;
    segmentCount = 0;

    recentSegments[(size_t) recentIndex] = energy;
    recentIndex = (recentIndex + 1) % (int) recentSegments.size();

    if (recentCount < (int) recentSegments.size())
        ++recentCount;

    if (recentCount < (int) recentSegments.size())
        return;

    double blockEnergy = 0.0;

    for (auto value : recentSegments)
        blockEnergy += value;

    blockEnergy /= (double) recentSegments.size();

    updateIntegrated (blockEnergy);

    shortTermEnergies[(size_t) shortTermIndex] = blockEnergy;
    shortTermIndex = (shortTermIndex + 1) % (int) shortTermEnergies.size();

    if (shortTermCount < (int) shortTermEnergies.size())
        ++shortTermCount;

    double shortTermEnergy = 0.0;

    for (int i = 0; i < shortTermCount; ++i)
        shortTermEnergy += shortTermEnergies[(size_t) i];

    shortTermEnergy /= (double) juce::jmax (1, shortTermCount);

    publishedShortTerm.store ((float) (-0.691 + 10.0 * std::log10 (juce::jmax (shortTermEnergy, 1.0e-12))),
                              std::memory_order_relaxed);
    publishedMomentary.store ((float) (-0.691 + 10.0 * std::log10 (juce::jmax (blockEnergy, 1.0e-12))),
                              std::memory_order_relaxed);
}

//==============================================================================
void MeterModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples  = buffer.getNumSamples();
    const auto numChannels = juce::jmin (2, buffer.getNumChannels());

    if (numSamples <= 0 || numChannels <= 0)
        return;

    if (resetRequested.exchange (false, std::memory_order_acquire))
        clearMetering();

    const auto* const* channels = buffer.getArrayOfReadPointers();
    float peak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto left  = channels[0][i];
        const auto right = numChannels > 1 ? channels[1][i] : left;

        peak = juce::jmax (peak, std::abs (left), std::abs (right));

        std::array<float, 2> raw { left, right };
        std::array<float, 2> weighted { 0.0f, 0.0f };

        for (int channel = 0; channel < 2; ++channel)
        {
            auto sample = raw[(size_t) channel];
            sample = shelfState[(size_t) channel].process (sample, shelfCoefficients);
            sample = highPassState[(size_t) channel].process (sample, highPassCoefficients);
            weighted[(size_t) channel] = sample;
        }

        segmentLeft  += (double) weighted[0] * (double) weighted[0];
        segmentRight += (double) weighted[1] * (double) weighted[1];

        corrLL += ((double) raw[0] * (double) raw[0] - corrLL) * (double) correlationCoefficient;
        corrRR += ((double) raw[1] * (double) raw[1] - corrRR) * (double) correlationCoefficient;
        corrLR += ((double) raw[0] * (double) raw[1] - corrLR) * (double) correlationCoefficient;

        if (++segmentCount >= segmentLength)
            finishSegment();
    }

    const auto correlationDenominator = std::sqrt (juce::jmax (1.0e-12, corrLL * corrRR));
    const auto correlation = juce::jlimit (-1.0f, 1.0f,
                                           (float) (corrLR / correlationDenominator));

    publishedPeak.store (gainToDb (peak), std::memory_order_relaxed);
    publishedCorrelation.store (correlation, std::memory_order_relaxed);
}
} // namespace phly::core
