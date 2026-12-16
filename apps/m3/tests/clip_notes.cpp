// The notes drawn inside a pattern clip on the timeline are the notes the clip
// plays: same cycle anchor, loop slice, `once` and cut at the clip end as
// ArrangementPlayer::scheduleInstrument.

#include "ClipNotes.h"

#include "Test.h"

using namespace phree;
using namespace phree::m3;

namespace
{
    constexpr double samplesPerBeat = 100.0;

    model::Pattern twoNotes()
    {
        model::Pattern pattern;
        pattern.id = 1;
        pattern.lengthBeats = 4.0;
        pattern.notes = { { 0.0, 1.0, 60, 0.8f }, { 2.0, 1.0, 67, 0.8f } };
        return pattern;
    }

    model::Clip clipAt (std::int64_t start, std::int64_t length, std::int64_t offset = 0)
    {
        model::Clip clip;
        clip.id = 1;
        clip.content = { model::ContentKind::Pattern, 1 };
        clip.placement = { start, length, offset };
        return clip;
    }

    std::vector<ClipNoteSpan> allSpans (const model::Pattern& pattern, const model::Clip& clip)
    {
        return clipNoteSpans (pattern, clip, samplesPerBeat, 0, 1000000, 10000);
    }
} // namespace

PHREE_TEST (clip_notes_sit_where_the_clip_plays_them_and_repeat_with_the_pattern)
{
    const auto spans = allSpans (twoNotes(), clipAt (1000, 800));

    REQUIRE_EQ (spans.size(), (std::size_t) 4);
    REQUIRE_EQ (spans[0].start, (std::int64_t) 1000);
    REQUIRE_EQ (spans[0].end, (std::int64_t) 1100);
    REQUIRE_EQ (spans[0].pitch, 60);
    REQUIRE_EQ (spans[1].start, (std::int64_t) 1200);
    REQUIRE_EQ (spans[1].pitch, 67);
    REQUIRE_EQ (spans[2].start, (std::int64_t) 1400);
    REQUIRE_EQ (spans[3].start, (std::int64_t) 1600);
}

PHREE_TEST (clip_notes_are_cut_at_the_clip_end_and_never_start_outside_it)
{
    // Ends half way through the second note, which is cut there.
    auto spans = allSpans (twoNotes(), clipAt (0, 250));
    REQUIRE_EQ (spans.size(), (std::size_t) 2);
    REQUIRE_EQ (spans[1].start, (std::int64_t) 200);
    REQUIRE_EQ (spans[1].end, (std::int64_t) 250);

    // Trimmed from the left into the first note: its onset is gone, so it does
    // not sound, and the next one keeps its place on the timeline.
    spans = allSpans (twoNotes(), clipAt (1050, 300, 50));
    REQUIRE_EQ (spans.size(), (std::size_t) 1);
    REQUIRE_EQ (spans[0].start, (std::int64_t) 1200);
    REQUIRE_EQ (spans[0].pitch, 67);
}

PHREE_TEST (clip_notes_follow_the_loop_slice_and_the_once_switch)
{
    const auto pattern = twoNotes();

    // A loop over the second half repeats only the high note.
    auto looped = clipAt (0, 400);
    looped.loop = { true, 200, 400, false };
    auto spans = allSpans (pattern, looped);
    REQUIRE_EQ (spans.size(), (std::size_t) 2);
    REQUIRE_EQ (spans[0].start, (std::int64_t) 0);
    REQUIRE_EQ (spans[0].pitch, 67);
    REQUIRE_EQ (spans[1].start, (std::int64_t) 200);

    const auto range = clipPitchRange (pattern, looped, samplesPerBeat);
    REQUIRE (range.valid);
    REQUIRE_EQ (range.low, 67);
    REQUIRE_EQ (range.high, 67);

    // Once: the rest of a long placement is silent, so it stays empty.
    auto once = clipAt (0, 4000);
    once.loop.once = true;
    REQUIRE_EQ (allSpans (pattern, once).size(), (std::size_t) 2);
}

PHREE_TEST (clip_notes_are_limited_to_the_asked_range_and_empty_clips_have_none)
{
    const auto pattern = twoNotes();
    const auto clip = clipAt (0, 40000);

    // The note still sounding at `from` counts; the one starting at `to` not.
    const auto spans = clipNoteSpans (pattern, clip, samplesPerBeat, 450, 800, 10000);
    REQUIRE_EQ (spans.size(), (std::size_t) 2);
    REQUIRE_EQ (spans[0].start, (std::int64_t) 400);
    REQUIRE_EQ (spans[1].start, (std::int64_t) 600);

    REQUIRE_EQ (clipNoteSpans (pattern, clip, samplesPerBeat, 0, 40000, 3).size(), (std::size_t) 3);

    model::Pattern empty;
    empty.id = 1;
    empty.lengthBeats = 4.0;
    REQUIRE (allSpans (empty, clip).empty());
    REQUIRE (! clipPitchRange (empty, clip, samplesPerBeat).valid);
}
