// Take comping (ADR 0077): a clip keeps its alternates inside itself and the
// active take is the clip, so switching is a swap. These tests pin the swap and
// its undo, the JSON shape, the audio-pool rule and the take limit.

#include "Helpers.h"
#include "Test.h"

#include <phree/model/Commands.h>
#include <phree/model/Persistence.h>
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <memory>
#include <string>

using namespace phree::model;

namespace
{

ClipTake makeTake (ContentKind kind, std::uint64_t contentId,
                   std::int64_t start, std::int64_t length,
                   std::int64_t offset = 0)
{
    ClipTake take;
    take.content = { kind, contentId };
    take.placement = { start, length, offset };
    return take;
}

AudioFile makeFile (AudioFileId id)
{
    AudioFile file;
    file.id = id;
    file.path = "C:/takes/alt " + std::to_string (id) + ".wav";
    file.lengthSamples = 48'000;
    file.sampleRate = 48'000;
    file.channels = 2;
    return file;
}

} // namespace

PHREE_TEST (switch_take_swaps_content_and_undoes_once)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    // Active: pattern 10 at unity. Alternates: pattern 20 at -3 dB and pattern
    // 30 somewhere else on the timeline.
    Clip clip = makeClip (1, 0, 1000);
    ClipTake quiet = makeTake (ContentKind::Pattern, 20, 0, 1000);
    quiet.mix = { -3.0, 10, 20 };
    const ClipTake elsewhere = makeTake (ContentKind::Pattern, 30, 2000, 500);
    clip.takes = { quiet, elsewhere };

    addClip (p, stack, 1, clip);
    const std::string before = serialise (p);

    stack.execute (std::make_unique<SwitchClipTake> (1, 0), p);

    const Clip* now = p.findClip (1);
    REQUIRE (now != nullptr);
    REQUIRE_EQ (now->content.id, (std::uint64_t) 20);
    REQUIRE_EQ (now->mix.gainDb, -3.0);
    REQUIRE_EQ (now->mix.fadeIn, (std::int64_t) 10);
    REQUIRE_EQ (now->takes.size(), (std::size_t) 2);

    // The take that was playing went into the slot it came from.
    REQUIRE_EQ (now->takes[0].content.id, (std::uint64_t) 10);
    REQUIRE_EQ (now->takes[0].mix.gainDb, 0.0);

    // The other alternate is untouched.
    REQUIRE (now->takes[1] == elsewhere);

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == before, "one undo puts the previous take back");
    REQUIRE_EQ (p.findClip (1)->content.id, (std::uint64_t) 10);
    REQUIRE_EQ (p.findClip (1)->takes[0].content.id, (std::uint64_t) 20);

    // Redo applies the same swap again.
    REQUIRE (stack.redo (p));
    REQUIRE_EQ (p.findClip (1)->content.id, (std::uint64_t) 20);
}

PHREE_TEST (switch_take_moves_the_clip_when_the_take_sits_elsewhere)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    Clip clip = makeClip (1, 0, 1000);
    clip.content = { ContentKind::Pattern, 10 };
    clip.takes = { makeTake (ContentKind::Pattern, 20, 3000, 500) };
    addClip (p, stack, 1, clip);

    stack.execute (std::make_unique<SwitchClipTake> (1, 0), p);

    REQUIRE_EQ (p.findClip (1)->placement.start, (std::int64_t) 3000);
    REQUIRE_EQ (p.findClip (1)->placement.length, (std::int64_t) 500);

    // The track's ordered id list followed: one clip, still consistent.
    REQUIRE_EQ (p.clipsOn (1)->size(), (std::size_t) 1);
    REQUIRE_EQ ((*p.clipsOn (1))[0], (ClipId) 1);

    REQUIRE (stack.undo (p));
    REQUIRE_EQ (p.findClip (1)->placement.start, (std::int64_t) 0);
}

PHREE_TEST (take_that_would_overlap_a_neighbour_is_refused)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    addClip (p, stack, 1, makeClip (1, 0, 1000));   // [0, 1000) pattern 10

    Clip second = makeClip (2, 1000, 1000);         // [1000, 2000) pattern 20
    second.takes = { makeTake (ContentKind::Pattern, 30, 0, 1000) };   // wants [0,1000)
    addClip (p, stack, 1, second);

    const std::string before = serialise (p);

    stack.execute (std::make_unique<SwitchClipTake> (2, 0), p);

    // Nothing was pushed: the command itself reported failure.
    REQUIRE_MSG (stack.undoName() != "SwitchClipTake",
                 "a refused switch is not an undo step");
    REQUIRE_MSG (serialise (p) == before,
                 "a take that would overlap the neighbour is refused, not forced");
    REQUIRE_EQ (p.findClip (2)->placement.start, (std::int64_t) 1000);
}

PHREE_TEST (take_list_round_trips_and_bad_takes_are_rejected)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    Clip clip = makeClip (1, 0, 1000);
    ClipTake take = makeTake (ContentKind::Audio, 7, 0, 1000, 250);
    take.loop = { true, 100, 600 };
    take.mix = { -6.0, 10, 20 };
    take.warp = { true, 100.0, 2.0 };
    clip.takes = { take };

    addClip (p, stack, 1, clip);

    const std::string text = serialise (p);
    REQUIRE_MSG (text.find ("\"takes\"") != std::string::npos,
                 "a clip with alternates writes them");

    std::string error;
    const auto back = deserialise (text, error);
    REQUIRE_MSG (back.has_value(), error);
    REQUIRE (serialise (*back) == text);

    const Clip* restored = back->findClip (1);
    REQUIRE (restored != nullptr);
    REQUIRE_EQ (restored->takes.size(), (std::size_t) 1);
    REQUIRE (restored->takes[0] == take);

    // A take that names no content can never sound: rejected, not dropped.
    std::string broken = text;
    const auto takesAt = broken.find ("\"takes\": [");
    REQUIRE (takesAt != std::string::npos);
    const auto idAt = broken.find ("\"id\": 7", takesAt);
    REQUIRE (idAt != std::string::npos);
    broken.replace (idAt, 7, "\"id\": 0");

    REQUIRE (! deserialise (broken, error).has_value());
    REQUIRE_MSG (error.find ("takes") != std::string::npos, error);

    // A clip without takes writes none, and still reads back.
    Project plain = projectWithEmptyTrack();
    const std::string plainJson = serialise (plain);
    REQUIRE (plainJson.find ("\"takes\"") == std::string::npos);
    REQUIRE (deserialise (plainJson, error).has_value());
}

PHREE_TEST (audio_file_used_only_by_a_take_is_not_removed)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    stack.execute (std::make_unique<AddAudioFile> (makeFile (3)), p);

    Clip clip = makeClip (1, 0, 1000);
    clip.takes = { makeTake (ContentKind::Audio, 3, 0, 1000) };
    addClip (p, stack, 1, clip);

    REQUIRE_EQ (p.audioFileUseCount (3), (std::size_t) 1);

    // Deleting the file would leave a take that cannot be switched back to.
    stack.execute (std::make_unique<RemoveAudioFile> (3), p);
    REQUIRE (p.findAudioFile (3) != nullptr);

    // Switching does not lose it either: it becomes the active content.
    stack.execute (std::make_unique<SwitchClipTake> (1, 0), p);
    REQUIRE_EQ (p.audioFileUseCount (3), (std::size_t) 1);

    // A pattern only an alternate uses is equally protected.
    Project q = projectWithEmptyTrack();
    UndoStack qStack;

    Pattern used = {};
    used.id = 5;
    used.lengthBeats = 4.0;
    used.notes = { { 0.0, 1.0, 60, 1.0f } };
    qStack.execute (std::make_unique<AddPattern> (used), q);

    Clip holder = makeClip (2, 0, 1000);
    holder.takes = { makeTake (ContentKind::Pattern, 5, 0, 1000) };
    addClip (q, qStack, 1, holder);

    qStack.execute (std::make_unique<RemovePattern> (5), q);
    REQUIRE (q.findPattern (5) != nullptr);
}

PHREE_TEST (removing_a_clip_takes_its_takes_with_it)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    stack.execute (std::make_unique<AddAudioFile> (makeFile (3)), p);

    Clip clip = makeClip (1, 0, 1000);
    clip.takes = { makeTake (ContentKind::Audio, 3, 0, 1000) };
    addClip (p, stack, 1, clip);

    const std::string before = serialise (p);

    stack.execute (std::make_unique<RemoveClip> (1), p);
    REQUIRE (p.findClip (1) == nullptr);
    REQUIRE_MSG (p.audioFileUseCount (3) == 0, "the take left with its clip");

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == before, "undo brings the clip and its takes back");
    REQUIRE_EQ (p.findClip (1)->takes.size(), (std::size_t) 1);
}

// A new recording that lands on an existing performance replaces what plays
// without throwing the old one away (ADR 0077): the take becomes the clip and
// the replaced performance waits in the list.
PHREE_TEST (add_take_replaces_the_performance_and_undoes_once)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    addClip (p, stack, 1, makeClip (1, 0, 1000));   // plays pattern 10

    const std::string before = serialise (p);

    stack.execute (std::make_unique<AddClipTake> (1, makeTake (ContentKind::Pattern, 20, 0, 1000)), p);

    REQUIRE_EQ (stack.undoName(), std::string ("AddClipTake"));

    const auto* now = p.findClip (1);
    REQUIRE (now != nullptr);
    REQUIRE_EQ (now->content.id, std::uint64_t { 20 });
    REQUIRE_EQ (now->takes.size(), std::size_t { 1 });
    REQUIRE_EQ (now->takes[0].content.id, std::uint64_t { 10 });

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == before, "one undo must put the old performance back");
    REQUIRE (p.findClip (1)->takes.empty());

    REQUIRE (stack.redo (p));
    REQUIRE_EQ (p.findClip (1)->content.id, std::uint64_t { 20 });
    REQUIRE_EQ (p.findClip (1)->takes.size(), std::size_t { 1 });
}

// A full list or a take with no content is refused, and a refused command is
// not part of the history at all.
PHREE_TEST (add_take_refuses_a_full_list_and_a_take_without_content)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    Clip clip = makeClip (1, 0, 1000);
    const auto alternate = makeTake (ContentKind::Pattern, 30, 0, 1000);

    for (std::size_t i = 0; i < maxClipTakes; ++i)
        clip.takes.push_back (alternate);

    addClip (p, stack, 1, clip);

    const auto depth = stack.depth();
    const std::string before = serialise (p);

    stack.execute (std::make_unique<AddClipTake> (1, makeTake (ContentKind::Pattern, 40, 0, 1000)), p);
    REQUIRE_EQ (stack.depth(), depth);
    REQUIRE_MSG (serialise (p) == before, "a full list is refused, not trimmed");

    stack.execute (std::make_unique<AddClipTake> (1, ClipTake {}), p);
    REQUIRE_EQ (stack.depth(), depth);
    REQUIRE (serialise (p) == before);

    // A clip that does not exist is refused the same way.
    stack.execute (std::make_unique<AddClipTake> (99, makeTake (ContentKind::Pattern, 50, 0, 1000)), p);
    REQUIRE_EQ (stack.depth(), depth);
}

PHREE_TEST (take_limit_refuses_the_seventeenth)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    const auto clipWithTakes = [] (std::size_t count)
    {
        Clip clip = makeClip (1, 0, 1000);
        const auto takes = makeTake (ContentKind::Pattern, 77, 0, 1000);

        for (std::size_t i = 0; i < count; ++i)
            clip.takes.push_back (takes);

        return clip;
    };

    // Full: rejected, so one clip cannot grow without bound.
    addClip (p, stack, 1, clipWithTakes (maxClipTakes + 1));
    REQUIRE_MSG (p.findClip (1) == nullptr, "17 takes do not fit in a clip");

    addClip (p, stack, 1, clipWithTakes (maxClipTakes));
    REQUIRE (p.findClip (1) != nullptr);
    REQUIRE_EQ (p.findClip (1)->takes.size(), maxClipTakes);

    // A take with an invalid placement is refused with the clip that holds it.
    Project q = projectWithEmptyTrack();
    UndoStack qStack;

    Clip bad = makeClip (2, 0, 1000);
    ClipTake broken = makeTake (ContentKind::Pattern, 77, -5, 1000);
    bad.takes = { broken };

    addClip (q, qStack, 1, bad);
    REQUIRE (q.findClip (2) == nullptr);
}
