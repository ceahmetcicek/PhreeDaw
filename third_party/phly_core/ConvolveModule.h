#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyConvolve'in çekirdeği: FFT convolution reverb.

    Sinyal zinciri:
      giriş -> convolution (yerleşik "Studio Room" IR)
      -> pre-delay -> low cut / high cut -> stereo width
      -> kuru/ıslak -> çıkış

    - mix:      0 .. 100 %. 0 = tamamen kuru.
    - predelay: 0 .. 250 ms.
    - lowCut:   20 .. 1000 Hz (ıslak yol).
    - highCut:  1 .. 20 kHz (ıslak yol).
    - width:    0 .. 200 %. 0 = mono, 100 = doğal, 200 = geniş.
    - output:   -12 .. +12 dB.

    Yerleşik IR deterministik olarak üretilir (oda + erken yansımalar,
    0.85 s). Tek başına eklentide "LOAD IR" ile kullanıcı IR'si yüklenebilir;
    PhlyNest kartı yerleşik IR ile çalışır. Convolution sıfır gecikmelidir;
    pre-delay yalnızca ıslak yolu geciktirir. */
class ConvolveModule final : public Module
{
public:
    enum ParamIndex { mix = 0, predelay, lowCut, highCut, width, output };

    static const ModuleType& getStaticType();

    ConvolveModule();
    ~ConvolveModule() override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

    /** Kullanıcı IR'si yükler; dosya varlığı kontrol edilir. Gerçek yükleme
        bir sonraki ses bloğunda güvenli biçimde yapılır. */
    bool loadCustomIr (const juce::File& file);
    void clearCustomIr();
    bool hasCustomIr() const noexcept;
    juce::String getIrName() const;
    /// Full path of the loaded IR, or an empty string for the built-in room.
    juce::String getIrPath() const;

private:
    void generateBuiltInIr();
    void handlePendingIrChange() noexcept;

    juce::dsp::Convolution convolution;

    juce::AudioBuffer<float> builtInIr;
    juce::AudioBuffer<float> dryBuffer;

    juce::File customIrFile;
    std::atomic<bool> customLoaded { false };
    // juce::dsp::Convolution must be loaded on the thread that calls process(),
    // so an IR change is handed to the audio thread: the message thread owns a
    // request until it publishes it, the audio thread takes it with one atomic
    // exchange and returns it for the message thread to delete. No lock, no
    // allocation and no free on the audio thread (AGENTS.md rule 1).
    struct IrRequest
    {
        juce::File file;                  // custom IR, or
        juce::AudioBuffer<float> builtIn; // the built-in room when file is empty
    };

    void publishIrRequest (std::unique_ptr<IrRequest>);
    void dropIrRequests();

    std::atomic<IrRequest*> pendingIr { nullptr };
    // Two slots are enough: each publish drains both, and between two publishes
    // the audio thread can retire at most the one it holds plus one new request.
    std::array<std::atomic<IrRequest*>, 2> retiredIr { nullptr, nullptr };

    std::array<std::vector<float>, 2> predelayLines;
    int predelayWriteIndex = 0;

    std::array<float, 2> lowCutState { 0.0f, 0.0f };
    std::array<float, 2> highCutState { 0.0f, 0.0f };

    juce::SmoothedValue<float> predelaySamples;
    juce::SmoothedValue<float> lowCutCoefficient;
    juce::SmoothedValue<float> highCutCoefficient;
    juce::SmoothedValue<float> widthAmount;
    juce::SmoothedValue<float> mixAmount;
    juce::SmoothedValue<float> outputGain;

    double currentSampleRate = 44100.0;
    int maxChunk = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ConvolveModule)
};
} // namespace phly::core
