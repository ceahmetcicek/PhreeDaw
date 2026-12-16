#pragma once

#include <array>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyEqDsp.h"
#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyVerb'in çekirdeği: algoritmik reverb (8 hatlı geri beslemeli gecikme
    ağı — FDN, Hadamard matrisi).

    Sinyal zinciri:
      kuru -> pre-delay -> 4 kademe difüzör (allpass) -> 8 hatlı FDN
      (hat başına: gecikme -> damping (low pass) -> low cut) -> stereo
      çıkış (hatların çift/tek toplamı) -> kuru/ıslak harman

    - size:      0 … 100 %  — oda büyüklüğü (hat gecikmeleri 0.5x … 1.6x)
    - decay:     0.2 … 20 s — RT60; hat kazancı g = 10^(-3·T/RT60)
    - preDelay:  0 … 250 ms
    - damping:   0 … 100 %  — kuyrukta yükseklerin sönümü (20 kHz … 1.2 kHz)
    - lowCut:    20 … 500 Hz — kuyruktan bas temizler
    - width:     0 … 100 %  — stereo genişlik (0 = mono kuyruk)
    - mix:       0 … 100 %  (varsayılan 25)

    Hadamard geri besleme matrisi kayıpsızdır (ortogonal): kuyruk yalnızca
    hat kazancı ve filtrelerle söner, "metalik" rezonans yapmaz. Hat
    uzunlukları asal sayılardır: tekrar eden desen (flutter) oluşmaz.

    Kuyruk: `getTailLengthSeconds` için decay + pre-delay önerilir. Gecikme
    (latency) yoktur: kuru sinyal anında geçer.

    Tıksızlık: tüm parametreler 20 ms yumuşatılır; size değişimi hat okuma
    kafalarını kaydırır (dijital atlama yok). */
class ReverbModule final : public Module
{
public:
    enum ParamIndex { size = 0, decay, preDelay, damping, lowCut, width, mix };

    static constexpr int numLines = 8;
    static constexpr int numDiffusers = 4;
    static constexpr double maxPreDelaySeconds = 0.25;

    static const ModuleType& getStaticType();

    ReverbModule();

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

private:
    struct DelayLine
    {
        std::vector<float> buffer;
        int writeIndex = 0;
        int length = 0;

        void setLength (int samples);
        void clear();
        float read (float delaySamples) const noexcept;
        void write (float value) noexcept;
    };

    /** Difüzör: sabit gecikmeli allpass (yankıları yayar). */
    struct Diffuser
    {
        DelayLine line;
        float coefficient = 0.7f;

        float process (float input) noexcept;
    };

    void updateLineTargets();

    std::array<DelayLine, numLines> lines;
    std::array<float, numLines> baseDelaySamples {};
    std::array<float, numLines> lineGain {};
    std::array<float, numLines> dampingState {};

    // The low cut's state of every line (phly::eq_dsp::State), one array per
    // field: process() filters four lines per SSE register.
    std::array<float, numLines> lowCutIc1 {};
    std::array<float, numLines> lowCutIc2 {};
    phly::eq_dsp::Coefficients lowCutCoefficients;

    std::array<std::array<Diffuser, numDiffusers>, 2> diffusers;
    std::array<DelayLine, 2> preDelayLines;

    juce::LinearSmoothedValue<float> sizeAmount, mixAmount, widthAmount, preDelaySamples;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> decaySeconds { 2.0f }, dampingHz { 20000.0f }, lowCutHz { 20.0f };

    float dampingCoefficient = 1.0f;
    double currentSampleRate = 44100.0;

    float lastSize = -1.0f;
    float lastRt60 = -1.0f;
    float lastDampingHz = -1.0f;
    float lastLowCutHz = -1.0f;
};
} // namespace phly::core
