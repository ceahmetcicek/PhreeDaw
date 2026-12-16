#pragma once

#include <cstdint>
#include <vector>

namespace phree::m3
{

/**
    Sample slicing (ADR 0084): transient detection and the slice plan, both
    pure functions so the whole feature is testable without a window.

    A marker is a position in the clip's *rendered content* — the warped
    samples when warp is on — exactly like the sample editor's selection and
    Placement::offset. Markers are view state; the project never stores them.

    Detection works on a mono mixdown. Energy is measured in 1 ms frames and a
    marker is a positive energy step (flux) that is a local maximum and clears
    an adaptive threshold: higher sensitivity lowers the threshold, so more
    quiet hits qualify. Onsets are at least 1 ms apart, and a second of
    silence resets the envelope, so the first hit after a long gap is always
    a candidate. A frame below -80 dBFS counts as silence and never becomes a
    marker.
*/
[[nodiscard]] std::vector<std::int64_t> detectTransients (const float* mono,
                                                          std::int64_t numSamples,
                                                          double sampleRate,
                                                          float sensitivity);

/// One piece of a sliced clip.
struct SliceSegment
{
    std::int64_t start = 0;     // timeline position, samples
    std::int64_t length = 0;    // timeline length, samples
    std::int64_t offset = 0;    // content sample the piece starts at

    friend bool operator== (const SliceSegment&, const SliceSegment&) = default;
};

/**
    Turns content-sample markers into the pieces they cut a clip into.

    Markers are sorted and duplicates removed. A marker outside
    (offset, offset + length) is ignored, exact edges included: a split there
    would produce an empty clip. The returned pieces cover the placement
    exactly — contiguous starts, lengths summing to clipLength, offsets
    continuing the content — so the split plays the same audio.

    Returns an empty plan when no marker survives: slicing with no markers is
    a no-op, not a one-piece "plan".
*/
[[nodiscard]] std::vector<SliceSegment> planSlices (std::int64_t clipStart,
                                                    std::int64_t clipOffset,
                                                    std::int64_t clipLength,
                                                    const std::vector<std::int64_t>& markers);

} // namespace phree::m3
