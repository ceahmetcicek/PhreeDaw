#include <phree/model/Clip.h>

#include <cmath>
#include <limits>

namespace phree::model
{

bool isValid (const Loop& loop) noexcept
{
    if (! loop.enabled)
        return true; // inert while disabled — stored verbatim for round-trips

    return loop.start >= 0 && loop.end > loop.start;
}

bool isValid (const Placement& placement) noexcept
{
    if (placement.start < 0 || placement.length <= 0 || placement.offset < 0)
        return false;

    // end = start + length must be representable (no signed overflow later).
    return placement.length <= std::numeric_limits<std::int64_t>::max() - placement.start;
}

bool isValid (const ClipMix& mix) noexcept
{
    return std::isfinite (mix.gainDb)
        && mix.gainDb >= minClipGainDb && mix.gainDb <= maxClipGainDb
        && mix.fadeIn >= 0 && mix.fadeOut >= 0;
}

bool isValid (const ClipTake& take) noexcept
{
    // An id of 0 names nothing, so the take could never sound.
    return take.content.id != 0
        && isValid (take.placement)
        && isValid (take.loop)
        && isValid (take.mix)
        && isValid (take.warp);
}

bool isValid (const ClipWarp& warp) noexcept
{
    if (! std::isfinite (warp.originalBpm)
        || warp.originalBpm < minWarpBpm || warp.originalBpm > maxWarpBpm
        || ! std::isfinite (warp.transpose) || warp.transpose < -48.0 || warp.transpose > 48.0
        || ! std::isfinite (warp.stretch)
        || warp.stretch < minWarpStretch || warp.stretch > maxWarpStretch
        || warp.markers.size() > maxWarpMarkers)
        return false;

    // Anchors must move forward in both spaces: a zero-width segment has no
    // stretch and would divide by zero in the renderer.
    std::int64_t lastSource = -1;
    std::int64_t lastContent = -1;

    for (const auto& marker : warp.markers)
    {
        if (marker.source <= lastSource || marker.content <= lastContent
            || marker.source < 0 || marker.content < 0)
            return false;

        lastSource = marker.source;
        lastContent = marker.content;
    }

    return true;
}

} // namespace phree::model
