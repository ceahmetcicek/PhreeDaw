#pragma once

#include <array>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyChorus'un çekirdeği: çok sesli koro / ensemble.

    Sinyal zinciri:
      kuru x -> 2…4 modülasyonlu gecikme sesi -> stereo yayılım
      -> kuru/ıslak harman -> çıkış kazancı

    - rate:   0.02 … 8 Hz (log). Her sesin LFO'su aynı hızda ama FAZI
              kaydırılmıştır (eşit aralıklı): sesler birbirini takip
              etmez, "kalabalık" duyulur.
    - depth:  0 … 100 % → gecikme sapması (en fazla ±5 ms). 0'da gecikme
              sabittir: modülasyon yok, yalnızca hafif renk.
    - voices: 2 / 3 / 4. Ses sayısı değişince kazançlar 20 ms yumuşatılır
              (tık yok); kapanan ses sıfıra iner, yenisi sıfırdan açılır.
    - spread: 0 … 100 % stereo yayılım. Sesler L↔R ekseninde simetrik
              dağıtılır; 0'da hepsi ortada (mono uyumlu).
    - mix:    0 … 100 %. **0'da sinyale hiç dokunulmaz** (marka ilkesi).
    - output: −12 … +12 dB.

    **Kesirli gecikme Hermite (4 nokta, 3. derece) ile okunur.** Doğrusal
    enterpolasyon modülasyonlu gecikmede duyulur bir tiz kaybı ve "zımpara"
    sesi üretir; Hermite bunu bastırır. Koro efektinin kalitesi doğrudan
    buna bağlıdır.

    Geri besleme YOKTUR: bu bir koro, flanger değil (flanger ayrı modül
    olacak). Böylece rezonans/tarak tepesi oluşmaz, ses yumuşak kalır.
*/
class ChorusModule final : public Module
{
public:
    enum ParamIndex { rate = 0, depth, voices, spread, mix, output };

    static constexpr int maxVoices = 4;

    static const ModuleType& getStaticType();

    ChorusModule();
    ~ChorusModule() override = default;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

private:
    /** Dairesel tampondan kesirli gecikmeyle okur (Hermite). */
    float readDelayed (int channel, float delaySamples) const noexcept;

    double currentSampleRate = 44100.0;

    std::array<std::vector<float>, 2> delayLines;
    int writeIndex = 0;
    int delayLength = 0;

    std::array<double, maxVoices> lfoPhase {};
    std::array<juce::SmoothedValue<float>, maxVoices> voiceGain;

    juce::SmoothedValue<float> rateSmoothed, depthSmoothed, spreadSmoothed;
    juce::SmoothedValue<float> mixSmoothed, outputSmoothed;

    float lastSpreadNow = -1.0f;
    std::array<float, maxVoices> voiceLeftGain {};
    std::array<float, maxVoices> voiceRightGain {};
    float lastOutDb = -999.0f;
    float cachedOutputGain = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChorusModule)
};
} // namespace phly::core
