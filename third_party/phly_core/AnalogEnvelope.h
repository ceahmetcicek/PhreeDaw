#pragma once

#include <cmath>

#include <juce_core/juce_core.h>

namespace phly::core
{
//==============================================================================
/**
    AnalogEnvelope — PhlySynth'in ADSR'ı (v0.5).

    Neden `juce::ADSR` değil?
      JUCE'nin zarfı DOĞRUSAL rampalar kullanır. Analog bir zarf ise bir
      kondansatörün dolup boşalmasıdır: ÜSTEL. Kulakta fark büyüktür —
      doğrusal decay "bir süre durup sonra düşüyor" gibi duyulur; üstel decay
      hemen karakterini verir, kuyruğu uzun ve doğal olur. Perküsif sesler
      doğrusal zarfla asla "tok" olmaz.

    Model (klasik analog ADSR):
      - Her kademe tek kutuplu bir RC süzgecidir: `v += (hedef - v) * (1 - a)`.
      - Kademe, HEDEFİ AŞAN bir noktaya doğru koşar ve eşiğe varınca durur;
        böylece kullanıcı "100 ms attack" dediğinde zarf gerçekten 100 ms'de
        tepeye ulaşır, sonsuza kadar yaklaşmaz.
      - Attack içbükey (hızlı başlar, yavaşlar), decay/release dışbükey
        (hızlı düşer, uzun kuyruk) — analog davranışın ta kendisi.

    API bilerek `juce::ADSR` ile aynı: çağıran kodda tip adından başka bir
    şey değişmez.
*/
class AnalogEnvelope
{
public:
    //==========================================================================
    struct Parameters
    {
        float attack  = 0.01f;  // saniye
        float decay   = 0.10f;  // saniye
        float sustain = 1.0f;   // 0..1
        float release = 0.10f;  // saniye
    };

    //==========================================================================
    void setSampleRate (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        recalculate();
    }

    void setParameters (const Parameters& newParameters) noexcept
    {
        parameters = newParameters;
        parameters.sustain = juce::jlimit (0.0f, 1.0f, parameters.sustain);
        recalculate();
    }

    const Parameters& getParameters() const noexcept { return parameters; }

    //==========================================================================
    void reset() noexcept
    {
        value = 0.0f;
        stage = Stage::idle;
    }

    void noteOn() noexcept
    {
        stage = Stage::attack;
    }

    void noteOff() noexcept
    {
        if (stage != Stage::idle)
            stage = Stage::release;
    }

    /** Nota hâlâ ses üretiyor mu? (release bitince false.) */
    bool isActive() const noexcept { return stage != Stage::idle; }

    //==========================================================================
    float getNextSample() noexcept
    {
        switch (stage)
        {
            case Stage::attack:
                value = attackBase + value * attackCoef;

                if (value >= 1.0f)
                {
                    value = 1.0f;
                    stage = Stage::decay;
                }
                break;

            case Stage::decay:
                value = decayBase + value * decayCoef;

                if (value <= parameters.sustain)
                {
                    value = parameters.sustain;
                    stage = Stage::sustain;
                }
                break;

            case Stage::sustain:
                value = parameters.sustain;
                break;

            case Stage::release:
                value = releaseBase + value * releaseCoef;

                if (value <= silenceThreshold)
                {
                    value = 0.0f;
                    stage = Stage::idle;
                }
                break;

            case Stage::idle:
            default:
                value = 0.0f;
                break;
        }

        return value;
    }

private:
    //==========================================================================
    enum class Stage { idle = 0, attack, decay, sustain, release };

    /** Kademe katsayısı: `samples` örnekte hedefe varacak tek kutuplu çarpan.
        `ratio` eğrinin ne kadar bükük olduğunu belirler — küçük oran daha
        üstel (dışbükey), büyük oran daha düz. */
    static float coefficientFor (float samples, float ratio) noexcept
    {
        if (samples <= 1.0f)
            return 0.0f; // anlık kademe

        return std::exp (-std::log ((1.0f + ratio) / ratio) / samples);
    }

    void recalculate() noexcept
    {
        const auto fs = static_cast<float> (sampleRate);

        const auto attackSamples  = juce::jmax (1.0f, parameters.attack  * fs);
        const auto decaySamples   = juce::jmax (1.0f, parameters.decay   * fs);
        const auto releaseSamples = juce::jmax (1.0f, parameters.release * fs);

        attackCoef = coefficientFor (attackSamples, attackRatio);
        attackBase = (1.0f + attackRatio) * (1.0f - attackCoef);

        decayCoef = coefficientFor (decaySamples, decayReleaseRatio);
        decayBase = (parameters.sustain - decayReleaseRatio) * (1.0f - decayCoef);

        releaseCoef = coefficientFor (releaseSamples, decayReleaseRatio);
        releaseBase = -decayReleaseRatio * (1.0f - releaseCoef);
    }

    //==========================================================================
    // Attack biraz düz (içbükey ama yumuşak), decay/release belirgin üstel:
    // analog zarfların ölçülen davranışı buna çok yakındır.
    static constexpr float attackRatio        = 0.3f;
    static constexpr float decayReleaseRatio  = 0.0002f;
    static constexpr float silenceThreshold   = 1.0e-5f;

    Parameters parameters;
    double sampleRate = 44100.0;

    Stage stage = Stage::idle;
    float value = 0.0f;

    float attackCoef = 0.0f, attackBase = 0.0f;
    float decayCoef = 0.0f, decayBase = 0.0f;
    float releaseCoef = 0.0f, releaseBase = 0.0f;
};
} // namespace phly::core
