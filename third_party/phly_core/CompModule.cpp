#include "CompModule.h"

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

    inline float computeGainDbFast (float inputDb, float thresholdDb, float slope) noexcept
    {
        const auto overshoot = inputDb - thresholdDb;

        if (2.0f * overshoot < -CompModule::kneeWidthDb)
            return 0.0f;

        if (2.0f * std::abs (overshoot) <= CompModule::kneeWidthDb)
        {
            const auto x = overshoot + CompModule::kneeWidthDb * 0.5f;
            return (slope * x * x) / (2.0f * CompModule::kneeWidthDb);
        }

        return slope * overshoot;
    }
}

//==============================================================================
const ModuleType& CompModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "comp";
        result.displayName = "Comp";
        result.cardColumns = 3;     // beş knob + gösterge: 3 x 2 ızgara
        result.hasGainReductionMeter = true;

        ParamDescriptor thresholdParam;
        thresholdParam.id           = "threshold";
        thresholdParam.name         = "Threshold";
        thresholdParam.kind         = ParamKind::Knob;
        thresholdParam.range        = { -60.0f, 0.0f, 0.1f };
        thresholdParam.defaultValue = -18.0f;
        thresholdParam.unitLabel    = "dB";
        thresholdParam.textFromValue = [] (float value) { return juce::String (value, 1) + " dB"; };
        thresholdParam.valueFromText = [] (const juce::String& text) { return parseClamped (text, -60.0f, 0.0f); };
        thresholdParam.displayValueFromValue = [] (float value) { return juce::String (value, 1); };
        thresholdParam.displayUnitFromValue  = [] (float) { return juce::String ("dB"); };
        result.params.push_back (std::move (thresholdParam));

        ParamDescriptor ratioParam;
        ratioParam.id           = "ratio";
        ratioParam.name         = "Ratio";
        ratioParam.kind         = ParamKind::Knob;
        ratioParam.range        = logRange (1.0f, 20.0f, 4.0f);
        ratioParam.defaultValue = 4.0f;
        ratioParam.textFromValue = [] (float value) { return juce::String (value, 1) + ":1"; };
        ratioParam.valueFromText = [] (const juce::String& text)
        {
            return parseClamped (text.upToFirstOccurrenceOf (":", false, false), 1.0f, 20.0f);
        };
        ratioParam.displayValueFromValue = [] (float value) { return juce::String (value, 1); };
        ratioParam.displayUnitFromValue  = [] (float) { return juce::String (": 1"); };
        result.params.push_back (std::move (ratioParam));

        ParamDescriptor attackParam;
        attackParam.id           = "attack";
        attackParam.name         = "Attack";
        attackParam.kind         = ParamKind::Knob;
        attackParam.range        = logRange (0.1f, 100.0f, 3.1622777f);
        attackParam.defaultValue = 10.0f;
        attackParam.unitLabel    = "ms";
        attackParam.textFromValue = [] (float value) { return formatMilliseconds (value) + " ms"; };
        attackParam.valueFromText = [] (const juce::String& text) { return parseClamped (text, 0.1f, 100.0f); };
        attackParam.displayValueFromValue = [] (float value) { return formatMilliseconds (value); };
        attackParam.displayUnitFromValue  = [] (float) { return juce::String ("ms"); };
        result.params.push_back (std::move (attackParam));

        ParamDescriptor releaseParam;
        releaseParam.id           = "release";
        releaseParam.name         = "Release";
        releaseParam.kind         = ParamKind::Knob;
        releaseParam.range        = logRange (10.0f, 1000.0f, 100.0f);
        releaseParam.defaultValue = 100.0f;
        releaseParam.unitLabel    = "ms";
        releaseParam.textFromValue = [] (float value) { return formatMilliseconds (value) + " ms"; };
        releaseParam.valueFromText = [] (const juce::String& text) { return parseClamped (text, 10.0f, 1000.0f); };
        releaseParam.displayValueFromValue = [] (float value) { return formatMilliseconds (value); };
        releaseParam.displayUnitFromValue  = [] (float) { return juce::String ("ms"); };
        result.params.push_back (std::move (releaseParam));

        ParamDescriptor makeupParam;
        makeupParam.id           = "makeup";
        makeupParam.name         = "Makeup";
        makeupParam.kind         = ParamKind::Knob;
        makeupParam.range        = { 0.0f, 24.0f, 0.1f };
        makeupParam.defaultValue = 0.0f;
        makeupParam.unitLabel    = "dB";
        makeupParam.textFromValue = [] (float value) { return juce::String (value, 1) + " dB"; };
        makeupParam.valueFromText = [] (const juce::String& text) { return parseClamped (text, 0.0f, 24.0f); };
        makeupParam.displayValueFromValue = [] (float value)
        {
            return "+" + juce::String (std::round (value * 10.0f) / 10.0f + 0.0f, 1);
        };
        makeupParam.displayUnitFromValue = [] (float) { return juce::String ("dB"); };
        result.params.push_back (std::move (makeupParam));

        return result;
    }();

    return type;
}

//==============================================================================
float CompModule::computeGainDb (float inputDb, float thresholdDb, float ratioValue) noexcept
{
    const auto overshoot = inputDb - thresholdDb;
    const auto slope = 1.0f / juce::jmax (1.0f, ratioValue) - 1.0f;

    if (2.0f * overshoot < -kneeWidthDb)
        return 0.0f;

    if (2.0f * std::abs (overshoot) <= kneeWidthDb)
    {
        const auto x = overshoot + kneeWidthDb * 0.5f;
        return slope * x * x / (2.0f * kneeWidthDb);
    }

    return slope * overshoot;
}

//==============================================================================
CompModule::CompModule()
    : Module (getStaticType())
{
}

void CompModule::prepare (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    thresholdSmoother.reset (sampleRate, 0.02);
    ratioSmoother.reset (sampleRate, 0.02);
    makeupSmoother.reset (sampleRate, 0.02);

    thresholdSmoother.setCurrentAndTargetValue (getParam (threshold));
    ratioSmoother.setCurrentAndTargetValue (getParam (ratio));
    makeupSmoother.setCurrentAndTargetValue (getParam (makeup));

    reset();
}

void CompModule::reset()
{
    thresholdSmoother.setCurrentAndTargetValue (thresholdSmoother.getTargetValue());
    ratioSmoother.setCurrentAndTargetValue (ratioSmoother.getTargetValue());
    makeupSmoother.setCurrentAndTargetValue (makeupSmoother.getTargetValue());

    cachedSampleRate = 0.0;
    cachedAttack = -9999.0f;
    cachedRelease = -9999.0f;
    cachedThreshold = -9999.0f;
    cachedRatio = -9999.0f;
    cachedMakeup = -9999.0f;

    reductionDb = 0.0f;
    gainReductionDb.store (0.0f);
}

void CompModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples  = buffer.getNumSamples();
    const auto numChannels = juce::jmin (buffer.getNumChannels(), 2);

    if (numSamples <= 0 || numChannels <= 0)
        return;

    const float threshParam = getParam (threshold);
    if (threshParam != cachedThreshold)
    {
        cachedThreshold = threshParam;
        thresholdSmoother.setTargetValue (threshParam);
    }

    const float ratParam = getParam (ratio);
    if (ratParam != cachedRatio)
    {
        cachedRatio = ratParam;
        ratioSmoother.setTargetValue (ratParam);
    }

    const float makeParam = getParam (makeup);
    if (makeParam != cachedMakeup)
    {
        cachedMakeup = makeParam;
        makeupSmoother.setTargetValue (makeParam);
    }

    const float attParam = getParam (attack);
    if (attParam != cachedAttack || currentSampleRate != cachedSampleRate)
    {
        cachedAttack = attParam;
        attackCoeff = coefficientFor (attParam, currentSampleRate);
    }

    const float relParam = getParam (release);
    if (relParam != cachedRelease || currentSampleRate != cachedSampleRate)
    {
        cachedRelease = relParam;
        releaseCoeff = coefficientFor (relParam, currentSampleRate);
    }

    cachedSampleRate = currentSampleRate;

    auto* left  = buffer.getWritePointer (0);
    auto* right = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    float blockMaxReduction = 0.0f;
    float currentRed = reductionDb;

    const bool isSmoothing = thresholdSmoother.isSmoothing()
                          || ratioSmoother.isSmoothing()
                          || makeupSmoother.isSmoothing();

    if (! isSmoothing)
    {
        const float thresholdDb = thresholdSmoother.getCurrentValue();
        const float ratioValue  = ratioSmoother.getCurrentValue();
        const float makeupDb    = makeupSmoother.getCurrentValue();
        thresholdSmoother.skip (numSamples);
        ratioSmoother.skip (numSamples);
        makeupSmoother.skip (numSamples);

        const float slope = 1.0f / juce::jmax (1.0f, ratioValue) - 1.0f;

        if (right != nullptr) // stereo
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float peak = juce::jmax (std::abs (left[i]), std::abs (right[i]));
                const float target = -computeGainDbFast (gainToDb (peak), thresholdDb, slope);

                const float coeff = target > currentRed ? attackCoeff : releaseCoeff;
                currentRed = target + coeff * (currentRed - target);

                blockMaxReduction = juce::jmax (blockMaxReduction, currentRed);

                const float gain = dbToGain (makeupDb - currentRed);
                left[i] *= gain;
                right[i] *= gain;
            }
        }
        else // mono
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float peak = std::abs (left[i]);
                const float target = -computeGainDbFast (gainToDb (peak), thresholdDb, slope);

                const float coeff = target > currentRed ? attackCoeff : releaseCoeff;
                currentRed = target + coeff * (currentRed - target);

                blockMaxReduction = juce::jmax (blockMaxReduction, currentRed);

                left[i] *= dbToGain (makeupDb - currentRed);
            }
        }
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto thresholdDb = thresholdSmoother.getNextValue();
            const auto ratioValue  = ratioSmoother.getNextValue();
            const auto makeupDb    = makeupSmoother.getNextValue();

            auto peak = std::abs (left[i]);
            if (right != nullptr)
                peak = juce::jmax (peak, std::abs (right[i]));

            const auto target = -computeGainDb (gainToDb (peak), thresholdDb, ratioValue);

            const auto coeff = target > currentRed ? attackCoeff : releaseCoeff;
            currentRed = target + coeff * (currentRed - target);

            blockMaxReduction = juce::jmax (blockMaxReduction, currentRed);

            const auto gain = dbToGain (makeupDb - currentRed);
            left[i] *= gain;
            if (right != nullptr)
                right[i] *= gain;
        }
    }

    reductionDb = currentRed;
    gainReductionDb.store (blockMaxReduction, std::memory_order_relaxed);
}
//==============================================================================
// Rest (ADR 0119): with silence in, the output is silence whatever the gain;
// the state is the reduction, which has released to exactly zero, and no
// smoother is moving. Nothing moves with time.
bool CompModule::atRest() const noexcept
{
    return reductionDb == 0.0f && ! thresholdSmoother.isSmoothing()
        && ! ratioSmoother.isSmoothing() && ! makeupSmoother.isSmoothing();
}

void CompModule::skipSilence (int, int) noexcept {}

} // namespace phly::core
