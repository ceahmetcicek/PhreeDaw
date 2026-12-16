#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyGain'in çekirdeği: hassas gain/trim + polarity invert + mute.

    Sinyal zinciri (hepsi çarpma!):
      gain x (invert ? -1 : +1) x (mute ? 0 : 1)

    Tüm geçişler tek bir 20 ms yumuşatıcıdan geçer: tık yok. */
class GainModule final : public Module
{
public:
    /** Gain aralığının tabanı: bu değer "-∞" (tam sessizlik) anlamına gelir. */
    static constexpr float minusInfinityDb = -100.0f;

    /** Parametre indeksleri (ModuleType.params sırasıyla birebir). */
    enum ParamIndex { gain = 0, invert, mute };

    /** Modül tanımı — tek doğruluk kaynağı (APVTS düzeni + arayüz). */
    static const ModuleType& getStaticType();

    GainModule();

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

private:
    juce::LinearSmoothedValue<float> gainSmoother;
};
} // namespace phly::core
