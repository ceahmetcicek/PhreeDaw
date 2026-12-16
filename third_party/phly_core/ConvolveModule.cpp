#include "ConvolveModule.h"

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

    juce::String signedText (float v, int decimals)
    {
        const auto rounded = std::round (v * std::pow (10.0f, (float) decimals))
                             / std::pow (10.0f, (float) decimals) + 0.0f;
        return (rounded >= 0.0f ? "+" : "") + juce::String (rounded, decimals);
    }

    juce::String frequencyText (float v)
    {
        return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz"
                            : juce::String (juce::roundToInt (v)) + " Hz";
    }

    float onePoleCoefficient (float hz, double sampleRate) noexcept
    {
        const auto clamped = juce::jlimit (10.0f, (float) (sampleRate * 0.45), hz);
        return (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi
                                        * (double) clamped / sampleRate));
    }
}

//==============================================================================
const ModuleType& ConvolveModule::getStaticType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "convolve";
        result.displayName = "Convolve";
        result.cardColumns = 3;

        const auto percent = [] (const juce::String& id, const juce::String& name,
                                 float defaultValue)
        {
            ParamDescriptor p;
            p.id           = id;
            p.name         = name;
            p.kind         = ParamKind::Knob;
            p.range        = { 0.0f, 100.0f, 1.0f };
            p.defaultValue = defaultValue;
            p.unitLabel    = "%";
            p.textFromValue = [] (float v)
            {
                return juce::String (juce::roundToInt (v)) + " %";
            };
            p.valueFromText = [] (const juce::String& t)
            {
                return parseNumber (t, 0.0f, 100.0f);
            };
            p.displayValueFromValue = [] (float v)
            {
                return juce::String (juce::roundToInt (v));
            };
            p.displayUnitFromValue = [] (float) { return juce::String ("%"); };
            return p;
        };

        ParamDescriptor widthParam = percent ("width", "Width", 100.0f);
        widthParam.range = { 0.0f, 200.0f, 1.0f };
        widthParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, 0.0f, 200.0f);
        };

        result.params.push_back (percent ("mix", "Mix", 100.0f));

        ParamDescriptor predelay;
        predelay.id           = "predelay";
        predelay.name         = "Pre-Delay";
        predelay.kind         = ParamKind::Knob;
        predelay.range        = juce::NormalisableRange<float> (0.0f, 250.0f, 0.1f, 0.5f);
        predelay.defaultValue = 0.0f;
        predelay.unitLabel    = "ms";
        predelay.textFromValue = [] (float v)
        {
            return v < 10.0f ? juce::String (v, 1) + " ms"
                             : juce::String (juce::roundToInt (v)) + " ms";
        };
        predelay.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, 0.0f, 250.0f);
        };
        predelay.displayValueFromValue = [] (float v)
        {
            return v < 10.0f ? juce::String (v, 1) : juce::String (juce::roundToInt (v));
        };
        predelay.displayUnitFromValue = [] (float) { return juce::String ("ms"); };
        result.params.push_back (std::move (predelay));

        ParamDescriptor lowCutParam;
        lowCutParam.id           = "lowcut";
        lowCutParam.name         = "Low Cut";
        lowCutParam.kind         = ParamKind::Knob;
        lowCutParam.range        = juce::NormalisableRange<float> (20.0f, 1000.0f, 1.0f, 0.5f);
        lowCutParam.defaultValue = 20.0f;
        lowCutParam.unitLabel    = "Hz";
        lowCutParam.textFromValue = [] (float v) { return frequencyText (v); };
        lowCutParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, 20.0f, 1000.0f);
        };
        lowCutParam.displayValueFromValue = [] (float v)
        {
            return juce::String (juce::roundToInt (v));
        };
        lowCutParam.displayUnitFromValue = [] (float) { return juce::String ("Hz"); };
        result.params.push_back (std::move (lowCutParam));

        ParamDescriptor highCutParam;
        highCutParam.id           = "highcut";
        highCutParam.name         = "High Cut";
        highCutParam.kind         = ParamKind::Knob;
        highCutParam.range        = juce::NormalisableRange<float> (1000.0f, 20000.0f, 1.0f, 0.35f);
        highCutParam.defaultValue = 20000.0f;
        highCutParam.unitLabel    = "Hz";
        highCutParam.textFromValue = [] (float v) { return frequencyText (v); };
        highCutParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, 1000.0f, 20000.0f);
        };
        highCutParam.displayValueFromValue = [] (float v)
        {
            return v >= 1000.0f ? juce::String (v / 1000.0f, 1) : juce::String (juce::roundToInt (v));
        };
        highCutParam.displayUnitFromValue = [] (float v)
        {
            return juce::String (v >= 1000.0f ? "kHz" : "Hz");
        };
        result.params.push_back (std::move (highCutParam));

        result.params.push_back (std::move (widthParam));

        ParamDescriptor outputParam;
        outputParam.id           = "output";
        outputParam.name         = "Output";
        outputParam.kind         = ParamKind::Knob;
        outputParam.range        = { -12.0f, 12.0f, 0.1f };
        outputParam.defaultValue = 0.0f;
        outputParam.unitLabel    = "dB";
        outputParam.bipolar      = true;
        outputParam.textFromValue = [] (float v) { return signedText (v, 1) + " dB"; };
        outputParam.valueFromText = [] (const juce::String& t)
        {
            return parseNumber (t, -12.0f, 12.0f);
        };
        outputParam.displayValueFromValue = [] (float v) { return signedText (v, 1); };
        outputParam.displayUnitFromValue = [] (float) { return juce::String ("dB"); };
        result.params.push_back (std::move (outputParam));

        return result;
    }();

    return type;
}

//==============================================================================
ConvolveModule::ConvolveModule()
    : Module (getStaticType())
{
}

void ConvolveModule::generateBuiltInIr()
{
    const auto length = juce::jmax (64, (int) (0.85 * currentSampleRate));

    builtInIr.setSize (2, length);
    builtInIr.clear();

    juce::Random random (0x50484c59);
    std::array<float, 2> lowPass { 0.0f, 0.0f };

    for (int i = 0; i < length; ++i)
    {
        const auto envelope = (float) std::exp (-6.0 * (double) i / (double) length);

        for (int channel = 0; channel < 2; ++channel)
        {
            const auto noise = random.nextFloat() * 2.0f - 1.0f;
            auto& state = lowPass[(size_t) channel];
            state += 0.3f * (noise - state);
            builtInIr.setSample (channel, i, state * envelope);
        }
    }

    // Doğrudan ses + erken yansımalar: IR'nin başlangıcı boş kalmasın.
    builtInIr.addSample (0, 0, 0.55f);
    builtInIr.addSample (1, 0, 0.55f);

    constexpr double tapTimes[] = { 0.013, 0.021, 0.034, 0.052, 0.077 };

    for (int tap = 0; tap < 5; ++tap)
    {
        const auto index = (int) (tapTimes[tap] * currentSampleRate);
        const auto amplitude = 0.4f * (float) std::exp (-tapTimes[tap] * 7.0);

        if (index > 0 && index < length)
        {
            builtInIr.addSample (tap % 2, index, amplitude);
            builtInIr.addSample (1 - tap % 2, index, amplitude * 0.6f);
        }
    }

    float peak = 0.0f;

    for (int channel = 0; channel < 2; ++channel)
        peak = juce::jmax (peak, builtInIr.getMagnitude (channel, 0, length));

    if (peak > 1.0e-6f)
        builtInIr.applyGain (0.5f / peak);
}

void ConvolveModule::prepare (double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    maxChunk = juce::jmax (32, maxBlockSize);

    generateBuiltInIr();

    dryBuffer.setSize (2, maxChunk);
    dryBuffer.clear();

    const auto predelayLength = (int) (0.25 * currentSampleRate) + 8;

    for (auto& line : predelayLines)
        line.assign ((size_t) predelayLength, 0.0f);

    predelayWriteIndex = 0;
    lowCutState.fill (0.0f);
    highCutState.fill (0.0f);

    for (auto* smoother : { &predelaySamples, &lowCutCoefficient, &highCutCoefficient,
                            &widthAmount, &mixAmount, &outputGain })
        smoother->reset (currentSampleRate, 0.02);

    predelaySamples.setCurrentAndTargetValue (
        getParam (predelay) * 0.001f * (float) currentSampleRate);
    lowCutCoefficient.setCurrentAndTargetValue (
        onePoleCoefficient (getParam (lowCut), currentSampleRate));
    highCutCoefficient.setCurrentAndTargetValue (
        onePoleCoefficient (getParam (highCut), currentSampleRate));
    widthAmount.setCurrentAndTargetValue (getParam (width) * 0.01f);
    mixAmount.setCurrentAndTargetValue (getParam (mix) * 0.01f);
    outputGain.setCurrentAndTargetValue (
        juce::Decibels::decibelsToGain (getParam (output)));

    if (customIrFile.existsAsFile())
    {
        convolution.loadImpulseResponse (customIrFile, juce::dsp::Convolution::Stereo::yes,
                                         juce::dsp::Convolution::Trim::yes, 0,
                                         juce::dsp::Convolution::Normalise::yes);
        customLoaded.store (true, std::memory_order_relaxed);
    }
    else
    {
        auto copy = builtInIr;
        convolution.loadImpulseResponse (std::move (copy), currentSampleRate,
                                         juce::dsp::Convolution::Stereo::yes,
                                         juce::dsp::Convolution::Trim::yes,
                                         juce::dsp::Convolution::Normalise::no);
        customLoaded.store (false, std::memory_order_relaxed);
    }

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = currentSampleRate;
    spec.maximumBlockSize = (juce::uint32) maxChunk;
    spec.numChannels = 2;

    convolution.prepare (spec);
    reset();

    // A request made before this prepare is already applied by the load above.
    // PhreeDaw always stops the audio callback around a prepare.
    dropIrRequests();
}

void ConvolveModule::reset()
{
    convolution.reset();

    dryBuffer.clear();

    for (auto& line : predelayLines)
        std::fill (line.begin(), line.end(), 0.0f);

    predelayWriteIndex = 0;
    lowCutState.fill (0.0f);
    highCutState.fill (0.0f);

    predelaySamples.setCurrentAndTargetValue (
        getParam (predelay) * 0.001f * (float) currentSampleRate);
    lowCutCoefficient.setCurrentAndTargetValue (
        onePoleCoefficient (getParam (lowCut), currentSampleRate));
    highCutCoefficient.setCurrentAndTargetValue (
        onePoleCoefficient (getParam (highCut), currentSampleRate));
    widthAmount.setCurrentAndTargetValue (getParam (width) * 0.01f);
    mixAmount.setCurrentAndTargetValue (getParam (mix) * 0.01f);
    outputGain.setCurrentAndTargetValue (
        juce::Decibels::decibelsToGain (getParam (output)));
}

//==============================================================================
bool ConvolveModule::loadCustomIr (const juce::File& file)
{
    if (! file.existsAsFile())
        return false;

    customIrFile = file;
    customLoaded.store (true, std::memory_order_relaxed);

    auto request = std::make_unique<IrRequest>();
    request->file = file;
    publishIrRequest (std::move (request));
    return true;
}

void ConvolveModule::clearCustomIr()
{
    customIrFile = {};
    customLoaded.store (false, std::memory_order_relaxed);

    if (builtInIr.getNumSamples() > 0)
    {
        auto request = std::make_unique<IrRequest>();
        request->builtIn = builtInIr;
        publishIrRequest (std::move (request));
    }
}

bool ConvolveModule::hasCustomIr() const noexcept
{
    return customLoaded.load (std::memory_order_relaxed);
}

juce::String ConvolveModule::getIrName() const
{
    return customIrFile.existsAsFile() ? customIrFile.getFileName()
                                       : juce::String ("STUDIO ROOM");
}

juce::String ConvolveModule::getIrPath() const
{
    return customIrFile.existsAsFile() ? customIrFile.getFullPathName()
                                       : juce::String();
}

ConvolveModule::~ConvolveModule()
{
    dropIrRequests();
}

void ConvolveModule::publishIrRequest (std::unique_ptr<IrRequest> request)
{
    for (auto& slot : retiredIr)
        delete slot.exchange (nullptr, std::memory_order_acquire);

    // A request the audio thread never took is simply replaced by the newer one.
    delete pendingIr.exchange (request.release(), std::memory_order_acq_rel);
}

void ConvolveModule::dropIrRequests()
{
    delete pendingIr.exchange (nullptr, std::memory_order_acq_rel);

    for (auto& slot : retiredIr)
        delete slot.exchange (nullptr, std::memory_order_acquire);
}

// Audio thread. The load calls only queue work for JUCE's background thread;
// the file is read there, and the buffer is moved, never copied or freed here.
void ConvolveModule::handlePendingIrChange() noexcept
{
    if (pendingIr.load (std::memory_order_relaxed) == nullptr)
        return;

    std::atomic<IrRequest*>* freeSlot = nullptr;

    for (auto& slot : retiredIr)
        if (slot.load (std::memory_order_relaxed) == nullptr)
            freeSlot = &slot;

    if (freeSlot == nullptr)
        return;

    auto* request = pendingIr.exchange (nullptr, std::memory_order_acq_rel);

    if (request == nullptr)
        return;

    if (request->file != juce::File())
        convolution.loadImpulseResponse (request->file, juce::dsp::Convolution::Stereo::yes,
                                         juce::dsp::Convolution::Trim::yes, 0,
                                         juce::dsp::Convolution::Normalise::yes);
    else
        convolution.loadImpulseResponse (std::move (request->builtIn), currentSampleRate,
                                         juce::dsp::Convolution::Stereo::yes,
                                         juce::dsp::Convolution::Trim::yes,
                                         juce::dsp::Convolution::Normalise::no);

    freeSlot->store (request, std::memory_order_release);
}

//==============================================================================
void ConvolveModule::process (juce::AudioBuffer<float>& buffer)
{
    const auto numSamples  = buffer.getNumSamples();
    const auto numChannels = juce::jmin (2, buffer.getNumChannels());

    if (numSamples <= 0 || numChannels <= 0)
        return;

    handlePendingIrChange();

    dryBuffer.setSize (numChannels, numSamples, false, false, true);

    for (int channel = 0; channel < numChannels; ++channel)
        dryBuffer.copyFrom (channel, 0, buffer, channel, 0, numSamples);

    // Convolution: blokları hazırlıktaki maksimum boyuta böl.
    juce::dsp::AudioBlock<float> whole (buffer.getArrayOfWritePointers(),
                                        (size_t) numChannels,
                                        (size_t) numSamples);

    for (int start = 0; start < numSamples; start += maxChunk)
    {
        auto chunk = whole.getSubBlock ((size_t) start,
                                        (size_t) juce::jmin (maxChunk, numSamples - start));
        juce::dsp::ProcessContextReplacing<float> context (chunk);
        convolution.process (context);
    }

    // --- Islak yol: pre-delay, filtreler, genişlik -----------------------
    predelaySamples.setTargetValue (
        getParam (predelay) * 0.001f * (float) currentSampleRate);
    lowCutCoefficient.setTargetValue (onePoleCoefficient (getParam (lowCut), currentSampleRate));
    highCutCoefficient.setTargetValue (onePoleCoefficient (getParam (highCut), currentSampleRate));
    widthAmount.setTargetValue (getParam (width) * 0.01f);
    mixAmount.setTargetValue (getParam (mix) * 0.01f);
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (getParam (output)));

    const auto lineLength = (int) predelayLines[0].size();
    auto* const* channels = buffer.getArrayOfWritePointers();
    const auto* const* dry = dryBuffer.getArrayOfReadPointers();

    for (int i = 0; i < numSamples; ++i)
    {
        const auto delay = predelaySamples.getNextValue();
        const auto lowCoeff = lowCutCoefficient.getNextValue();
        const auto highCoeff = highCutCoefficient.getNextValue();
        const auto width = widthAmount.getNextValue();
        const auto mix = mixAmount.getNextValue();
        const auto outGain = outputGain.getNextValue();

        std::array<float, 2> wet { 0.0f, 0.0f };

        for (int channel = 0; channel < numChannels; ++channel)
        {
            wet[(size_t) channel] = channels[channel][i];
            predelayLines[(size_t) channel][(size_t) predelayWriteIndex] = wet[(size_t) channel];
        }

        if (delay > 0.5f)
        {
            for (int channel = 0; channel < numChannels; ++channel)
                wet[(size_t) channel] = fractional_delay::read (
                    predelayLines[(size_t) channel], predelayWriteIndex, delay);
        }

        if (++predelayWriteIndex >= lineLength)
            predelayWriteIndex = 0;

        for (int channel = 0; channel < numChannels; ++channel)
        {
            auto sample = wet[(size_t) channel];

            auto& lowState = lowCutState[(size_t) channel];
            lowState += lowCoeff * (sample - lowState);
            sample -= lowState;

            auto& highState = highCutState[(size_t) channel];
            highState += highCoeff * (sample - highState);
            sample = highState;

            wet[(size_t) channel] = sample;
        }

        if (numChannels == 2 && std::abs (width - 1.0f) > 0.001f)
        {
            const auto mid = 0.5f * (wet[0] + wet[1]);
            const auto side = 0.5f * (wet[0] - wet[1]) * width;
            wet[0] = mid + side;
            wet[1] = mid - side;
        }

        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto mixed = dry[(size_t) channel][i] * (1.0f - mix)
                               + wet[(size_t) channel] * mix;
            channels[channel][i] = mixed * outGain;
        }
    }
}
} // namespace phly::core
