#pragma once

#include <array>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyDrive'ın çekirdeği: analog karakterli satürasyon (4x oversampling).

    Sinyal zinciri (oversampled alanda, 4x):
      kuru x -> drive kazancı -> karakter eğrisi -> DC engeli -> ton (tilt)
      -> kuru/ıslak harman -> çıkış kazancı

    - drive:     0 … 24 dB giriş kazancı (varsayılan 0: sessiz sinyaller
                 dokunulmadan geçer, yalnızca tepeler doyar)
    - character: Tube (asimetrik tanh: çift harmonikler) / Tape (yumuşak
                 atan: tek harmonikler) / Hard (sert kırpma)
                 Tüm eğrilerin küçük-sinyal kazancı 1'dir.
    - tone:      −100 … +100 % → ±6 dB tilt (1 kHz çevresinde koyu/parlak);
                 yalnızca ıslak sinyale
    - mix:       0 … 100 % (paralel satürasyon). Harman oversampled alanda
                 yapılır: kuru ve ıslak aynı filtrelerden geçer, faz farkı
                 yoktur (tarak filtresi oluşmaz).
    - output:    −12 … +12 dB

    Drive / tone / mix / output 20 ms yumuşatılır; karakter değişimi iki
    eğrinin 20 ms harmanıdır (tık yok). Oversampling: JUCE polifaz IIR yarım
    bant (4x) — düşük gecikmeli; gecikme raporlanmaz (birkaç örneklik faz
    kayması). */
class DriveModule final : public Module
{
public:
    enum ParamIndex { drive = 0, character, tone, mix, output };
    enum Character { tube = 0, tape, hard, numCharacters };

    static constexpr int oversamplingOrder = 2; // 2^2 = 4x

    static const ModuleType& getStaticType();

    /** Karakter eğrisi (küçük-sinyal kazancı 1). */
    static float shape (int characterType, float x) noexcept;

    DriveModule();
    ~DriveModule() override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

private:
    void processChunk (juce::dsp::AudioBlock<float>& block);

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    int maxChunk = 512;
    double oversampledRate = 192000.0;

    juce::LinearSmoothedValue<float> driveGain, toneTilt, mixAmount, outputGain;
    juce::LinearSmoothedValue<float> characterBlend; // 0 -> eski, 1 -> yeni karakter
    int previousCharacter = tube;
    int activeCharacter = tube;

    // Kanal başına durumlar (oversampled alanda).
    std::array<float, 2> dcInput {}, dcOutput {};
    std::array<float, 2> toneLowState {};
    float dcCoefficient = 0.9999f;
    float toneCoefficient = 0.03f;
    float lastTiltDb = -999999.0f;

    // Rest (ADR 0119): samples of silent input since the last sound. The
    // oversampler's filters are JUCE's and cannot be read; they decay by a
    // factor below 1 every sample and JUCE snaps them to zero, so a second
    // of silence through them leaves them at zero.
    std::int64_t quietSamples = 0;
    std::int64_t downQuietSamples = 0;   // the same for the downsampler's input
    float cachedHighGain = 1.0f;
    float cachedLowGain = 1.0f;
};
} // namespace phly::core
