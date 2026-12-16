#include "PhaserModule.h"

#include <cmath>

namespace phly::core
{
namespace
{
    constexpr float sweepOctaves = 2.0f; // depth %100'de ±2 oktav

    float parseNumber (const juce::String& text, float start, float end)
    {
        return juce::jlimit (start, end, text.retainCharacters ("0123456789.-").getFloatValue());
    }

    juce::String frequencyText (float hz)
    {
        return hz >= 1000.0f ? juce::String (hz / 1000.0f, 2) + " kHz"
                             : juce::String (juce::roundToInt (hz)) + " Hz";
    }

    /** Geri besleme yolunda yumuşak doyum: %95'te bile patlamaz. */
    float softClip (float x) noexcept
    {
        const auto c = juce::jlimit (-3.0f, 3.0f, x);
        return c * (27.0f + c * c) / (27.0f + 9.0f * c * c);
    }
}

//==============================================================================
const ModuleType& PhaserModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "phaser";
        result.displayName = "Phaser";
        result.cardColumns = 2;

        ParamDescriptor rateParam;
        rateParam.id           = "rate";
        rateParam.name         = "Rate";
        rateParam.kind         = ParamKind::Knob;
        rateParam.range        = juce::NormalisableRange<float> (0.02f, 8.0f, 0.01f, 0.35f);
        rateParam.defaultValue = 0.4f;
        rateParam.unitLabel    = "Hz";
        rateParam.textFromValue = [] (float v) { return juce::String (v, 2) + " Hz"; };
        rateParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.02f, 8.0f); };
        rateParam.displayValueFromValue = [] (float v) { return juce::String (v, 2); };
        rateParam.displayUnitFromValue  = [] (float) { return juce::String ("Hz"); };
        result.params.push_back (std::move (rateParam));

        const auto percent = [] (const juce::String& id, const juce::String& name, float defaultValue)
        {
            ParamDescriptor p;
            p.id           = id;
            p.name         = name;
            p.kind         = ParamKind::Knob;
            p.range        = { 0.0f, 100.0f, 1.0f };
            p.defaultValue = defaultValue;
            p.unitLabel    = "%";
            p.textFromValue = [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; };
            p.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.0f, 100.0f); };
            p.displayValueFromValue = [] (float v) { return juce::String (juce::roundToInt (v)); };
            p.displayUnitFromValue  = [] (float) { return juce::String ("%"); };
            return p;
        };

        result.params.push_back (percent ("depth", "Depth", 70.0f));

        ParamDescriptor centreParam;
        centreParam.id           = "centre";
        centreParam.name         = "Centre";
        centreParam.kind         = ParamKind::Knob;
        centreParam.range        = juce::NormalisableRange<float> (100.0f, 4000.0f, 1.0f, 0.4f);
        centreParam.defaultValue = 700.0f;
        centreParam.unitLabel    = "Hz";
        centreParam.textFromValue = [] (float v) { return frequencyText (v); };
        centreParam.valueFromText = [] (const juce::String& t)
        {
            const auto value = parseNumber (t, 0.0f, 4000.0f);
            return juce::jlimit (100.0f, 4000.0f,
                                 t.containsIgnoreCase ("k") ? value * 1000.0f : value);
        };
        centreParam.displayValueFromValue = [] (float v)
        {
            return v >= 1000.0f ? juce::String (v / 1000.0f, 1) : juce::String (juce::roundToInt (v));
        };
        centreParam.displayUnitFromValue = [] (float v) { return juce::String (v >= 1000.0f ? "kHz" : "Hz"); };
        result.params.push_back (std::move (centreParam));

        auto feedbackParam = percent ("feedback", "Feedback", 40.0f);
        feedbackParam.range = { 0.0f, 95.0f, 1.0f };
        result.params.push_back (std::move (feedbackParam));

        ParamDescriptor stagesParam;
        stagesParam.id           = "stages";
        stagesParam.name         = "Stages";
        stagesParam.kind         = ParamKind::Selector;
        stagesParam.range        = { 0.0f, 2.0f, 1.0f };
        stagesParam.defaultValue = 1.0f; // 8 kademe: klasik
        stagesParam.choices      = { "4", "8", "12" };
        result.params.push_back (std::move (stagesParam));

        result.params.push_back (percent ("spread", "Spread", 60.0f));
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
PhaserModule::PhaserModule()
    : Module (getStaticType())
{
}

void PhaserModule::prepare (double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    for (auto* smoothed : { &rateSmoothed, &depthSmoothed, &centreSmoothed, &feedbackSmoothed,
                            &spreadSmoothed, &mixSmoothed, &outputSmoothed, &stagesSmoothed })
        smoothed->reset (currentSampleRate, 0.02);

    rateSmoothed.setCurrentAndTargetValue (getParam (rate));
    depthSmoothed.setCurrentAndTargetValue (getParam (depth));
    centreSmoothed.setCurrentAndTargetValue (getParam (centre));
    feedbackSmoothed.setCurrentAndTargetValue (getParam (feedback));
    spreadSmoothed.setCurrentAndTargetValue (getParam (spread));
    mixSmoothed.setCurrentAndTargetValue (getParam (mix));
    outputSmoothed.setCurrentAndTargetValue (getParam (output));
    stagesSmoothed.setCurrentAndTargetValue (getParam (stages));

    reset();
}

void PhaserModule::reset()
{
    lfoPhase = 0.0;
    feedbackState.fill (0.0f);

    for (auto& channel : allpass)
        for (auto& stage : channel)
            stage.clear();

    lastOutDb = -999.0f;
}

//==============================================================================
void PhaserModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples = buffer.getNumSamples();
    const auto numChannels = juce::jmin (2, buffer.getNumChannels());

    if (numSamples <= 0 || numChannels <= 0)
        return;

    rateSmoothed.setTargetValue (getParam (rate));
    depthSmoothed.setTargetValue (getParam (depth));
    centreSmoothed.setTargetValue (getParam (centre));
    feedbackSmoothed.setTargetValue (getParam (feedback));
    spreadSmoothed.setTargetValue (getParam (spread));
    mixSmoothed.setTargetValue (getParam (mix));
    outputSmoothed.setTargetValue (getParam (output));
    stagesSmoothed.setTargetValue (getParam (stages));

    auto* const* channels = buffer.getArrayOfWritePointers();
    auto* ch0 = channels[0];
    auto* ch1 = numChannels > 1 ? channels[1] : nullptr;
    auto* ap0 = allpass[0].data();
    auto* ap1 = allpass[1].data();
    const auto maxFreq = (float) currentSampleRate * 0.45f;
    const auto piOverSr = juce::MathConstants<float>::pi / (float) currentSampleRate;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto rateNow = rateSmoothed.getNextValue();
        const auto depthNow = depthSmoothed.getNextValue() * 0.01f;
        const auto centreNow = centreSmoothed.getNextValue();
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
        const auto stagesNow = stagesSmoothed.getNextValue();

        lfoPhase += (double) rateNow / currentSampleRate;

        if (lfoPhase >= 1.0)
            lfoPhase -= std::floor (lfoPhase);

        // Kademe sayısı kesirli olabilir (geçiş anında): tam kademeler tam
        // uygulanır, kesirli olan kısım harmanlanır — tık yok.
        const auto stageCount = 4.0f + stagesNow * 4.0f;    // 4 / 8 / 12
        const auto wholeStages = juce::jlimit (0, maxStages, (int) std::floor (stageCount));
        const auto partial = juce::jlimit (0.0f, 1.0f, stageCount - (float) wholeStages);

        // Channel 0
        auto phase0 = lfoPhase;
        phase0 -= std::floor (phase0);
        const auto modulation0 = (float) std::sin (juce::MathConstants<double>::twoPi * phase0);
        const auto freq0 = juce::jlimit (20.0f, maxFreq, centreNow * std::pow (2.0f, modulation0 * sweepOctaves * depthNow));
        const auto tangent0 = std::tan (juce::MathConstants<float>::pi * freq0 / (float) currentSampleRate);
        const auto coeff0 = (tangent0 - 1.0f) / (tangent0 + 1.0f);

        const auto dry0 = ch0[i];
        auto wet0 = dry0 + feedbackState[0] * feedbackNow;
        for (int stage = 0; stage < wholeStages; ++stage)
            wet0 = ap0[stage].process (wet0, coeff0);

        if (partial > 0.0f && wholeStages < maxStages)
        {
            const auto extra = ap0[wholeStages].process (wet0, coeff0);
            wet0 += (extra - wet0) * partial;
        }

        feedbackState[0] = softClip (wet0);
        ch0[i] = (dry0 + (wet0 - dry0) * mixNow) * outputGain;

        // Channel 1
        if (ch1 != nullptr)
        {
            float coeff1;
            if (spreadNow == 0.0f)
            {
                coeff1 = coeff0;
            }
            else
            {
                auto phase1 = lfoPhase + 0.5 * (double) spreadNow;
                phase1 -= std::floor (phase1);
                const auto modulation1 = (float) std::sin (juce::MathConstants<double>::twoPi * phase1);
                const auto freq1 = juce::jlimit (20.0f, maxFreq, centreNow * std::pow (2.0f, modulation1 * sweepOctaves * depthNow));
                const auto tangent1 = std::tan (juce::MathConstants<float>::pi * freq1 / (float) currentSampleRate);
                coeff1 = (tangent1 - 1.0f) / (tangent1 + 1.0f);
            }

            const auto dry1 = ch1[i];
            auto wet1 = dry1 + feedbackState[1] * feedbackNow;
            for (int stage = 0; stage < wholeStages; ++stage)
                wet1 = ap1[stage].process (wet1, coeff1);

            if (partial > 0.0f && wholeStages < maxStages)
            {
                const auto extra = ap1[wholeStages].process (wet1, coeff1);
                wet1 += (extra - wet1) * partial;
            }

            feedbackState[1] = softClip (wet1);
            ch1[i] = (dry1 + (wet1 - dry1) * mixNow) * outputGain;
        }
    }
}
//==============================================================================
// Rest (ADR 0119): every allpass and the feedback hold zeros and nothing
// glides; the LFO still moves, in the same steps as process().
bool PhaserModule::atRest() const noexcept
{
    if (rateSmoothed.isSmoothing() || depthSmoothed.isSmoothing() || centreSmoothed.isSmoothing()
        || feedbackSmoothed.isSmoothing() || spreadSmoothed.isSmoothing()
        || mixSmoothed.isSmoothing() || outputSmoothed.isSmoothing() || stagesSmoothed.isSmoothing())
        return false;

    if (feedbackState[0] != 0.0f || feedbackState[1] != 0.0f)
        return false;

    for (const auto& channel : allpass)
        for (const auto& stage : channel)
            if (stage.x1 != 0.0f || stage.y1 != 0.0f)
                return false;

    return true;
}

void PhaserModule::skipSilence (int numChannelsIn, int numSamples) noexcept
{
    const auto numChannels = juce::jmin (2, numChannelsIn);

    if (numSamples <= 0 || numChannels <= 0)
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
}

} // namespace phly::core
