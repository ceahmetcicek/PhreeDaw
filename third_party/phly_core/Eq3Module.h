#pragma once

#include <array>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyEqDsp.h"
#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyEQ3'ün çekirdeği: basit 3 bant EQ (raf / çan / raf) — mono/stereo.

    Bantlar (sırayla uygulanır):
      - LOW : alçak raf,  30 … 500 Hz   (varsayılan 120 Hz), ±12 dB
      - MID : çan,       200 Hz … 8 kHz (varsayılan 1 kHz),  ±12 dB, Q 0.7
      - HIGH: yüksek raf, 2 … 16 kHz    (varsayılan 8 kHz),  ±12 dB

    Parametre sırası kart ızgarasını belirler (3 sütun): üst sıra kazançlar
    (LOW · MID · HIGH), alt sıra frekanslar.

    Tüm kazanç ve frekans geçişleri 20 ms yumuşatılır (frekanslar çarpımsal);
    yumuşatma sürerken katsayılar 16 örnekte bir güncellenir. Tüm kazançlar
    0 dB iken sinyal örnek-örnek değişmeden geçer. */
class Eq3Module final : public Module
{
public:
    /** Parametre indeksleri (ModuleType.params sırasıyla birebir). */
    enum ParamIndex { lowGain = 0, midGain, highGain, lowFreq, midFreq, highFreq };

    static constexpr float midQ   = 0.7f;      // geniş, müzikal çan
    static constexpr float shelfQ = 0.70710678f; // aşmasız raf (Butterworth)

    /** Modül tanımı — tek doğruluk kaynağı (APVTS düzeni + arayüz). */
    static const ModuleType& getStaticType();

    Eq3Module();

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

private:
    static constexpr int numBands = 3;
    static constexpr int coefficientInterval = 16; // yumuşatma sürerken

    void updateCoefficients();

    std::array<juce::LinearSmoothedValue<float>, numBands> gainSmoothers;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>, numBands> frequencySmoothers;

    std::array<float, numBands> cachedGain { -9999.0f, -9999.0f, -9999.0f };
    std::array<float, numBands> cachedFreq { -9999.0f, -9999.0f, -9999.0f };

    std::array<phly::eq_dsp::Coefficients, numBands> coefficients;
    std::array<std::array<phly::eq_dsp::State, numBands>, 2> states; // [kanal][bant]

    double currentSampleRate = 44100.0;
};
} // namespace phly::core
