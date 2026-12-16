#pragma once

#include <array>
#include <cmath>
#include <complex>

#include <juce_core/juce_core.h>

//==============================================================================
/**
    PhlyAudio EQ'larının DSP çekirdeği: TPT durum-değişken filtre (Andrew
    Simper / Cytomic, "Linear Trapezoidal Integrated SVF").

    Neden bu yapı?
      - Katsayılar örnek ya da alt blok başına güncellenebilir: knob
        çevrilirken "zipper" ve patlama olmaz (klasik biquad'ın aksine).
      - Çıkış = m0·giriş + m1·bant + m2·alçak karışımıdır; 0 dB'de m1 = m2 = 0
        ve m0 = 1 olur: sinyal ÖRNEK-ÖRNEK değişmeden geçer.

    Formüller (A = 10^(dB/40), g = tan(π·f/fs), k = 1/Q):
      - Çan (bell):     k = 1/(Q·A); m0 = 1;  m1 = k·(A² − 1); m2 = 0
      - Alçak raf:      g = g/√A;    m0 = 1;  m1 = k·(A − 1);  m2 = A² − 1
      - Yüksek raf:     g = g·√A;    m0 = A²; m1 = k·(1 − A)·A; m2 = 1 − A²
      - Low cut (HP):   m0 = 1;  m1 = −k; m2 = −1          (kademe başına 12 dB/oct)
      - High cut (LP):  m0 = 0;  m1 = 0;  m2 = 1           (kademe başına 12 dB/oct)
      - Notch:          m0 = 1;  m1 = −k; m2 = 0

    Tepki (arayüz eğrisi): trapez entegrasyon = bilineer dönüşüm; bu yüzden
    H(e^jω) = (m0·(s² + k·s + 1) + m1·s + m2) / (s² + k·s + 1),
    s = j·tan(π·f/fs) / g — dijital filtrenin TAM tepkisidir (yaklaşık değil).

    Bu başlık phly_core'dadır: PhlyEQ3, PhlyEQ8 ve PhlyNest aynı çekirdeği
    kullanır.
*/
namespace phly::eq_dsp
{
//==============================================================================
enum class Shape { lowShelf, bell, highShelf, lowCut, highCut, notch };

/** Tek kanalın filtre durumu. */
struct State
{
    float ic1eq = 0.0f;
    float ic2eq = 0.0f;
};

/** Bir andaki katsayılar (frekans, kazanç ve Q'dan üretilir). */
struct Coefficients
{
    float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f;
    float m0 = 1.0f, m1 = 0.0f, m2 = 0.0f;
    float g = 0.0f, k = 1.0f; // tepki hesabı için saklanır
};

inline Coefficients makeCoefficients (Shape shape, float frequencyHz, float gainDb, float q, double sampleRate)
{
    const auto nyquistSafe = juce::jlimit (10.0, sampleRate * 0.49, (double) frequencyHz);
    const auto A = std::pow (10.0f, gainDb / 40.0f);
    auto g = (float) std::tan (juce::MathConstants<double>::pi * nyquistSafe / sampleRate);
    auto k = 1.0f / juce::jmax (0.01f, q);

    Coefficients c;

    switch (shape)
    {
        case Shape::bell:
            k = 1.0f / (juce::jmax (0.01f, q) * A);
            c.m0 = 1.0f;
            c.m1 = k * (A * A - 1.0f);
            c.m2 = 0.0f;
            break;

        case Shape::lowShelf:
            g /= std::sqrt (A);
            c.m0 = 1.0f;
            c.m1 = k * (A - 1.0f);
            c.m2 = A * A - 1.0f;
            break;

        case Shape::highShelf:
            g *= std::sqrt (A);
            c.m0 = A * A;
            c.m1 = k * (1.0f - A) * A;
            c.m2 = 1.0f - A * A;
            break;

        case Shape::lowCut:
            c.m0 = 1.0f;
            c.m1 = -k;
            c.m2 = -1.0f;
            break;

        case Shape::highCut:
            c.m0 = 0.0f;
            c.m1 = 0.0f;
            c.m2 = 1.0f;
            break;

        case Shape::notch:
            c.m0 = 1.0f;
            c.m1 = -k;
            c.m2 = 0.0f;
            break;
    }

    c.g = g;
    c.k = k;
    c.a1 = 1.0f / (1.0f + g * (g + k));
    c.a2 = g * c.a1;
    c.a3 = g * c.a2;
    return c;
}

/** Tek örnek işler. */
inline float process (float input, State& state, const Coefficients& c) noexcept
{
    const auto v3 = input - state.ic2eq;
    const auto v1 = c.a1 * state.ic1eq + c.a2 * v3;               // bant geçiren
    const auto v2 = state.ic2eq + c.a2 * state.ic1eq + c.a3 * v3; // alçak geçiren

    state.ic1eq = 2.0f * v1 - state.ic1eq;
    state.ic2eq = 2.0f * v2 - state.ic2eq;

    return c.m0 * input + c.m1 * v1 + c.m2 * v2;
}

/** Dijital filtrenin f frekansındaki genliği (lineer; arayüz eğrisi). */
inline double magnitudeAt (const Coefficients& c, double frequencyHz, double sampleRate)
{
    const auto w = std::tan (juce::MathConstants<double>::pi
                             * juce::jlimit (1.0, sampleRate * 0.4999, frequencyHz) / sampleRate);
    const std::complex<double> s (0.0, w / juce::jmax (1.0e-9, (double) c.g));
    const auto denominator = s * s + (double) c.k * s + 1.0;
    const auto numerator = (double) c.m0 * denominator + (double) c.m1 * s + (double) c.m2;
    return std::abs (numerator / denominator);
}

//==============================================================================
/** Kademeli filtre: low/high cut için 12 / 24 / 48 dB/oct (1 / 2 / 4 SVF).

    Kademe Q'ları Butterworth dağılımıdır ve kullanıcı Q'suyla ölçeklenir
    (ölçek = Q / 0.7071): Q 0.71'de tam Butterworth (köşede −3 dB, düz geçiş
    bandı); Q artınca köşe rezonansı yükselir. Diğer şekiller tek kademedir. */
struct Cascade
{
    static constexpr int maxStages = 4;

    int numStages = 1;
    std::array<Coefficients, maxStages> stages;
};

using CascadeState = std::array<State, Cascade::maxStages>;

/** Eğim indeksi: 0 = 12, 1 = 24, 2 = 48 dB/oct. */
inline int stagesForSlope (int slopeIndex) noexcept
{
    return slopeIndex <= 0 ? 1 : (slopeIndex == 1 ? 2 : 4);
}

inline Cascade makeCascade (Shape shape, float frequencyHz, float gainDb, float q, double sampleRate, int slopeIndex)
{
    Cascade cascade;
    const bool isCut = shape == Shape::lowCut || shape == Shape::highCut;

    if (! isCut)
    {
        cascade.numStages = 1;
        cascade.stages[0] = makeCoefficients (shape, frequencyHz, gainDb, q, sampleRate);
        return cascade;
    }

    static constexpr float butterworth2[] { 0.70710678f };
    static constexpr float butterworth4[] { 0.54119610f, 1.30656296f };
    static constexpr float butterworth8[] { 0.50979558f, 0.60134489f, 0.89997622f, 2.56291545f };

    cascade.numStages = stagesForSlope (slopeIndex);
    const float* qs = cascade.numStages == 1 ? butterworth2 : (cascade.numStages == 2 ? butterworth4 : butterworth8);
    const auto scale = juce::jmax (0.01f, q) / 0.70710678f;

    for (int s = 0; s < cascade.numStages; ++s)
        cascade.stages[(size_t) s] = makeCoefficients (shape, frequencyHz, gainDb, qs[s] * scale, sampleRate);

    return cascade;
}

inline float process (float input, CascadeState& states, const Cascade& cascade) noexcept
{
    auto sample = input;

    for (int s = 0; s < cascade.numStages; ++s)
        sample = process (sample, states[(size_t) s], cascade.stages[(size_t) s]);

    return sample;
}

inline double magnitudeAt (const Cascade& cascade, double frequencyHz, double sampleRate)
{
    double magnitude = 1.0;

    for (int s = 0; s < cascade.numStages; ++s)
        magnitude *= magnitudeAt (cascade.stages[(size_t) s], frequencyHz, sampleRate);

    return magnitude;
}

/** Denormal koruması: çok küçük durumları sıfırla (blok sonunda). */
inline void snapToZero (State& state) noexcept
{
    if (std::abs (state.ic1eq) < 1.0e-15f) state.ic1eq = 0.0f;
    if (std::abs (state.ic2eq) < 1.0e-15f) state.ic2eq = 0.0f;
}
} // namespace phly::eq_dsp
