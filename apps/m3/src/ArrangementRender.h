#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace phree::m3
{

class ArrangementPlayer;

/**
    Offline (faster than real time) render of a built player, message thread
    only: the player must not be attached to an audio callback. Plays
    `frames` samples from `start` in blocks of `blockSize` into `left` /
    `right` (resized). `afterBlock` runs after each block, e.g. to let
    sandboxed plugin hosts catch up; returning false aborts the render.
    The graph's reported latency is rendered extra and trimmed from the
    front, and the graph runs past the last clip, so `frames` may include a
    release tail. Returns false on abort or bad arguments.
*/
bool renderOffline (ArrangementPlayer& player, std::int64_t start, std::int64_t frames,
                    int blockSize, std::vector<float>& left, std::vector<float>& right,
                    const std::function<bool()>& afterBlock = {});

/// TPDF dither for a fixed-point export at `bits` (ADR 0063): adds the sum of
/// two uniform randoms of +-half an LSB each. Deterministic for a seed;
/// does nothing for bits >= 32 (float).
void applyTpdfDither (std::vector<float>& samples, int bits, unsigned seed);

} // namespace phree::m3
