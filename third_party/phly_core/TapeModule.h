#pragma once

#include <array>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyTape'in çekirdeği: bant doyumu + wow/flutter.

    Sinyal zinciri:
      giriş -> (isteğe bağlı 4x oversampling) yumuşak doyum
      -> tilt ton -> wow/flutter gecikme modülasyonu -> kuru/ıslak -> çıkış

    - drive:   0 .. 24 dB. 0'da doyum aşaması tamamen atlanır.
    - tone:    -100 .. +100 %. Tilt: bas <-> tiz dengesi (en fazla ±9 dB).
    - wow:     0 .. 100 %. Yavaş hız dalgalanması (0.7 Hz, 3 ms'e kadar).
    - flutter: 0 .. 100 %. Hızlı hışırtı (6.5 Hz, 0.4 ms'e kadar).
    - mix:     0 .. 100 %. 0 = tamamen kuru.
    - output:  -12 .. +12 dB.

    Varsayılanlar (drive 0, tone 0, wow/flutter 0, mix 100, output 0) tam
    şeffaftır: doyum ve gecikme yolları atlanır. Wow/flutter açıkken ses
    kısa bir taban gecikmeyle (5 ms) geciktirilir; bu bir efekt rengidir,
    gecikme raporlanmaz. */
class TapeModule final : public Module
{
public:
    enum ParamIndex { drive = 0, tone, wow, flutter, mix, output };

    static constexpr int oversamplingOrder = 2; // 2^2 = 4x

    static const ModuleType& getStaticType();

    TapeModule();
    ~TapeModule() override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

private:
    void processSaturation (juce::dsp::AudioBlock<float>& block);

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    int maxChunk = 512;
    double currentSampleRate = 44100.0;

    juce::AudioBuffer<float> dryBuffer;
    std::array<std::vector<float>, 2> delayLines;
    int delayWriteIndex = 0;

    std::array<float, 2> toneLowState { 0.0f, 0.0f };

    double wowPhase = 0.0;
    double flutterPhase = 0.0;

    // Rest (ADR 0119): samples of silent input the oversampler has run on
    // since it last saw sound. Its filters are JUCE's and cannot be read;
    // they decay every sample and JUCE snaps them to zero, so a second of
    // silence through them leaves them at zero.
    std::int64_t oversamplerQuiet = 0;

    juce::SmoothedValue<float> driveGain;
    juce::SmoothedValue<float> tiltDb;
    juce::SmoothedValue<float> mixAmount;
    juce::SmoothedValue<float> outputGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapeModule)
};
} // namespace phly::core
