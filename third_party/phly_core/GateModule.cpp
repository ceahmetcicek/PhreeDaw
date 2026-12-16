#include "GateModule.h"

#include <cmath>

namespace phly::core
{
namespace
{
    float parseNumber (const juce::String& text, float start, float end)
    {
        return juce::jlimit (start, end, text.retainCharacters ("0123456789.-").getFloatValue());
    }

    juce::String decibelText (float v, int decimals = 1)
    {
        const auto rounded = std::round (v * std::pow (10.0f, (float) decimals))
                             / std::pow (10.0f, (float) decimals) + 0.0f;
        return juce::String (rounded, decimals) + " dB";
    }

    /** Zaman sabitinden tek kutuplu katsayı (ms -> çarpan). */
    float timeCoefficient (float milliseconds, double sampleRate) noexcept
    {
        const auto samples = juce::jmax (1.0, (double) milliseconds * 0.001 * sampleRate);
        return (float) std::exp (-1.0 / samples);
    }
}

//==============================================================================
const ModuleType& GateModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "gate";
        result.displayName = "Gate";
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
                return v < 10.0f ? juce::String (v, 2) + " ms" : juce::String (juce::roundToInt (v)) + " ms";
            };
            p.valueFromText = [low, high] (const juce::String& t) { return parseNumber (t, low, high); };
            p.displayValueFromValue = [] (float v)
            {
                return v < 10.0f ? juce::String (v, 2) : juce::String (juce::roundToInt (v));
            };
            p.displayUnitFromValue = [] (float) { return juce::String ("ms"); };
            return p;
        };

        result.params.push_back (decibels ("threshold", "Threshold", -80.0f, 0.0f, -40.0f));
        result.params.push_back (decibels ("range", "Range", -80.0f, 0.0f, -40.0f));
        result.params.push_back (milliseconds ("attack", "Attack", 0.05f, 100.0f, 1.0f, 0.3f));
        result.params.push_back (milliseconds ("hold", "Hold", 0.0f, 500.0f, 50.0f, 0.4f));
        result.params.push_back (milliseconds ("release", "Release", 5.0f, 2000.0f, 150.0f, 0.35f));

        ParamDescriptor sidechainParam;
        sidechainParam.id           = "sidechain";
        sidechainParam.name         = "SC HP";
        sidechainParam.kind         = ParamKind::Knob;
        sidechainParam.range        = juce::NormalisableRange<float> (20.0f, 2000.0f, 1.0f, 0.4f);
        sidechainParam.defaultValue = 20.0f; // kapalı sayılır
        sidechainParam.unitLabel    = "Hz";
        sidechainParam.textFromValue = [] (float v)
        {
            return v <= 21.0f ? juce::String ("Off") : juce::String (juce::roundToInt (v)) + " Hz";
        };
        sidechainParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 20.0f, 2000.0f); };
        sidechainParam.displayValueFromValue = [] (float v)
        {
            return v <= 21.0f ? juce::String ("Off") : juce::String (juce::roundToInt (v));
        };
        sidechainParam.displayUnitFromValue = [] (float v) { return juce::String (v <= 21.0f ? "" : "Hz"); };
        result.params.push_back (std::move (sidechainParam));

        result.params.push_back (decibels ("output", "Output", -12.0f, 12.0f, 0.0f, true));

        return result;
    }();

    return type;
}

//==============================================================================
GateModule::GateModule()
    : Module (getStaticType())
{
}

void GateModule::prepare (double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    outputSmoothed.reset (currentSampleRate, 0.02);
    outputSmoothed.setCurrentAndTargetValue (getParam (output));

    reset();
}

void GateModule::reset()
{
    for (auto& channel : sidechainFilter)
        channel = {};

    envelope = 0.0f;
    gateOpen = false;
    holdCountdown = 0.0;

    cachedSampleRate = 0.0;
    cachedThreshold = -9999.0f;
    cachedRange = -9999.0f;
    cachedAttack = -9999.0f;
    cachedHold = -9999.0f;
    cachedRelease = -9999.0f;
    cachedSidechain = -9999.0f;
    cachedOutput = -9999.0f;

    currentGain = juce::Decibels::decibelsToGain (getParam (range));
    gainReductionDb.store (0.0f, std::memory_order_relaxed);
}

//==============================================================================
void GateModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples = buffer.getNumSamples();
    const auto numChannels = juce::jmin (2, buffer.getNumChannels());

    if (numSamples <= 0 || numChannels <= 0)
        return;

    const float outParam = getParam (output);
    if (outParam != cachedOutput)
    {
        cachedOutput = outParam;
        outputSmoothed.setTargetValue (outParam);
    }

    const auto thresholdDb = getParam (threshold);
    const auto rangeDb = getParam (range);
    const auto attackMs = getParam (attack);
    const auto holdMs = getParam (hold);
    const auto releaseMs = getParam (release);
    const auto sidechainHz = getParam (sidechain);

    if (thresholdDb != cachedThreshold)
    {
        cachedThreshold = thresholdDb;
        openLevel = juce::Decibels::decibelsToGain (thresholdDb);
        closeLevel = juce::Decibels::decibelsToGain (thresholdDb - hysteresisDb);
    }

    if (rangeDb != cachedRange)
    {
        cachedRange = rangeDb;
        closedGain = juce::Decibels::decibelsToGain (rangeDb);
    }

    const bool transparent = rangeDb >= -0.01f;

    if (attackMs != cachedAttack || currentSampleRate != cachedSampleRate)
    {
        cachedAttack = attackMs;
        attackCoefficient = timeCoefficient (attackMs, currentSampleRate);
        envelopeCoefficient = timeCoefficient (juce::jmax (0.5f, attackMs * 0.5f), currentSampleRate);
    }

    if (releaseMs != cachedRelease || currentSampleRate != cachedSampleRate)
    {
        cachedRelease = releaseMs;
        releaseCoefficient = timeCoefficient (releaseMs, currentSampleRate);
    }

    if (holdMs != cachedHold || currentSampleRate != cachedSampleRate)
    {
        cachedHold = holdMs;
        holdSamples = (double) holdMs * 0.001 * currentSampleRate;
    }

    if (sidechainHz != cachedSidechain || currentSampleRate != cachedSampleRate)
    {
        cachedSidechain = sidechainHz;
        filtering = sidechainHz > 21.0f;
        if (filtering)
        {
            filterCoefficients = phly::filter_dsp::makeCoefficients (
                sidechainHz, phly::filter_dsp::resonanceToK (0.0f), currentSampleRate);
        }
    }

    cachedSampleRate = currentSampleRate;

    auto* left = buffer.getWritePointer (0);
    auto* right = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    const bool outputSmoothing = outputSmoothed.isSmoothing();
    const float staticOutputGain = outputSmoothing
                                       ? 1.0f
                                       : juce::Decibels::decibelsToGain (outputSmoothed.getCurrentValue());
    if (! outputSmoothing)
        outputSmoothed.skip (numSamples);

    float minAppliedGain = 1.0f;
    const float envCoeffInv = 1.0f - envelopeCoefficient;

    if (right != nullptr) // stereo
    {
        auto scFilter0 = sidechainFilter[0];
        auto scFilter1 = sidechainFilter[1];

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = left[i];
            const float inR = right[i];

            float sampleL = inL;
            float sampleR = inR;

            if (filtering)
            {
                sampleL = phly::filter_dsp::process (sampleL, scFilter0, filterCoefficients).hp;
                sampleR = phly::filter_dsp::process (sampleR, scFilter1, filterCoefficients).hp;
            }

            const float detector = juce::jmax (std::abs (sampleL), std::abs (sampleR));

            envelope = detector > envelope
                           ? detector
                           : envelope * envelopeCoefficient + detector * envCoeffInv;

            if (! gateOpen)
            {
                if (envelope >= openLevel)
                {
                    gateOpen = true;
                    holdCountdown = holdSamples;
                }
            }
            else
            {
                if (envelope >= closeLevel)
                {
                    holdCountdown = holdSamples;
                }
                else if (holdCountdown > 0.0)
                {
                    holdCountdown -= 1.0;
                }
                else
                {
                    gateOpen = false;
                }
            }

            const auto targetGain = gateOpen ? 1.0f : closedGain;
            const auto coefficient = targetGain > currentGain ? attackCoefficient : releaseCoefficient;
            currentGain = targetGain + (currentGain - targetGain) * coefficient;

            const auto appliedGain = transparent ? 1.0f : currentGain;
            const auto outputGain = outputSmoothing
                                        ? juce::Decibels::decibelsToGain (outputSmoothed.getNextValue())
                                        : staticOutputGain;

            const auto totalGain = appliedGain * outputGain;
            left[i] = inL * totalGain;
            right[i] = inR * totalGain;

            if (appliedGain < minAppliedGain)
                minAppliedGain = appliedGain;
        }

        sidechainFilter[0] = scFilter0;
        sidechainFilter[1] = scFilter1;
    }
    else // mono
    {
        auto scFilter0 = sidechainFilter[0];

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = left[i];
            float sampleL = inL;

            if (filtering)
                sampleL = phly::filter_dsp::process (sampleL, scFilter0, filterCoefficients).hp;

            const float detector = std::abs (sampleL);

            envelope = detector > envelope
                           ? detector
                           : envelope * envelopeCoefficient + detector * envCoeffInv;

            if (! gateOpen)
            {
                if (envelope >= openLevel)
                {
                    gateOpen = true;
                    holdCountdown = holdSamples;
                }
            }
            else
            {
                if (envelope >= closeLevel)
                {
                    holdCountdown = holdSamples;
                }
                else if (holdCountdown > 0.0)
                {
                    holdCountdown -= 1.0;
                }
                else
                {
                    gateOpen = false;
                }
            }

            const auto targetGain = gateOpen ? 1.0f : closedGain;
            const auto coefficient = targetGain > currentGain ? attackCoefficient : releaseCoefficient;
            currentGain = targetGain + (currentGain - targetGain) * coefficient;

            const auto appliedGain = transparent ? 1.0f : currentGain;
            const auto outputGain = outputSmoothing
                                        ? juce::Decibels::decibelsToGain (outputSmoothed.getNextValue())
                                        : staticOutputGain;

            left[i] = inL * appliedGain * outputGain;

            if (appliedGain < minAppliedGain)
                minAppliedGain = appliedGain;
        }

        sidechainFilter[0] = scFilter0;
    }

    const float worstReduction = juce::jmax (0.0f, -juce::Decibels::gainToDecibels (minAppliedGain, -80.0f));
    gainReductionDb.store (worstReduction, std::memory_order_relaxed);
}
} // namespace phly::core
