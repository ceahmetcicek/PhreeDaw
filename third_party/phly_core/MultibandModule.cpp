#include "MultibandModule.h"

#include <cmath>

namespace phly::core
{
namespace
{
    constexpr float silenceDb = -120.0f;

    /** dB -> lineer (std::exp; juce::Decibels'ten hızlı, eşdeğer). */
    inline float dbToGain (float db) noexcept
    {
        return std::exp (db * 0.11512925464970228f); // ln(10) / 20
    }

    inline float gainToDb (float gain) noexcept
    {
        return gain > 1.0e-6f ? 20.0f * std::log10 (gain) : silenceDb;
    }

    /** Zaman sabitinden (ms) tek kutuplu yumuşatma katsayısı. */
    inline float coefficientFor (float milliseconds, double sampleRate) noexcept
    {
        const auto samples = juce::jmax (1.0, (double) milliseconds * 0.001 * sampleRate);
        return (float) std::exp (-1.0 / samples);
    }

    /** "10.0" / "0.50" / "100" — ms gösterimi (büyüklüğe göre hassasiyet). */
    juce::String formatMilliseconds (float value)
    {
        if (value < 9.995f)
            return juce::String (value, 2);

        if (value < 99.95f)
            return juce::String (value, 1);

        return juce::String (juce::roundToInt (value));
    }

    juce::NormalisableRange<float> logRange (float start, float end, float centre)
    {
        juce::NormalisableRange<float> range { start, end };
        range.setSkewForCentre (centre);
        return range;
    }

    float parseClamped (const juce::String& text, float start, float end)
    {
        return juce::jlimit (start, end, text.retainCharacters ("0123456789.-").getFloatValue());
    }

    /** Denormal eşiği: bunun altındaki durum/çıkış sıfıra çekilir (AGENTS kural 7). */
    constexpr float denormalFloor = 1.0e-25f;

    inline float flushDenormal (float value) noexcept
    {
        return std::abs (value) < denormalFloor ? 0.0f : value;
    }
}

//==============================================================================
const ModuleType& MultibandModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "multiband";
        result.displayName = "Multiband";
        result.cardColumns = 6; // 3 bant x 5 knob + mix/bypass: 6 x 3 ızgara
        result.hasGainReductionMeter = true;

        const juce::NormalisableRange<float> thresholdRange { -60.0f, 0.0f, 0.1f };
        const juce::NormalisableRange<float> ratioRange     = logRange (1.0f, 20.0f, 4.0f);
        const juce::NormalisableRange<float> attackRange    = logRange (0.1f, 100.0f, 3.1622777f);
        const juce::NormalisableRange<float> releaseRange   = logRange (10.0f, 1000.0f, 100.0f);
        const juce::NormalisableRange<float> makeupRange    { 0.0f, 24.0f, 0.1f };

        const char* ids[3]   = { "low", "mid", "high" };
        const char* names[3] = { "Low", "Mid", "High" };

        for (int band = 0; band < 3; ++band)
        {
            const juce::String prefix (ids[band]);
            const juce::String label (names[band]);

            // Threshold.
            ParamDescriptor thresholdParam;
            thresholdParam.id           = prefix + "Threshold";
            thresholdParam.name         = label + " Thr";
            thresholdParam.kind         = ParamKind::Knob;
            thresholdParam.range        = thresholdRange;
            thresholdParam.defaultValue = -18.0f;
            thresholdParam.unitLabel    = "dB";
            thresholdParam.textFromValue = [] (float v) { return juce::String (v, 1) + " dB"; };
            thresholdParam.valueFromText = [] (const juce::String& t) { return parseClamped (t, -60.0f, 0.0f); };
            thresholdParam.displayValueFromValue = [] (float v) { return juce::String (v, 1); };
            thresholdParam.displayUnitFromValue  = [] (float) { return juce::String ("dB"); };
            result.params.push_back (std::move (thresholdParam));

            // Ratio.
            ParamDescriptor ratioParam;
            ratioParam.id           = prefix + "Ratio";
            ratioParam.name         = label + " Ratio";
            ratioParam.kind         = ParamKind::Knob;
            ratioParam.range        = ratioRange;
            ratioParam.defaultValue = 4.0f;
            ratioParam.textFromValue = [] (float v) { return juce::String (v, 1) + ":1"; };
            ratioParam.valueFromText = [] (const juce::String& t)
            {
                return parseClamped (t.upToFirstOccurrenceOf (":", false, false), 1.0f, 20.0f);
            };
            ratioParam.displayValueFromValue = [] (float v) { return juce::String (v, 1); };
            ratioParam.displayUnitFromValue  = [] (float) { return juce::String (": 1"); };
            result.params.push_back (std::move (ratioParam));

            // Attack.
            ParamDescriptor attackParam;
            attackParam.id           = prefix + "Attack";
            attackParam.name         = label + " Atk";
            attackParam.kind         = ParamKind::Knob;
            attackParam.range        = attackRange;
            attackParam.defaultValue = 10.0f;
            attackParam.unitLabel    = "ms";
            attackParam.textFromValue = [] (float v) { return formatMilliseconds (v) + " ms"; };
            attackParam.valueFromText = [] (const juce::String& t) { return parseClamped (t, 0.1f, 100.0f); };
            attackParam.displayValueFromValue = [] (float v) { return formatMilliseconds (v); };
            attackParam.displayUnitFromValue  = [] (float) { return juce::String ("ms"); };
            result.params.push_back (std::move (attackParam));

            // Release.
            ParamDescriptor releaseParam;
            releaseParam.id           = prefix + "Release";
            releaseParam.name         = label + " Rel";
            releaseParam.kind         = ParamKind::Knob;
            releaseParam.range        = releaseRange;
            releaseParam.defaultValue = 100.0f;
            releaseParam.unitLabel    = "ms";
            releaseParam.textFromValue = [] (float v) { return formatMilliseconds (v) + " ms"; };
            releaseParam.valueFromText = [] (const juce::String& t) { return parseClamped (t, 10.0f, 1000.0f); };
            releaseParam.displayValueFromValue = [] (float v) { return formatMilliseconds (v); };
            releaseParam.displayUnitFromValue  = [] (float) { return juce::String ("ms"); };
            result.params.push_back (std::move (releaseParam));

            // Makeup (bant kazancı).
            ParamDescriptor makeupParam;
            makeupParam.id           = prefix + "Makeup";
            makeupParam.name         = label + " Gain";
            makeupParam.kind         = ParamKind::Knob;
            makeupParam.range        = makeupRange;
            makeupParam.defaultValue = 0.0f;
            makeupParam.unitLabel    = "dB";
            makeupParam.textFromValue = [] (float v) { return "+" + juce::String (v, 1) + " dB"; };
            makeupParam.valueFromText = [] (const juce::String& t) { return parseClamped (t, 0.0f, 24.0f); };
            makeupParam.displayValueFromValue = [] (float v)
            {
                return "+" + juce::String (std::round (v * 10.0f) / 10.0f + 0.0f, 1);
            };
            makeupParam.displayUnitFromValue = [] (float) { return juce::String ("dB"); };
            result.params.push_back (std::move (makeupParam));
        }

        // Global dry/wet.
        ParamDescriptor mixParam;
        mixParam.id           = "mix";
        mixParam.name         = "Mix";
        mixParam.kind         = ParamKind::Knob;
        mixParam.range        = { 0.0f, 100.0f, 0.1f };
        mixParam.defaultValue = 100.0f;
        mixParam.unitLabel    = "%";
        mixParam.textFromValue = [] (float v) { return juce::String (v, 0) + " %"; };
        mixParam.valueFromText = [] (const juce::String& t) { return parseClamped (t, 0.0f, 100.0f); };
        mixParam.displayValueFromValue = [] (float v) { return juce::String (v, 0); };
        mixParam.displayUnitFromValue  = [] (float) { return juce::String ("%"); };
        result.params.push_back (std::move (mixParam));

        ParamDescriptor bypassParam;
        bypassParam.id           = "bypass";
        bypassParam.name         = "Bypass";
        bypassParam.kind         = ParamKind::Toggle;
        bypassParam.range        = { 0.0f, 1.0f, 1.0f };
        bypassParam.defaultValue = 0.0f;
        result.params.push_back (std::move (bypassParam));

        return result;
    }();

    return type;
}

//==============================================================================
float MultibandModule::computeGainDb (float inputDb, float thresholdDb, float ratioValue) noexcept
{
    // Yumuşak dizli statik eğri (Giannoulis, Massberg & Reiss, 2012).
    const auto overshoot = inputDb - thresholdDb;
    const auto slope = 1.0f / juce::jmax (1.0f, ratioValue) - 1.0f; // <= 0

    if (2.0f * overshoot < -kneeWidthDb)
        return 0.0f;

    if (2.0f * std::abs (overshoot) <= kneeWidthDb)
    {
        const auto x = overshoot + kneeWidthDb * 0.5f;
        return slope * x * x / (2.0f * kneeWidthDb);
    }

    return slope * overshoot;
}

namespace
{
    inline float computeGainDbWithSlope (float inputDb, float thresholdDb, float slope) noexcept
    {
        const auto overshoot = inputDb - thresholdDb;

        if (2.0f * overshoot < -MultibandModule::kneeWidthDb)
            return 0.0f;

        if (2.0f * std::abs (overshoot) <= MultibandModule::kneeWidthDb)
        {
            const auto x = overshoot + MultibandModule::kneeWidthDb * 0.5f;
            return slope * x * x / (2.0f * MultibandModule::kneeWidthDb);
        }

        return slope * overshoot;
    }
}

//==============================================================================
void MultibandModule::Biquad::setLowPass (double sampleRate, double frequency, double q) noexcept
{
    const auto w0 = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate;
    const auto cosw = std::cos (w0);
    const auto alpha = std::sin (w0) / (2.0 * q);
    const auto a0 = 1.0 + alpha;

    b0 = (float) (((1.0 - cosw) * 0.5) / a0);
    b1 = (float) ((1.0 - cosw) / a0);
    b2 = b0;
    a1 = (float) (-2.0 * cosw / a0);
    a2 = (float) ((1.0 - alpha) / a0);
}

void MultibandModule::Biquad::setHighPass (double sampleRate, double frequency, double q) noexcept
{
    const auto w0 = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate;
    const auto cosw = std::cos (w0);
    const auto alpha = std::sin (w0) / (2.0 * q);
    const auto a0 = 1.0 + alpha;

    b0 = (float) (((1.0 + cosw) * 0.5) / a0);
    b1 = (float) (-(1.0 + cosw) / a0);
    b2 = b0;
    a1 = (float) (-2.0 * cosw / a0);
    a2 = (float) ((1.0 - alpha) / a0);
}

void MultibandModule::Biquad::reset() noexcept
{
    z1[0] = z1[1] = z2[0] = z2[1] = 0.0f;
}

//==============================================================================
MultibandModule::MultibandModule()
    : Module (getStaticType())
{
    for (auto& value : bandReductionDb_)
        value.store (0.0f, std::memory_order_relaxed);
}

void MultibandModule::prepare (double sampleRate, int)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;

    // LR4: iki Butterworth kesiti (Q = 1/sqrt(2)). Crossover sabittir.
    constexpr double butterworthQ = 0.70710678118654752440;
    lowLp1_.setLowPass (currentSampleRate, lowCrossoverHz, butterworthQ);
    lowLp2_.setLowPass (currentSampleRate, lowCrossoverHz, butterworthQ);
    hpLow1_.setHighPass (currentSampleRate, lowCrossoverHz, butterworthQ);
    hpLow2_.setHighPass (currentSampleRate, lowCrossoverHz, butterworthQ);
    midLp1_.setLowPass (currentSampleRate, highCrossoverHz, butterworthQ);
    midLp2_.setLowPass (currentSampleRate, highCrossoverHz, butterworthQ);
    highHp1_.setHighPass (currentSampleRate, highCrossoverHz, butterworthQ);
    highHp2_.setHighPass (currentSampleRate, highCrossoverHz, butterworthQ);

    for (int band = 0; band < numBands; ++band)
    {
        thresholdSmoother_[band].reset (currentSampleRate, 0.02);
        ratioSmoother_[band].reset (currentSampleRate, 0.02);
        makeupSmoother_[band].reset (currentSampleRate, 0.02);

        thresholdSmoother_[band].setCurrentAndTargetValue (
            getParam (lowThreshold + band * numBandParams));
        ratioSmoother_[band].setCurrentAndTargetValue (
            getParam (lowRatio + band * numBandParams));
        makeupSmoother_[band].setCurrentAndTargetValue (
            getParam (lowMakeup + band * numBandParams));

        lastMakeupDb_[band] = -999.0f;
        cachedMakeupGain_[band] = 1.0f;
    }

    mixSmoother_.reset (currentSampleRate, 0.02);
    mixSmoother_.setCurrentAndTargetValue (getParam (mix) * 0.01f);

    reset();
}

void MultibandModule::reset()
{
    lowLp1_.reset();
    lowLp2_.reset();
    hpLow1_.reset();
    hpLow2_.reset();
    midLp1_.reset();
    midLp2_.reset();
    highHp1_.reset();
    highHp2_.reset();

    for (int band = 0; band < numBands; ++band)
    {
        thresholdSmoother_[band].setCurrentAndTargetValue (thresholdSmoother_[band].getTargetValue());
        ratioSmoother_[band].setCurrentAndTargetValue (ratioSmoother_[band].getTargetValue());
        makeupSmoother_[band].setCurrentAndTargetValue (makeupSmoother_[band].getTargetValue());

        reductionDb_[band] = 0.0f;
        bandReductionDb_[band].store (0.0f, std::memory_order_relaxed);

        lastMakeupDb_[band] = -999.0f;
        cachedMakeupGain_[band] = 1.0f;
    }

    mixSmoother_.setCurrentAndTargetValue (mixSmoother_.getTargetValue());
    gainReductionDb_.store (0.0f, std::memory_order_relaxed);
}

void MultibandModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples = buffer.getNumSamples();
    const auto numChannels = juce::jmin (buffer.getNumChannels(), 2);

    if (numSamples <= 0 || numChannels <= 0)
        return;

    const juce::ScopedNoDenormals noDenormals;

    // Bypass: girişe hiç dokunma (null testi bit-birebir).
    if (getParam (bypass) > 0.5f)
    {
        for (auto& value : bandReductionDb_)
            value.store (0.0f, std::memory_order_relaxed);

        gainReductionDb_.store (0.0f, std::memory_order_relaxed);
        return;
    }

    for (int band = 0; band < numBands; ++band)
    {
        thresholdSmoother_[band].setTargetValue (getParam (lowThreshold + band * numBandParams));
        ratioSmoother_[band].setTargetValue (getParam (lowRatio + band * numBandParams));
        makeupSmoother_[band].setTargetValue (getParam (lowMakeup + band * numBandParams));

        const auto curMakeup = makeupSmoother_[band].getTargetValue();
        if (curMakeup != lastMakeupDb_[band])
        {
            lastMakeupDb_[band] = curMakeup;
            cachedMakeupGain_[band] = dbToGain (curMakeup);
        }
    }

    mixSmoother_.setTargetValue (juce::jlimit (0.0f, 1.0f, getParam (mix) * 0.01f));

    float attackCoefficient[numBands] {};
    float releaseCoefficient[numBands] {};
    float ratioSlope[numBands] {};
    const bool ratioSmoothing[numBands] {
        ratioSmoother_[0].isSmoothing(),
        ratioSmoother_[1].isSmoothing(),
        ratioSmoother_[2].isSmoothing()
    };

    for (int band = 0; band < numBands; ++band)
    {
        attackCoefficient[band] = coefficientFor (getParam (lowAttack + band * numBandParams),
                                                  currentSampleRate);
        releaseCoefficient[band] = coefficientFor (getParam (lowRelease + band * numBandParams),
                                                   currentSampleRate);
        if (! ratioSmoothing[band])
            ratioSlope[band] = 1.0f / juce::jmax (1.0f, ratioSmoother_[band].getTargetValue()) - 1.0f;
    }

    auto* left = buffer.getWritePointer (0);
    auto* right = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    float blockMaxReduction[numBands] {};

    if (numChannels == 2)
    {
        auto* ch0 = left;
        auto* ch1 = right;

        for (int i = 0; i < numSamples; ++i)
        {
            const auto dryLeft = ch0[i];
            const auto dryRight = ch1[i];

            const auto low0 = lowLp2_.process (0, lowLp1_.process (0, dryLeft));
            const auto upper0 = hpLow2_.process (0, hpLow1_.process (0, dryLeft));
            const auto mid0 = midLp2_.process (0, midLp1_.process (0, upper0));
            const auto high0 = highHp2_.process (0, highHp1_.process (0, upper0));

            const auto low1 = lowLp2_.process (1, lowLp1_.process (1, dryRight));
            const auto upper1 = hpLow2_.process (1, hpLow1_.process (1, dryRight));
            const auto mid1 = midLp2_.process (1, midLp1_.process (1, upper1));
            const auto high1 = highHp2_.process (1, highHp1_.process (1, upper1));

            // Low band
            const auto thrLow = thresholdSmoother_[low].getNextValue();
            const auto slopeLow = ratioSmoothing[low]
                                      ? (1.0f / juce::jmax (1.0f, ratioSmoother_[low].getNextValue()) - 1.0f)
                                      : ratioSlope[low];
            const auto mkLow = makeupSmoother_[low].getNextValue();
            const auto peakLow = juce::jmax (std::abs (low0), std::abs (low1));
            const auto targetLow = -computeGainDbWithSlope (gainToDb (peakLow), thrLow, slopeLow);
            const auto coeffLow = targetLow > reductionDb_[low] ? attackCoefficient[low] : releaseCoefficient[low];
            reductionDb_[low] = flushDenormal (targetLow + coeffLow * (reductionDb_[low] - targetLow));
            blockMaxReduction[low] = juce::jmax (blockMaxReduction[low], reductionDb_[low]);
            const auto gainLow = (reductionDb_[low] == 0.0f && mkLow == lastMakeupDb_[low])
                                     ? cachedMakeupGain_[low]
                                     : dbToGain (mkLow - reductionDb_[low]);

            // Mid band
            const auto thrMid = thresholdSmoother_[mid].getNextValue();
            const auto slopeMid = ratioSmoothing[mid]
                                      ? (1.0f / juce::jmax (1.0f, ratioSmoother_[mid].getNextValue()) - 1.0f)
                                      : ratioSlope[mid];
            const auto mkMid = makeupSmoother_[mid].getNextValue();
            const auto peakMid = juce::jmax (std::abs (mid0), std::abs (mid1));
            const auto targetMid = -computeGainDbWithSlope (gainToDb (peakMid), thrMid, slopeMid);
            const auto coeffMid = targetMid > reductionDb_[mid] ? attackCoefficient[mid] : releaseCoefficient[mid];
            reductionDb_[mid] = flushDenormal (targetMid + coeffMid * (reductionDb_[mid] - targetMid));
            blockMaxReduction[mid] = juce::jmax (blockMaxReduction[mid], reductionDb_[mid]);
            const auto gainMid = (reductionDb_[mid] == 0.0f && mkMid == lastMakeupDb_[mid])
                                     ? cachedMakeupGain_[mid]
                                     : dbToGain (mkMid - reductionDb_[mid]);

            // High band
            const auto thrHigh = thresholdSmoother_[high].getNextValue();
            const auto slopeHigh = ratioSmoothing[high]
                                       ? (1.0f / juce::jmax (1.0f, ratioSmoother_[high].getNextValue()) - 1.0f)
                                       : ratioSlope[high];
            const auto mkHigh = makeupSmoother_[high].getNextValue();
            const auto peakHigh = juce::jmax (std::abs (high0), std::abs (high1));
            const auto targetHigh = -computeGainDbWithSlope (gainToDb (peakHigh), thrHigh, slopeHigh);
            const auto coeffHigh = targetHigh > reductionDb_[high] ? attackCoefficient[high] : releaseCoefficient[high];
            reductionDb_[high] = flushDenormal (targetHigh + coeffHigh * (reductionDb_[high] - targetHigh));
            blockMaxReduction[high] = juce::jmax (blockMaxReduction[high], reductionDb_[high]);
            const auto gainHigh = (reductionDb_[high] == 0.0f && mkHigh == lastMakeupDb_[high])
                                      ? cachedMakeupGain_[high]
                                      : dbToGain (mkHigh - reductionDb_[high]);

            const auto wetLeft = low0 * gainLow + mid0 * gainMid + high0 * gainHigh;
            const auto wetRight = low1 * gainLow + mid1 * gainMid + high1 * gainHigh;

            const auto mixAmount = mixSmoother_.getNextValue();

            ch0[i] = flushDenormal (dryLeft + mixAmount * (wetLeft - dryLeft));
            ch1[i] = flushDenormal (dryRight + mixAmount * (wetRight - dryRight));
        }
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto dryLeft = left[i];

            const auto low0 = lowLp2_.process (0, lowLp1_.process (0, dryLeft));
            const auto upper0 = hpLow2_.process (0, hpLow1_.process (0, dryLeft));
            const auto mid0 = midLp2_.process (0, midLp1_.process (0, upper0));
            const auto high0 = highHp2_.process (0, highHp1_.process (0, upper0));

            // Low band
            const auto thrLow = thresholdSmoother_[low].getNextValue();
            const auto slopeLow = ratioSmoothing[low]
                                      ? (1.0f / juce::jmax (1.0f, ratioSmoother_[low].getNextValue()) - 1.0f)
                                      : ratioSlope[low];
            const auto mkLow = makeupSmoother_[low].getNextValue();
            const auto peakLow = std::abs (low0);
            const auto targetLow = -computeGainDbWithSlope (gainToDb (peakLow), thrLow, slopeLow);
            const auto coeffLow = targetLow > reductionDb_[low] ? attackCoefficient[low] : releaseCoefficient[low];
            reductionDb_[low] = flushDenormal (targetLow + coeffLow * (reductionDb_[low] - targetLow));
            blockMaxReduction[low] = juce::jmax (blockMaxReduction[low], reductionDb_[low]);
            const auto gainLow = (reductionDb_[low] == 0.0f && mkLow == lastMakeupDb_[low])
                                     ? cachedMakeupGain_[low]
                                     : dbToGain (mkLow - reductionDb_[low]);

            // Mid band
            const auto thrMid = thresholdSmoother_[mid].getNextValue();
            const auto slopeMid = ratioSmoothing[mid]
                                      ? (1.0f / juce::jmax (1.0f, ratioSmoother_[mid].getNextValue()) - 1.0f)
                                      : ratioSlope[mid];
            const auto mkMid = makeupSmoother_[mid].getNextValue();
            const auto peakMid = std::abs (mid0);
            const auto targetMid = -computeGainDbWithSlope (gainToDb (peakMid), thrMid, slopeMid);
            const auto coeffMid = targetMid > reductionDb_[mid] ? attackCoefficient[mid] : releaseCoefficient[mid];
            reductionDb_[mid] = flushDenormal (targetMid + coeffMid * (reductionDb_[mid] - targetMid));
            blockMaxReduction[mid] = juce::jmax (blockMaxReduction[mid], reductionDb_[mid]);
            const auto gainMid = (reductionDb_[mid] == 0.0f && mkMid == lastMakeupDb_[mid])
                                     ? cachedMakeupGain_[mid]
                                     : dbToGain (mkMid - reductionDb_[mid]);

            // High band
            const auto thrHigh = thresholdSmoother_[high].getNextValue();
            const auto slopeHigh = ratioSmoothing[high]
                                       ? (1.0f / juce::jmax (1.0f, ratioSmoother_[high].getNextValue()) - 1.0f)
                                       : ratioSlope[high];
            const auto mkHigh = makeupSmoother_[high].getNextValue();
            const auto peakHigh = std::abs (high0);
            const auto targetHigh = -computeGainDbWithSlope (gainToDb (peakHigh), thrHigh, slopeHigh);
            const auto coeffHigh = targetHigh > reductionDb_[high] ? attackCoefficient[high] : releaseCoefficient[high];
            reductionDb_[high] = flushDenormal (targetHigh + coeffHigh * (reductionDb_[high] - targetHigh));
            blockMaxReduction[high] = juce::jmax (blockMaxReduction[high], reductionDb_[high]);
            const auto gainHigh = (reductionDb_[high] == 0.0f && mkHigh == lastMakeupDb_[high])
                                      ? cachedMakeupGain_[high]
                                      : dbToGain (mkHigh - reductionDb_[high]);

            const auto wetLeft = low0 * gainLow + mid0 * gainMid + high0 * gainHigh;

            const auto mixAmount = mixSmoother_.getNextValue();

            left[i] = flushDenormal (dryLeft + mixAmount * (wetLeft - dryLeft));
        }
    }

    for (int band = 0; band < numBands; ++band)
    {
        if (reductionDb_[band] < 1.0e-6f)
            reductionDb_[band] = 0.0f;

        bandReductionDb_[band].store (blockMaxReduction[band], std::memory_order_relaxed);
    }

    const auto maxReduction = juce::jmax (blockMaxReduction[low],
                                          juce::jmax (blockMaxReduction[mid],
                                                      blockMaxReduction[high]));
    gainReductionDb_.store (maxReduction, std::memory_order_relaxed);
}

//==============================================================================
float MultibandModule::getBandGainReductionDb (Band band) const noexcept
{
    if (band < low || band >= numBands)
        return 0.0f;

    return bandReductionDb_[(int) band].load (std::memory_order_relaxed);
}
//==============================================================================
// Rest (ADR 0119): with bypass on, process() only clears the meters, which
// are clear already. Otherwise every crossover holds zeros, no band is
// reducing and nothing glides. Nothing moves with time.
bool MultibandModule::atRest() const noexcept
{
    if (getParam (bypass) > 0.5f)
        return true;

    if (mixSmoother_.isSmoothing())
        return false;

    for (int band = 0; band < numBands; ++band)
        if (thresholdSmoother_[band].isSmoothing() || ratioSmoother_[band].isSmoothing()
            || makeupSmoother_[band].isSmoothing() || reductionDb_[band] != 0.0f)
            return false;

    for (const auto* biquad : { &lowLp1_, &lowLp2_, &hpLow1_, &hpLow2_,
                                &midLp1_, &midLp2_, &highHp1_, &highHp2_ })
        for (int ch = 0; ch < 2; ++ch)
            if (biquad->z1[ch] != 0.0f || biquad->z2[ch] != 0.0f)
                return false;

    return true;
}

void MultibandModule::skipSilence (int, int) noexcept {}

} // namespace phly::core
