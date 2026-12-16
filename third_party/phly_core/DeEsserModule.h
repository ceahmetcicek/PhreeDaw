#pragma once

#include <array>
#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyDeEsser'in çekirdeği: yüksek frekans (ıslık) bastırıcı.

    Sinyal zinciri:
      giriş -> iki kutuplu alçak geçiren (LP) + tamamlayıcı yüksek geçiren (HP)
      -> HP seviyesinden algılama -> eşik + azaltma aralığı
      -> yalnızca HP bandına kazanç -> LP + HP birleşimi -> çıkış

    - frequency: 2 .. 12 kHz. Ayrım noktası.
    - threshold: -60 .. 0 dB. HP bandı bu seviyeyi aşınca kısılır.
    - range:     0 .. 24 dB. En fazla azaltma. 0 dB'de modül şeffaftır.
    - attack:    0.1 .. 20 ms.
    - release:   20 .. 500 ms.
    - output:    -12 .. +12 dB.
    - listen:    AÇIKken yalnızca HP bandı duyulur (ayar için).

    LP ve HP tamamlayıcıdır (HP = giriş - LP); kazanç 1 iken birleşim
    girişe birebir eşittir. Kazanç azaltımı yalnızca HP bandına uygulanır,
    bu yüzden düşük frekanslar ve gövde korunur. */
class DeEsserModule final : public Module
{
public:
    enum ParamIndex { frequency = 0, threshold, range, attack, release, output, listen };

    static const ModuleType& getStaticType();

    DeEsserModule();
    ~DeEsserModule() override = default;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

    float getGainReductionDb() const noexcept override;

private:
    double currentSampleRate = 44100.0;
    double cachedSampleRate = 0.0;
    float cachedFrequency = -9999.0f;
    float cachedAttack = -9999.0f;
    float cachedRelease = -9999.0f;
    float cachedOutputParam = -9999.0f;

    float lpCoeff = 0.0f;
    float attackRate = 0.0f;
    float releaseRate = 0.0f;

    std::array<float, 2> lowState1 { 0.0f, 0.0f };
    std::array<float, 2> lowState2 { 0.0f, 0.0f };

    float currentReductionDb = 0.0f;
    std::atomic<float> publishedReductionDb { 0.0f };

    juce::SmoothedValue<float> outputSmoothed;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeEsserModule)
};
} // namespace phly::core
