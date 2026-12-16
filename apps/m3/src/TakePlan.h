#pragma once

#include <cstdint>
#include <vector>

namespace phree::m3
{

/**
    One clip's worth of a recorded take (ADR 0075): where it lands on the
    timeline and which file sample its first frame comes from.
*/
struct TakeSegment
{
    std::int64_t start = 0;    ///< timeline sample of the first audible frame
    std::int64_t length = 0;   ///< audible frames in this segment
    std::int64_t offset = 0;   ///< file sample that sounds at `start`
};

/// Upper bound on passes, so a long take over a tiny loop cannot ask for an
/// unbounded number of clips on the message thread.
inline constexpr int maxTakeSegments = 256;

/**
    Splits one recorded take into the clips that will hold it.

    Without a loop the take is one segment: it lands at `start` and its first
    audible file sample is `latency` (the input/output latency measured for the
    device, compensated the same way a single take always was).

    With `loopLength` > 0 every turn of the loop becomes its own segment: the
    take is recorded in one continuous file, and the passes are laid out one
    after another from `start`. This is the single-lane version of loop
    recording — nothing is stacked on top of anything and no pass is silently
    dropped, because the clip model has no take lanes.

    Returns empty when there is nothing audible (no frames, or the take is
    shorter than its latency) so the caller can drop the file.
*/
[[nodiscard]] std::vector<TakeSegment> splitTakeIntoSegments (std::int64_t start,
                                                             std::int64_t frames,
                                                             std::int64_t latency,
                                                             std::int64_t loopLength);

/// One block's share of a punched take (ADR 0076).
struct TakeSlice
{
    int offset = 0;        ///< first sample of the block that is inside the window
    int count = 0;         ///< samples to write (0: this block contributes nothing)
    bool finished = false; ///< the window ends in or before this block
};

/**
    Cuts one process block to the punch window.

    The window is in playhead time, exactly like `start`/`positionSamples`, so a
    block that straddles the in or out point is cut sample-accurately instead of
    being rounded to the block (AGENTS.md rule 3). `finished` is how the audio
    thread tells the message thread that a punch take has nothing left to write:
    the take ends there, while playback carries on.

    A negative `gateEnd` means the window has no out point and never finishes:
    that is how a count-in take (ADR 0078) waits for its start and then records
    until the player stops.

    Returns an empty slice with `finished` when the block is at or past the end,
    so the caller writes nothing and closes the take.
*/
[[nodiscard]] TakeSlice sliceTakeBlock (std::int64_t blockStart,
                                        int blockSamples,
                                        std::int64_t gateStart,
                                        std::int64_t gateEnd);

} // namespace phree::m3
