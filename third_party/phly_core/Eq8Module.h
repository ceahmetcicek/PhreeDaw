#pragma once

#include <array>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyEqDsp.h"
#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyEQ8'in çekirdeği: 8 bant parametrik EQ (Pro-Q / EQ Eight tarzı).

    Her bant: açık/kapalı, tip (Low Cut / Low Shelf / Bell / Notch /
    High Shelf / High Cut), frekans (20 Hz – 20 kHz), kazanç (±18 dB; cut ve
    notch'ta kullanılmaz), Q (0.1 – 18), eğim (yalnızca cut: 12 / 24 /
    48 dB/oct, v0.2), stereo modu (Stereo / Mid / Side / Left / Right, v0.3).
    Ayrıca çıkış kazancı (±18 dB).

    Stereo modu: Mid/Side'da örnek başına M = (L+R)/2, S = (L−R)/2; yalnızca
    seçilen bileşen filtrelenir, L = M + S, R = M − S ile geri dönülür.
    Left/Right'ta yalnızca o kanal işlenir. Mono girişte Side bandı etkisizdir
    (Side bileşeni yoktur), diğer modlar mono kanalı işler.

    Bantlar seri uygulanır. Varsayılan dizilim EQ Eight'e benzer (low cut,
    low shelf, 4 çan, high shelf, high cut) ve HEPSİ KAPALI: plugin takılınca
    ses örnek-örnek değişmez.

    Tıksız geçişler:
      - Frekans / Q çarpımsal, kazanç doğrusal 20 ms yumuşatılır; yumuşatma
        sürerken katsayılar 16 örnekte bir güncellenir.
      - Açma/kapama: bant "ıslak" oranı 20 ms rampayla 0 ↔ 1 (kuru sinyalle
        harman). Tamamen kapalı bant hiç işlenmez (CPU + tam passthrough).
      - Tip ya da eğim değişimi: bant 20 ms'de sessizce kurusuna iner,
        değişir (filtre hafızası sıfırlanır), 20 ms'de geri gelir.

    Parametre sırası: bant başına { on, type, freq, gain, q } x 8, sonra
    output, sonra bant eğimleri x 8 (v0.2), en sonda bant stereo modları x 8
    (v0.3). Yeni parametreler hep SONA eklenir: eski indeksler ve kayıtlı
    projeler değişmez.
    Kimlikler: "b1on", "b1type", "b1freq", "b1gain", "b1q", …, "output",
    "b1slope" … "b8slope", "b1stereo" … "b8stereo". */
class Eq8Module final : public Module
{
public:
    static constexpr int numBands = 8;
    static constexpr int paramsPerBand = 5;

    /** Bant içindeki parametre konumu. */
    enum BandParam { bandOn = 0, bandType, bandFreq, bandGain, bandQ };

    /** Tip seçenekleri (Selector sırası). */
    enum Type { lowCut = 0, lowShelf, bell, notch, highShelf, highCut, numTypes };

    static constexpr int outputParam = numBands * paramsPerBand; // 40

    /** Eğim seçenekleri (Selector sırası): 12 / 24 / 48 dB/oct. */
    enum Slope { slope12 = 0, slope24, slope48, numSlopes };

    static int paramIndex (int band, BandParam which) noexcept { return band * paramsPerBand + which; }

    /** Bandın eğim parametresi (output'tan sonra; v0.2). */
    static int slopeParamIndex (int band) noexcept { return outputParam + 1 + band; }

    /** Stereo modları (Selector sırası). */
    enum StereoMode { stereo = 0, mid, side, left, right, numStereoModes };

    /** Bandın stereo modu parametresi (eğimlerden sonra; v0.3). */
    static int stereoParamIndex (int band) noexcept { return outputParam + 1 + numBands + band; }

    /** Tipte eğim anlamlı mı (yalnızca low/high cut)? */
    static bool typeUsesSlope (int type) noexcept { return type == lowCut || type == highCut; }

    /** Tip -> DSP şekli. */
    static phly::eq_dsp::Shape shapeFor (int type) noexcept;

    /** Tipte kazanç anlamlı mı (cut/notch'ta değil)? */
    static bool typeUsesGain (int type) noexcept;

    /** Modül tanımı — tek doğruluk kaynağı (APVTS düzeni + arayüz). */
    static const ModuleType& getStaticType();

    Eq8Module();

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

private:
    static constexpr int coefficientInterval = 16;

    struct Band
    {
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> frequency { 1000.0f };
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> q { 0.71f };
        juce::LinearSmoothedValue<float> gain { 0.0f };
        juce::LinearSmoothedValue<float> mix { 0.0f };  // 0 = kuru, 1 = tam ıslak

        int activeType = bell;
        int activeSlope = slope12;
        int activeStereo = stereo;
        phly::eq_dsp::Cascade cascade;
        std::array<phly::eq_dsp::CascadeState, 2> states {};
    };

    void updateCoefficients (Band& band) const;

    std::array<Band, numBands> bands;
    juce::LinearSmoothedValue<float> outputGainDb { 0.0f };
    double currentSampleRate = 44100.0;
    float lastOutDb = -999.0f;
    float cachedOutGain = 1.0f;
};
} // namespace phly::core
