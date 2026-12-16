#include "PitchModule.h"

#include <cmath>

#include "FractionalDelay.h"

namespace phly::core
{
namespace
{
    float parseNumber (const juce::String& text, float start, float end)
    {
        return juce::jlimit (start, end, text.retainCharacters ("0123456789.-").getFloatValue());
    }

    juce::String signedInteger (float v)
    {
        const auto rounded = juce::roundToInt (v);
        return (rounded >= 0 ? "+" : "") + juce::String (rounded);
    }

    juce::String frequencyText (float v)
    {
        return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz"
                            : juce::String (juce::roundToInt (v)) + " Hz";
    }

    struct DelayTap
    {
        int i0, i1, i2, i3;
        float fraction;
    };

    inline DelayTap computeTap (int writeIndex, int length, float delaySamples) noexcept
    {
        const auto clamped = juce::jlimit (1.0f, (float) (length - 3), delaySamples);
        const auto position = (float) writeIndex - clamped;
        auto wrapped = position < 0.0f ? position + (float) length : position;

        // A position just below 0 plus the length rounds to the length itself in
        // float (the step near 10^4 is 0.001), which read one past the line.
        if (wrapped >= (float) length)
            wrapped -= (float) length;

        const auto index = (int) wrapped;
        const auto fraction = wrapped - (float) index;

        int i0 = index - 1;
        if (i0 < 0) i0 += length;
        int i1 = index;
        int i2 = index + 1;
        if (i2 >= length) i2 -= length;
        int i3 = index + 2;
        if (i3 >= length) i3 -= length;

        return { i0, i1, i2, i3, fraction };
    }

    inline float readTap (const float* line, const DelayTap& tap) noexcept
    {
        return fractional_delay::hermite (line[tap.i0], line[tap.i1], line[tap.i2], line[tap.i3], tap.fraction);
    }
}

//==============================================================================
const ModuleType& PitchModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "pitch";
        result.displayName = "Pitch";
        result.cardColumns = 3;

        ParamDescriptor semitoneParam;
        semitoneParam.id           = "semitones";
        semitoneParam.name         = "Semitones";
        semitoneParam.kind         = ParamKind::Knob;
        semitoneParam.range        = { -24.0f, 24.0f, 1.0f };
        semitoneParam.defaultValue = 0.0f;
        semitoneParam.unitLabel    = "st";
        semitoneParam.bipolar      = true;
        semitoneParam.textFromValue = [] (float v) { return signedInteger (v) + " st"; };
        semitoneParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, -24.0f, 24.0f);
        };
        semitoneParam.displayValueFromValue = [] (float v) { return signedInteger (v); };
        semitoneParam.displayUnitFromValue = [] (float) { return juce::String ("st"); };
        result.params.push_back (std::move (semitoneParam));

        ParamDescriptor centParam;
        centParam.id           = "cents";
        centParam.name         = "Cents";
        centParam.kind         = ParamKind::Knob;
        centParam.range        = { -100.0f, 100.0f, 1.0f };
        centParam.defaultValue = 0.0f;
        centParam.unitLabel    = "ct";
        centParam.bipolar      = true;
        centParam.textFromValue = [] (float v) { return signedInteger (v) + " ct"; };
        centParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, -100.0f, 100.0f);
        };
        centParam.displayValueFromValue = [] (float v) { return signedInteger (v); };
        centParam.displayUnitFromValue = [] (float) { return juce::String ("ct"); };
        result.params.push_back (std::move (centParam));

        ParamDescriptor windowParam;
        windowParam.id           = "window";
        windowParam.name         = "Window";
        windowParam.kind         = ParamKind::Knob;
        windowParam.range        = juce::NormalisableRange<float> (10.0f, 100.0f, 0.1f, 0.7f);
        windowParam.defaultValue = 50.0f;
        windowParam.unitLabel    = "ms";
        windowParam.textFromValue = [] (float v)
        {
            return juce::String (std::round (v * 10.0f) / 10.0f + 0.0f, 1) + " ms";
        };
        windowParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, 10.0f, 100.0f);
        };
        windowParam.displayValueFromValue = [] (float v)
        {
            return juce::String (std::round (v * 10.0f) / 10.0f + 0.0f, 1);
        };
        windowParam.displayUnitFromValue = [] (float) { return juce::String ("ms"); };
        result.params.push_back (std::move (windowParam));

        ParamDescriptor toneParam;
        toneParam.id           = "tone";
        toneParam.name         = "Tone";
        toneParam.kind         = ParamKind::Knob;
        toneParam.range        = juce::NormalisableRange<float> (500.0f, 20000.0f, 1.0f, 0.25f);
        toneParam.defaultValue = 20000.0f;
        toneParam.unitLabel    = "Hz";
        toneParam.textFromValue = [] (float v) { return frequencyText (v); };
        toneParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, 500.0f, 20000.0f);
        };
        toneParam.displayValueFromValue = [] (float v)
        {
            return v >= 1000.0f ? juce::String (v / 1000.0f, 1) : juce::String (juce::roundToInt (v));
        };
        toneParam.displayUnitFromValue = [] (float v)
        {
            return juce::String (v >= 1000.0f ? "kHz" : "Hz");
        };
        result.params.push_back (std::move (toneParam));

        ParamDescriptor mixParam;
        mixParam.id           = "mix";
        mixParam.name         = "Mix";
        mixParam.kind         = ParamKind::Knob;
        mixParam.range        = { 0.0f, 100.0f, 1.0f };
        mixParam.defaultValue = 100.0f;
        mixParam.unitLabel    = "%";
        mixParam.textFromValue = [] (float v)
        {
            return juce::String (juce::roundToInt (v)) + " %";
        };
        mixParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, 0.0f, 100.0f);
        };
        mixParam.displayValueFromValue = [] (float v)
        {
            return juce::String (juce::roundToInt (v));
        };
        mixParam.displayUnitFromValue = [] (float) { return juce::String ("%"); };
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
        outputParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, -12.0f, 12.0f);
        };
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
PitchModule::PitchModule()
    : Module (getStaticType())
{
}

void PitchModule::prepare (double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    const auto lineLength = (int) (2.0 * (double) maxWindowMs * 0.001 * currentSampleRate) + 8;

    for (auto& line : lines)
        line.assign ((size_t) lineLength, 0.0f);

    windowSamples.reset (currentSampleRate, 0.05);
    toneCoefficient.reset (currentSampleRate, 0.02);
    mixAmount.reset (currentSampleRate, 0.02);
    outputGain.reset (currentSampleRate, 0.02);

    windowSamples.setCurrentAndTargetValue (
        getParam (window) * 0.001f * (float) currentSampleRate);

    const auto cutoff = juce::jlimit (20.0f, (float) (currentSampleRate * 0.45),
                                      getParam (tone));
    toneCoefficient.setCurrentAndTargetValue (
        (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi
                                 * (double) cutoff / currentSampleRate)));

    mixAmount.setCurrentAndTargetValue (getParam (mix) * 0.01f);
    lastOutDb = getParam (output);
    cachedOutputGain = juce::Decibels::decibelsToGain (lastOutDb);
    outputGain.setCurrentAndTargetValue (cachedOutputGain);

    reset();
}

void PitchModule::reset()
{
    for (auto& line : lines)
        std::fill (line.begin(), line.end(), 0.0f);

    writeIndex = 0;
    phase = 0.0;
    toneState.fill (0.0f);

    windowSamples.setCurrentAndTargetValue (
        getParam (window) * 0.001f * (float) currentSampleRate);
    mixAmount.setCurrentAndTargetValue (getParam (mix) * 0.01f);
    lastOutDb = getParam (output);
    cachedOutputGain = juce::Decibels::decibelsToGain (lastOutDb);
    outputGain.setCurrentAndTargetValue (cachedOutputGain);
}

//==============================================================================
void PitchModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples  = buffer.getNumSamples();
    const auto numChannels = juce::jmin (2, buffer.getNumChannels());

    if (numSamples <= 0 || numChannels <= 0 || lines[0].empty())
        return;

    const auto semitoneAmount = getParam (semitones);
    const auto centAmount     = getParam (cents) * 0.01f;
    const auto shift          = semitoneAmount + centAmount;
    const auto active         = std::abs (shift) > 0.001f;
    const auto ratio          = std::pow (2.0, (double) shift / 12.0);

    windowSamples.setTargetValue (
        juce::jmax (4.0f, getParam (window) * 0.001f * (float) currentSampleRate));

    const auto cutoff = juce::jlimit (20.0f, (float) (currentSampleRate * 0.45),
                                      getParam (tone));
    toneCoefficient.setTargetValue (
        (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi
                                 * (double) cutoff / currentSampleRate)));

    mixAmount.setTargetValue (getParam (mix) * 0.01f);

    const auto curOutDb = getParam (output);
    if (curOutDb != lastOutDb)
    {
        lastOutDb = curOutDb;
        cachedOutputGain = juce::Decibels::decibelsToGain (curOutDb);
    }
    outputGain.setTargetValue (cachedOutputGain);

    const auto lineLength = (int) lines[0].size();
    auto* const* channels = buffer.getArrayOfWritePointers();
    auto* ch0 = channels[0];
    auto* ch1 = numChannels > 1 ? channels[1] : nullptr;
    auto* line0 = lines[0].data();
    auto* line1 = lines[1].data();

    for (int i = 0; i < numSamples; ++i)
    {
        const auto window = juce::jmax (4.0f, windowSamples.getNextValue());
        const auto toneCoeff = toneCoefficient.getNextValue();
        const auto mix = mixAmount.getNextValue();
        const auto outGain = outputGain.getNextValue();

        const float in0 = ch0[i];
        const float in1 = ch1 != nullptr ? ch1[i] : 0.0f;
        line0[writeIndex] = in0;
        if (ch1 != nullptr)
            line1[writeIndex] = in1;

        if (active)
        {
            // Perde yukarı: okuma kafası yazmadan hızlıdır -> gecikme azalır.
            phase -= (ratio - 1.0) / (double) window;
            phase -= std::floor (phase);

            const auto p1 = (float) phase;
            auto p2 = p1 + 0.5f;

            if (p2 >= 1.0f)
                p2 -= 1.0f;

            const auto delay1 = 2.0f + p1 * window;
            const auto delay2 = 2.0f + p2 * window;
            const auto gain1 = 1.0f - std::abs (2.0f * p1 - 1.0f);
            const auto gain2 = 1.0f - gain1;

            const auto tap1 = computeTap (writeIndex, lineLength, delay1);
            const auto tap2 = computeTap (writeIndex, lineLength, delay2);

            const auto a0 = readTap (line0, tap1);
            const auto b0 = readTap (line0, tap2);
            const auto filtered0 = a0 * gain1 + b0 * gain2;
            toneState[0] += toneCoeff * (filtered0 - toneState[0]);
            const float wet0 = toneState[0];

            ch0[i] = (in0 * (1.0f - mix) + wet0 * mix) * outGain;

            if (ch1 != nullptr)
            {
                const auto a1 = readTap (line1, tap1);
                const auto b1 = readTap (line1, tap2);
                const auto filtered1 = a1 * gain1 + b1 * gain2;
                toneState[1] += toneCoeff * (filtered1 - toneState[1]);
                const float wet1 = toneState[1];
                ch1[i] = (in1 * (1.0f - mix) + wet1 * mix) * outGain;
            }
        }
        else
        {
            toneState[0] += toneCoeff * (in0 - toneState[0]);
            const auto mixed0 = in0 * (1.0f - mix) + in0 * mix;
            ch0[i] = mixed0 * outGain;

            if (ch1 != nullptr)
            {
                toneState[1] += toneCoeff * (in1 - toneState[1]);
                const auto mixed1 = in1 * (1.0f - mix) + in1 * mix;
                ch1[i] = mixed1 * outGain;
            }
        }

        if (++writeIndex >= lineLength)
            writeIndex = 0;
    }
}
} // namespace phly::core
