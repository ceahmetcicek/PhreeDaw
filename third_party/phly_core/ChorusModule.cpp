#include "ChorusModule.h"

#include <cmath>

#include "FractionalDelay.h"

namespace phly::core
{
namespace
{
    // Taban gecikme + sapma: klasik koro aralığı. Taban çok kısa olursa
    // tarak filtresi (flanger) duyulur, çok uzun olursa "slapback" olur.
    constexpr float baseDelayMs = 14.0f;
    constexpr float maxSweepMs  = 5.0f;
    constexpr float maxDelayMs  = baseDelayMs + maxSweepMs + 4.0f;

    float parseNumber (const juce::String& text, float start, float end)
    {
        return juce::jlimit (start, end, text.retainCharacters ("0123456789.-").getFloatValue());
    }

}

//==============================================================================
const ModuleType& ChorusModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "chorus";
        result.displayName = "Chorus";
        result.cardColumns = 2;

        ParamDescriptor rateParam;
        rateParam.id           = "rate";
        rateParam.name         = "Rate";
        rateParam.kind         = ParamKind::Knob;
        rateParam.range        = juce::NormalisableRange<float> (0.02f, 8.0f, 0.01f, 0.35f);
        rateParam.defaultValue = 0.6f;
        rateParam.unitLabel    = "Hz";
        rateParam.textFromValue = [] (float v) { return juce::String (v, 2) + " Hz"; };
        rateParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.02f, 8.0f); };
        rateParam.displayValueFromValue = [] (float v) { return juce::String (v, 2); };
        rateParam.displayUnitFromValue  = [] (float) { return juce::String ("Hz"); };
        result.params.push_back (std::move (rateParam));

        ParamDescriptor depthParam;
        depthParam.id           = "depth";
        depthParam.name         = "Depth";
        depthParam.kind         = ParamKind::Knob;
        depthParam.range        = { 0.0f, 100.0f, 1.0f };
        depthParam.defaultValue = 45.0f;
        depthParam.unitLabel    = "%";
        depthParam.textFromValue = [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; };
        depthParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.0f, 100.0f); };
        depthParam.displayValueFromValue = [] (float v) { return juce::String (juce::roundToInt (v)); };
        depthParam.displayUnitFromValue  = [] (float) { return juce::String ("%"); };
        result.params.push_back (std::move (depthParam));

        ParamDescriptor voicesParam;
        voicesParam.id           = "voices";
        voicesParam.name         = "Voices";
        voicesParam.kind         = ParamKind::Selector;
        voicesParam.range        = { 0.0f, 2.0f, 1.0f };
        voicesParam.defaultValue = 0.0f;
        voicesParam.choices      = { "2", "3", "4" };
        result.params.push_back (std::move (voicesParam));

        ParamDescriptor spreadParam;
        spreadParam.id           = "spread";
        spreadParam.name         = "Spread";
        spreadParam.kind         = ParamKind::Knob;
        spreadParam.range        = { 0.0f, 100.0f, 1.0f };
        spreadParam.defaultValue = 70.0f;
        spreadParam.unitLabel    = "%";
        spreadParam.textFromValue = [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; };
        spreadParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.0f, 100.0f); };
        spreadParam.displayValueFromValue = [] (float v) { return juce::String (juce::roundToInt (v)); };
        spreadParam.displayUnitFromValue  = [] (float) { return juce::String ("%"); };
        result.params.push_back (std::move (spreadParam));

        ParamDescriptor mixParam;
        mixParam.id           = "mix";
        mixParam.name         = "Mix";
        mixParam.kind         = ParamKind::Knob;
        mixParam.range        = { 0.0f, 100.0f, 1.0f };
        mixParam.defaultValue = 50.0f;
        mixParam.unitLabel    = "%";
        mixParam.textFromValue = [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; };
        mixParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.0f, 100.0f); };
        mixParam.displayValueFromValue = [] (float v) { return juce::String (juce::roundToInt (v)); };
        mixParam.displayUnitFromValue  = [] (float) { return juce::String ("%"); };
        result.params.push_back (std::move (mixParam));

        ParamDescriptor outputParam;
        outputParam.id           = "output";
        outputParam.name         = "Output";
        outputParam.kind         = ParamKind::Knob;
        outputParam.range        = { -12.0f, 12.0f, 0.1f };
        outputParam.defaultValue = 0.0f;
        outputParam.unitLabel    = "dB";
        outputParam.bipolar      = true;
        outputParam.textFromValue = [] (float v)
        {
            const auto rounded = std::round (v * 10.0f) / 10.0f + 0.0f;
            return (rounded >= 0.0f ? "+" : "") + juce::String (rounded, 1) + " dB";
        };
        outputParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, -12.0f, 12.0f); };
        outputParam.displayValueFromValue = [] (float v)
        {
            const auto rounded = std::round (v * 10.0f) / 10.0f + 0.0f;
            return (rounded >= 0.0f ? "+" : "") + juce::String (rounded, 1);
        };
        outputParam.displayUnitFromValue = [] (float) { return juce::String ("dB"); };
        result.params.push_back (std::move (outputParam));

        return result;
    }();

    return type;
}

//==============================================================================
ChorusModule::ChorusModule()
    : Module (getStaticType())
{
}

void ChorusModule::prepare (double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    delayLength = juce::jmax (16, (int) std::ceil (maxDelayMs * 0.001 * currentSampleRate) + 4);

    for (auto& line : delayLines)
        line.assign ((size_t) delayLength, 0.0f);

    for (auto* smoothed : { &rateSmoothed, &depthSmoothed, &spreadSmoothed,
                            &mixSmoothed, &outputSmoothed })
        smoothed->reset (currentSampleRate, 0.02);

    rateSmoothed.setCurrentAndTargetValue (getParam (rate));
    depthSmoothed.setCurrentAndTargetValue (getParam (depth));
    spreadSmoothed.setCurrentAndTargetValue (getParam (spread));
    mixSmoothed.setCurrentAndTargetValue (getParam (mix));
    outputSmoothed.setCurrentAndTargetValue (getParam (output));

    const auto activeVoices = 2 + juce::jlimit (0, 2, juce::roundToInt (getParam (voices)));

    for (int v = 0; v < maxVoices; ++v)
    {
        voiceGain[(size_t) v].reset (currentSampleRate, 0.02);
        voiceGain[(size_t) v].setCurrentAndTargetValue (v < activeVoices ? 1.0f : 0.0f);
    }

    reset();
}

void ChorusModule::reset()
{
    for (auto& line : delayLines)
        std::fill (line.begin(), line.end(), 0.0f);

    writeIndex = 0;

    // LFO fazları eşit aralıklı: sesler birbirini takip etmesin.
    for (int v = 0; v < maxVoices; ++v)
        lfoPhase[(size_t) v] = (double) v / (double) maxVoices;

    lastSpreadNow = -1.0f;
    lastOutDb = -999.0f;
}

//==============================================================================
float ChorusModule::readDelayed (int channel, float delaySamples) const noexcept
{
    // Ortak Hermite okuyucusu (bkz. FractionalDelay.h): flanger ile aynı
    // kod — biri düzeltilip diğeri unutulmasın.
    return fractional_delay::read (delayLines[(size_t) channel], writeIndex, delaySamples);
}

//==============================================================================
void ChorusModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples = buffer.getNumSamples();
    const auto numChannels = juce::jmin (2, buffer.getNumChannels());

    if (numSamples <= 0 || numChannels <= 0 || delayLength <= 0)
        return;

    rateSmoothed.setTargetValue (getParam (rate));
    depthSmoothed.setTargetValue (getParam (depth));
    spreadSmoothed.setTargetValue (getParam (spread));
    mixSmoothed.setTargetValue (getParam (mix));
    outputSmoothed.setTargetValue (getParam (output));

    const auto activeVoices = 2 + juce::jlimit (0, 2, juce::roundToInt (getParam (voices)));

    for (int v = 0; v < maxVoices; ++v)
        voiceGain[(size_t) v].setTargetValue (v < activeVoices ? 1.0f : 0.0f);

    auto* const* channels = buffer.getArrayOfWritePointers();
    auto* ch0 = channels[0];
    auto* ch1 = numChannels > 1 ? channels[1] : nullptr;
    auto* line0 = delayLines[0].data();
    auto* line1 = delayLines[1].data();

    const auto baseDelay = baseDelayMs * 0.001f * (float) currentSampleRate;
    const auto maxSweep  = maxSweepMs * 0.001f * (float) currentSampleRate;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto rateNow = rateSmoothed.getNextValue();
        const auto depthNow = depthSmoothed.getNextValue() * 0.01f;
        const auto spreadNow = spreadSmoothed.getNextValue() * 0.01f;
        const auto mixNow = mixSmoothed.getNextValue() * 0.01f;
        const auto outDb = outputSmoothed.getNextValue();
        if (outDb != lastOutDb)
        {
            lastOutDb = outDb;
            cachedOutputGain = juce::Decibels::decibelsToGain (outDb);
        }
        const auto outputGain = cachedOutputGain;

        if (spreadNow != lastSpreadNow)
        {
            lastSpreadNow = spreadNow;
            for (int v = 0; v < maxVoices; ++v)
            {
                const auto position = maxVoices > 1
                                          ? ((float) v / (float) (maxVoices - 1)) * 2.0f - 1.0f
                                          : 0.0f;
                const auto pan = position * spreadNow;
                voiceLeftGain[(size_t) v]  = std::sqrt (juce::jlimit (0.0f, 1.0f, 0.5f * (1.0f - pan)));
                voiceRightGain[(size_t) v] = std::sqrt (juce::jlimit (0.0f, 1.0f, 0.5f * (1.0f + pan)));
            }
        }

        const float dry0 = ch0[i];
        const float dry1 = ch1 != nullptr ? ch1[i] : dry0;
        line0[writeIndex] = dry0;
        line1[writeIndex] = dry1;

        std::array<float, 2> wet { 0.0f, 0.0f };
        std::array<float, 2> power { 0.0f, 0.0f };

        for (int v = 0; v < maxVoices; ++v)
        {
            const auto gain = voiceGain[(size_t) v].getNextValue();

            lfoPhase[(size_t) v] += (double) rateNow / currentSampleRate;

            if (lfoPhase[(size_t) v] >= 1.0)
                lfoPhase[(size_t) v] -= std::floor (lfoPhase[(size_t) v]);

            if (gain <= 1.0e-5f)
                continue;

            const auto modulation = (float) std::sin (juce::MathConstants<double>::twoPi
                                                      * lfoPhase[(size_t) v]);
            const auto delaySamples = baseDelay + modulation * maxSweep * depthNow;

            const auto leftGain = voiceLeftGain[(size_t) v];
            const auto rightGain = voiceRightGain[(size_t) v];

            const auto source = readDelayed (v % 2 == 0 ? 0 : juce::jmin (1, numChannels == 1 ? 0 : 1),
                                             delaySamples);

            const auto leftWeight = leftGain * gain;
            const auto rightWeight = rightGain * gain;

            wet[0] += source * leftWeight;
            wet[1] += source * rightWeight;

            power[0] += leftWeight * leftWeight;
            power[1] += rightWeight * rightWeight;
        }

        if (power[0] > 1.0e-6f)
            wet[0] /= std::sqrt (power[0]);
        if (power[1] > 1.0e-6f)
            wet[1] /= std::sqrt (power[1]);

        if (numChannels == 1)
        {
            const auto wetSample = 0.5f * (wet[0] + wet[1]);
            ch0[i] = (dry0 + (wetSample - dry0) * mixNow) * outputGain;
        }
        else
        {
            ch0[i] = (dry0 + (wet[0] - dry0) * mixNow) * outputGain;
            ch1[i] = (dry1 + (wet[1] - dry1) * mixNow) * outputGain;
        }

        writeIndex = (writeIndex + 1 >= delayLength) ? 0 : (writeIndex + 1);
    }
}
//==============================================================================
// Rest (ADR 0119): the lines hold zeros and nothing glides; every voice's
// LFO and the write head still move, in the same steps as process().
bool ChorusModule::atRest() const noexcept
{
    if (rateSmoothed.isSmoothing() || depthSmoothed.isSmoothing() || spreadSmoothed.isSmoothing()
        || mixSmoothed.isSmoothing() || outputSmoothed.isSmoothing())
        return false;

    for (const auto& gain : voiceGain)
        if (gain.isSmoothing())
            return false;

    return isSilent (delayLines[0]) && isSilent (delayLines[1]);
}

void ChorusModule::skipSilence (int numChannelsIn, int numSamples) noexcept
{
    const auto numChannels = juce::jmin (2, numChannelsIn);

    if (numSamples <= 0 || numChannels <= 0 || delayLength <= 0)
        return;

    // process() reads the (settled) rate as getNextValue(), i.e. its target.
    // The increment process() computes each sample, once: the same operands
    // give the same double.
    const double increment = (double) rateSmoothed.getTargetValue() / currentSampleRate;

    for (auto& voicePhase : lfoPhase)
    {
        double phase = voicePhase;

        for (int i = 0; i < numSamples; ++i)
        {
            phase += increment;

            if (phase >= 1.0)
                phase -= std::floor (phase);
        }

        voicePhase = phase;
    }

    writeIndex = advanceIndex (writeIndex, numSamples, delayLength);
}

} // namespace phly::core
