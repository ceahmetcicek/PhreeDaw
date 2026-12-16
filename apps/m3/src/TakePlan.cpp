#include "TakePlan.h"

#include <algorithm>

namespace phree::m3
{

std::vector<TakeSegment> splitTakeIntoSegments (std::int64_t start,
                                                std::int64_t frames,
                                                std::int64_t latency,
                                                std::int64_t loopLength)
{
    std::vector<TakeSegment> segments;

    const auto head = std::max<std::int64_t> (0, latency);
    const auto content = frames - head;

    if (start < 0 || content <= 0)
        return segments;

    // No loop: the take is one clip, exactly like before loop recording.
    if (loopLength <= 0)
    {
        segments.push_back ({ start, content, head });
        return segments;
    }

    for (std::int64_t pass = 0; pass < (std::int64_t) maxTakeSegments; ++pass)
    {
        const auto used = pass * loopLength;

        if (used >= content)
            break;

        // The last turn keeps only what was actually recorded, so a take that
        // ends mid-loop does not claim silence as content.
        segments.push_back ({ start + used, std::min (loopLength, content - used), head + used });
    }

    return segments;
}

TakeSlice sliceTakeBlock (std::int64_t blockStart,
                          int blockSamples,
                          std::int64_t gateStart,
                          std::int64_t gateEnd)
{
    TakeSlice slice;

    if (blockSamples <= 0)
    {
        slice.finished = true;
        return slice;
    }

    // A gate with no end stays open: a count-in take (ADR 0078) is gated at its
    // start only, while punch always has an out point (ADR 0076).
    const bool openEnded = gateEnd < 0;

    if (! openEnded && gateEnd <= gateStart)
    {
        slice.finished = true;
        return slice;
    }

    const auto blockEnd = blockStart + blockSamples;
    slice.finished = ! openEnded && blockEnd >= gateEnd;

    const auto from = std::max (blockStart, gateStart);
    const auto to = openEnded ? blockEnd : std::min (blockEnd, gateEnd);

    if (to <= from)
        return slice;

    slice.offset = (int) (from - blockStart);
    slice.count = (int) (to - from);
    return slice;
}

} // namespace phree::m3
