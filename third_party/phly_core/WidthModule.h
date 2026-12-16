#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyWidth'in çekirdeği: mid/side stereo genişlik + mono + L/R swap.

    Sinyal zinciri (mid/side):
      mid  = (L + R) / 2
      side = (L - R) / 2 x width
      L'   = mid + side,  R' = mid - side

    - width: %0 (mono) ... %200 (geniş); %100 = değişmez
    - mono:  çıkışı mono'ya katlar (width'i 0'a sürer)
    - swap:  sol/sağ kanalları yer değiştirir (20 ms harman: tıksız geçiş)

    Tüm geçişler 20 ms yumuşatıcıdan geçer: tık oluşmaz. */
class WidthModule final : public Module
{
public:
    /** Parametre indeksleri (ModuleType.params sırasıyla birebir). */
    enum ParamIndex { width = 0, mono, swap };

    /** Modül tanımı — tek doğruluk kaynağı (APVTS düzeni + arayüz). */
    static const ModuleType& getStaticType();

    WidthModule();

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

private:
    // Genişlik çarpanı rampası (0..2): width + mono geçişlerini tıksız yapar.
    juce::LinearSmoothedValue<float> widthSmoother;

    // L/R swap harmanı (0..1): SWAP geçişini tıksız yapar.
    juce::LinearSmoothedValue<float> swapSmoother;

    float cachedTargetWidth = -9999.0f;
    float cachedTargetSwap = -9999.0f;
};
} // namespace phly::core
