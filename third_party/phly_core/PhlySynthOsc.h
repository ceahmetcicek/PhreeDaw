#pragma once

#include <cmath>

#include <juce_core/juce_core.h>

//==============================================================================
/**
    PhlySynth'in osilatör çekirdeği: polyBLEP ile aliasing'i bastırılmış
    sanal analog dalga üreteci.

    Neden polyBLEP?
      - Klasik "naive" testere/kare dalgalar yüksek notalarda belirgin
        aliasing üretir (metalik cızırtı). polyBLEP, süreksizlik noktalarının
        çevresine küçük bir düzeltme ekler; ses temiz kalır, maliyet düşüktür.
      - Sinüs ve üçgen dalgaların harmonikleri hızla düştüğü için düzeltme
        gerekmez (üçgen naive üretilir).

    Dalga geçişi (ör. testere -> kare) 10 ms crossfade ile yapılır: tık yok.
    Aynı faz üzerinden iki dalga birlikte hesaplanır; geçiş boyunca ses
    süreklidir.
*/
namespace phly::synth_dsp
{
//==============================================================================
/** Dalga biçimi — sıra, parametre seçenekleriyle birebir aynıdır. */
enum class Waveform : int
{
    sine = 0,
    triangle,
    saw,
    pulse
};

/** Tek örnekteki süreksizliği yumuşatan polyBLEP düzeltmesi. */
forcedinline float polyBlep (float t, float dt) noexcept
{
    if (dt <= 0.0f)
        return 0.0f;

    // Süreksizlikten hemen SONRA (t < dt): ikinci derece eğri.
    if (t < dt)
    {
        t /= dt;
        return t + t - t * t - 1.0f;
    }

    // Süreksizlikten hemen ÖNCE (t > 1 - dt).
    if (t > 1.0f - dt)
    {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }

    return 0.0f;
}

//==============================================================================
/** Tek ses için polyBLEP osilatör (faz sürekliliği korunur). */
class PolyBlepOscillator
{
public:
    /** Dalga geçiş crossfade süresi (marka standardı: tık yok). */
    static constexpr float crossfadeSeconds = 0.01f;

    void setSampleRate (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        requestedFrequency = -1.0; // the increment depends on the rate

        if (crossfade > 0.0f)
            crossfadeStep = 1.0f / (crossfadeSeconds * static_cast<float> (sampleRate));
    }

    /** Fazı başlatır (0…1) ve süren crossfade'i iptal eder. */
    void reset (double startPhase = 0.0) noexcept
    {
        phase = startPhase - std::floor (startPhase);
        crossfade = 0.0f;
        wrapped = false;
    }

    /** Fazı dışarıdan sıfırlar (hard sync). */
    void setPhase (double newPhase) noexcept
    {
        phase = newPhase - std::floor (newPhase);
        wrapped = false;
    }

    double getPhase() const noexcept { return phase; }

    /** Son getNextSample() çağrısında faz 1.0'ı aştı mı? (hard sync için) */
    bool hasWrapped() const noexcept { return wrapped; }

    void setFrequency (double newFrequencyHz) noexcept
    {
        // Compared with the last request, not with `frequency`: that one starts
        // at 440 with no increment yet, and holds the clamped value.
        if (newFrequencyHz == requestedFrequency)
            return;

        requestedFrequency = newFrequencyHz;

        const auto maxFrequency = 0.45 * sampleRate;
        frequency = juce::jlimit (0.01, maxFrequency, newFrequencyHz);
        increment = frequency / sampleRate;
    }

    void setWaveform (Waveform newWaveform) noexcept
    {
        if (newWaveform == waveform)
            return;

        previousWaveform = waveform;
        waveform = newWaveform;
        crossfade = 1.0f;
        crossfadeStep = 1.0f / (crossfadeSeconds * static_cast<float> (sampleRate));
    }

    /** Darbe genişliği (yalnızca pulse dalgasında); 5…95 %. */
    void setPulseWidth (float newWidth01) noexcept
    {
        if (newWidth01 == pulseWidth)
            return;

        pulseWidth = juce::jlimit (0.05f, 0.95f, newWidth01);
    }

    /** Advances exactly as getNextSample() does without computing the
        wave: for an oscillator whose output is multiplied by a level of 0.
        Phase, the wrap flag (hard sync) and a running crossfade move on, so
        the oscillator is in the same state when its level comes back. */
    void skipSample() noexcept
    {
        if (crossfade > 0.0f)
            crossfade = juce::jmax (0.0f, crossfade - crossfadeStep);

        wrapped = false;
        phase += increment;

        if (phase >= 1.0)
        {
            phase -= 1.0;
            wrapped = true;
        }
    }

    forcedinline float getNextSample() noexcept
    {
        const auto t  = static_cast<float> (phase);
        const auto dt = static_cast<float> (increment);

        auto value = shape (waveform, t, dt);

        if (crossfade > 0.0f)
        {
            const auto old = shape (previousWaveform, t, dt);
            value = old + (value - old) * (1.0f - crossfade);
            crossfade = juce::jmax (0.0f, crossfade - crossfadeStep);
        }

        wrapped = false;
        phase += increment;

        // Faz her zaman [0, 1) aralığında kalır (increment < 0.5).
        if (phase >= 1.0)
        {
            phase -= 1.0;
            wrapped = true;
        }

        return value;
    }

private:
    //==========================================================================
    /** Dalga biçimini verilen fazda üretir (faz ilerletmez). */
    forcedinline float shape (Waveform w, float t, float dt) const noexcept
    {
        switch (w)
        {
            case Waveform::sine:
                return std::sin (juce::MathConstants<float>::twoPi * t);

            case Waveform::triangle:
                // -1 (t=0) -> +1 (t=0.5) -> -1 (t=1); harmonikler hızla düşer.
                return 1.0f - 4.0f * std::abs (t - 0.5f);

            case Waveform::pulse:
            {
                auto v = t < pulseWidth ? 1.0f : -1.0f;
                v += polyBlep (t, dt); // yükselen kenar (faz sıfırı)

                auto fallingEdge = t - pulseWidth;
                if (fallingEdge < 0.0f)
                    fallingEdge += 1.0f;

                v -= polyBlep (fallingEdge, dt); // düşen kenar
                return v;
            }

            case Waveform::saw:
            default:
                return 2.0f * t - 1.0f - polyBlep (t, dt);
        }
    }

    //==========================================================================
    double phase = 0.0;
    double increment = 0.0;
    double frequency = 440.0;
    double requestedFrequency = -1.0;
    double sampleRate = 44100.0;

    Waveform waveform = Waveform::saw;
    Waveform previousWaveform = Waveform::saw;
    float pulseWidth = 0.5f;

    float crossfade = 0.0f;     // 1 = eski dalga, 0 = yeni dalga
    float crossfadeStep = 0.0f;
    bool wrapped = false;
};
} // namespace phly::synth_dsp
