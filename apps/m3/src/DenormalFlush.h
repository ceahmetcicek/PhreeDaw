#pragma once

#if defined(_MSC_VER)
    #include <immintrin.h>
#endif

namespace phree::m3
{

/**
    Rule 7 at the host level (ADR 0002). MXCSR is per-thread CPU state, not a
    per-node concern: the DSP nodes already flush denormals on their own output,
    and the graph sums only. Setting FTZ+DAZ once on the thread that runs the
    audio render (offline render loop, or the realtime callback) covers
    everything downstream without the subtly-wrong "save/restore MXCSR around
    every process block" pattern.

    Call once per thread that enters the render path.
*/
inline void enableDenormalFlush() noexcept
{
#if defined(_MSC_VER)
    _mm_setcsr (_mm_getcsr() | 0x8040u);   // bit 15 FTZ, bit 6 DAZ
#endif
}

} // namespace phree::m3
