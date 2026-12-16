#pragma once

#include <array>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyPitch'in çekirdeği: grenli (granular) pitch shifter.

    İki okuma kafası, yarım pencere aralıkla, üçgen crossfade ile birleşir.
    Okuma konumu yazma konumuna göre `ratio` hızıyla ilerler; bu, girişin
    perdesini değiştirir.

    - semitones: -24 .. +24 (tam yarım ton).
    - cents:     -100 .. +100 (ince ayar).
    - window:    10 .. 100 ms. Gren penceresi. Kısa = daha çok modülasyon,
                 uzun = daha temiz ama daha gecikmeli.
    - tone:      500 Hz .. 20 kHz alçak geçiren (ıslak yol).
    - mix:       0 .. 100 %.
    - output:    -12 .. +12 dB.

    Perde 0'a çok yakınken ( |shift| < 0.001 yarım ton ) ıslak yol baypas
    edilir: modül şeffaf kalır, gecikme/comb oluşmaz. Formant koruması
    yoktur; bu bilinçli bir renk tercihidir. */
class PitchModule final : public Module
{
public:
    enum ParamIndex { semitones = 0, cents, window, tone, mix, output };

    static constexpr float maxWindowMs = 100.0f;

    static const ModuleType& getStaticType();

    PitchModule();
    ~PitchModule() override = default;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

private:
    double currentSampleRate = 44100.0;

    std::array<std::vector<float>, 2> lines;
    int writeIndex = 0;
    double phase = 0.0;

    std::array<float, 2> toneState { 0.0f, 0.0f };

    juce::SmoothedValue<float> windowSamples;
    juce::SmoothedValue<float> toneCoefficient;
    juce::SmoothedValue<float> mixAmount;
    juce::SmoothedValue<float> outputGain;

    float lastOutDb = -999.0f;
    float cachedOutputGain = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PitchModule)
};
} // namespace phly::core
