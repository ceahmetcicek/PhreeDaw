#pragma once

#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyComp'un çekirdeği: ileri beslemeli (feed-forward) kompresör.

    Sinyal zinciri:
      1) Algılayıcı: kanallar bağlı (stereo linked) tepe seviyesi, dB
      2) Kazanç hesaplayıcı: eşik + oran, 6 dB yumuşak diz (soft knee)
      3) Zaman sabitleri: kazanç azaltımı dB alanında attack / release ile
         yumuşatılır (dallanan tepe yumuşatıcı)
      4) Makeup kazancı

    - threshold: −60 … 0 dB      (varsayılan −18 dB)
    - ratio:     1:1 … 20:1      (varsayılan 4:1; 1:1 = sıkıştırma yok)
    - attack:    0.1 … 100 ms    (varsayılan 10 ms)
    - release:   10 … 1000 ms    (varsayılan 100 ms)
    - makeup:    0 … +24 dB      (varsayılan 0 dB)

    Threshold, ratio ve makeup değişimleri 20 ms yumuşatıcıdan geçer (marka
    standardı: tık yok). Gecikme (lookahead) yoktur; kuyruk yoktur.

    Kazanç azaltımı göstergesi: blok içindeki en büyük azaltım (dB, pozitif)
    atomik olarak yayınlanır; arayüz kilitsiz okur. */
class CompModule final : public Module
{
public:
    /** Parametre indeksleri (ModuleType.params sırasıyla birebir). */
    enum ParamIndex { threshold = 0, ratio, attack, release, makeup };

    /** Yumuşak diz genişliği (dB) — sabit; odaklı modül ilkesi. */
    static constexpr float kneeWidthDb = 6.0f;

    /** Modül tanımı — tek doğruluk kaynağı (APVTS düzeni + arayüz). */
    static const ModuleType& getStaticType();

    /** Statik kazanç eğrisi: giriş seviyesi (dB) -> kazanç değişimi (dB, <= 0).
        Test ve arayüz (eğri çizimi) için de kullanılabilir. */
    static float computeGainDb (float inputDb, float thresholdDb, float ratioValue) noexcept;

    CompModule();

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

    float getGainReductionDb() const noexcept override { return gainReductionDb.load (std::memory_order_relaxed); }

private:
    juce::LinearSmoothedValue<float> thresholdSmoother;
    juce::LinearSmoothedValue<float> ratioSmoother;
    juce::LinearSmoothedValue<float> makeupSmoother;

    double currentSampleRate = 44100.0;
    double cachedSampleRate = 0.0;
    float cachedAttack = -9999.0f;
    float cachedRelease = -9999.0f;
    float cachedThreshold = -9999.0f;
    float cachedRatio = -9999.0f;
    float cachedMakeup = -9999.0f;

    float attackCoeff = 0.0f;
    float releaseCoeff = 0.0f;

    float reductionDb = 0.0f; // yumuşatılmış kazanç azaltımı (dB, pozitif)

    std::atomic<float> gainReductionDb { 0.0f }; // gösterge (dB, pozitif)
};
} // namespace phly::core
