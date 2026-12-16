#include "Eq3Module.h"

#include <cmath>

namespace phly::core
{
namespace
{
    constexpr phly::eq_dsp::Shape shapes[3] { phly::eq_dsp::Shape::lowShelf,
                                              phly::eq_dsp::Shape::bell,
                                              phly::eq_dsp::Shape::highShelf };

    juce::NormalisableRange<float> logRange (float start, float end)
    {
        juce::NormalisableRange<float> range { start, end };
        range.setSkewForCentre (std::sqrt (start * end));
        return range;
    }

    juce::String formatGainDisplay (float value)
    {
        const auto rounded = std::round (value * 10.0f) / 10.0f + 0.0f;
        return (rounded >= 0.0f ? "+" : "") + juce::String (rounded, 1);
    }

    juce::String formatFrequencyValue (float hz)
    {
        return hz < 999.5f ? juce::String (juce::roundToInt (hz)) : juce::String (hz / 1000.0f, 2);
    }

    juce::String formatFrequencyUnit (float hz)
    {
        return hz < 999.5f ? juce::String ("Hz") : juce::String ("kHz");
    }

    juce::String formatFrequencyText (float hz)
    {
        return formatFrequencyValue (hz) + " " + formatFrequencyUnit (hz);
    }

    float parseFrequency (const juce::String& text, float start, float end)
    {
        const auto trimmed = text.trim();
        const auto multiplier = trimmed.containsIgnoreCase ("k") ? 1000.0f : 1.0f;
        return juce::jlimit (start, end, trimmed.getFloatValue() * multiplier);
    }

    ParamDescriptor makeGainParam (const juce::String& id, const juce::String& name)
    {
        ParamDescriptor param;
        param.id           = id;
        param.name         = name;
        param.kind         = ParamKind::Knob;
        param.range        = { -12.0f, 12.0f, 0.1f };
        param.defaultValue = 0.0f;
        param.unitLabel    = "dB";
        param.bipolar      = true;
        param.textFromValue = [] (float value) { return formatGainDisplay (value) + " dB"; };
        param.valueFromText = [] (const juce::String& text)
        {
            return juce::jlimit (-12.0f, 12.0f, text.retainCharacters ("0123456789.-").getFloatValue());
        };
        param.displayValueFromValue = [] (float value) { return formatGainDisplay (value); };
        param.displayUnitFromValue  = [] (float) { return juce::String ("dB"); };
        return param;
    }

    ParamDescriptor makeFrequencyParam (const juce::String& id, const juce::String& name,
                                        float start, float end, float defaultHz)
    {
        ParamDescriptor param;
        param.id           = id;
        param.name         = name;
        param.kind         = ParamKind::Knob;
        param.range        = logRange (start, end);
        param.defaultValue = defaultHz;
        param.unitLabel    = "Hz";
        param.textFromValue = [] (float value) { return formatFrequencyText (value); };
        param.valueFromText = [start, end] (const juce::String& text) { return parseFrequency (text, start, end); };
        param.displayValueFromValue = [] (float value) { return formatFrequencyValue (value); };
        param.displayUnitFromValue  = [] (float value) { return formatFrequencyUnit (value); };
        return param;
    }

    inline float svfStep (float input, float& ic1, float& ic2, const phly::eq_dsp::Coefficients& c) noexcept
    {
        const auto v3 = input - ic2;
        const auto v1 = c.a1 * ic1 + c.a2 * v3;
        const auto v2 = ic2 + c.a2 * ic1 + c.a3 * v3;

        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;

        return c.m0 * input + c.m1 * v1 + c.m2 * v2;
    }
}

//==============================================================================
const ModuleType& Eq3Module::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "eq3";
        result.displayName = "EQ3";
        result.cardColumns = 3;

        result.params.push_back (makeGainParam ("low", "Low"));
        result.params.push_back (makeGainParam ("mid", "Mid"));
        result.params.push_back (makeGainParam ("high", "High"));
        result.params.push_back (makeFrequencyParam ("lowfreq", "Low Freq", 30.0f, 500.0f, 120.0f));
        result.params.push_back (makeFrequencyParam ("midfreq", "Mid Freq", 200.0f, 8000.0f, 1000.0f));
        result.params.push_back (makeFrequencyParam ("highfreq", "High Freq", 2000.0f, 16000.0f, 8000.0f));

        return result;
    }();

    return type;
}

//==============================================================================
Eq3Module::Eq3Module()
    : Module (getStaticType())
{
}

void Eq3Module::prepare (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    for (int b = 0; b < numBands; ++b)
    {
        gainSmoothers[(size_t) b].reset (sampleRate, 0.02);
        gainSmoothers[(size_t) b].setCurrentAndTargetValue (getParam (lowGain + b));

        frequencySmoothers[(size_t) b].reset (sampleRate, 0.02);
        frequencySmoothers[(size_t) b].setCurrentAndTargetValue (getParam (lowFreq + b));
    }

    for (auto& channel : states)
        channel.fill ({});

    cachedGain.fill (-9999.0f);
    cachedFreq.fill (-9999.0f);

    updateCoefficients();
}

void Eq3Module::reset()
{
    for (int b = 0; b < numBands; ++b)
    {
        gainSmoothers[(size_t) b].setCurrentAndTargetValue (gainSmoothers[(size_t) b].getTargetValue());
        frequencySmoothers[(size_t) b].setCurrentAndTargetValue (frequencySmoothers[(size_t) b].getTargetValue());
    }

    for (auto& channel : states)
        channel.fill ({});

    cachedGain.fill (-9999.0f);
    cachedFreq.fill (-9999.0f);

    updateCoefficients();
}

void Eq3Module::updateCoefficients()
{
    for (int b = 0; b < numBands; ++b)
        coefficients[(size_t) b] = phly::eq_dsp::makeCoefficients (shapes[b],
                                                                   frequencySmoothers[(size_t) b].getCurrentValue(),
                                                                   gainSmoothers[(size_t) b].getCurrentValue(),
                                                                   b == 1 ? midQ : shelfQ,
                                                                   currentSampleRate);
}

void Eq3Module::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples  = buffer.getNumSamples();
    const auto numChannels = juce::jmin (buffer.getNumChannels(), 2);

    if (numSamples <= 0 || numChannels <= 0)
        return;

    bool smoothing = false;

    for (int b = 0; b < numBands; ++b)
    {
        const float g = getParam (lowGain + b);
        if (g != cachedGain[(size_t) b])
        {
            cachedGain[(size_t) b] = g;
            gainSmoothers[(size_t) b].setTargetValue (g);
        }

        const float f = getParam (lowFreq + b);
        if (f != cachedFreq[(size_t) b])
        {
            cachedFreq[(size_t) b] = f;
            frequencySmoothers[(size_t) b].setTargetValue (f);
        }

        smoothing = smoothing || gainSmoothers[(size_t) b].isSmoothing()
                              || frequencySmoothers[(size_t) b].isSmoothing();
    }

    const int interval = smoothing ? coefficientInterval : numSamples;

    for (int start = 0; start < numSamples; start += interval)
    {
        const int length = juce::jmin (interval, numSamples - start);

        if (smoothing)
        {
            for (int b = 0; b < numBands; ++b)
            {
                gainSmoothers[(size_t) b].skip (length);
                frequencySmoothers[(size_t) b].skip (length);
            }

            updateCoefficients();
        }

        const auto& c0 = coefficients[0];
        const auto& c1 = coefficients[1];
        const auto& c2 = coefficients[2];

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto* data = buffer.getWritePointer (ch, start);
            auto& s0 = states[(size_t) ch][0];
            auto& s1 = states[(size_t) ch][1];
            auto& s2 = states[(size_t) ch][2];

            float ic1_0 = s0.ic1eq;
            float ic2_0 = s0.ic2eq;
            float ic1_1 = s1.ic1eq;
            float ic2_1 = s1.ic2eq;
            float ic1_2 = s2.ic1eq;
            float ic2_2 = s2.ic2eq;

            for (int i = 0; i < length; ++i)
            {
                float sample = data[i];
                sample = svfStep (sample, ic1_0, ic2_0, c0);
                sample = svfStep (sample, ic1_1, ic2_1, c1);
                sample = svfStep (sample, ic1_2, ic2_2, c2);
                data[i] = sample;
            }

            s0.ic1eq = ic1_0;
            s0.ic2eq = ic2_0;
            s1.ic1eq = ic1_1;
            s1.ic2eq = ic2_1;
            s2.ic1eq = ic1_2;
            s2.ic2eq = ic2_2;
        }
    }

    for (auto& channel : states)
        for (auto& state : channel)
            phly::eq_dsp::snapToZero (state);
}
//==============================================================================
// Rest (ADR 0119): every band's filter holds zeros and nothing glides.
// Nothing moves with time.
bool Eq3Module::atRest() const noexcept
{
    for (int b = 0; b < numBands; ++b)
        if (gainSmoothers[(size_t) b].isSmoothing() || frequencySmoothers[(size_t) b].isSmoothing())
            return false;

    for (const auto& channel : states)
        for (const auto& state : channel)
            if (state.ic1eq != 0.0f || state.ic2eq != 0.0f)
                return false;

    return true;
}

void Eq3Module::skipSilence (int, int) noexcept {}

} // namespace phly::core
