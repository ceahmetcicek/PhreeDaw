#pragma once

#include <array>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyFlanger'ın çekirdeği: kısa modülasyonlu gecikme + geri besleme.

    Koro ile farkı NEDİR? Koro uzun gecikme (≈14 ms) ve geri beslemesiz
    çalışır; sonuç "kalabalık" bir sestir. Flanger ÇOK KISA gecikme
    (0.3…10 ms) ve geri besleme kullanır: kuru sinyalle toplanınca
    harmonik dizilimli tarak (comb) çentikleri oluşur — o klasik "jet"
    süpürmesi buradan gelir.

    - rate:     0.02 … 8 Hz (log).
    - depth:    0 … 100 % → gecikme sapması (taban gecikmenin %90'ına
                kadar; hiçbir zaman 0'a inmez).
    - delay:    0.3 … 10 ms taban gecikme. Çentiklerin aralığını belirler.
    - feedback: −95 … +95 % (ÇİFT YÖNLÜ). Artı değer tepe, eksi değer
                çukur vurgular: eksi geri besleme "içi boş" (hollow)
                karakter verir — klasik flanger'ın polarite anahtarı.
                Geri besleme yolunda yumuşak doyum vardır.
    - spread:   0 … 100 % → sağ kanalın LFO fazı 0…180° kaydırılır.
    - mix:      0 … 100 % (varsayılan %50: tarak çentikleri kuru + ıslak
                toplamından doğar). **0'da sinyale hiç dokunulmaz.**
    - output:   −12 … +12 dB.

    Kesirli gecikme ortak Hermite okuyucusundan gelir (bkz.
    FractionalDelay.h): kayan gecikmede tiz kaybı ve zımpara sesi olmaz.
*/
class FlangerModule final : public Module
{
public:
    enum ParamIndex { rate = 0, depth, delay, feedback, spread, mix, output };

    static const ModuleType& getStaticType();

    FlangerModule();
    ~FlangerModule() override = default;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;
    bool atRest() const noexcept override;
    void skipSilence (int numChannels, int numSamples) noexcept override;

private:
    double currentSampleRate = 44100.0;
    double lfoPhase = 0.0;

    std::array<std::vector<float>, 2> delayLines;
    std::array<float, 2> feedbackState { 0.0f, 0.0f };
    int writeIndex = 0;

    juce::SmoothedValue<float> rateSmoothed, depthSmoothed, delaySmoothed;
    juce::SmoothedValue<float> feedbackSmoothed, spreadSmoothed, mixSmoothed, outputSmoothed;

    float lastOutDb = -999.0f;
    float cachedOutputGain = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FlangerModule)
};
} // namespace phly::core
