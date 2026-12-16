#include "ReverbModule.h"

#include <cmath>

#include <xmmintrin.h>   // SSE: part of the x64 baseline, no CPU check needed

namespace phly::core
{
namespace
{
    constexpr int coefficientInterval = 16;

    // Hat uzunlukları (ms, 1.0x size): asal sayılara yakın, ortak katı yok —
    // tekrar eden desen (flutter) oluşmaz.
    constexpr float baseDelaysMs[ReverbModule::numLines]
        { 29.7f, 37.1f, 41.3f, 47.9f, 53.7f, 61.1f, 67.3f, 73.9f };

    // Difüzör gecikmeleri (ms): kısa ve asal; iki kanalda hafif farklı
    // (stereo görüntü açılır).
    constexpr float diffuserMs[2][ReverbModule::numDiffusers]
        { { 4.7f, 7.3f, 11.1f, 17.3f }, { 5.3f, 8.1f, 12.7f, 19.1f } };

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

    juce::String percentValue (float v) { return juce::String (juce::roundToInt (v)); }

    juce::String secondsValue (float s)
    {
        return s < 9.995f ? juce::String (s, 2) : juce::String (s, 1);
    }

    juce::String frequencyValue (float hz)
    {
        return hz < 999.5f ? juce::String (juce::roundToInt (hz)) : juce::String (hz / 1000.0f, 2);
    }

    juce::String frequencyUnit (float hz)
    {
        return hz < 999.5f ? juce::String ("Hz") : juce::String ("kHz");
    }

    ParamDescriptor percentParam (const juce::String& id, const juce::String& name, float defaultValue)
    {
        ParamDescriptor param;
        param.id           = id;
        param.name         = name;
        param.kind         = ParamKind::Knob;
        param.range        = { 0.0f, 100.0f, 1.0f };
        param.defaultValue = defaultValue;
        param.textFromValue = [] (float v) { return percentValue (v) + " %"; };
        param.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.0f, 100.0f); };
        param.displayValueFromValue = [] (float v) { return percentValue (v); };
        param.displayUnitFromValue  = [] (float) { return juce::String ("%"); };
        return param;
    }
}

//==============================================================================
void ReverbModule::DelayLine::setLength (int samples)
{
    length = juce::jmax (4, samples);
    buffer.assign ((size_t) length, 0.0f);
    writeIndex = 0;
}

void ReverbModule::DelayLine::clear()
{
    std::fill (buffer.begin(), buffer.end(), 0.0f);
    writeIndex = 0;
}

// read(), write() and the diffuser run for every line and sample: inlined
// into process(), which is their only caller on the audio path.
forcedinline float ReverbModule::DelayLine::read (float delaySamples) const noexcept
{
    const auto clamped = juce::jlimit (1.0f, (float) length - 2.0f, delaySamples);
    auto position = (double) writeIndex - (double) clamped;

    // Yazma okumasından sonra yapıldığı için konum tam olarak length'e
    // yuvarlanabilir (float hassasiyeti); tek bir toplama yeterli değildir.
    if (position < 0.0)
        position += (double) length;
    else if (position >= (double) length)
        position -= (double) length;

    const int index0 = (int) position;
    const int index1 = (index0 + 1 >= length) ? 0 : index0 + 1;
    const auto fraction = (float) (position - (double) index0);

    const auto* buf = buffer.data();
    return buf[(size_t) index0] + (buf[(size_t) index1] - buf[(size_t) index0]) * fraction;
}

forcedinline void ReverbModule::DelayLine::write (float value) noexcept
{
    buffer[(size_t) writeIndex] = value;
    writeIndex = (writeIndex + 1 >= length) ? 0 : writeIndex + 1;
}

forcedinline float ReverbModule::Diffuser::process (float input) noexcept
{
    // Schroeder allpass: y = -g·x + d + g·y_delayed  (burada sabit gecikme).
    const int readIdx = (line.writeIndex + 2 >= line.length) ? (line.writeIndex + 2 - line.length) : (line.writeIndex + 2);
    const auto delayed = line.buffer[(size_t) readIdx];
    const auto toStore = input + delayed * coefficient;
    line.write (toStore);
    return delayed - toStore * coefficient;
}

//==============================================================================
const ModuleType& ReverbModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "reverb";
        result.displayName = "Verb";
        result.cardColumns = 4; // 4 x 2: size/decay/predelay/damping + lowcut/width/mix

        result.params.push_back (percentParam ("size", "Size", 60.0f));

        ParamDescriptor decayParam;
        decayParam.id           = "decay";
        decayParam.name         = "Decay";
        decayParam.kind         = ParamKind::Knob;
        decayParam.range        = logRange (0.2f, 20.0f);
        decayParam.defaultValue = 2.0f;
        decayParam.unitLabel    = "s";
        decayParam.textFromValue = [] (float v) { return secondsValue (v) + " s"; };
        decayParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.2f, 20.0f); };
        decayParam.displayValueFromValue = [] (float v) { return secondsValue (v); };
        decayParam.displayUnitFromValue  = [] (float) { return juce::String ("s"); };
        result.params.push_back (std::move (decayParam));

        ParamDescriptor preDelayParam;
        preDelayParam.id           = "predelay";
        preDelayParam.name         = "Pre-Delay";
        preDelayParam.kind         = ParamKind::Knob;
        preDelayParam.range        = { 0.0f, 250.0f, 1.0f };
        preDelayParam.defaultValue = 20.0f;
        preDelayParam.unitLabel    = "ms";
        preDelayParam.textFromValue = [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; };
        preDelayParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 0.0f, 250.0f); };
        preDelayParam.displayValueFromValue = [] (float v) { return juce::String (juce::roundToInt (v)); };
        preDelayParam.displayUnitFromValue  = [] (float) { return juce::String ("ms"); };
        result.params.push_back (std::move (preDelayParam));

        result.params.push_back (percentParam ("damping", "Damping", 40.0f));

        ParamDescriptor lowCutParam;
        lowCutParam.id           = "lowcut";
        lowCutParam.name         = "Low Cut";
        lowCutParam.kind         = ParamKind::Knob;
        lowCutParam.range        = logRange (20.0f, 500.0f);
        lowCutParam.defaultValue = 60.0f;
        lowCutParam.unitLabel    = "Hz";
        lowCutParam.textFromValue = [] (float v) { return frequencyValue (v) + " " + frequencyUnit (v); };
        lowCutParam.valueFromText = [] (const juce::String& t) { return parseNumber (t, 20.0f, 500.0f); };
        lowCutParam.displayValueFromValue = [] (float v) { return frequencyValue (v); };
        lowCutParam.displayUnitFromValue  = [] (float v) { return frequencyUnit (v); };
        result.params.push_back (std::move (lowCutParam));

        result.params.push_back (percentParam ("width", "Width", 100.0f));
        result.params.push_back (percentParam ("mix", "Mix", 25.0f));

        return result;
    }();

    return type;
}

//==============================================================================
ReverbModule::ReverbModule()
    : Module (getStaticType())
{
}

void ReverbModule::prepare (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    for (int l = 0; l < numLines; ++l)
    {
        // En büyük size (1.6x) + ara değer payı.
        baseDelaySamples[(size_t) l] = baseDelaysMs[l] * 0.001f * (float) sampleRate;
        lines[(size_t) l].setLength ((int) std::ceil (baseDelaySamples[(size_t) l] * 1.6f) + 8);
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        for (int d = 0; d < numDiffusers; ++d)
        {
            auto& diffuser = diffusers[(size_t) ch][(size_t) d];
            diffuser.line.setLength ((int) std::ceil (diffuserMs[ch][d] * 0.001f * (float) sampleRate) + 2);
            diffuser.coefficient = 0.7f;
        }

        preDelayLines[(size_t) ch].setLength ((int) std::ceil (maxPreDelaySeconds * sampleRate) + 8);
    }

    sizeAmount.reset (sampleRate, 0.05);
    mixAmount.reset (sampleRate, 0.02);
    widthAmount.reset (sampleRate, 0.02);
    preDelaySamples.reset (sampleRate, 0.05);
    decaySeconds.reset (sampleRate, 0.05);
    dampingHz.reset (sampleRate, 0.02);
    lowCutHz.reset (sampleRate, 0.02);

    sizeAmount.setCurrentAndTargetValue (getParam (size) * 0.01f);
    mixAmount.setCurrentAndTargetValue (getParam (mix) * 0.01f);
    widthAmount.setCurrentAndTargetValue (getParam (width) * 0.01f);
    preDelaySamples.setCurrentAndTargetValue (getParam (preDelay) * 0.001f * (float) sampleRate);
    decaySeconds.setCurrentAndTargetValue (getParam (decay));
    dampingHz.setCurrentAndTargetValue (juce::jmap (getParam (damping), 0.0f, 100.0f, 20000.0f, 1200.0f));
    lowCutHz.setCurrentAndTargetValue (getParam (lowCut));

    reset();
    updateLineTargets();
}

void ReverbModule::reset()
{
    for (auto& line : lines)
        line.clear();

    for (auto& channel : diffusers)
        for (auto& diffuser : channel)
            diffuser.line.clear();

    for (auto& line : preDelayLines)
        line.clear();

    dampingState = {};
    lowCutIc1 = {};
    lowCutIc2 = {};

    lastSize = -1.0f;
    lastRt60 = -1.0f;
    lastDampingHz = -1.0f;
    lastLowCutHz = -1.0f;
}

void ReverbModule::updateLineTargets()
{
    const auto curSize = sizeAmount.getCurrentValue();
    const auto curDecay = decaySeconds.getCurrentValue();
    const auto curDamping = dampingHz.getCurrentValue();
    const auto curLowCut = lowCutHz.getCurrentValue();

    if (curSize != lastSize || curDecay != lastRt60)
    {
        lastSize = curSize;
        lastRt60 = curDecay;
        const auto sizeScale = juce::jmap (curSize, 0.0f, 1.0f, 0.5f, 1.6f);
        const auto rt60 = juce::jmax (0.05f, curDecay);

        for (int l = 0; l < numLines; ++l)
        {
            const auto delaySeconds = baseDelaySamples[(size_t) l] * sizeScale / (float) currentSampleRate;
            lineGain[(size_t) l] = std::pow (10.0f, -3.0f * delaySeconds / rt60);
        }
    }

    if (curDamping != lastDampingHz)
    {
        lastDampingHz = curDamping;
        dampingCoefficient = 1.0f - std::exp (-juce::MathConstants<float>::twoPi
                                              * curDamping / (float) currentSampleRate);
        dampingCoefficient = juce::jlimit (0.005f, 1.0f, dampingCoefficient);
    }

    if (curLowCut != lastLowCutHz)
    {
        lastLowCutHz = curLowCut;
        lowCutCoefficients = phly::eq_dsp::makeCoefficients (phly::eq_dsp::Shape::lowCut,
                                                             curLowCut, 0.0f, 0.7071f, currentSampleRate);
    }
}

//==============================================================================
void ReverbModule::process (juce::AudioBuffer<float>& buffer)
{
    const int numChannels = juce::jmin (buffer.getNumChannels(), 2);
    const int numSamples = buffer.getNumSamples();

    if (numChannels <= 0 || numSamples <= 0 || lines[0].length <= 0)
        return;

    sizeAmount.setTargetValue (getParam (size) * 0.01f);
    mixAmount.setTargetValue (getParam (mix) * 0.01f);
    widthAmount.setTargetValue (getParam (width) * 0.01f);
    preDelaySamples.setTargetValue (getParam (preDelay) * 0.001f * (float) currentSampleRate);
    decaySeconds.setTargetValue (getParam (decay));
    dampingHz.setTargetValue (juce::jmap (getParam (damping), 0.0f, 100.0f, 20000.0f, 1200.0f));
    lowCutHz.setTargetValue (getParam (lowCut));

    auto* left = buffer.getWritePointer (0);
    auto* right = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    for (int start = 0; start < numSamples; start += coefficientInterval)
    {
        const int length = juce::jmin (coefficientInterval, numSamples - start);

        // Kazançlar ve filtre katsayıları alt blok başına.
        sizeAmount.skip (length);
        decaySeconds.skip (length);
        dampingHz.skip (length);
        lowCutHz.skip (length);
        updateLineTargets();

        const auto sizeScale = juce::jmap (sizeAmount.getCurrentValue(), 0.0f, 1.0f, 0.5f, 1.6f);
        std::array<float, numLines> lineDelays;
        for (int l = 0; l < numLines; ++l)
            lineDelays[(size_t) l] = baseDelaySamples[(size_t) l] * sizeScale;

        const auto two = _mm_set1_ps (2.0f);
        const auto dampingA = _mm_set1_ps (dampingCoefficient);
        const auto lowCutA1 = _mm_set1_ps (lowCutCoefficients.a1);
        const auto lowCutA2 = _mm_set1_ps (lowCutCoefficients.a2);
        const auto lowCutA3 = _mm_set1_ps (lowCutCoefficients.a3);
        const auto lowCutM0 = _mm_set1_ps (lowCutCoefficients.m0);
        const auto lowCutM1 = _mm_set1_ps (lowCutCoefficients.m1);
        const auto lowCutM2 = _mm_set1_ps (lowCutCoefficients.m2);

        for (int i = start; i < start + length; ++i)
        {
            const auto wetAmount = mixAmount.getNextValue();
            const auto stereoWidth = widthAmount.getNextValue();
            const auto preDelayAmount = preDelaySamples.getNextValue();

            const auto dryLeft = left[i];
            const auto dryRight = right != nullptr ? right[i] : dryLeft;

            // Pre-delay.
            preDelayLines[0].write (dryLeft);
            auto inLeft = preDelayAmount < 1.0f ? dryLeft : preDelayLines[0].read (preDelayAmount);

            auto inRight = inLeft;

            if (right != nullptr)
            {
                preDelayLines[1].write (dryRight);
                inRight = preDelayAmount < 1.0f ? dryRight : preDelayLines[1].read (preDelayAmount);
            }

            // Difüzörler (kanal başına 4 kademe allpass).
            for (int d = 0; d < numDiffusers; ++d)
            {
                inLeft = diffusers[0][(size_t) d].process (inLeft);
                inRight = diffusers[1][(size_t) d].process (inRight);
            }

            // FDN: hatları oku, damping + low cut, Hadamard ile karıştır.
            std::array<float, numLines> readings {};

            for (int l = 0; l < numLines; ++l)
                readings[(size_t) l] = lines[(size_t) l].read (lineDelays[(size_t) l]);

            // The eight lines do not feed each other until the mix below, so
            // their filters run four to an SSE register. Each lane does the
            // scalar arithmetic in the scalar order, which gives the same bits:
            //
            //   damping (one pole):  state += dampingCoefficient * (value - state)
            //   low cut:             phly::eq_dsp::process()
            //   decay:               value * lineGain
            for (int l = 0; l < numLines; l += 4)
            {
                const auto read = _mm_loadu_ps (readings.data() + l);

                // Damping: tek kutuplu alçak geçiren (kuyrukta yüksekler söner).
                auto damped = _mm_loadu_ps (dampingState.data() + l);
                damped = _mm_add_ps (damped, _mm_mul_ps (dampingA, _mm_sub_ps (read, damped)));
                _mm_storeu_ps (dampingState.data() + l, damped);

                const auto ic1 = _mm_loadu_ps (lowCutIc1.data() + l);
                const auto ic2 = _mm_loadu_ps (lowCutIc2.data() + l);

                const auto v3 = _mm_sub_ps (damped, ic2);
                const auto v1 = _mm_add_ps (_mm_mul_ps (lowCutA1, ic1), _mm_mul_ps (lowCutA2, v3));
                const auto v2 = _mm_add_ps (_mm_add_ps (ic2, _mm_mul_ps (lowCutA2, ic1)), _mm_mul_ps (lowCutA3, v3));

                _mm_storeu_ps (lowCutIc1.data() + l, _mm_sub_ps (_mm_mul_ps (two, v1), ic1));
                _mm_storeu_ps (lowCutIc2.data() + l, _mm_sub_ps (_mm_mul_ps (two, v2), ic2));

                const auto cut = _mm_add_ps (_mm_add_ps (_mm_mul_ps (lowCutM0, damped), _mm_mul_ps (lowCutM1, v1)),
                                             _mm_mul_ps (lowCutM2, v2));

                _mm_storeu_ps (readings.data() + l, _mm_mul_ps (cut, _mm_loadu_ps (lineGain.data() + l)));
            }

            // Fast Walsh-Hadamard Transform (8-point, kayıpsız karıştırma)
            const float a0 = readings[0] + readings[1];
            const float a1 = readings[0] - readings[1];
            const float a2 = readings[2] + readings[3];
            const float a3 = readings[2] - readings[3];
            const float a4 = readings[4] + readings[5];
            const float a5 = readings[4] - readings[5];
            const float a6 = readings[6] + readings[7];
            const float a7 = readings[6] - readings[7];

            const float b0 = a0 + a2;
            const float b1 = a1 + a3;
            const float b2 = a0 - a2;
            const float b3 = a1 - a3;
            const float b4 = a4 + a6;
            const float b5 = a5 + a7;
            const float b6 = a4 - a6;
            const float b7 = a5 - a7;

            const float c0 = b0 + b4;
            const float c1 = b1 + b5;
            const float c2 = b2 + b6;
            const float c3 = b3 + b7;
            const float c4 = b0 - b4;
            const float c5 = b1 - b5;
            const float c6 = b2 - b6;
            const float c7 = b3 - b7;

            constexpr float hadamardScale = 0.35355339f; // 1/sqrt(8)

            lines[0].write (inLeft * 0.5f + c0 * hadamardScale);
            lines[1].write (inRight * 0.5f + c1 * hadamardScale);
            lines[2].write (inLeft * 0.5f + c2 * hadamardScale);
            lines[3].write (inRight * 0.5f + c3 * hadamardScale);
            lines[4].write (inLeft * 0.5f + c4 * hadamardScale);
            lines[5].write (inRight * 0.5f + c5 * hadamardScale);
            lines[6].write (inLeft * 0.5f + c6 * hadamardScale);
            lines[7].write (inRight * 0.5f + c7 * hadamardScale);

            // Stereo çıkış: çift hatlar sol, tek hatlar sağ.
            float wetLeft = (readings[0] + readings[2] + readings[4] + readings[6]) * 0.5f;
            float wetRight = (readings[1] + readings[3] + readings[5] + readings[7]) * 0.5f;

            // Genişlik: mid/side ile daralt (0 = mono kuyruk).
            const auto mid = (wetLeft + wetRight) * 0.5f;
            const auto side = (wetLeft - wetRight) * 0.5f * stereoWidth;
            wetLeft = mid + side;
            wetRight = mid - side;

            left[i] = dryLeft + (wetLeft - dryLeft) * wetAmount;

            if (right != nullptr)
                right[i] = dryRight + (wetRight - dryRight) * wetAmount;
        }
    }

    // phly::eq_dsp::snapToZero(), per field.
    for (auto* states : { &lowCutIc1, &lowCutIc2 })
        for (auto& state : *states)
            if (std::abs (state) < 1.0e-15f)
                state = 0.0f;

    for (auto& state : dampingState)
        if (std::abs (state) < 1.0e-15f)
            state = 0.0f;
}
//==============================================================================
// Rest (ADR 0119): every line, diffuser and filter holds zeros and nothing
// glides, so silence in is silence out and only the write heads move.
bool ReverbModule::atRest() const noexcept
{
    if (sizeAmount.isSmoothing() || mixAmount.isSmoothing() || widthAmount.isSmoothing()
        || preDelaySamples.isSmoothing() || decaySeconds.isSmoothing()
        || dampingHz.isSmoothing() || lowCutHz.isSmoothing())
        return false;

    for (int l = 0; l < numLines; ++l)
        if (dampingState[(size_t) l] != 0.0f || lowCutIc1[(size_t) l] != 0.0f
            || lowCutIc2[(size_t) l] != 0.0f)
            return false;

    for (const auto& line : lines)
        if (! isSilent (line.buffer))
            return false;

    for (const auto& channel : diffusers)
        for (const auto& diffuser : channel)
            if (! isSilent (diffuser.line.buffer))
                return false;

    for (const auto& line : preDelayLines)
        if (! isSilent (line.buffer))
            return false;

    return true;
}

void ReverbModule::skipSilence (int numChannelsIn, int numSamples) noexcept
{
    const int numChannels = juce::jmin (numChannelsIn, 2);

    if (numChannels <= 0 || numSamples <= 0 || lines[0].length <= 0)
        return;

    const auto advance = [numSamples] (DelayLine& line)
    {
        line.writeIndex = advanceIndex (line.writeIndex, numSamples, line.length);
    };

    advance (preDelayLines[0]);

    if (numChannels > 1)
        advance (preDelayLines[1]);

    for (auto& channel : diffusers)
        for (auto& diffuser : channel)
            advance (diffuser.line);

    for (auto& line : lines)
        advance (line);
}

} // namespace phly::core
