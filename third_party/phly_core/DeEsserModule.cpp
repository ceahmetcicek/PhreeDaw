#include "DeEsserModule.h"

#include <cmath>

namespace phly::core
{
namespace
{
    float parseNumber (const juce::String& text, float start, float end)
    {
        return juce::jlimit (start, end, text.retainCharacters ("0123456789.-").getFloatValue());
    }

    float timeCoefficient (float milliseconds, double sampleRate) noexcept
    {
        const auto samples = juce::jmax (1.0, (double) milliseconds * 0.001 * sampleRate);
        return (float) std::exp (-1.0 / samples);
    }

    inline float gainToDb (float gain) noexcept
    {
        return gain > 1.0e-6f ? 20.0f * std::log10 (gain) : -120.0f;
    }

    juce::String frequencyText (float v)
    {
        return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz"
                            : juce::String (juce::roundToInt (v)) + " Hz";
    }
}

//==============================================================================
const ModuleType& DeEsserModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "deesser";
        result.displayName = "De-esser";
        result.cardColumns = 2;
        result.hasGainReductionMeter = true;

        const auto decibels = [] (const juce::String& id, const juce::String& name,
                                   float low, float high, float defaultValue, bool bipolar = false)
        {
            ParamDescriptor p;
            p.id           = id;
            p.name         = name;
            p.kind         = ParamKind::Knob;
            p.range        = { low, high, 0.1f };
            p.defaultValue = defaultValue;
            p.unitLabel    = "dB";
            p.bipolar      = bipolar;
            p.textFromValue = [bipolar] (float v)
            {
                const auto rounded = std::round (v * 10.0f) / 10.0f + 0.0f;
                return (bipolar && rounded >= 0.0f ? "+" : "") + juce::String (rounded, 1) + " dB";
            };
            p.valueFromText = [low, high] (const juce::String& t) { return parseNumber (t, low, high); };
            p.displayValueFromValue = [bipolar] (float v)
            {
                const auto rounded = std::round (v * 10.0f) / 10.0f + 0.0f;
                return (bipolar && rounded >= 0.0f ? "+" : "") + juce::String (rounded, 1);
            };
            p.displayUnitFromValue = [] (float) { return juce::String ("dB"); };
            return p;
        };

        const auto milliseconds = [] (const juce::String& id, const juce::String& name,
                                       float low, float high, float defaultValue, float skew)
        {
            ParamDescriptor p;
            p.id           = id;
            p.name         = name;
            p.kind         = ParamKind::Knob;
            p.range        = juce::NormalisableRange<float> (low, high, 0.01f, skew);
            p.defaultValue = defaultValue;
            p.unitLabel    = "ms";
            p.textFromValue = [] (float v)
            {
                return v < 10.0f ? juce::String (v, 2) + " ms"
                                 : juce::String (juce::roundToInt (v)) + " ms";
            };
            p.valueFromText = [low, high] (const juce::String& t) { return parseNumber (t, low, high); };
            p.displayValueFromValue = [] (float v)
            {
                return v < 10.0f ? juce::String (v, 2) : juce::String (juce::roundToInt (v));
            };
            p.displayUnitFromValue = [] (float) { return juce::String ("ms"); };
            return p;
        };

        ParamDescriptor frequencyParam;
        frequencyParam.id           = "frequency";
        frequencyParam.name         = "Frequency";
        frequencyParam.kind         = ParamKind::Knob;
        frequencyParam.range        = juce::NormalisableRange<float> (2000.0f, 12000.0f, 1.0f, 0.5f);
        frequencyParam.defaultValue = 6000.0f;
        frequencyParam.unitLabel    = "Hz";
        frequencyParam.textFromValue = [] (float v) { return frequencyText (v); };
        frequencyParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, 2000.0f, 12000.0f);
        };
        frequencyParam.displayValueFromValue = [] (float v)
        {
            return v >= 1000.0f ? juce::String (v / 1000.0f, 1) : juce::String (juce::roundToInt (v));
        };
        frequencyParam.displayUnitFromValue = [] (float v)
        {
            return juce::String (v >= 1000.0f ? "kHz" : "Hz");
        };
        result.params.push_back (std::move (frequencyParam));

        result.params.push_back (decibels ("threshold", "Threshold", -60.0f, 0.0f, -30.0f));
        result.params.push_back (decibels ("range", "Range", 0.0f, 24.0f, 12.0f));
        result.params.push_back (milliseconds ("attack", "Attack", 0.1f, 20.0f, 1.0f, 0.4f));
        result.params.push_back (milliseconds ("release", "Release", 20.0f, 500.0f, 80.0f, 0.5f));
        result.params.push_back (decibels ("output", "Output", -12.0f, 12.0f, 0.0f, true));

        ParamDescriptor listenParam;
        listenParam.id           = "listen";
        listenParam.name         = "Listen";
        listenParam.kind         = ParamKind::Toggle;
        listenParam.defaultValue = 0.0f;
        result.params.push_back (std::move (listenParam));

        return result;
    }();

    return type;
}

//==============================================================================
DeEsserModule::DeEsserModule()
    : Module (getStaticType())
{
}

void DeEsserModule::prepare (double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    outputSmoothed.reset (currentSampleRate, 0.02);
    outputSmoothed.setCurrentAndTargetValue (
        juce::Decibels::decibelsToGain (getParam (output)));

    reset();
}

void DeEsserModule::reset()
{
    lowState1.fill (0.0f);
    lowState2.fill (0.0f);
    currentReductionDb = 0.0f;
    publishedReductionDb.store (0.0f, std::memory_order_relaxed);
    cachedSampleRate = 0.0;
    cachedFrequency = -9999.0f;
    cachedAttack = -9999.0f;
    cachedRelease = -9999.0f;
    cachedOutputParam = -9999.0f;
    outputSmoothed.setCurrentAndTargetValue (
        juce::Decibels::decibelsToGain (getParam (output)));
}

float DeEsserModule::getGainReductionDb() const noexcept
{
    return publishedReductionDb.load (std::memory_order_relaxed);
}

//==============================================================================
void DeEsserModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples  = buffer.getNumSamples();
    const auto numChannels = juce::jmin (2, buffer.getNumChannels());

    if (numSamples <= 0 || numChannels <= 0)
        return;

    const float outParam = getParam (output);
    if (outParam != cachedOutputParam)
    {
        cachedOutputParam = outParam;
        outputSmoothed.setTargetValue (juce::Decibels::decibelsToGain (outParam));
    }

    const auto thresholdDb = getParam (threshold);
    const auto rangeDb     = getParam (range);
    const auto attackParam  = getParam (attack);
    const auto releaseParam = getParam (release);
    const auto freqParam    = getParam (frequency);
    const auto listenOn     = getParam (listen) >= 0.5f;

    if (currentSampleRate != cachedSampleRate || freqParam != cachedFrequency)
    {
        cachedFrequency = freqParam;
        const auto cutoff = juce::jlimit (20.0f, (float) (currentSampleRate * 0.45), freqParam);
        lpCoeff = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi
                                          * (double) cutoff / currentSampleRate));
    }

    if (currentSampleRate != cachedSampleRate || attackParam != cachedAttack)
    {
        cachedAttack = attackParam;
        attackRate = 1.0f - timeCoefficient (attackParam, currentSampleRate);
    }

    if (currentSampleRate != cachedSampleRate || releaseParam != cachedRelease)
    {
        cachedRelease = releaseParam;
        releaseRate = 1.0f - timeCoefficient (releaseParam, currentSampleRate);
    }

    cachedSampleRate = currentSampleRate;

    auto* left = buffer.getWritePointer (0);
    auto* right = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    const bool outputSmoothing = outputSmoothed.isSmoothing();
    const float staticOutputGain = outputSmoothing ? 1.0f : outputSmoothed.getCurrentValue();
    if (! outputSmoothing)
        outputSmoothed.skip (numSamples);

    float worstReduction = 0.0f;
    float currentRed = currentReductionDb;

    const float thresholdLinear = juce::Decibels::decibelsToGain (thresholdDb);

    if (right != nullptr) // stereo
    {
        float low1_0 = lowState1[0];
        float low2_0 = lowState2[0];
        float low1_1 = lowState1[1];
        float low2_1 = lowState2[1];

        if (listenOn)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float inL = left[i];
                const float inR = right[i];

                low1_0 += lpCoeff * (inL - low1_0);
                low2_0 += lpCoeff * (low1_0 - low2_0);
                const float highL = inL - low2_0;

                low1_1 += lpCoeff * (inR - low1_1);
                low2_1 += lpCoeff * (low1_1 - low2_1);
                const float highR = inR - low2_1;

                const float detector = juce::jmax (std::abs (highL), std::abs (highR));
                float targetReduction = 0.0f;
                if (detector > thresholdLinear)
                {
                    const float detectorDb = gainToDb (detector);
                    targetReduction = juce::jmin (rangeDb, detectorDb - thresholdDb);
                }

                const float rate = targetReduction > currentRed ? attackRate : releaseRate;
                currentRed += (targetReduction - currentRed) * rate;

                worstReduction = juce::jmax (worstReduction, currentRed);

                const float bandGain = juce::Decibels::decibelsToGain (-currentRed);
                const float outGain = outputSmoothing ? outputSmoothed.getNextValue() : staticOutputGain;

                left[i] = highL * bandGain * outGain;
                right[i] = highR * bandGain * outGain;
            }
        }
        else
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float inL = left[i];
                const float inR = right[i];

                low1_0 += lpCoeff * (inL - low1_0);
                low2_0 += lpCoeff * (low1_0 - low2_0);
                const float highL = inL - low2_0;

                low1_1 += lpCoeff * (inR - low1_1);
                low2_1 += lpCoeff * (low1_1 - low2_1);
                const float highR = inR - low2_1;

                const float detector = juce::jmax (std::abs (highL), std::abs (highR));
                float targetReduction = 0.0f;
                if (detector > thresholdLinear)
                {
                    const float detectorDb = gainToDb (detector);
                    targetReduction = juce::jmin (rangeDb, detectorDb - thresholdDb);
                }

                const float rate = targetReduction > currentRed ? attackRate : releaseRate;
                currentRed += (targetReduction - currentRed) * rate;

                worstReduction = juce::jmax (worstReduction, currentRed);

                const float bandGain = juce::Decibels::decibelsToGain (-currentRed);
                const float outGain = outputSmoothing ? outputSmoothed.getNextValue() : staticOutputGain;

                left[i] = (low2_0 + highL * bandGain) * outGain;
                right[i] = (low2_1 + highR * bandGain) * outGain;
            }
        }

        lowState1[0] = low1_0;
        lowState2[0] = low2_0;
        lowState1[1] = low1_1;
        lowState2[1] = low2_1;
    }
    else // mono
    {
        float low1_0 = lowState1[0];
        float low2_0 = lowState2[0];

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = left[i];

            low1_0 += lpCoeff * (inL - low1_0);
            low2_0 += lpCoeff * (low1_0 - low2_0);
            const float highL = inL - low2_0;

            const float detector = std::abs (highL);
            float targetReduction = 0.0f;
            if (detector > thresholdLinear)
            {
                const float detectorDb = gainToDb (detector);
                targetReduction = juce::jmin (rangeDb, detectorDb - thresholdDb);
            }

            const float rate = targetReduction > currentRed ? attackRate : releaseRate;
            currentRed += (targetReduction - currentRed) * rate;

            worstReduction = juce::jmax (worstReduction, currentRed);

            const float bandGain = juce::Decibels::decibelsToGain (-currentRed);
            const float outGain = outputSmoothing ? outputSmoothed.getNextValue() : staticOutputGain;

            const float sample = listenOn ? highL * bandGain : low2_0 + highL * bandGain;
            left[i] = sample * outGain;
        }

        lowState1[0] = low1_0;
        lowState2[0] = low2_0;
    }

    currentReductionDb = currentRed;
    publishedReductionDb.store (worstReduction, std::memory_order_relaxed);
}
} // namespace phly::core
