#pragma once

#include <phree/model/Commands.h>
#include <phree/model/Project.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace phree::m3
{

/**
    A time selection: `[start, end)` in samples. Empty when end <= start.
*/
struct TimeRange
{
    std::int64_t start = 0;
    std::int64_t end = 0;

    friend bool operator== (const TimeRange&, const TimeRange&) = default;
};

/**
    The next grid line from `position` in `direction` (+1 or -1), for moving the
    playhead with the arrow keys. From between two lines it goes to the nearest
    line that way, not a whole step on. Never below zero; a step that is not
    positive leaves the position alone.
*/
[[nodiscard]] std::int64_t stepOnGrid (std::int64_t position, double step, int direction) noexcept;

/**
    Moves the range by a gesture: the sample grabbed at the press stays under
    the mouse. The length is kept and the range never starts before zero, so
    dragging past the beginning stops at 0 instead of shrinking or wrapping.

    An empty range is returned unchanged: there is nothing to grab.
*/
[[nodiscard]] TimeRange movedRange (TimeRange, std::int64_t grab, std::int64_t at) noexcept;

/**
    One edge follows the mouse (drag a handle), the other stays put. The range
    never empties and never starts below zero: the moving edge stops one sample
    short of the other.
*/
[[nodiscard]] TimeRange resizedRange (TimeRange, bool startEdge, std::int64_t at) noexcept;

/**
    What a time selection does to the clips under it (ADR 0081).

    A selection is not a clip: the range is view state and the operations are
    ordinary model commands. Both helpers return the steps of **one** undo
    entry, so a whole range can be cleared or cut in a single CTRL+Z.

    The helpers read the project as it is now and never need a step to have
    been applied: a clip that straddles a range edge is described by its
    resulting pieces in one go (`SetPlacement` for the piece that keeps the id,
    `AddClip` for the rest). Ids for the new pieces come from one counter that
    starts at nextClipId(), so two pieces of the same edit cannot collide.
*/

/**
    The steps that clear `[start, end)` on every track: a clip inside the range
    goes away, a clip that sticks out is trimmed, and a clip that straddles
    both edges keeps its head and gets a new tail — the same surgery a drop
    does (ADR 0051), applied to the range instead of to a placement.

    `onlyTracks` limits the surgery to those tracks; null means every track.

    Empty when the range is empty, so the caller can report "nothing selected"
    instead of opening an undo entry that changes nothing.
*/
[[nodiscard]] std::vector<std::unique_ptr<model::Command>>
rangeDeleteSteps (const model::Project&, std::int64_t start, std::int64_t end,
                  const std::vector<model::TrackId>* onlyTracks = nullptr);

/**
    CTRL+D over a time selection: what lies in [start, end) on `tracks` is
    copied to [end, 2 * end - start), right after itself. The destination is
    cleared first, as a drop clears what it lands on (ADR 0051); a clip that
    crosses an edge of the range is copied in part, its content offset moved
    with the cut. Pattern clips get their own pattern. Empty when nothing
    lies in the range. Run as one CommandGroup.
*/
[[nodiscard]] std::vector<std::unique_ptr<model::Command>>
rangeDuplicateSteps (const model::Project&, std::int64_t start, std::int64_t end,
                     const std::vector<model::TrackId>& tracks);

/**
    The steps that cut every clip crossing `start` or `end` at that edge and
    leave the audio where it was (Ableton's split over a time selection). A
    clip that straddles both edges becomes three pieces; the leftmost keeps the
    id, the session slot and the fade-in, the others continue the content
    through Placement::offset and take the original fade-out on the last one.

    Empty when no clip crosses an edge.
*/
[[nodiscard]] std::vector<std::unique_ptr<model::Command>>
rangeSplitSteps (const model::Project&, std::int64_t start, std::int64_t end,
                 const std::vector<model::TrackId>* onlyTracks = nullptr);

} // namespace phree::m3
