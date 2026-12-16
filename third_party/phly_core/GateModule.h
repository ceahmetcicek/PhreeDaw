#pragma once

#include <array>
#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyFilterDsp.h"
#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyGate'in çekirdeği: gürültü kapısı / expander.

    Sinyal zinciri:
      algılayıcı (stereo bağlı, yan zincir yüksek geçiren) -> zarf
      -> histerezisli kapı + hold -> kazanç rampası -> çıkış

    - threshold: −80 … 0 dB. Kapının açıldığı seviye.
    - range:     −80 … 0 dB. Kapı KAPALIYKEN uygulanan kazanç.
                 **0 dB'de modül sinyale hiç dokunmaz** (marka ilkesi):
                 kapı çalışır ama kısma yapmaz.
    - attack:    0.05 … 100 ms (açılma).
    - hold:      0 … 500 ms. Eşiğin altına inince hemen kapanmaz;
                 davul kuyruklarının kesilmemesi için şart.
    - release:   5 … 2000 ms (kapanma).
    - sidechain: 20 Hz … 2 kHz yüksek geçiren — YALNIZCA algılayıcıya.
                 Bas sızıntısının (kick bleed) kapıyı açmasını engeller;
                 sesin kendisi filtrelenmez.
    - output:    −12 … +12 dB.

    **Histerezis 3 dB'dir (sabit).** Açma eşiği `threshold`, kapanma eşiği
    `threshold − 3 dB`: sinyal eşiğin tam üstünde gezinirken kapı
    "çırpınmaz" (chatter). Ayrı bir knob yapılmadı — doğru değeri bilen
    kullanıcı azdır, yanlış değer sesi mahveder.

    Algılama STEREO BAĞLIDIR (iki kanalın büyüğü): kanallar ayrı ayrı
    kapansaydı stereo görüntü kapı her çalıştığında kayardı.
*/
class GateModule final : public Module
{
public:
    enum ParamIndex { threshold = 0, range, attack, hold, release, sidechain, output };

    static constexpr float hysteresisDb = 3.0f;

    static const ModuleType& getStaticType();

    GateModule();
    ~GateModule() override = default;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

    /** Anlık kazanç azaltımı (dB, pozitif) — arayüz göstergesi. */
    float getGainReductionDb() const noexcept override { return gainReductionDb.load (std::memory_order_relaxed); }

private:
    double currentSampleRate = 44100.0;
    double cachedSampleRate = 0.0;
    float cachedThreshold = -9999.0f;
    float cachedRange = -9999.0f;
    float cachedAttack = -9999.0f;
    float cachedHold = -9999.0f;
    float cachedRelease = -9999.0f;
    float cachedSidechain = -9999.0f;
    float cachedOutput = -9999.0f;

    float openLevel = 0.0f;
    float closeLevel = 0.0f;
    float closedGain = 0.0f;
    float attackCoefficient = 0.0f;
    float releaseCoefficient = 0.0f;
    float envelopeCoefficient = 0.0f;
    double holdSamples = 0.0;
    bool filtering = false;
    phly::filter_dsp::Coefficients filterCoefficients {};

    // Algılayıcı: yan zincir yüksek geçiren (kanal başına) + zarf.
    std::array<phly::filter_dsp::Channel, 2> sidechainFilter;
    float envelope = 0.0f;

    bool gateOpen = false;
    double holdCountdown = 0.0;
    float currentGain = 0.0f;

    std::atomic<float> gainReductionDb { 0.0f };

    juce::SmoothedValue<float> outputSmoothed;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GateModule)
};
} // namespace phly::core
