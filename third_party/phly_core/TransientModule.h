#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyTransient'in çekirdeği: attack / sustain şekillendirici.

    Sinyal zinciri:
      algılayıcı (stereo bağlı) -> hızlı + yavaş zarf
      -> attack / sustain kazancı -> hassasiyet kapısı -> çıkış

    - attack:    -100 .. +100 %. Pozitif transientleri (vuruş başlarını)
                 güçlendirir, negatif yumuşatır. Tam ölçek ±12 dB.
    - sustain:   -100 .. +100 %. Kuyrukları / gövdeyi güçlendirir veya
                 kısar. Tam ölçek ±12 dB.
    - sensitivity: -80 .. 0 dB. Bunun altındaki sinyallerde modül nötr
                 kalır (gürültüyü şekillendirmez).
    - output:    -12 .. +12 dB.

    Varsayılan attack/sustain 0: modül sinyale dokunmaz (marka ilkesi).
    Kazanç değişimi örnek başına uygulanır; ayrı bir rampa gerekmez çünkü
    zarf zaten süreklidir. */
class TransientModule final : public Module
{
public:
    enum ParamIndex { attack = 0, sustain, sensitivity, output };

    static const ModuleType& getStaticType();

    TransientModule();
    ~TransientModule() override = default;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

private:
    void updateCoefficients();

    double currentSampleRate = 44100.0;
    double cachedSampleRate = 0.0;

    float fastEnvelope = 0.0f;
    float slowEnvelope = 0.0f;
    float activeAmount = 1.0f;

    float fastRelease = 0.0f;
    float fastReleaseInv = 1.0f;
    float slowAttack = 0.0f;
    float slowAttackInv = 1.0f;
    float slowRelease = 0.0f;
    float slowReleaseInv = 1.0f;
    float activeCoeff = 0.0f;
    float activeCoeffInv = 1.0f;

    float cachedOutputParam = -9999.0f;

    juce::SmoothedValue<float> outputSmoothed;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TransientModule)
};
} // namespace phly::core
