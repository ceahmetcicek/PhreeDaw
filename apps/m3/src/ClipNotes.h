#pragma once

#include <phree/model/Clip.h>
#include <phree/model/Pattern.h>

#include <cstdint>
#include <vector>

namespace phree::m3
{

/// One note as it sounds on the timeline, in timeline samples.
struct ClipNoteSpan
{
    std::int64_t start = 0;
    std::int64_t end = 0;
    int pitch = 0;
};

/// The pitches a clip's picture spans. A clip with no notes to show has
/// `valid` false, which is what makes an empty clip look empty.
struct ClipPitchRange
{
    int low = 0;
    int high = 0;
    bool valid = false;
};

/// Lowest and highest pitch among the notes inside the clip's loop slice. Not
/// narrowed to the visible part, so scrolling and trimming do not rescale it.
[[nodiscard]] ClipPitchRange clipPitchRange (const model::Pattern&, const model::Clip&,
                                             double samplesPerBeat);

/**
    The notes a pattern clip plays between `from` and `to` (timeline samples),
    in the same terms as ArrangementPlayer::scheduleInstrument: the cycle starts
    at start - offset and repeats the loop slice or the whole pattern, a `once`
    clip plays cycle 0 only, a note starting outside the placement never sounds,
    and a note is cut at the clip's end.

    `maxNotes` bounds the work of one call. A note starting before `from` that
    still sounds at `from` is included.
*/
[[nodiscard]] std::vector<ClipNoteSpan> clipNoteSpans (const model::Pattern&, const model::Clip&,
                                                       double samplesPerBeat,
                                                       std::int64_t from, std::int64_t to,
                                                       std::size_t maxNotes);

} // namespace phree::m3
