#include "phree/dsp/GainNode.h"

#include <algorithm>
#include <cmath>

#include <xmmintrin.h>   // SSE: part of the x64 baseline, no CPU check needed

namespace phree::dsp
{
namespace
{
    constexpr float quarterTurnPi = 3.14159265358979323846f * 0.25f;

    /// Rule 7: every DSP process block flushes denormals to zero.
    inline float flushDenormal (float x) noexcept
    {
        return (x > -1.0e-15f && x < 1.0e-15f) ? 0.0f : x;
    }

    /// The steady-gain loop, four samples per SSE register: multiply, then
    /// flushDenormal() as a mask. Same IEEE multiply and the same compares
    /// (a NaN fails both and passes through, as in the scalar code), so the
    /// same bits, +0.0f included for a flushed sample.
    inline void scaleAndFlush (float* x, float gain, int numSamples) noexcept
    {
        const __m128 g = _mm_set1_ps (gain);
        const __m128 low = _mm_set1_ps (-1.0e-15f);
        const __m128 high = _mm_set1_ps (1.0e-15f);

        int i = 0;
        for (; i + 4 <= numSamples; i += 4)
        {
            const __m128 y = _mm_mul_ps (_mm_loadu_ps (x + i), g);
            const __m128 tiny = _mm_and_ps (_mm_cmpgt_ps (y, low), _mm_cmplt_ps (y, high));
            _mm_storeu_ps (x + i, _mm_andnot_ps (tiny, y));
        }

        for (; i < numSamples; ++i)
            x[i] = flushDenormal (x[i] * gain);
    }

    // NaN-safe clamp. NaN compares false against everything, so a NaN pan
    // falls through to the 0.0f branch.
    inline float cleanPan (float p) noexcept
    {
        if (p >= -1.0f && p <= 1.0f)
            return p;
        return (p < 0.0f) ? -1.0f : (p > 0.0f ? 1.0f : 0.0f);
    }

    inline float cleanGain (float g) noexcept
    {
        return (g != g) ? 0.0f : g;   // NaN -> 0 (silence, never a blow-up)
    }

    /// Constant-power pan law with unity centre: angle 0..pi/2 over pan
    /// -1..+1, scaled by sqrt(2). Centered -> (1, 1) per channel, hard
    /// left -> (sqrt 2, 0), hard right -> (0, sqrt 2). Perceived energy is
    /// constant everywhere: lg^2 + rg^2 == 2 for every pan value. The unity
    /// center matters: TASK test 1 requires gain 0.5 on DC 1.0 to settle
    /// at 0.5 per channel with default pan.
    inline void panGains (float pan, float& lg, float& rg) noexcept
    {
        const float p = cleanPan (pan);

        // Exact endpoint snaps (ADR 0001). Float cos/sin of the quarter-turn
        // are not exactly 0/1/+-; the repo-level null test requires the unity
        // chain to be bit-identical, so centre must be exactly (1, 1).
        if (p <= -1.0f) { lg = 1.4142135623730950488f; rg = 0.0f; return; }
        if (p >=  1.0f) { lg = 0.0f; rg = 1.4142135623730950488f; return; }
        if (p ==  0.0f) { lg = 1.0f; rg = 1.0f; return; }

        const float angle = (p + 1.0f) * quarterTurnPi;
        lg = std::cos (angle) * 1.4142135623730950488f;
        rg = std::sin (angle) * 1.4142135623730950488f;
    }
} // namespace

void GainNode::setGain (float linearGain) noexcept
{
    gainTarget_.store (cleanGain (linearGain), std::memory_order_relaxed);
}

void GainNode::setGainDb (float db) noexcept
{
    setGain (std::pow (10.0f, db / 20.0f));
}

void GainNode::setPan (float pan) noexcept
{
    panTarget_.store (cleanPan (pan), std::memory_order_relaxed);
}

void GainNode::prepare (double sampleRate, int /*maxBlockSize*/)
{
    sampleRate_ = (sampleRate > 0.0) ? sampleRate : 48000.0;
    // At least 5 ms of ramp, at least one sample.
    rampLen_ = (int) std::ceil (0.005 * sampleRate_);
    if (rampLen_ < 1)
        rampLen_ = 1;

    prepared_ = true;

    // Snap the ramp onto the current targets so a re-prepare never clicks.
    const float g = gainTarget_.load (std::memory_order_relaxed);
    const float p = panTarget_.load (std::memory_order_relaxed);
    panGains (p, curL_, curR_);
    curL_ *= g;
    curR_ *= g;
    targetL_ = curL_;
    targetR_ = curR_;
    stepL_ = stepR_ = 0.0f;
    rampLeft_ = 0;
}

void GainNode::reset() noexcept
{
    // Same snap as prepare(), minus the sample-rate work (frozen contract:
    // reset() may run on the audio thread, so no allocation and no recompute
    // of rampLen_ that could surprise an in-flight ramp).
    const float g = gainTarget_.load (std::memory_order_relaxed);
    const float p = panTarget_.load (std::memory_order_relaxed);
    panGains (p, curL_, curR_);
    curL_ *= g;
    curR_ *= g;
    targetL_ = curL_;
    targetR_ = curR_;
    stepL_ = stepR_ = 0.0f;
    rampLeft_ = 0;
}

void GainNode::process (float* const* channels,
                        int /*numChannels*/,
                        int numSamples) noexcept
{
    // channels is guaranteed [2][numSamples] by the frozen contract;
    // numChannels is asserted by the graph, we read channels[0] and [1].
    float* l = channels[0];
    float* r = channels[1];

    const float g = gainTarget_.load (std::memory_order_relaxed);
    const float p = panTarget_.load (std::memory_order_relaxed);

    if (! prepared_)
    {
        // prepare() was skipped: behave as snap-to-target so we never output
        // on unstated values. Still no allocation.
        panGains (p, targetL_, targetR_);
        targetL_ *= g;
        targetR_ *= g;
        curL_ = targetL_;
        curR_ = targetR_;
        rampLeft_ = 0;
    }
    else if (curL_ != targetL_ || curR_ != targetR_ || rampLeft_ == 0)
    {
        // A setter changed the target since we last looked, or the previous
        // ramp has settled. Re-anchor a new ramp from wherever we are now, so
        // a change mid-ramp re-targets without a discontinuity. The worst
        // per-sample jump of the whole ramp is |step| = delta / rampLen,
        // which is what the "no click" property relies on.
        float lg, rg;
        panGains (p, lg, rg);
        targetL_ = g * lg;
        targetR_ = g * rg;
        if (targetL_ != curL_ || targetR_ != curR_)
        {
            stepL_ = (targetL_ - curL_) / (float) rampLen_;
            stepR_ = (targetR_ - curR_) / (float) rampLen_;
            rampLeft_ = rampLen_;
        }
    }

    if (rampLeft_ == 0)
    {
        if (curL_ == 0.0f && curR_ == 0.0f)
        {
            std::fill_n (l, numSamples, 0.0f);
            std::fill_n (r, numSamples, 0.0f);
            return;
        }

        scaleAndFlush (l, curL_, numSamples);
        scaleAndFlush (r, curR_, numSamples);
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
        {
            if (rampLeft_ > 0)
            {
                // Advance the ramp; snap exactly onto the target at the end so
                // fp rounding cannot leave a last-sample offset.
                curL_ += stepL_;
                curR_ += stepR_;
                if (--rampLeft_ == 0)
                {
                    curL_ = targetL_;
                    curR_ = targetR_;
                }
            }
            l[i] = flushDenormal (l[i] * curL_);
            r[i] = flushDenormal (r[i] * curR_);
        }
    }
}

} // namespace phree::dsp
