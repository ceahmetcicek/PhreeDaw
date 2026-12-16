#pragma once

#include <array>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyPhaser'ın çekirdeği: modülasyonlu allpass zinciri (4 / 8 / 12 kademe).

    Sinyal zinciri (kanal başına):
      kuru x + geri besleme -> N kademeli allpass -> çentikler
      -> kuru/ıslak harman -> çıkış kazancı

    - rate:     0.02 … 8 Hz (log).
    - depth:    0 … 100 % → LFO'nun süpürme genişliği (±2 oktav).
    - centre:   100 Hz … 4 kHz (log). Süpürmenin merkezi; çentiklerin
                nerede gezineceğini belirler.
    - feedback: 0 … 95 %. Çentikleri keskinleştirir (rezonans). Geri
                besleme yolunda YUMUŞAK DOYUM vardır: %95'te bile
                patlamaz, sıkışır.
    - stages:   4 / 8 / 12 allpass kademesi → 2 / 4 / 6 çentik.
    - spread:   0 … 100 % → sağ kanalın LFO fazı 0…180° kaydırılır.
                0'da iki kanal birebir aynıdır (mono uyumlu).
    - mix:      0 … 100 %. **0'da sinyale hiç dokunulmaz.**
    - output:   −12 … +12 dB.

    Klasik faz efekti çentikleri ıslak + kuru TOPLAMINDAN doğar; bu yüzden
    mix %50 civarı en belirgin sestir (tam ıslakta allpass zinciri yalnızca
    fazı döndürür, genlik tepkisi düzdür — "hiçbir şey olmuyor" hissi).

    Kademe sayısı değişimi 20 ms'de harmanlanır (tık yok).
*/
class PhaserModule final : public Module
{
public:
    enum ParamIndex { rate = 0, depth, centre, feedback, stages, spread, mix, output };

    static constexpr int maxStages = 12;

    static const ModuleType& getStaticType();

    PhaserModule();
    ~PhaserModule() override = default;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

private:
    /** Tek birinci dereceden allpass: y = -a*x + x1 + a*y1. */
    struct Allpass
    {
        float x1 = 0.0f, y1 = 0.0f;

        float process (float x, float a) noexcept
        {
            const auto y = -a * x + x1 + a * y1;
            x1 = x;
            y1 = y;
            return y;
        }

        void clear() noexcept { x1 = 0.0f; y1 = 0.0f; }
    };

    double currentSampleRate = 44100.0;
    double lfoPhase = 0.0;

    std::array<std::array<Allpass, maxStages>, 2> allpass;
    std::array<float, 2> feedbackState { 0.0f, 0.0f };

    juce::SmoothedValue<float> rateSmoothed, depthSmoothed, centreSmoothed;
    juce::SmoothedValue<float> feedbackSmoothed, spreadSmoothed, mixSmoothed, outputSmoothed;
    juce::SmoothedValue<float> stagesSmoothed; // kademe sayısı: tıksız geçiş

    float lastOutDb = -999.0f;
    float cachedOutputGain = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PhaserModule)
};
} // namespace phly::core
