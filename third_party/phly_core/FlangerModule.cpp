#include "FlangerModule.h"

#include <cmath>

#include "FractionalDelay.h"

namespace phly::core
{
namespace
{
    constexpr float maxDelayMs = 12.0f; // tampon payı (10 ms taban + sapma)

    float parseNumber (const juce::String& text, float start, float end)
    {
        return juce::jlimit (start, end, text.retainCharacters ("0123456789.-").getFloatValue());
    }

    /** Geri besleme yolunda yumuşak doyum (±%95'te bile kararlı). */
    float softClip (float x) noexcept
    {
        const auto c = juce::jlimit (-3.0f, 3.0f, x);
        return c * (27.0f + c * c) / (27.0f + 9.0f * c * c);
    }
}

//==============================================================================
const ModuleType& FlangerModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "flanger";
        result.displayName = "Flanger";
        result.cardColumns = 2;

        const auto percent = [] (const juce::String& id, const juce::String& name,
                                 float defaultValue, float low = 0.0f, float high = 100.0f,
                                 bool bipolar = false)
        {
            ParamDescriptor p;
            p.id           = id;
            p.name         = name;
            p.kind         = ParamKind::Knob;
            p.range        = { low, high, 1.0f };
            p.defaultValue = defaultValue;
            p.unitLabel    = "%";
            p.bipolar      = bipolar;
            p.textFromValue = [bipolar] (float v)
            {
                const auto rounded = juce::roundToInt (v);
                return (bipolar && rounded >= 0 ? "+" : "") + juce::String (rounded) + " %";
            };
            p.valueFromText = [low, high] (const juce::String& t) { return parseNumber (t, low, high); };
            p.displayValueFromValue = [bipolar] (float v)
            {
                const auto rounded = juce::roundToInt (v);
                return (bipolar && rounded >= 0 ? "+" : "") + juce::String (rounded);
            };
            p.displayUnitFromValue = [] (float) { return juce::String ("%"); };
            return p;
        };

        ParamDescriptor rateParam;
        rateParam.id           = "rate";
        rateParam.name         = "Rate";
        rateParam.kind         = ParamKind::Knob;
        rateParam.range        = juce::NormalisableRange<float> (0.02f, 8.0f, 0.01f, 0.35f);
        rateParam.defaultValue = 0.25f;
        rateParam.unitLabel    = "Hz";
        rateParam.textFromValue = [] (float v) { return juce::String (v, 2) + " Hz"; };
        rateParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.02f, 8.0f); };
        rateParam.displayValueFromValue = [] (float v) { return juce::String (v, 2); };
        rateParam.displayUnitFromValue  = [] (float) { return juce::String ("Hz"); };
        result.params.push_back (std::move (rateParam));

        result.params.push_back (percent ("depth", "Depth", 80.0f));

        ParamDescriptor delayParam;
        delayParam.id           = "delay";
        delayParam.name         = "Delay";
        delayParam.kind         = ParamKind::Knob;
        delayParam.range        = juce::NormalisableRange<float> (0.3f, 10.0f, 0.01f, 0.5f);
        delayParam.defaultValue = 2.5f;
        delayParam.unitLabel    = "ms";
        delayParam.textFromValue = [] (float v) { return juce::String (v, 2) + " ms"; };
        delayParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.3f, 10.0f); };
        delayParam.displayValueFromValue = [] (float v) { return juce::String (v, 2); };
        delayParam.displayUnitFromValue  = [] (float) { return juce::String ("ms"); };
        result.params.push_back (std::move (delayParam));

        result.params.push_back (percent ("feedback", "Feedback", 60.0f, -95.0f, 95.0f, true));
        result.params.push_back (percent ("spread", "Spread", 50.0f));
        result.params.push_back (percent ("mix", "Mix", 50.0f));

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
FlangerModule::FlangerModule()
    : Module (getStaticType())
{
}

void FlangerModule::prepare (double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    const auto length = juce::jmax (16, (int) std::ceil (maxDelayMs * 0.001 * currentSampleRate) + 8);

    for (auto& line : delayLines)
        line.assign ((size_t) length, 0.0f);

    for (auto* smoothed : { &rateSmoothed, &depthSmoothed, &delaySmoothed, &feedbackSmoothed,
                            &spreadSmoothed, &mixSmoothed, &outputSmoothed })
        smoothed->reset (currentSampleRate, 0.02);

    rateSmoothed.setCurrentAndTargetValue (getParam (rate));
    depthSmoothed.setCurrentAndTargetValue (getParam (depth));
    delaySmoothed.setCurrentAndTargetValue (getParam (delay));
    feedbackSmoothed.setCurrentAndTargetValue (getParam (feedback));
    spreadSmoothed.setCurrentAndTargetValue (getParam (spread));
    mixSmoothed.setCurrentAndTargetValue (getParam (mix));
    outputSmoothed.setCurrentAndTargetValue (getParam (output));

    reset();
}

void FlangerModule::reset()
{
    for (auto& line : delayLines)
        std::fill (line.begin(), line.end(), 0.0f);

    writeIndex = 0;
    lfoPhase = 0.0;
    feedbackState.fill (0.0f);

    lastOutDb = -999.0f;
}

//==============================================================================
void FlangerModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples = buffer.getNumSamples();
    const auto numChannels = juce::jmin (2, buffer.getNumChannels());

    if (numSamples <= 0 || numChannels <= 0 || delayLines[0].empty())
        return;

    rateSmoothed.setTargetValue (getParam (rate));
    depthSmoothed.setTargetValue (getParam (depth));
    delaySmoothed.setTargetValue (getParam (delay));
    feedbackSmoothed.setTargetValue (getParam (feedback));
    spreadSmoothed.setTargetValue (getParam (spread));
    mixSmoothed.setTargetValue (getParam (mix));
    outputSmoothed.setTargetValue (getParam (output));

    auto* const* channels = buffer.getArrayOfWritePointers();
    auto* ch0 = channels[0];
    auto* ch1 = numChannels > 1 ? channels[1] : nullptr;
    auto* line0 = delayLines[0].data();
    auto* line1 = delayLines[1].data();
    const auto& dLine0 = delayLines[0];
    const auto& dLine1 = delayLines[1];
    const int lineLength = (int) delayLines[0].size();

    for (int i = 0; i < numSamples; ++i)
    {
        const auto rateNow = rateSmoothed.getNextValue();
        const auto depthNow = depthSmoothed.getNextValue() * 0.01f;
        const auto delayMs = delaySmoothed.getNextValue();
        const auto feedbackNow = feedbackSmoothed.getNextValue() * 0.01f;
        const auto spreadNow = spreadSmoothed.getNextValue() * 0.01f;
        const auto mixNow = mixSmoothed.getNextValue() * 0.01f;
        const auto outDb = outputSmoothed.getNextValue();
        if (outDb != lastOutDb)
        {
            lastOutDb = outDb;
            cachedOutputGain = juce::Decibels::decibelsToGain (outDb);
        }
        const auto outputGain = cachedOutputGain;

        lfoPhase += (double) rateNow / currentSampleRate;

        if (lfoPhase >= 1.0)
            lfoPhase -= std::floor (lfoPhase);

        const auto baseSamples = delayMs * 0.001f * (float) currentSampleRate;

        // Channel 0
        auto phase0 = lfoPhase;
        phase0 -= std::floor (phase0);
        const auto modulation0 = (float) std::sin (juce::MathConstants<double>::twoPi * phase0);
        const auto delaySamples0 = baseSamples * (1.0f + 0.9f * depthNow * modulation0);

        const auto dry0 = ch0[i];
        const auto delayed0 = fractional_delay::read (dLine0, writeIndex, delaySamples0);
        const auto intoLine0 = softClip (dry0 + delayed0 * feedbackNow);
        line0[writeIndex] = intoLine0;
        ch0[i] = (dry0 + (delayed0 - dry0) * mixNow) * outputGain;

        // Channel 1
        if (ch1 != nullptr)
        {
            float delaySamples1;
            if (spreadNow == 0.0f)
            {
                delaySamples1 = delaySamples0;
            }
            else
            {
                auto phase1 = lfoPhase + 0.5 * (double) spreadNow;
                phase1 -= std::floor (phase1);
                const auto modulation1 = (float) std::sin (juce::MathConstants<double>::twoPi * phase1);
                delaySamples1 = baseSamples * (1.0f + 0.9f * depthNow * modulation1);
            }

            const auto dry1 = ch1[i];
            const auto delayed1 = fractional_delay::read (dLine1, writeIndex, delaySamples1);
            const auto intoLine1 = softClip (dry1 + delayed1 * feedbackNow);
            line1[writeIndex] = intoLine1;
            ch1[i] = (dry1 + (delayed1 - dry1) * mixNow) * outputGain;
        }
        else
        {
            line1[writeIndex] = intoLine0;
        }

        writeIndex = (writeIndex + 1 >= lineLength) ? 0 : (writeIndex + 1);
    }
}
//==============================================================================
// Rest (ADR 0119): the lines hold zeros and nothing glides; the LFO and the
// write head still move, in the same steps as process().
bool FlangerModule::atRest() const noexcept
{
    if (rateSmoothed.isSmoothing() || depthSmoothed.isSmoothing() || delaySmoothed.isSmoothing()
        || feedbackSmoothed.isSmoothing() || spreadSmoothed.isSmoothing()
        || mixSmoothed.isSmoothing() || outputSmoothed.isSmoothing())
        return false;

    if (feedbackState[0] != 0.0f || feedbackState[1] != 0.0f)
        return false;

    return isSilent (delayLines[0]) && isSilent (delayLines[1]);
}

void FlangerModule::skipSilence (int numChannelsIn, int numSamples) noexcept
{
    const auto numChannels = juce::jmin (2, numChannelsIn);

    if (numSamples <= 0 || numChannels <= 0 || delayLines[0].empty())
        return;

    // The increment process() computes each sample, once: the same operands
    // give the same double.
    const double increment = (double) rateSmoothed.getTargetValue() / currentSampleRate;
    double phase = lfoPhase;

    for (int i = 0; i < numSamples; ++i)
    {
        phase += increment;

        if (phase >= 1.0)
            phase -= std::floor (phase);
    }

    lfoPhase = phase;

    writeIndex = advanceIndex (writeIndex, numSamples, (int) delayLines[0].size());
}

} // namespace phly::core
