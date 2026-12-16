#pragma once

#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyMultiband'ın çekirdeği: 3 bantlı mastering kompresörü.

    Bantlar (sabit Linkwitz-Riley 4. derece crossover, ADR 0086):
      low  < 200 Hz
      mid  200 Hz – 2 kHz
      high > 2 kHz

    Sinyal zinciri:
      1) Crossover ağacı: low = LP4(200), mid = HP4(200)·LP4(2k),
         high = HP4(200)·HP4(2k). Sıkıştırma yokken bantların toplamı
         büyüklükçe düzdür (fazı değişir; toplu gecikme yoktur).
      2) Her bantta ileri beslemeli (feed-forward) kompresör: kanallar bağlı
         tepe detektörü, 6 dB yumuşak diz, attack/release dB alanında.
      3) Bant makeup kazancı; ardından global kuru/ıslak mix.
      4) Bypass açıkken girişe hiç dokunulmaz: çıkış girişle bit-birebir.

    Parametreler (her bant için ayrı):
      threshold −60 … 0 dB, ratio 1:1 … 20:1, attack 0.1 … 100 ms,
      release 10 … 1000 ms, makeup 0 … +24 dB
    Global: mix 0 … 100 % (varsayılan 100), bypass (0/1).

    **Gecikme yoktur:** lookahead yok, crossover yalnız IIR faz kayması
    yaratır; toplu örnek gecikmesi bildirilmez, PDC'ye ek yük çıkmaz.

    RT sözleşmesi: process() tahsis etmez, kilitlemez, dosya okumaz; bant
    parametreleri atomik okunur ve 20 ms yumuşatılır. Denormal flush:
    ScopedNoDenormals + biquad durumlarının ve çıkışın sıfırlanması.

    Kazanç azaltımı göstergesi: `getGainReductionDb()` blok içindeki **en
    büyük bant** azaltımını verir; `getBandGainReductionDb(band)` tek bandı
    verir (test ve ileride bant göstergesi için). */
class MultibandModule final : public Module
{
public:
    /** Parametre indeksleri (ModuleType.params sırasıyla birebir). */
    enum ParamIndex
    {
        lowThreshold = 0, lowRatio, lowAttack, lowRelease, lowMakeup,
        midThreshold, midRatio, midAttack, midRelease, midMakeup,
        highThreshold, highRatio, highAttack, highRelease, highMakeup,
        mix, bypass
    };

    /** Bant indeksleri; crossover sabittir (ADR 0086). */
    enum Band { low = 0, mid, high, numBands };

    static constexpr float lowCrossoverHz  = 200.0f;
    static constexpr float highCrossoverHz = 2000.0f;

    /** Yumuşak diz genişliği (dB) — COMP ile aynı marka standardı. */
    static constexpr float kneeWidthDb = 6.0f;

    /** Modül tanımı — tek doğruluk kaynağı (APVTS düzeni + arayüz). */
    static const ModuleType& getStaticType();

    /** Statik kazanç eğrisi: giriş seviyesi (dB) -> kazanç değişimi (dB, <= 0).
        COMP ile aynı formül; test ve arayüz eğrisi için. */
    static float computeGainDb (float inputDb, float thresholdDb, float ratioValue) noexcept;

    MultibandModule();

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

    float getGainReductionDb() const noexcept override
    {
        return gainReductionDb_.load (std::memory_order_relaxed);
    }

    /** Tek bandın blok içindeki en büyük azaltımı (dB, pozitif; 0 = yok). */
    float getBandGainReductionDb (Band band) const noexcept;

private:
    /** İkinci derece Butterworth kesiti; iki kanal aynı katsayıları paylaşır.
        LR4 = iki kesitin serisi (Q = 1/sqrt(2)). */
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1[2] {}, z2[2] {};

        void setLowPass (double sampleRate, double frequency, double q) noexcept;
        void setHighPass (double sampleRate, double frequency, double q) noexcept;
        void reset() noexcept;

        inline float process (int channel, float input) noexcept
        {
            const auto ch = (size_t) channel;
            const auto output = b0 * input + z1[ch];
            const auto n1 = b1 * input - a1 * output + z2[ch];
            const auto n2 = b2 * input - a2 * output;
            z1[ch] = std::abs (n1) < 1.0e-25f ? 0.0f : n1;
            z2[ch] = std::abs (n2) < 1.0e-25f ? 0.0f : n2;
            return output;
        }
    };

    static constexpr int numBandParams = 5; // threshold/ratio/attack/release/makeup

    Biquad lowLp1_, lowLp2_;      // LR4 low  @ 200 Hz
    Biquad hpLow1_, hpLow2_;      // LR4 high @ 200 Hz (mid + high'a gider)
    Biquad midLp1_, midLp2_;      // LR4 low  @ 2 kHz (mid)
    Biquad highHp1_, highHp2_;    // LR4 high @ 2 kHz (high)

    juce::LinearSmoothedValue<float> thresholdSmoother_[numBands];
    juce::LinearSmoothedValue<float> ratioSmoother_[numBands];
    juce::LinearSmoothedValue<float> makeupSmoother_[numBands];
    juce::LinearSmoothedValue<float> mixSmoother_;

    float reductionDb_[numBands] {}; // yumuşatılmış azaltım (dB, pozitif)
    double currentSampleRate = 48000.0;

    float lastMakeupDb_[numBands] { -999.0f, -999.0f, -999.0f };
    float cachedMakeupGain_[numBands] { 1.0f, 1.0f, 1.0f };

    std::atomic<float> bandReductionDb_[numBands] {};
    std::atomic<float> gainReductionDb_ { 0.0f };
};
} // namespace phly::core
