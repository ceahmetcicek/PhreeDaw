#pragma once

#include <array>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyFilterDsp.h"
#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyCrush'ın çekirdeği: bit derinliği + örnekleme hızı düşürme (lo-fi).

    Sinyal zinciri:
      kuru x -> drive kazancı -> örnek tut (rate) -> nicemleme (bits)
      -> ton (alçak geçiren) -> kuru/ıslak harman -> çıkış kazancı

    - drive:  0 … 24 dB. Nicemlemeden ÖNCE: sinyali daha az basamağa
              iter, yani "crush" miktarını çalış tarzına bağlar.
    - bits:   1 … 16 (kesirli). Basamak sayısı `2^bits`; kesirli değerler
              süpürmeyi pürüzsüz yapar (tam sayı kademeler zıplardı).
    - rate:   100 Hz … örnekleme hızı (log). Klasik örnek-tut: aradaki
              örnekler son tutulan değeri tekrar eder — aliasing bu
              efektin KARAKTERİDİR, bastırılmaz.
    - tone:   200 Hz … 20 kHz alçak geçiren (24 dB/okt), yalnızca ıslak
              sinyale. Lo-fi'nin sert tizini dizginlemek için; 20 kHz'de
              etkisizdir.
    - mix:    0 … 100 % paralel harman.
    - output: −12 … +12 dB.

    **Şeffaflık garantisi:** bits ≥ 15.9 ve rate ≥ örnekleme hızının
    %99'u iken nicemleme ve tutma tamamen atlanır — modül sinyale
    dokunmaz (tonun kapalı olduğu varsayılır). PhlyDrive'daki "0'da
    şeffaf" ilkesinin aynısı: efekti açmadıkça ses değişmez.

    Örnek-tut fazı KANALLAR ARASI ORTAKTIR: stereo görüntü kaymaz.
    Tüm sürekli parametreler 20 ms yumuşatılır (tık yok).
*/
class CrushModule final : public Module
{
public:
    enum ParamIndex { drive = 0, bits, rate, tone, mix, output };

    static const ModuleType& getStaticType();

    /** Tek örneği verilen basamak sayısına nicemler (simetrik, DC eklemez). */
    static float quantise (float x, float levels) noexcept;

    CrushModule();
    ~CrushModule() override = default;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

private:
    double currentSampleRate = 44100.0;

    juce::SmoothedValue<float> driveSmoothed, bitsSmoothed, rateSmoothed;
    juce::SmoothedValue<float> toneSmoothed, mixSmoothed, outputSmoothed;

    // Örnek-tut durumu: faz ortak, tutulan değer kanal başına.
    double holdPhase = 1.0; // 1.0: ilk örnekte hemen yakala
    std::array<float, 2> heldSample { 0.0f, 0.0f };

    // Ton: iki kademeli TPT alçak geçiren (24 dB/okt), kanal başına.
    std::array<phly::filter_dsp::Channel, 2> toneStage1, toneStage2;

    float lastDriveDb = -999.0f;
    float cachedDriveGain = 1.0f;
    float lastOutDb = -999.0f;
    float cachedOutputGain = 1.0f;
    float lastBitsNow = -999.0f;
    float cachedLevels = 1.0f;
    float cachedStep = 1.0f;
    float lastToneNow = -999.0f;
    phly::filter_dsp::Coefficients cachedToneCoeffs {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrushModule)
};
} // namespace phly::core
