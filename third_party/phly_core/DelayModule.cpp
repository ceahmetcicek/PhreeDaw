#include "DelayModule.h"

#include <cmath>

namespace phly::core
{
namespace
{
    constexpr int coefficientInterval = 16;

    juce::NormalisableRange<float> logRange (float start, float end)
    {
        juce::NormalisableRange<float> range { start, end };
        range.setSkewForCentre (std::sqrt (start * end));
        return range;
    }

    float parseNumber (const juce::String& text, float start, float end)
    {
        const auto trimmed = text.trim();
        const auto multiplier = trimmed.containsIgnoreCase ("k") ? 1000.0f : 1.0f;
        return juce::jlimit (start, end, trimmed.retainCharacters ("0123456789.-").getFloatValue() * multiplier);
    }

    juce::String millisecondsValue (float ms)
    {
        if (ms < 9.995f)  return juce::String (ms, 2);
        if (ms < 99.95f)  return juce::String (ms, 1);
        return juce::String (juce::roundToInt (ms));
    }

    juce::String frequencyValue (float hz)
    {
        return hz < 999.5f ? juce::String (juce::roundToInt (hz)) : juce::String (hz / 1000.0f, 2);
    }

    juce::String frequencyUnit (float hz)
    {
        return hz < 999.5f ? juce::String ("Hz") : juce::String ("kHz");
    }
}

//==============================================================================
const ModuleType& DelayModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "delay";
        result.displayName = "Delay";
        result.cardColumns = 3; // 3 x 2: time/feedback/mix + lowcut/highcut/pingpong

        ParamDescriptor timeParam;
        timeParam.id           = "time";
        timeParam.name         = "Time";
        timeParam.kind         = ParamKind::Knob;
        timeParam.range        = logRange (1.0f, 2000.0f);
        timeParam.defaultValue = 350.0f;
        timeParam.unitLabel    = "ms";
        timeParam.textFromValue = [] (float v) { return millisecondsValue (v) + " ms"; };
        timeParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 1.0f, 2000.0f); };
        timeParam.displayValueFromValue = [] (float v) { return millisecondsValue (v); };
        timeParam.displayUnitFromValue  = [] (float) { return juce::String ("ms"); };
        result.params.push_back (std::move (timeParam));

        ParamDescriptor feedbackParam;
        feedbackParam.id           = "feedback";
        feedbackParam.name         = "Feedback";
        feedbackParam.kind         = ParamKind::Knob;
        feedbackParam.range        = { 0.0f, 95.0f, 1.0f };
        feedbackParam.defaultValue = 35.0f;
        feedbackParam.textFromValue = [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; };
        feedbackParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.0f, 95.0f); };
        feedbackParam.displayValueFromValue = [] (float v) { return juce::String (juce::roundToInt (v)); };
        feedbackParam.displayUnitFromValue  = [] (float) { return juce::String ("%"); };
        result.params.push_back (std::move (feedbackParam));

        ParamDescriptor mixParam;
        mixParam.id           = "mix";
        mixParam.name         = "Mix";
        mixParam.kind         = ParamKind::Knob;
        mixParam.range        = { 0.0f, 100.0f, 1.0f };
        mixParam.defaultValue = 30.0f;
        mixParam.textFromValue = [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; };
        mixParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.0f, 100.0f); };
        mixParam.displayValueFromValue = [] (float v) { return juce::String (juce::roundToInt (v)); };
        mixParam.displayUnitFromValue  = [] (float) { return juce::String ("%"); };
        result.params.push_back (std::move (mixParam));

        ParamDescriptor lowCutParam;
        lowCutParam.id           = "lowcut";
        lowCutParam.name         = "Low Cut";
        lowCutParam.kind         = ParamKind::Knob;
        lowCutParam.range        = logRange (20.0f, 2000.0f);
        lowCutParam.defaultValue = 20.0f;
        lowCutParam.unitLabel    = "Hz";
        lowCutParam.textFromValue = [] (float v) { return frequencyValue (v) + " " + frequencyUnit (v); };
        lowCutParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 20.0f, 2000.0f); };
        lowCutParam.displayValueFromValue = [] (float v) { return frequencyValue (v); };
        lowCutParam.displayUnitFromValue  = [] (float v) { return frequencyUnit (v); };
        result.params.push_back (std::move (lowCutParam));

        ParamDescriptor highCutParam;
        highCutParam.id           = "highcut";
        highCutParam.name         = "High Cut";
        highCutParam.kind         = ParamKind::Knob;
        highCutParam.range        = logRange (1000.0f, 20000.0f);
        highCutParam.defaultValue = 20000.0f;
        highCutParam.unitLabel    = "Hz";
        highCutParam.textFromValue = [] (float v) { return frequencyValue (v) + " " + frequencyUnit (v); };
        highCutParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 1000.0f, 20000.0f); };
        highCutParam.displayValueFromValue = [] (float v) { return frequencyValue (v); };
        highCutParam.displayUnitFromValue  = [] (float v) { return frequencyUnit (v); };
        result.params.push_back (std::move (highCutParam));

        ParamDescriptor pingPongParam;
        pingPongParam.id           = "pingpong";
        pingPongParam.name         = "Ping Pong";
        pingPongParam.kind         = ParamKind::Toggle;
        pingPongParam.range        = { 0.0f, 1.0f, 1.0f };
        pingPongParam.defaultValue = 0.0f;
        result.params.push_back (std::move (pingPongParam));

        return result;
    }();

    return type;
}

//==============================================================================
DelayModule::DelayModule()
    : Module (getStaticType())
{
}

void DelayModule::prepare (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    lineLength = juce::jmax (64, (int) std::ceil (maxDelaySeconds * sampleRate) + 4);

    for (auto& line : lines)
        line.assign ((size_t) lineLength, 0.0f);

    writeIndex = 0;

    delaySamples.reset (sampleRate, 0.15); // "bant makarası": yavaş, pürüzsüz kayma
    feedbackAmount.reset (sampleRate, 0.02);
    mixAmount.reset (sampleRate, 0.02);
    pingPongBlend.reset (sampleRate, 0.02);
    lowCutHz.reset (sampleRate, 0.02);
    highCutHz.reset (sampleRate, 0.02);

    delaySamples.setCurrentAndTargetValue (juce::jmax (1.0f, getParam (time) * 0.001f * (float) sampleRate));
    feedbackAmount.setCurrentAndTargetValue (getParam (feedback) * 0.01f);
    mixAmount.setCurrentAndTargetValue (getParam (mix) * 0.01f);
    pingPongBlend.setCurrentAndTargetValue (getParam (pingPong) > 0.5f ? 1.0f : 0.0f);
    lowCutHz.setCurrentAndTargetValue (getParam (lowCut));
    highCutHz.setCurrentAndTargetValue (getParam (highCut));

    reset();
}

void DelayModule::reset()
{
    for (auto& line : lines)
        std::fill (line.begin(), line.end(), 0.0f);

    lowCutState = {};
    highCutState = {};

    lowCutCoefficients = phly::eq_dsp::makeCoefficients (phly::eq_dsp::Shape::lowCut,
                                                         lowCutHz.getCurrentValue(), 0.0f, 0.7071f, currentSampleRate);
    highCutCoefficients = phly::eq_dsp::makeCoefficients (phly::eq_dsp::Shape::highCut,
                                                          highCutHz.getCurrentValue(), 0.0f, 0.7071f, currentSampleRate);
}

//==============================================================================
float DelayModule::readDelayed (int channel, float delayInSamples) const noexcept
{
    // Kesirli okuma: doğrusal ara değer (okuma kafası kayarken pürüzsüz).
    const auto position = (float) writeIndex - delayInSamples;
    auto wrapped = position;

    if (wrapped < 0.0f)
        wrapped += (float) lineLength;

    // A position just below 0 plus the length rounds to the length itself in
    // float (the step near 10^4 is 0.001), which read one past the line.
    if (wrapped >= (float) lineLength)
        wrapped -= (float) lineLength;

    const int index0 = (int) wrapped;
    const int index1 = (index0 + 1 >= lineLength) ? 0 : (index0 + 1);
    const auto fraction = wrapped - (float) index0;

    const auto* line = lines[(size_t) channel].data();
    return line[(size_t) index0] + (line[(size_t) index1] - line[(size_t) index0]) * fraction;
}

void DelayModule::process (juce::AudioBuffer<float>& buffer)
{
    const int numChannels = juce::jmin (buffer.getNumChannels(), 2);
    const int numSamples = buffer.getNumSamples();

    if (numChannels <= 0 || numSamples <= 0 || lineLength <= 0)
        return;

    delaySamples.setTargetValue (juce::jlimit (1.0f, (float) lineLength - 4.0f,
                                               getParam (time) * 0.001f * (float) currentSampleRate));
    feedbackAmount.setTargetValue (getParam (feedback) * 0.01f);
    mixAmount.setTargetValue (getParam (mix) * 0.01f);
    pingPongBlend.setTargetValue (getParam (pingPong) > 0.5f ? 1.0f : 0.0f);
    lowCutHz.setTargetValue (getParam (lowCut));
    highCutHz.setTargetValue (getParam (highCut));

    auto* left = buffer.getWritePointer (0);
    auto* right = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;
    auto* line0 = lines[0].data();
    auto* line1 = lines[1].data();

    for (int start = 0; start < numSamples; start += coefficientInterval)
    {
        const int length = juce::jmin (coefficientInterval, numSamples - start);

        // Filtre katsayıları alt blok başına (yumuşatma sürerken kayar).
        if (lowCutHz.isSmoothing() || highCutHz.isSmoothing())
        {
            lowCutHz.skip (length);
            highCutHz.skip (length);
            lowCutCoefficients = phly::eq_dsp::makeCoefficients (phly::eq_dsp::Shape::lowCut,
                                                                 lowCutHz.getCurrentValue(), 0.0f, 0.7071f, currentSampleRate);
            highCutCoefficients = phly::eq_dsp::makeCoefficients (phly::eq_dsp::Shape::highCut,
                                                                  highCutHz.getCurrentValue(), 0.0f, 0.7071f, currentSampleRate);
        }

        for (int i = start; i < start + length; ++i)
        {
            const auto delay = delaySamples.getNextValue();
            const auto fb = feedbackAmount.getNextValue();
            const auto wetAmount = mixAmount.getNextValue();
            const auto pong = pingPongBlend.getNextValue();

            const auto dryLeft = left[i];
            const auto dryRight = right != nullptr ? right[i] : 0.0f;

            // Gecikme hattından oku.
            const auto position = (float) writeIndex - delay;
            auto wrapped = position;
            if (wrapped < 0.0f)
                wrapped += (float) lineLength;

            // Just below 0 plus the length rounds to the length (see readDelayed).
            if (wrapped >= (float) lineLength)
                wrapped -= (float) lineLength;

            const int index0 = (int) wrapped;
            const int index1 = (index0 + 1 >= lineLength) ? 0 : (index0 + 1);
            const auto fraction = wrapped - (float) index0;

            const auto wetLeft = line0[index0] + (line0[index1] - line0[index0]) * fraction;
            const auto wetRight = right != nullptr
                                      ? (line1[index0] + (line1[index1] - line1[index0]) * fraction)
                                      : 0.0f;

            // Geri besleme döngüsünde filtre (her turda biraz daha koyu/ince).
            auto feedbackLeft = phly::eq_dsp::process (wetLeft, lowCutState[0], lowCutCoefficients);
            feedbackLeft = phly::eq_dsp::process (feedbackLeft, highCutState[0], highCutCoefficients);

            auto feedbackRight = wetRight;

            if (right != nullptr)
            {
                feedbackRight = phly::eq_dsp::process (wetRight, lowCutState[1], lowCutCoefficients);
                feedbackRight = phly::eq_dsp::process (feedbackRight, highCutState[1], highCutCoefficients);
            }

            // Ping-pong: geri besleme karşı kanala gider (0 = düz, 1 = çapraz).
            const auto routedLeft = feedbackLeft + (feedbackRight - feedbackLeft) * pong;
            const auto routedRight = feedbackRight + (feedbackLeft - feedbackRight) * pong;

            line0[writeIndex] = dryLeft + routedLeft * fb;

            if (right != nullptr)
                line1[writeIndex] = dryRight + routedRight * fb;

            left[i] = dryLeft + (wetLeft - dryLeft) * wetAmount;

            if (right != nullptr)
                right[i] = dryRight + (wetRight - dryRight) * wetAmount;

            writeIndex = (writeIndex + 1 >= lineLength) ? 0 : (writeIndex + 1);
        }
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        phly::eq_dsp::snapToZero (lowCutState[(size_t) ch]);
        phly::eq_dsp::snapToZero (highCutState[(size_t) ch]);
    }
}
//==============================================================================
// Rest (ADR 0119): both lines and the feedback filters hold zeros and nothing
// glides; only the write head moves (its position enters the read position
// in float, so it advances exactly).
bool DelayModule::atRest() const noexcept
{
    if (delaySamples.isSmoothing() || feedbackAmount.isSmoothing() || mixAmount.isSmoothing()
        || pingPongBlend.isSmoothing() || lowCutHz.isSmoothing() || highCutHz.isSmoothing())
        return false;

    for (int ch = 0; ch < 2; ++ch)
        if (lowCutState[(size_t) ch].ic1eq != 0.0f || lowCutState[(size_t) ch].ic2eq != 0.0f
            || highCutState[(size_t) ch].ic1eq != 0.0f || highCutState[(size_t) ch].ic2eq != 0.0f)
            return false;

    return isSilent (lines[0]) && isSilent (lines[1]);
}

void DelayModule::skipSilence (int numChannels, int numSamples) noexcept
{
    if (numChannels <= 0 || numSamples <= 0 || lineLength <= 0)
        return;

    writeIndex = advanceIndex (writeIndex, numSamples, lineLength);
}

} // namespace phly::core
