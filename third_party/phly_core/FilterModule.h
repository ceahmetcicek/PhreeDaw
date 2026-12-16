#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyFilterDsp.h"
#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyFilter'ın çekirdeği: TPT durum-değişken filtre (12 dB/oct) — mono/stereo.

    - cutoff:    20 Hz ... 20 kHz (log ölçek); varsayılan 20 kHz = tam açık
    - resonance: %0 ... %100; Q 0.707 (Butterworth) ... 10 (üstel harita)
    - mode:      LP / HP — geçiş, LP ve HP çıkışları harmanlanarak yapılır

    Tüm geçişler (cutoff, resonance, mod) 20 ms yumuşatıcıdan geçer: tık yok. */
class FilterModule final : public Module
{
public:
    /** Parametre indeksleri (ModuleType.params sırasıyla birebir). */
    enum ParamIndex { cutoff = 0, resonance, mode };

    /** Modül tanımı — tek doğruluk kaynağı (APVTS düzeni + arayüz). */
    static const ModuleType& getStaticType();

    FilterModule();

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

private:
    // 20 ms yumuşatıcılar: cutoff (Hz), sönümleme k, mod harmanı (0 = LP, 1 = HP).
    juce::LinearSmoothedValue<float> cutoffSmoother;
    juce::LinearSmoothedValue<float> kSmoother;
    juce::LinearSmoothedValue<float> modeSmoother;

    float cachedCutoff = -9999.0f;
    float cachedResonance = -9999.0f;
    float cachedMode = -9999.0f;

    // Kanal filtre durumları (stereo: [0] sol, [1] sağ; mono: [0]).
    phly::filter_dsp::Channel channelState[2];

    double currentSampleRate = 44100.0;
};
} // namespace phly::core
