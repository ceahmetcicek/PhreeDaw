#include "Eq8Module.h"

#include <cmath>

namespace phly::core
{
namespace
{
    struct BandDefault
    {
        int type;
        float frequency;
    };

    // EQ Eight'e benzer başlangıç dizilimi (hepsi kapalı).
    constexpr BandDefault bandDefaults[Eq8Module::numBands]
    {
        { Eq8Module::lowCut,    30.0f   },
        { Eq8Module::lowShelf,  80.0f   },
        { Eq8Module::bell,      200.0f  },
        { Eq8Module::bell,      500.0f  },
        { Eq8Module::bell,      1200.0f },
        { Eq8Module::bell,      3000.0f },
        { Eq8Module::highShelf, 8000.0f },
        { Eq8Module::highCut,   18000.0f }
    };

    constexpr float defaultQ = 0.71f;

    juce::NormalisableRange<float> logRange (float start, float end)
    {
        juce::NormalisableRange<float> range { start, end };
        range.setSkewForCentre (std::sqrt (start * end));
        return range;
    }

    juce::String formatSignedDb (float value)
    {
        const auto rounded = std::round (value * 10.0f) / 10.0f + 0.0f;
        return (rounded >= 0.0f ? "+" : "") + juce::String (rounded, 1);
    }

    juce::String formatFrequencyValue (float hz)
    {
        if (hz < 999.5f)
            return juce::String (juce::roundToInt (hz));

        return hz < 9995.0f ? juce::String (hz / 1000.0f, 2) : juce::String (hz / 1000.0f, 1);
    }

    juce::String formatFrequencyUnit (float hz)
    {
        return hz < 999.5f ? juce::String ("Hz") : juce::String ("kHz");
    }

    float parseFrequency (const juce::String& text)
    {
        const auto trimmed = text.trim();
        const auto multiplier = trimmed.containsIgnoreCase ("k") ? 1000.0f : 1.0f;
        return juce::jlimit (20.0f, 20000.0f, trimmed.getFloatValue() * multiplier);
    }

    float parseNumber (const juce::String& text, float start, float end)
    {
        return juce::jlimit (start, end, text.retainCharacters ("0123456789.-").getFloatValue());
    }
}

//==============================================================================
phly::eq_dsp::Shape Eq8Module::shapeFor (int type) noexcept
{
    using phly::eq_dsp::Shape;

    switch (type)
    {
        case lowCut:    return Shape::lowCut;
        case lowShelf:  return Shape::lowShelf;
        case notch:     return Shape::notch;
        case highShelf: return Shape::highShelf;
        case highCut:   return Shape::highCut;
        case bell:
        default:        return Shape::bell;
    }
}

bool Eq8Module::typeUsesGain (int type) noexcept
{
    return type == lowShelf || type == bell || type == highShelf;
}

//==============================================================================
const ModuleType& Eq8Module::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "eq8";
        result.displayName = "EQ8";
        result.cardColumns = 5; // eğri ekranı + seçili bant satırı (özel kart)

        for (int b = 0; b < numBands; ++b)
        {
            const auto prefix = "b" + juce::String (b + 1);
            const auto label = "Band " + juce::String (b + 1) + " ";

            ParamDescriptor on;
            on.id           = prefix + "on";
            on.name         = label + "On";
            on.kind         = ParamKind::Toggle;
            on.range        = { 0.0f, 1.0f, 1.0f };
            on.defaultValue = 0.0f;
            result.params.push_back (std::move (on));

            ParamDescriptor typeParam;
            typeParam.id           = prefix + "type";
            typeParam.name         = label + "Type";
            typeParam.kind         = ParamKind::Selector;
            typeParam.range        = { 0.0f, (float) (numTypes - 1), 1.0f };
            typeParam.defaultValue = (float) bandDefaults[b].type;
            typeParam.choices      = { "Low Cut", "Low Shelf", "Bell", "Notch", "High Shelf", "High Cut" };
            result.params.push_back (std::move (typeParam));

            ParamDescriptor freq;
            freq.id           = prefix + "freq";
            freq.name         = label + "Freq";
            freq.kind         = ParamKind::Knob;
            freq.range        = logRange (20.0f, 20000.0f);
            freq.defaultValue = bandDefaults[b].frequency;
            freq.unitLabel    = "Hz";
            freq.textFromValue = [] (float v) { return formatFrequencyValue (v) + " " + formatFrequencyUnit (v); };
            freq.valueFromText = [] (const juce::String& t) { return parseFrequency (t); };
            freq.displayValueFromValue = [] (float v) { return formatFrequencyValue (v); };
            freq.displayUnitFromValue  = [] (float v) { return formatFrequencyUnit (v); };
            result.params.push_back (std::move (freq));

            ParamDescriptor gain;
            gain.id           = prefix + "gain";
            gain.name         = label + "Gain";
            gain.kind         = ParamKind::Knob;
            gain.range        = { -18.0f, 18.0f, 0.1f };
            gain.defaultValue = 0.0f;
            gain.unitLabel    = "dB";
            gain.bipolar      = true;
            gain.textFromValue = [] (float v) { return formatSignedDb (v) + " dB"; };
            gain.valueFromText = [] (const juce::String& t) { return parseNumber (t, -18.0f, 18.0f); };
            gain.displayValueFromValue = [] (float v) { return formatSignedDb (v); };
            gain.displayUnitFromValue  = [] (float) { return juce::String ("dB"); };
            result.params.push_back (std::move (gain));

            ParamDescriptor q;
            q.id           = prefix + "q";
            q.name         = label + "Q";
            q.kind         = ParamKind::Knob;
            q.range        = logRange (0.1f, 18.0f);
            q.defaultValue = defaultQ;
            q.textFromValue = [] (float v) { return juce::String (v, 2); };
            q.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.1f, 18.0f); };
            q.displayValueFromValue = [] (float v) { return juce::String (v, 2); };
            q.displayUnitFromValue  = [] (float) { return juce::String ("Q"); };
            result.params.push_back (std::move (q));
        }

        ParamDescriptor output;
        output.id           = "output";
        output.name         = "Output";
        output.kind         = ParamKind::Knob;
        output.range        = { -18.0f, 18.0f, 0.1f };
        output.defaultValue = 0.0f;
        output.unitLabel    = "dB";
        output.bipolar      = true;
        output.textFromValue = [] (float v) { return formatSignedDb (v) + " dB"; };
        output.valueFromText = [] (const juce::String& t) { return parseNumber (t, -18.0f, 18.0f); };
        output.displayValueFromValue = [] (float v) { return formatSignedDb (v); };
        output.displayUnitFromValue  = [] (float) { return juce::String ("dB"); };
        result.params.push_back (std::move (output));

        // v0.2: kesme eğimleri — sona eklendi (v0.1 indeksleri sabit kalsın).
        for (int b = 0; b < numBands; ++b)
        {
            ParamDescriptor slope;
            slope.id           = "b" + juce::String (b + 1) + "slope";
            slope.name         = "Band " + juce::String (b + 1) + " Slope";
            slope.kind         = ParamKind::Selector;
            slope.range        = { 0.0f, (float) (numSlopes - 1), 1.0f };
            slope.defaultValue = (float) slope12;
            slope.choices      = { "12 dB", "24 dB", "48 dB" };
            result.params.push_back (std::move (slope));
        }

        // v0.3: bant başına stereo modu — sona eklendi.
        for (int b = 0; b < numBands; ++b)
        {
            ParamDescriptor stereoMode;
            stereoMode.id           = "b" + juce::String (b + 1) + "stereo";
            stereoMode.name         = "Band " + juce::String (b + 1) + " Stereo";
            stereoMode.kind         = ParamKind::Selector;
            stereoMode.range        = { 0.0f, (float) (numStereoModes - 1), 1.0f };
            stereoMode.defaultValue = (float) stereo;
            stereoMode.choices      = { "Stereo", "Mid", "Side", "Left", "Right" };
            result.params.push_back (std::move (stereoMode));
        }

        return result;
    }();

    return type;
}

//==============================================================================
Eq8Module::Eq8Module()
    : Module (getStaticType())
{
}

void Eq8Module::updateCoefficients (Band& band) const
{
    band.cascade = phly::eq_dsp::makeCascade (shapeFor (band.activeType),
                                               band.frequency.getCurrentValue(),
                                               band.gain.getCurrentValue(),
                                               band.q.getCurrentValue(),
                                               currentSampleRate,
                                               band.activeSlope);
}

void Eq8Module::prepare (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    for (int b = 0; b < numBands; ++b)
    {
        auto& band = bands[(size_t) b];

        band.frequency.reset (sampleRate, 0.02);
        band.q.reset (sampleRate, 0.02);
        band.gain.reset (sampleRate, 0.02);
        band.mix.reset (sampleRate, 0.02);

        band.frequency.setCurrentAndTargetValue (getParam (paramIndex (b, bandFreq)));
        band.q.setCurrentAndTargetValue (getParam (paramIndex (b, bandQ)));
        band.gain.setCurrentAndTargetValue (getParam (paramIndex (b, bandGain)));
        band.activeType = juce::roundToInt (getParam (paramIndex (b, bandType)));
        band.activeSlope = juce::roundToInt (getParam (slopeParamIndex (b)));
        band.activeStereo = juce::roundToInt (getParam (stereoParamIndex (b)));
        band.mix.setCurrentAndTargetValue (getParam (paramIndex (b, bandOn)) > 0.5f ? 1.0f : 0.0f);

        band.states = {};
        updateCoefficients (band);
    }

    outputGainDb.reset (sampleRate, 0.02);
    outputGainDb.setCurrentAndTargetValue (getParam (outputParam));
    lastOutDb = -999.0f;
    cachedOutGain = 1.0f;
}

void Eq8Module::reset()
{
    for (auto& band : bands)
    {
        band.frequency.setCurrentAndTargetValue (band.frequency.getTargetValue());
        band.q.setCurrentAndTargetValue (band.q.getTargetValue());
        band.gain.setCurrentAndTargetValue (band.gain.getTargetValue());
        band.mix.setCurrentAndTargetValue (band.mix.getTargetValue());
        band.states = {};
        updateCoefficients (band);
    }

    outputGainDb.setCurrentAndTargetValue (outputGainDb.getTargetValue());
    lastOutDb = -999.0f;
    cachedOutGain = 1.0f;
}

void Eq8Module::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples  = buffer.getNumSamples();
    const auto numChannels = juce::jmin (buffer.getNumChannels(), 2);

    if (numSamples <= 0 || numChannels <= 0)
        return;

    // --- Hedefler (blok başında) --------------------------------------------
    bool anyBandMixSmoothing = false;
    for (int b = 0; b < numBands; ++b)
    {
        auto& band = bands[(size_t) b];

        const bool wantOn = getParam (paramIndex (b, bandOn)) > 0.5f;
        const int wantType = juce::jlimit (0, numTypes - 1, juce::roundToInt (getParam (paramIndex (b, bandType))));
        const int wantSlope = juce::jlimit (0, numSlopes - 1, juce::roundToInt (getParam (slopeParamIndex (b))));
        const int wantStereo = juce::jlimit (0, numStereoModes - 1, juce::roundToInt (getParam (stereoParamIndex (b))));
        const bool configChanged = wantType != band.activeType
                                   || (typeUsesSlope (wantType) && wantSlope != band.activeSlope)
                                   || wantStereo != band.activeStereo;

        band.frequency.setTargetValue (getParam (paramIndex (b, bandFreq)));
        band.q.setTargetValue (getParam (paramIndex (b, bandQ)));
        band.gain.setTargetValue (getParam (paramIndex (b, bandGain)));

        const bool fullyDry = ! band.mix.isSmoothing() && band.mix.getCurrentValue() <= 0.0f;

        if (configChanged)
        {
            if (fullyDry)
            {
                // Kurudayken tip/eğim/mod anında değişir: hafıza sıfırdan başlar.
                band.activeType = wantType;
                band.activeSlope = wantSlope;
                band.activeStereo = wantStereo;
                band.states = {};
                updateCoefficients (band);
                band.mix.setTargetValue (wantOn ? 1.0f : 0.0f);
            }
            else
            {
                band.mix.setTargetValue (0.0f); // önce kuruya in, sonra değiştir
            }
        }
        else
        {
            if (fullyDry && wantOn)
                band.states = {}; // kapalıyken işlenmedi: eski hafızayla başlama

            band.mix.setTargetValue (wantOn ? 1.0f : 0.0f);
        }

        if (band.mix.isSmoothing())
            anyBandMixSmoothing = true;
    }

    outputGainDb.setTargetValue (getParam (outputParam));

    const bool stereoInput = numChannels == 2;

    // --- İşleme: alt bloklar ----------------------------------------------------
    for (int start = 0; start < numSamples; start += coefficientInterval)
    {
        const int length = juce::jmin (coefficientInterval, numSamples - start);

        for (auto& band : bands)
        {
            const bool smoothing = band.frequency.isSmoothing() || band.q.isSmoothing()
                                   || band.gain.isSmoothing();

            if (smoothing)
            {
                band.frequency.skip (length);
                band.q.skip (length);
                band.gain.skip (length);
                updateCoefficients (band);
            }

            const bool mixMoving = band.mix.isSmoothing();

            if (! mixMoving && band.mix.getCurrentValue() <= 0.0f)
                continue; // tamamen kapalı: hiç dokunma (tam passthrough)

            int mode = band.activeStereo;

            if (! stereoInput)
            {
                if (mode == side)
                {
                    if (mixMoving)
                        band.mix.skip (length);

                    continue;
                }

                mode = stereo; // mono: Mid / Left / Right = tek kanalı işle
            }

            if (! mixMoving)
            {
                // Tam ıslak filtreleme (en yaygın çalışma durumu)
                if (mode == stereo && stereoInput)
                {
                    auto* ch0 = buffer.getWritePointer (0, start);
                    auto* ch1 = buffer.getWritePointer (1, start);
                    auto& state0 = band.states[0];
                    auto& state1 = band.states[1];

                    for (int i = 0; i < length; ++i)
                    {
                        ch0[i] = phly::eq_dsp::process (ch0[i], state0, band.cascade);
                        ch1[i] = phly::eq_dsp::process (ch1[i], state1, band.cascade);
                    }
                }
                else if (mode == mid && stereoInput)
                {
                    auto* ch0 = buffer.getWritePointer (0, start);
                    auto* ch1 = buffer.getWritePointer (1, start);
                    auto& state = band.states[0];

                    for (int i = 0; i < length; ++i)
                    {
                        auto midVal = (ch0[i] + ch1[i]) * 0.5f;
                        const auto sideVal = (ch0[i] - ch1[i]) * 0.5f;
                        midVal = phly::eq_dsp::process (midVal, state, band.cascade);
                        ch0[i] = midVal + sideVal;
                        ch1[i] = midVal - sideVal;
                    }
                }
                else if (mode == side && stereoInput)
                {
                    auto* ch0 = buffer.getWritePointer (0, start);
                    auto* ch1 = buffer.getWritePointer (1, start);
                    auto& state = band.states[0];

                    for (int i = 0; i < length; ++i)
                    {
                        const auto midVal = (ch0[i] + ch1[i]) * 0.5f;
                        auto sideVal = (ch0[i] - ch1[i]) * 0.5f;
                        sideVal = phly::eq_dsp::process (sideVal, state, band.cascade);
                        ch0[i] = midVal + sideVal;
                        ch1[i] = midVal - sideVal;
                    }
                }
                else
                {
                    const int ch = (mode == right && stereoInput) ? 1 : 0;
                    auto* data = buffer.getWritePointer (ch, start);
                    auto& state = band.states[(size_t) ch];

                    for (int i = 0; i < length; ++i)
                        data[i] = phly::eq_dsp::process (data[i], state, band.cascade);
                }
            }
            else
            {
                // Rampa: kuru ↔ ıslak harmanı (örnek başına; kanallar aynı oran).
                float mixValues[coefficientInterval];

                for (int i = 0; i < length; ++i)
                    mixValues[i] = band.mix.getNextValue();

                auto wetSample = [&] (float input, phly::eq_dsp::CascadeState& state, int i)
                {
                    const auto wet = phly::eq_dsp::process (input, state, band.cascade);
                    return input + (wet - input) * mixValues[i];
                };

                if (mode == stereo || mode == left || mode == right)
                {
                    const int firstChannel = mode == right ? 1 : 0;
                    const int lastChannel  = mode == left ? 0 : numChannels - 1;

                    for (int ch = firstChannel; ch <= lastChannel; ++ch)
                    {
                        auto* data = buffer.getWritePointer (ch, start);
                        auto& state = band.states[(size_t) ch];

                        for (int i = 0; i < length; ++i)
                            data[i] = wetSample (data[i], state, i);
                    }
                }
                else
                {
                    auto* leftData  = buffer.getWritePointer (0, start);
                    auto* rightData = buffer.getWritePointer (1, start);
                    auto& state = band.states[0];

                    for (int i = 0; i < length; ++i)
                    {
                        auto midValue  = (leftData[i] + rightData[i]) * 0.5f;
                        auto sideValue = (leftData[i] - rightData[i]) * 0.5f;

                        if (mode == mid)
                            midValue = wetSample (midValue, state, i);
                        else
                            sideValue = wetSample (sideValue, state, i);

                        leftData[i]  = midValue + sideValue;
                        rightData[i] = midValue - sideValue;
                    }
                }
            }
        }

        // Tip/eğim değişimi: kuruya inen bant yeni ayara geçer ve geri gelir.
        if (anyBandMixSmoothing)
        {
            for (int b = 0; b < numBands; ++b)
            {
                auto& band = bands[(size_t) b];
                const int wantType = juce::jlimit (0, numTypes - 1, juce::roundToInt (getParam (paramIndex (b, bandType))));
                const int wantSlope = juce::jlimit (0, numSlopes - 1, juce::roundToInt (getParam (slopeParamIndex (b))));
                const int wantStereo = juce::jlimit (0, numStereoModes - 1, juce::roundToInt (getParam (stereoParamIndex (b))));
                const bool configChanged = wantType != band.activeType
                                           || (typeUsesSlope (wantType) && wantSlope != band.activeSlope)
                                           || wantStereo != band.activeStereo;

                if (configChanged && ! band.mix.isSmoothing() && band.mix.getCurrentValue() <= 0.0f)
                {
                    band.activeType = wantType;
                    band.activeSlope = wantSlope;
                    band.activeStereo = wantStereo;
                    band.states = {};
                    updateCoefficients (band);
                    band.mix.setTargetValue (getParam (paramIndex (b, bandOn)) > 0.5f ? 1.0f : 0.0f);
                }
            }
        }

        // Çıkış kazancı (0 dB ve sabitken dokunulmaz: tam passthrough).
        if (outputGainDb.isSmoothing() || ! juce::approximatelyEqual (outputGainDb.getTargetValue(), 0.0f))
        {
            auto* ch0 = buffer.getWritePointer (0, start);
            auto* ch1 = stereoInput ? buffer.getWritePointer (1, start) : nullptr;

            for (int i = 0; i < length; ++i)
            {
                const auto outDb = outputGainDb.getNextValue();
                if (outDb != lastOutDb)
                {
                    lastOutDb = outDb;
                    cachedOutGain = juce::Decibels::decibelsToGain (outDb);
                }

                ch0[i] *= cachedOutGain;
                if (ch1 != nullptr)
                    ch1[i] *= cachedOutGain;
            }
        }
    }

    for (auto& band : bands)
        for (auto& channel : band.states)
            for (auto& state : channel)
                phly::eq_dsp::snapToZero (state);
}
//==============================================================================
// Rest (ADR 0119): no band glides or waits to change type, and every band
// that filters holds zeros. A band at mix 0 is not touched by process() and
// starts from cleared state when it comes back on, so its memory does not
// count. Nothing moves with time.
bool Eq8Module::atRest() const noexcept
{
    if (outputGainDb.isSmoothing())
        return false;

    for (int b = 0; b < numBands; ++b)
    {
        const auto& band = bands[(size_t) b];

        if (band.frequency.isSmoothing() || band.q.isSmoothing() || band.gain.isSmoothing()
            || band.mix.isSmoothing())
            return false;

        const bool wantOn = getParam (paramIndex (b, bandOn)) > 0.5f;
        const int wantType = juce::jlimit (0, numTypes - 1, juce::roundToInt (getParam (paramIndex (b, bandType))));
        const int wantSlope = juce::jlimit (0, numSlopes - 1, juce::roundToInt (getParam (slopeParamIndex (b))));
        const int wantStereo = juce::jlimit (0, numStereoModes - 1, juce::roundToInt (getParam (stereoParamIndex (b))));

        if (wantType != band.activeType || (typeUsesSlope (wantType) && wantSlope != band.activeSlope)
            || wantStereo != band.activeStereo)
            return false;

        const bool fullyDry = band.mix.getCurrentValue() <= 0.0f;

        if (fullyDry && wantOn)
            return false;   // the next block clears it and fades it in

        if (fullyDry)
            continue;

        for (const auto& channel : band.states)
            for (const auto& state : channel)
                if (state.ic1eq != 0.0f || state.ic2eq != 0.0f)
                    return false;
    }

    return true;
}

void Eq8Module::skipSilence (int, int) noexcept {}

} // namespace phly::core
