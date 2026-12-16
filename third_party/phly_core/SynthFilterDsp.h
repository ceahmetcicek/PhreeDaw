#pragma once

#include <cmath>

#include <xmmintrin.h>   // SSE: part of the x64 baseline, no CPU check needed

#include <juce_core/juce_core.h>

#include "PhlyFilterDsp.h"

//==============================================================================
/**
    PhlySynth'in analog karakterli filtresi (v0.5).

    Neden ayrı bir başlık?
      `phly::filter_dsp` bir MİKSAJ aracının filtresidir: tam doğrusal, şeffaf,
      ölçülebilir. PhlyFilter ve PhlyNest bunu kullanır ve böyle kalmalıdır.
      Enstrüman filtresi ise başka bir iş yapar: ANALOG DEVRE gibi davranmalı —
      rezonans tepesi kendi kendini sınırlamalı, yüksek seviyede sıkışmalı,
      sürüldükçe karakter kazanmalıdır. Bu yüzden synth kendi filtresini
      kullanır; miksaj modülleri etkilenmez.

    Fark tek bir yerde: rezonans yolu (bant-geçiren durum değişkeni) yumuşak
    doyuma girer.

      - Küçük sinyalde doyum eğrisi neredeyse DOĞRUSALDIR: sessiz çalarken
        filtre eskisi gibi temiz ve ölçülebilir kalır.
      - Durum büyüdükçe (yüksek rezonans, yüksek giriş, drive) eğri bükülür:
        rezonans tepesi patlamak yerine sıkışır, "squelch" hissi çıkar.
      - Doyum ÇİFT YÖNLÜ ve monotondur: katlanma (foldover) yok, kararlılık
        TPT topolojisinden gelir — yüksek rezonansta bile ıslık/patlama yok.

    `nonlinearity = 0` verildiğinde çıkış, doğrusal filtreyle ÖRNEK-ÖRNEK
    aynıdır (regresyon testi bunu doğrular).
*/
namespace phly::core::synth_filter
{
//==============================================================================
/** Tek kanalın durumu (doğrusal çekirdekle aynı alanlar). */
struct Channel
{
    float ic1eq = 0.0f;
    float ic2eq = 0.0f;

    void clear() noexcept { ic1eq = 0.0f; ic2eq = 0.0f; }
};

using Coefficients = phly::filter_dsp::Coefficients;
using Response     = phly::filter_dsp::Response;

//==============================================================================
/** Yumuşak doyum: tanh'ın Padé yaklaşımı (ses iş parçacığı için ucuz).

    |x| <= 3 aralığında tanh'a çok yakındır ve tam 1.0'da doyar; giriş bu
    aralığa kırpılır, böylece eğri her zaman monoton kalır (katlanma yok). */
forcedinline float softSaturate (float x) noexcept
{
    const auto c = juce::jlimit (-3.0f, 3.0f, x);
    return c * (27.0f + c * c) / (27.0f + 9.0f * c * c);
}

//==============================================================================
/** Tek örnek; `nonlinearity` 0 (tamamen doğrusal) … 1 (tam analog karakter). */
forcedinline Response process (float x, Channel& state, const Coefficients& c,
                         float nonlinearity) noexcept
{
    const auto v3 = x - state.ic2eq;
    const auto v1 = c.a1 * state.ic1eq + c.a2 * v3;
    const auto v2 = state.ic2eq + c.a2 * state.ic1eq + c.a3 * v3;

    const auto next1 = 2.0f * v1 - state.ic1eq;

    // Rezonans yolu doyar: tepe kendi kendini sınırlar (analog davranış).
    state.ic1eq = next1 + (softSaturate (next1) - next1) * nonlinearity;
    state.ic2eq = 2.0f * v2 - state.ic2eq;

    const auto high = x - c.k * v1 - v2;
    return { v2, high, v1, v2 + high };
}

//==============================================================================
// Four filters at once.
//
// A voice runs nine of these filters per unison layer and sample, and the
// state update of each one waits on a division. Run one after the other they
// are most of what a held note costs. Filters that do not feed each other can
// share an SSE register instead: one lane per filter.
//
// Every lane does the arithmetic of process() above, operation for operation
// and in the same order (IEEE add, sub, mul, div, min and max give the same
// bits packed or scalar), so a lane's output and state are bit for bit those
// of the scalar filter. The regression test and the preset hashes hold that.

/** State of four independent filters, one per lane. */
struct Channel4
{
    float ic1eq[4] {};
    float ic2eq[4] {};
};

/** Coefficients of four filters; lanes may differ (filter A next to filter B). */
struct Coefficients4
{
    __m128 k, a1, a2, a3;
};

/** The four outputs of four filters. */
struct Response4
{
    __m128 lp, hp, bp, notch;
};

/** softSaturate() per lane. The operand order of min/max matters: it is the
    one that hands a NaN through exactly as juce::jlimit does. */
forcedinline __m128 softSaturate4 (__m128 x) noexcept
{
    const auto twentySeven = _mm_set1_ps (27.0f);
    const auto c  = _mm_max_ps (_mm_set1_ps (-3.0f), _mm_min_ps (_mm_set1_ps (3.0f), x));
    const auto cc = _mm_mul_ps (c, c);

    // 9 * c * c is (9 * c) * c in the scalar code, not 9 * (c * c).
    const auto nineCc = _mm_mul_ps (_mm_mul_ps (_mm_set1_ps (9.0f), c), c);

    return _mm_div_ps (_mm_mul_ps (c, _mm_add_ps (twentySeven, cc)),
                       _mm_add_ps (twentySeven, nineCc));
}

/** One sample through four filters; see process(). */
forcedinline Response4 process4 (__m128 x, Channel4& state, const Coefficients4& c,
                                 __m128 nonlinearity) noexcept
{
    const auto ic1 = _mm_loadu_ps (state.ic1eq);
    const auto ic2 = _mm_loadu_ps (state.ic2eq);
    const auto two = _mm_set1_ps (2.0f);

    const auto v3 = _mm_sub_ps (x, ic2);
    const auto v1 = _mm_add_ps (_mm_mul_ps (c.a1, ic1), _mm_mul_ps (c.a2, v3));
    const auto v2 = _mm_add_ps (_mm_add_ps (ic2, _mm_mul_ps (c.a2, ic1)), _mm_mul_ps (c.a3, v3));

    const auto next1 = _mm_sub_ps (_mm_mul_ps (two, v1), ic1);

    _mm_storeu_ps (state.ic1eq,
                   _mm_add_ps (next1, _mm_mul_ps (_mm_sub_ps (softSaturate4 (next1), next1), nonlinearity)));
    _mm_storeu_ps (state.ic2eq, _mm_sub_ps (_mm_mul_ps (two, v2), ic2));

    const auto high = _mm_sub_ps (_mm_sub_ps (x, _mm_mul_ps (c.k, v1)), v2);
    return { v2, high, v1, _mm_add_ps (v2, high) };
}
} // namespace phly::core::synth_filter
