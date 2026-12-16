#pragma once

#include <array>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyEqDsp.h"
#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyDelay'in çekirdeği: stereo gecikme (ping-pong + geri besleme filtresi).

    Sinyal zinciri (kanal başına):
      kuru -> [gecikme hattı] -> geri besleme döngüsünde low cut + high cut
      -> ping-pong yönlendirme -> kuru/ıslak harman

    - time:     1 … 2000 ms (log; varsayılan 350 ms). Değişim "bant makarası"
                gibidir: okuma kafası hedefe doğru kayar, kısa bir ses perdesi
                kayması olur (dijital atlama ve tık yoktur).
    - feedback: 0 … 95 % (üstte kendini besleyen döngü patlamaz)
    - lowCut:   20 … 2000 Hz   — tekrarlardan bas temizler
    - highCut:  1 … 20 kHz     — tekrarlar her turda koyulaşır (bant hissi)
    - pingPong: kapalı/açık — açıkken tekrarlar sol ve sağ arasında sekerek
                gider (L'nin geri beslemesi R'ye, R'ninki L'ye)
    - mix:      0 … 100 % (varsayılan 30)

    Kuyruk: `getTailLengthSeconds` için 4 saniye önerilir (geri besleme 95%'te
    bile sönümlenir). Gecikme (latency) yoktur: kuru sinyal anında geçer.

    Tıksızlık: mix, geri besleme ve filtre frekansları 20 ms yumuşatılır;
    time ise okuma kafasının kaymasıyla sürekli değişir. Ping-pong geçişi
    20 ms harmanla yapılır. */
class DelayModule final : public Module
{
public:
    /** Parametre indeksleri — ModuleType.params sırasıyla BİREBİR aynı
        olmalı (kart ızgarası da bu sırayı kullanır). */
    enum ParamIndex { time = 0, feedback, mix, lowCut, highCut, pingPong };

    /** Gecikme hattı kapasitesi (saniye): en büyük time + yumuşatma payı. */
    static constexpr double maxDelaySeconds = 2.2;

    static const ModuleType& getStaticType();

    DelayModule();

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

private:
    float readDelayed (int channel, float delaySamples) const noexcept;

    std::array<std::vector<float>, 2> lines;
    int writeIndex = 0;
    int lineLength = 0;
    double currentSampleRate = 44100.0;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> delaySamples { 1000.0f };
    juce::LinearSmoothedValue<float> feedbackAmount, mixAmount, pingPongBlend;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> lowCutHz { 20.0f }, highCutHz { 20000.0f };

    // Geri besleme döngüsündeki filtreler (kanal başına).
    std::array<phly::eq_dsp::State, 2> lowCutState {}, highCutState {};
    phly::eq_dsp::Coefficients lowCutCoefficients, highCutCoefficients;
};
} // namespace phly::core
