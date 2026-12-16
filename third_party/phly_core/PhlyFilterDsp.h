#pragma once

#include <cmath>

#include <juce_core/juce_core.h>

//==============================================================================
/**
    PhlyFilter'ın DSP çekirdeği: TPT durum-değişken filtre (Zavalishin topolojisi).

    Neden bu topoloji?
      - Yüksek rezonansta (k -> 0) bile kararlıdır; klasik "doğrudan biçim"
        filtrelerdeki patlama/ıslık riski yoktur.
      - LP ve HP çıkışları aynı geçişte birlikte üretilir; mod geçişi bu iki uç
        arasında harmanlanarak (bkz. FilterModule) tıksız yapılabilir.
      - Katsayılar örnek başına güncellenebilir: cutoff süpürmeleri pürüzsüz.

    Bu başlık phly_core'dadır: hem tek başına PhlyFilter hem PhlyNest aynı
    çekirdeği kullanır (Aşama 7a).
*/
namespace phly::filter_dsp
{
//==============================================================================
/** Tek kanalın filtre durumu (tüm gecikmeli terimler). */
struct Channel
{
    float ic1eq = 0.0f;
    float ic2eq = 0.0f;
};

/** Bir andaki katsayı kümesi (cutoff + sönümlemeden üretilir). */
struct Coefficients
{
    float g  = 0.0f;
    float k  = 1.41421356f; // sönümleme katsayısı: k = 1 / Q
    float a1 = 0.0f;
    float a2 = 0.0f;
    float a3 = 0.0f;
};

/** Bir örneğin dört standart SVF çıkışı. */
struct Response
{
    float lp = 0.0f;
    float hp = 0.0f;
    float bp = 0.0f;
    float notch = 0.0f;
};

//==============================================================================
/** Rezonans oranını (0..1) sönümleme katsayısına çevirir.

    Q aralığı: 0.7071 (Butterworth — düz geçiş bandı) ... 10 (güçlü ama güvenli
    tepe; odaklı mixing aracı ilkesi — ıslık gibi patlamaz). Harita üstel:
    knob'un her bölgesi benzer "hissedilir" değişim verir. */
inline float resonanceToK (float resonance01)
{
    constexpr float minQ = 0.7071f;
    constexpr float maxQ = 10.0f;

    const auto q = minQ * std::pow (maxQ / minQ, juce::jlimit (0.0f, 1.0f, resonance01));
    return 1.0f / q;
}

/** Katsayıları üretir.

    cutoffHz, örnekleme frekansına göre sınırlanır (0.45 x fs): Nyquist
    yakınında tan() sonsuza kaçmasın, düşük örnekleme oranlarında da kararlı
    kalınsın. */
inline Coefficients makeCoefficients (float cutoffHz, float k, double sampleRate)
{
    const auto fs = static_cast<float> (sampleRate);
    const auto fc = juce::jlimit (20.0f, 0.45f * fs, cutoffHz);

    const auto g  = std::tan (juce::MathConstants<float>::pi * fc / fs);
    const auto a1 = 1.0f / (1.0f + g * (g + k));
    const auto a2 = g * a1;
    const auto a3 = g * a2;

    return { g, k, a1, a2, a3 };
}

/** Tek örneği işler; hem LP hem HP çıkışını birlikte döndürür. */
inline Response process (float x, Channel& state, const Coefficients& c)
{
    const auto v3 = x - state.ic2eq;
    const auto v1 = c.a1 * state.ic1eq + c.a2 * v3;
    const auto v2 = state.ic2eq + c.a2 * state.ic1eq + c.a3 * v3;

    state.ic1eq = 2.0f * v1 - state.ic1eq;
    state.ic2eq = 2.0f * v2 - state.ic2eq;

    // v1 = band-pass, v2 = low-pass; high-pass ve notch aynı durumdan
    // türetilir. Notch = low + high (fazları doğru olduğu için).
    const auto high = x - c.k * v1 - v2;
    return { v2, high, v1, v2 + high };
}
} // namespace phly::filter_dsp
