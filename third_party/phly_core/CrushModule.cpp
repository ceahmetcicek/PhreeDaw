#include "CrushModule.h"

#include <cmath>

namespace phly::core
{
namespace
{
    constexpr float transparentBits = 15.9f;   // bunun üstü: nicemleme atlanır
    constexpr float transparentRateRatio = 0.99f;
    constexpr float toneOpenHz = 19500.0f;     // bunun üstü: ton süzgeci atlanır

    float parseNumber (const juce::String& text, float start, float end)
    {
        return juce::jlimit (start, end, text.retainCharacters ("0123456789.-").getFloatValue());
    }

    juce::String frequencyText (float hz)
    {
        return hz >= 1000.0f ? juce::String (hz / 1000.0f, 2) + " kHz"
                             : juce::String (juce::roundToInt (hz)) + " Hz";
    }
}

//==============================================================================
float CrushModule::quantise (float x, float levels) noexcept
{
    if (levels <= 1.0f)
        return x >= 0.0f ? 1.0f : -1.0f; // 1 bit: yalnızca işaret

    // Simetrik yuvarlama: 0 girişte 0 çıkar, DC eklenmez.
    const auto step = 1.0f / levels;
    return std::round (x / step) * step;
}

//==============================================================================
const ModuleType& CrushModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "crush";
        result.displayName = "Crush";
        result.cardColumns = 2; // 3 x 2 knob

        ParamDescriptor driveParam;
        driveParam.id           = "drive";
        driveParam.name         = "Drive";
        driveParam.kind         = ParamKind::Knob;
        driveParam.range        = { 0.0f, 24.0f, 0.1f };
        driveParam.defaultValue = 0.0f;
        driveParam.unitLabel    = "dB";
        driveParam.textFromValue = [] (float v) { return juce::String (v, 1) + " dB"; };
        driveParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.0f, 24.0f); };
        driveParam.displayValueFromValue = [] (float v) { return juce::String (std::round (v * 10.0f) / 10.0f, 1); };
        driveParam.displayUnitFromValue  = [] (float) { return juce::String ("dB"); };
        result.params.push_back (std::move (driveParam));

        ParamDescriptor bitsParam;
        bitsParam.id           = "bits";
        bitsParam.name         = "Bits";
        bitsParam.kind         = ParamKind::Knob;
        bitsParam.range        = { 1.0f, 16.0f, 0.1f };
        bitsParam.defaultValue = 16.0f;
        bitsParam.unitLabel    = "bit";
        bitsParam.textFromValue = [] (float v) { return juce::String (v, 1) + " bit"; };
        bitsParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 1.0f, 16.0f); };
        bitsParam.displayValueFromValue = [] (float v) { return juce::String (std::round (v * 10.0f) / 10.0f, 1); };
        bitsParam.displayUnitFromValue  = [] (float) { return juce::String ("bit"); };
        result.params.push_back (std::move (bitsParam));

        ParamDescriptor rateParam;
        rateParam.id           = "rate";
        rateParam.name         = "Rate";
        rateParam.kind         = ParamKind::Knob;
        rateParam.range        = juce::NormalisableRange<float> (100.0f, 48000.0f, 1.0f, 0.25f);
        rateParam.defaultValue = 48000.0f;
        rateParam.unitLabel    = "Hz";
        rateParam.textFromValue = [] (float v) { return frequencyText (v); };
        rateParam.valueFromText = [] (const juce::String& t)
        {
            const auto value = parseNumber (t, 0.0f, 48000.0f);
            return juce::jlimit (100.0f, 48000.0f,
                                 t.containsIgnoreCase ("k") ? value * 1000.0f : value);
        };
        rateParam.displayValueFromValue = [] (float v)
        {
            return v >= 1000.0f ? juce::String (v / 1000.0f, 1) : juce::String (juce::roundToInt (v));
        };
        rateParam.displayUnitFromValue = [] (float v) { return juce::String (v >= 1000.0f ? "kHz" : "Hz"); };
        result.params.push_back (std::move (rateParam));

        ParamDescriptor toneParam;
        toneParam.id           = "tone";
        toneParam.name         = "Tone";
        toneParam.kind         = ParamKind::Knob;
        toneParam.range        = juce::NormalisableRange<float> (200.0f, 20000.0f, 1.0f, 0.3f);
        toneParam.defaultValue = 20000.0f;
        toneParam.unitLabel    = "Hz";
        toneParam.textFromValue = [] (float v) { return frequencyText (v); };
        toneParam.valueFromText = [] (const juce::String& t)
        {
            const auto value = parseNumber (t, 0.0f, 20000.0f);
            return juce::jlimit (200.0f, 20000.0f,
                                 t.containsIgnoreCase ("k") ? value * 1000.0f : value);
        };
        toneParam.displayValueFromValue = [] (float v)
        {
            return v >= 1000.0f ? juce::String (v / 1000.0f, 1) : juce::String (juce::roundToInt (v));
        };
        toneParam.displayUnitFromValue = [] (float v) { return juce::String (v >= 1000.0f ? "kHz" : "Hz"); };
        result.params.push_back (std::move (toneParam));

        ParamDescriptor mixParam;
        mixParam.id           = "mix";
        mixParam.name         = "Mix";
        mixParam.kind         = ParamKind::Knob;
        mixParam.range        = { 0.0f, 100.0f, 1.0f };
        mixParam.defaultValue = 100.0f;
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
CrushModule::CrushModule()
    : Module (getStaticType())
{
}

void CrushModule::prepare (double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    for (auto* smoothed : { &driveSmoothed, &bitsSmoothed, &rateSmoothed,
                            &toneSmoothed, &mixSmoothed, &outputSmoothed })
        smoothed->reset (currentSampleRate, 0.02);

    driveSmoothed.setCurrentAndTargetValue (getParam (drive));
    bitsSmoothed.setCurrentAndTargetValue (getParam (bits));
    rateSmoothed.setCurrentAndTargetValue (getParam (rate));
    toneSmoothed.setCurrentAndTargetValue (getParam (tone));
    mixSmoothed.setCurrentAndTargetValue (getParam (mix));
    outputSmoothed.setCurrentAndTargetValue (getParam (output));

    reset();
}

void CrushModule::reset()
{
    holdPhase = 1.0;
    heldSample.fill (0.0f);

    for (auto& channel : toneStage1)
        channel = {};

    for (auto& channel : toneStage2)
        channel = {};

    lastDriveDb = -999.0f;
    lastOutDb = -999.0f;
    lastBitsNow = -999.0f;
    lastToneNow = -999.0f;
}

//==============================================================================
void CrushModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples = buffer.getNumSamples();
    const auto numChannels = juce::jmin (2, buffer.getNumChannels());

    if (numSamples <= 0 || numChannels <= 0)
        return;

    driveSmoothed.setTargetValue (getParam (drive));
    bitsSmoothed.setTargetValue (getParam (bits));
    rateSmoothed.setTargetValue (getParam (rate));
    toneSmoothed.setTargetValue (getParam (tone));
    mixSmoothed.setTargetValue (getParam (mix));
    outputSmoothed.setTargetValue (getParam (output));

    auto* const* channels = buffer.getArrayOfWritePointers();
    auto* ch0 = channels[0];
    auto* ch1 = numChannels > 1 ? channels[1] : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto driveDb = driveSmoothed.getNextValue();
        if (driveDb != lastDriveDb)
        {
            lastDriveDb = driveDb;
            cachedDriveGain = juce::Decibels::decibelsToGain (driveDb);
        }
        const auto driveGain = cachedDriveGain;

        const auto bitsNow = bitsSmoothed.getNextValue();
        const auto rateNow = juce::jlimit (100.0f, (float) currentSampleRate, rateSmoothed.getNextValue());
        const auto toneNow = toneSmoothed.getNextValue();
        const auto mixNow = mixSmoothed.getNextValue() * 0.01f;

        const auto outDb = outputSmoothed.getNextValue();
        if (outDb != lastOutDb)
        {
            lastOutDb = outDb;
            cachedOutputGain = juce::Decibels::decibelsToGain (outDb);
        }
        const auto outputGain = cachedOutputGain;

        const bool quantising = bitsNow < transparentBits;
        const bool holding = rateNow < (float) currentSampleRate * transparentRateRatio;
        const bool filtering = toneNow < toneOpenHz;

        // Örnek-tut fazı kanallardan ÖNCE ilerletilir: iki kanal aynı anda
        // yakalar, stereo görüntü kaymaz.
        bool capture = ! holding;

        if (holding)
        {
            holdPhase += (double) rateNow / currentSampleRate;

            if (holdPhase >= 1.0)
            {
                holdPhase -= std::floor (holdPhase);
                capture = true;
            }
        }

        if (bitsNow != lastBitsNow)
        {
            lastBitsNow = bitsNow;
            cachedLevels = std::pow (2.0f, bitsNow - 1.0f);
            cachedStep = 1.0f / cachedLevels;
        }
        const auto levels = cachedLevels;
        const auto step = cachedStep;

        if (filtering && toneNow != lastToneNow)
        {
            lastToneNow = toneNow;
            cachedToneCoeffs = phly::filter_dsp::makeCoefficients (
                toneNow, phly::filter_dsp::resonanceToK (0.0f), currentSampleRate);
        }

        const auto quantiseSample = [levels, step] (float x) noexcept -> float
        {
            if (levels <= 1.0f)
                return x >= 0.0f ? 1.0f : -1.0f;
            return std::round (x / step) * step;
        };

        const auto dry0 = ch0[i];
        auto wet0 = dry0 * driveGain;

        if (holding)
        {
            if (capture)
                heldSample[0] = wet0;
            wet0 = heldSample[0];
        }

        if (quantising)
            wet0 = quantiseSample (wet0);

        if (filtering)
        {
            const auto first0 = phly::filter_dsp::process (wet0, toneStage1[0], cachedToneCoeffs).lp;
            wet0 = phly::filter_dsp::process (first0, toneStage2[0], cachedToneCoeffs).lp;
        }

        ch0[i] = (dry0 + (wet0 - dry0) * mixNow) * outputGain;

        if (ch1 != nullptr)
        {
            const auto dry1 = ch1[i];
            auto wet1 = dry1 * driveGain;

            if (holding)
            {
                if (capture)
                    heldSample[1] = wet1;
                wet1 = heldSample[1];
            }

            if (quantising)
                wet1 = quantiseSample (wet1);

            if (filtering)
            {
                const auto first1 = phly::filter_dsp::process (wet1, toneStage1[1], cachedToneCoeffs).lp;
                wet1 = phly::filter_dsp::process (first1, toneStage2[1], cachedToneCoeffs).lp;
            }

            ch1[i] = (dry1 + (wet1 - dry1) * mixNow) * outputGain;
        }
    }
}
} // namespace phly::core
