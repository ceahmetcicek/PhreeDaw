#pragma once

#include <array>
#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyLimit'in çekirdeği: tavan koruyucu (limiter + güvenlik kırpıcı).

    Sinyal zinciri:
      giriş kazancı -> kanallar bağlı tepe limiter -> yumuşak/sert kırpıcı
      -> tavan (ceiling)

    - input:    0 … 24 dB giriş kazancı (varsayılan 0)
    - ceiling:  −20 … 0 dB çıkış tavanı (varsayılan −0.3)
    - release:  5 … 500 ms (varsayılan 80)
    - character: Clean (sert kırpma) / Warm (yumuşak kırpma)
    - GR göstergesi (dB, pozitif) — kart ve editör okur

    **Gecikme (lookahead) YOKTUR.** Gerekçe: PhlyNest çok bantlı rack'te
    modül gecikmesi telafi edilmiyor; bir banda gecikmeli modül koymak
    bantlar arası faz bozulması yaratırdı. Bunun yerine limiter anında
    tepki verir (attack = 0) ve tavanı garantiye alan kırpıcı en sonda
    durur: örnek-örnek `|çıkış| <= ceiling` kesindir.

    Tık yok: kazanç azaltımı dB alanında üstel release ile toparlanır;
    giriş/tavan değişimleri 20 ms yumuşatılır. Kırpma yalnızca limiter'ın
    bırakabileceği küçük aşımları (hızlı geçişler) yakalar. */
class LimiterModule final : public Module
{
public:
    enum ParamIndex { input = 0, ceiling, release, character };
    enum Character { clean = 0, warm, numCharacters };

    static const ModuleType& getStaticType();

    LimiterModule();

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

    float getGainReductionDb() const noexcept override
    {
        return gainReductionDb.load (std::memory_order_relaxed);
    }

private:
    juce::LinearSmoothedValue<float> inputGain, ceilingLinear;

    float envelope = 1.0f;       // anlık kazanç çarpanı (1 = azaltım yok)
    float releaseCoefficient = 0.999f;
    double currentSampleRate = 44100.0;

    float cachedInputParam = -9999.0f;
    float cachedCeilingParam = -9999.0f;
    float cachedReleaseParam = -9999.0f;
    double cachedSampleRate = 0.0;

    std::atomic<float> gainReductionDb { 0.0f };
};
} // namespace phly::core
