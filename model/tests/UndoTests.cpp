// Undo/redo tests: command semantics, stack depths, byte-identical restores.

#include "Helpers.h"
#include "Test.h"

#include <phree/model/Commands.h>
#include <phree/model/Persistence.h>
#include <phree/model/UndoStack.h>

#include <limits>
#include <memory>

using namespace phree::model;

PHREE_TEST (add_undo_redo_restores_identical_state)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    const std::string before = serialise (p);

    addClip (p, stack, 1, makeClip (1, 0, 1000));
    REQUIRE (p.findClip (1) != nullptr);

    const std::string after = serialise (p);
    REQUIRE (after != before);

    REQUIRE_EQ (stack.undoName(), std::string ("AddClip"));
    REQUIRE (stack.redoName().empty());

    REQUIRE (stack.undo (p));
    REQUIRE (p.findClip (1) == nullptr);
    REQUIRE_MSG (serialise (p) == before, "undo must restore byte-identical state");
    REQUIRE (stack.undoName().empty());
    REQUIRE_EQ (stack.redoName(), std::string ("AddClip"));

    REQUIRE (stack.redo (p));
    REQUIRE (p.findClip (1) != nullptr);
    REQUIRE_MSG (serialise (p) == after, "redo must restore byte-identical state");
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE_EQ (stack.redoDepth(), std::size_t { 0 });
}

PHREE_TEST (move_track_reorders_inside_its_kind_and_undoes)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack (1, "A");
    UndoStack stack;

    addTrack (p, stack, 2, "B");
    addTrack (p, stack, 3, "C");

    {
        Track bus;
        bus.id = 50;
        bus.name = "Group";
        bus.kind = TrackKind::group;
        stack.execute (std::make_unique<AddTrack> (std::move (bus)), p);
    }

    {
        Track ret;
        ret.id = 60;
        ret.name = "Return";
        ret.kind = TrackKind::returnTrack;
        stack.execute (std::make_unique<AddTrack> (std::move (ret)), p);
    }

    REQUIRE_EQ (p.tracks().size(), std::size_t { 5 });
    const std::string before = serialise (p);

    // C to the front: the order is the list order.
    stack.execute (std::make_unique<MoveTrack> (3, 0), p);
    REQUIRE_EQ (p.tracks()[0].id, TrackId { 3 });
    REQUIRE_EQ (p.tracks()[1].id, TrackId { 1 });
    REQUIRE_EQ (p.tracks()[2].id, TrackId { 2 });

    // A group can never land above a normal track: the index is clamped into
    // its own block instead of being refused.
    stack.execute (std::make_unique<MoveTrack> (50, 0), p);
    REQUIRE_EQ (p.tracks()[3].id, TrackId { 50 });
    REQUIRE_EQ (p.tracks()[4].id, TrackId { 60 });

    // Same at the far end: a normal track stops at the last normal slot.
    stack.execute (std::make_unique<MoveTrack> (1, 99), p);
    REQUIRE_EQ (p.tracks()[2].id, TrackId { 1 });
    REQUIRE_EQ (p.tracks()[3].id, TrackId { 50 });

    // The saved document carries the new order (no schema change needed).
    std::string error;
    const auto reloaded = deserialise (serialise (p), error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE_EQ (reloaded->tracks()[2].id, TrackId { 1 });

    // Undo walks the moves back, one drag at a time.
    REQUIRE (stack.undo (p));
    REQUIRE (stack.undo (p));
    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == before, "undo must restore the original order");
}

PHREE_TEST (three_commands_two_undos_one_redo)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    addClip (p, stack, 1, makeClip (1, 0, 100));
    addClip (p, stack, 1, makeClip (2, 200, 100));
    addClip (p, stack, 1, makeClip (3, 400, 100));

    REQUIRE_EQ (stack.depth(), std::size_t { 3 });
    REQUIRE_EQ (stack.redoDepth(), std::size_t { 0 });
    REQUIRE (stack.canUndo());
    REQUIRE (! stack.canRedo());

    REQUIRE (stack.undo (p));
    REQUIRE (p.findClip (3) == nullptr);
    REQUIRE (p.findClip (2) != nullptr);
    REQUIRE_EQ (stack.depth(), std::size_t { 2 });
    REQUIRE_EQ (stack.redoDepth(), std::size_t { 1 });

    REQUIRE (stack.undo (p));
    REQUIRE (p.findClip (2) == nullptr);
    REQUIRE (p.findClip (1) != nullptr);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE_EQ (stack.redoDepth(), std::size_t { 2 });

    REQUIRE (stack.redo (p));
    REQUIRE (p.findClip (2) != nullptr);
    REQUIRE (p.findClip (3) == nullptr);
    REQUIRE_EQ (stack.depth(), std::size_t { 2 });
    REQUIRE_EQ (stack.redoDepth(), std::size_t { 1 });

    // Final state: exactly clips 1 and 2 — compare against a reference built
    // with the same two adds.
    Project expected = projectWithEmptyTrack();
    UndoStack expectedStack;
    addClip (expected, expectedStack, 1, makeClip (1, 0, 100));
    addClip (expected, expectedStack, 1, makeClip (2, 200, 100));
    REQUIRE (p == expected);
}

PHREE_TEST (new_execute_clears_redo_stack)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    addClip (p, stack, 1, makeClip (1, 0, 100));
    addClip (p, stack, 1, makeClip (2, 200, 100));
    REQUIRE (stack.undo (p)); // redo now holds clip 2's add
    REQUIRE (stack.canRedo());

    addClip (p, stack, 1, makeClip (3, 400, 100));
    REQUIRE_MSG (! stack.canRedo(), "a new command must clear the redo stack");
    REQUIRE (! stack.redo (p));

    REQUIRE (p.findClip (1) != nullptr);
    REQUIRE_MSG (p.findClip (2) == nullptr, "cleared redo must stay unreachable");
    REQUIRE (p.findClip (3) != nullptr);
}

PHREE_TEST (remove_move_setloop_roundtrip_through_undo)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    addClip (p, stack, 1, makeClip (1, 0, 100));     // A [0, 100)
    addClip (p, stack, 1, makeClip (2, 200, 100));   // B [200, 300)
    addClip (p, stack, 1, makeClip (3, 400, 100));   // C [400, 500)

    // --- RemoveClip: exact restore, exact position.
    const std::string beforeRemove = serialise (p);
    stack.execute (std::make_unique<RemoveClip> (2), p);
    REQUIRE (p.findClip (2) == nullptr);
    const std::string afterRemove = serialise (p);

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == beforeRemove, "RemoveClip revert must restore the clip exactly");

    REQUIRE (stack.redo (p));
    REQUIRE_EQ (serialise (p), afterRemove);
    REQUIRE (stack.undo (p)); // back to A,B,C for the next section

    // --- MoveClip: accepted move, rejected move, exact restores.
    const std::string beforeMove = serialise (p);
    stack.execute (std::make_unique<MoveClip> (3, 500), p);
    REQUIRE_EQ (p.findClip (3)->placement.start, std::int64_t { 500 });
    const std::string afterMove = serialise (p);

    stack.execute (std::make_unique<MoveClip> (3, 150), p); // would overlap A and B
    REQUIRE_MSG (p.findClip (3)->placement.start == 500, "overlapping move must be rejected");
    REQUIRE_MSG (serialise (p) == afterMove, "rejected move must not change anything");
    REQUIRE_EQ (stack.depth(), std::size_t { 4 }); // 3 adds + accepted move only

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == beforeMove, "MoveClip revert must restore the exact position");
    REQUIRE (stack.redo (p));

    // --- SetLoop: valid and invalid loops, exact restores.
    const std::string beforeLoop = serialise (p);
    stack.execute (std::make_unique<SetLoop> (1, Loop { true, 10, 90 }), p);
    REQUIRE (p.findClip (1)->loop.enabled);
    REQUIRE_EQ (p.findClip (1)->loop.start, std::int64_t { 10 });
    REQUIRE_EQ (p.findClip (1)->loop.end, std::int64_t { 90 });
    const std::string afterLoop = serialise (p);

    stack.execute (std::make_unique<SetLoop> (1, Loop { true, 90, 10 }), p); // inverted
    REQUIRE_MSG (serialise (p) == afterLoop, "invalid enabled loop must be rejected");

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == beforeLoop, "SetLoop revert must restore the exact loop");

    // Undo/redo once more to prove the whole chain still holds.
    REQUIRE (stack.redo (p));
    REQUIRE_EQ (serialise (p), afterLoop);
}

PHREE_TEST (set_placement_moves_trims_reorders_and_is_undoable)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    addClip (p, stack, 1, makeClip (1, 0, 100));     // A [0, 100)
    addClip (p, stack, 1, makeClip (2, 200, 100));   // B [200, 300)
    addClip (p, stack, 1, makeClip (3, 400, 100));   // C [400, 500)

    const std::string before = serialise (p);

    // Move A after B and trim it short in one command, as a drag would.
    // New span [300, 350) fits the gap before C.
    stack.execute (std::make_unique<SetPlacement> (1, Placement { 300, 50 }), p);
    REQUIRE_EQ (p.findClip (1)->placement.start, std::int64_t { 300 });
    REQUIRE_EQ (p.findClip (1)->placement.length, std::int64_t { 50 });

    const auto* order = p.clipsOn (1);
    REQUIRE (order != nullptr);
    REQUIRE_EQ (order->size(), std::size_t { 3 });
    REQUIRE_EQ ((*order)[0], (ClipId) 2);
    REQUIRE_EQ ((*order)[1], (ClipId) 1);
    REQUIRE_EQ ((*order)[2], (ClipId) 3);

    const std::string afterMove = serialise (p);
    REQUIRE (afterMove != before);

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == before, "SetPlacement revert must restore start, length and order");
    REQUIRE_EQ ((*p.clipsOn (1))[0], (ClipId) 1);

    REQUIRE (stack.redo (p));
    REQUIRE_EQ (serialise (p), afterMove);

    // Trim only the right edge; the start must not move.
    stack.execute (std::make_unique<SetPlacement> (3, Placement { 400, 60 }), p);
    REQUIRE_EQ (p.findClip (3)->placement.start, std::int64_t { 400 });
    REQUIRE_EQ (p.findClip (3)->placement.length, std::int64_t { 60 });
    const std::string afterTrim = serialise (p);

    // B [200, 300) cannot grow to [280, 380): A now starts at 300.
    stack.execute (std::make_unique<SetPlacement> (2, Placement { 280, 100 }), p);
    REQUIRE_MSG (serialise (p) == afterTrim, "overlapping resize must be rejected");
    REQUIRE_EQ (stack.depth(), std::size_t { 5 }); // 3 adds + move + trim

    // Same placement and zero length are both discarded, not history entries.
    stack.execute (std::make_unique<SetPlacement> (3, Placement { 400, 60 }), p);
    stack.execute (std::make_unique<SetPlacement> (3, Placement { 400, 0 }), p);
    REQUIRE_EQ (stack.depth(), std::size_t { 5 });
    REQUIRE_EQ (serialise (p), afterTrim);

    REQUIRE (stack.undo (p)); // trim
    REQUIRE_EQ (serialise (p), afterMove);
    REQUIRE (stack.undo (p)); // move
    REQUIRE_MSG (serialise (p) == before, "undoing both edits must restore the original project");
}

PHREE_TEST (undo_redo_on_empty_stack_are_safe)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    REQUIRE (! stack.canUndo());
    REQUIRE (! stack.canRedo());
    REQUIRE (! stack.undo (p));
    REQUIRE (! stack.redo (p));
    REQUIRE_EQ (stack.depth(), std::size_t { 0 });

    // A rejected command never reaches the stack, so undo is still empty.
    stack.execute (std::make_unique<AddClip> (99, makeClip (1, 0, 10)), p); // unknown track
    REQUIRE_EQ (stack.depth(), std::size_t { 0 });
    REQUIRE (! stack.undo (p));
}

PHREE_TEST (set_tempo_is_undoable_and_rejects_invalid)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    REQUIRE_EQ (p.tempo(), 120.0);
    const std::string before = serialise (p);

    stack.execute (std::make_unique<SetTempo> (133.5), p);
    REQUIRE_EQ (p.tempo(), 133.5);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });

    const std::string after = serialise (p);
    REQUIRE (after != before);

    REQUIRE (stack.undo (p));
    REQUIRE_EQ (p.tempo(), 120.0);
    REQUIRE_MSG (serialise (p) == before, "undo must restore byte-identical tempo state");

    REQUIRE (stack.redo (p));
    REQUIRE_EQ (p.tempo(), 133.5);
    REQUIRE (serialise (p) == after);

    // Invalid tempi: the command fails, is discarded, and changes nothing.
    const double invalid[] = { 0.0, -120.0,
                               std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN() };

    for (const double bpm : invalid)
        stack.execute (std::make_unique<SetTempo> (bpm), p);

    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE_EQ (p.tempo(), 133.5);
    REQUIRE (serialise (p) == after);
}

PHREE_TEST (track_mixer_commands_are_undoable_and_validated)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    const std::string before = serialise (p);

    stack.execute (std::make_unique<SetTrackGain> (1, -6.5), p);
    stack.execute (std::make_unique<SetTrackPan> (1, 0.25), p);
    stack.execute (std::make_unique<SetTrackMute> (1, true), p);
    stack.execute (std::make_unique<SetTrackSolo> (1, true), p);

    REQUIRE_EQ (stack.depth(), std::size_t { 4 });
    REQUIRE (p.tracks()[0].gainDb == -6.5);
    REQUIRE (p.tracks()[0].pan == 0.25);
    REQUIRE (p.tracks()[0].mute);
    REQUIRE (p.tracks()[0].solo);

    const std::string after = serialise (p);
    REQUIRE (after != before);

    for (int i = 0; i < 4; ++i)
        REQUIRE (stack.undo (p));

    REQUIRE_MSG (serialise (p) == before,
                 "undo must restore byte-identical mixer state");
    REQUIRE (! p.tracks()[0].mute);
    REQUIRE (! p.tracks()[0].solo);

    for (int i = 0; i < 4; ++i)
        REQUIRE (stack.redo (p));

    REQUIRE_MSG (serialise (p) == after,
                 "redo must restore byte-identical mixer state");

    // Invalid values and unknown tracks are discarded without touching the
    // project or the history.
    stack.execute (std::make_unique<SetTrackGain> (1, 7.0), p);
    stack.execute (std::make_unique<SetTrackGain> (1,
                      std::numeric_limits<double>::quiet_NaN()), p);
    stack.execute (std::make_unique<SetTrackPan> (1, -1.5), p);
    stack.execute (std::make_unique<SetTrackMute> (99, false), p);
    stack.execute (std::make_unique<SetTrackSolo> (99, false), p);

    REQUIRE_EQ (stack.depth(), std::size_t { 4 });
    REQUIRE (serialise (p) == after);
}

PHREE_TEST (set_time_signature_is_undoable_and_rejects_invalid)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    REQUIRE (p.timeSignature() == (TimeSignature { 4, 4 }));
    const std::string before = serialise (p);

    stack.execute (std::make_unique<SetTimeSignature> (TimeSignature { 7, 8 }), p);
    REQUIRE (p.timeSignature() == (TimeSignature { 7, 8 }));
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });

    const std::string after = serialise (p);
    REQUIRE (after != before);

    REQUIRE (stack.undo (p));
    REQUIRE (p.timeSignature() == (TimeSignature { 4, 4 }));
    REQUIRE_MSG (serialise (p) == before, "undo must restore byte-identical meter state");

    REQUIRE (stack.redo (p));
    REQUIRE (p.timeSignature() == (TimeSignature { 7, 8 }));
    REQUIRE (serialise (p) == after);

    // Invalid meter: the command fails, is discarded, and changes nothing.
    stack.execute (std::make_unique<SetTimeSignature> (TimeSignature { 4, 3 }), p);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE (p.timeSignature() == (TimeSignature { 7, 8 }));
    REQUIRE (serialise (p) == after);
}

PHREE_TEST (markers_add_and_remove_are_undoable)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    const std::string before = serialise (p);

    stack.execute (std::make_unique<AddMarker> (Marker { 1, 48'000, "drop" }), p);
    REQUIRE_EQ (p.markers().size(), std::size_t { 1 });
    REQUIRE_EQ (stack.undoName(), std::string ("AddMarker"));

    const std::string afterAdd = serialise (p);

    // A duplicate id is rejected by the model and never reaches the history.
    stack.execute (std::make_unique<AddMarker> (Marker { 1, 96'000, "again" }), p);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE_EQ (p.markers().size(), std::size_t { 1 });
    REQUIRE (serialise (p) == afterAdd);

    REQUIRE (stack.undo (p));
    REQUIRE (p.markers().empty());
    REQUIRE_MSG (serialise (p) == before, "undo must restore byte-identical marker state");

    REQUIRE (stack.redo (p));
    REQUIRE_EQ (p.markers().size(), std::size_t { 1 });
    REQUIRE (serialise (p) == afterAdd);

    stack.execute (std::make_unique<RemoveMarker> (MarkerId { 1 }), p);
    REQUIRE (p.markers().empty());
    REQUIRE_EQ (stack.undoName(), std::string ("RemoveMarker"));

    // Removing an unknown marker changes nothing and is not recorded.
    stack.execute (std::make_unique<RemoveMarker> (MarkerId { 99 }), p);
    REQUIRE_EQ (stack.depth(), std::size_t { 2 });

    REQUIRE (stack.undo (p));
    REQUIRE_EQ (p.markers().size(), std::size_t { 1 });
    REQUIRE_MSG (serialise (p) == afterAdd, "undo must restore the removed marker exactly");

    REQUIRE (stack.undo (p));
    REQUIRE (p.markers().empty());
    REQUIRE (serialise (p) == before);
}

PHREE_TEST (add_clips_is_one_atomic_undo_step)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    const std::string before = serialise (p);

    std::vector<std::pair<TrackId, Clip>> take;
    take.emplace_back (1, makeClip (1, 0, 1000));
    take.emplace_back (1, makeClip (2, 1000, 500));
    stack.execute (std::make_unique<AddClips> (take), p);

    REQUIRE (p.findClip (1) != nullptr);
    REQUIRE (p.findClip (2) != nullptr);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE_EQ (stack.undoName(), std::string ("AddClips"));

    const std::string after = serialise (p);

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == before, "undo must remove the whole batch");

    REQUIRE (stack.redo (p));
    REQUIRE_MSG (serialise (p) == after, "redo must restore the whole batch");

    // The third clip overlaps the fourth (same batch): nothing is inserted.
    std::vector<std::pair<TrackId, Clip>> bad;
    bad.emplace_back (1, makeClip (3, 2000, 1000));
    bad.emplace_back (1, makeClip (4, 2500, 1000));
    stack.execute (std::make_unique<AddClips> (bad), p);

    REQUIRE (p.findClip (3) == nullptr);
    REQUIRE (p.findClip (4) == nullptr);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE_MSG (serialise (p) == after, "a rejected batch must leave no trace");

    // An empty batch is not an undo step.
    stack.execute (std::make_unique<AddClips> (std::vector<std::pair<TrackId, Clip>> {}), p);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
}

PHREE_TEST (pattern_commands_are_undoable_and_guarded)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;
    const std::string empty = serialise (p);

    Pattern pattern;
    pattern.id = 5;
    pattern.notes = { { 0.0, 0.25, 36, 1.0f } };
    stack.execute (std::make_unique<AddPattern> (pattern), p);
    REQUIRE_EQ (stack.undoName(), std::string ("AddPattern"));

    // Duplicate ids and notes past the cycle never reach the history.
    stack.execute (std::make_unique<AddPattern> (pattern), p);
    Pattern bad = pattern;
    bad.id = 6;
    bad.notes = { { 4.0, 0.25, 36, 1.0f } };
    stack.execute (std::make_unique<AddPattern> (bad), p);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });

    const std::string added = serialise (p);

    Pattern edited = pattern;
    edited.lengthBeats = 8.0;
    edited.notes.push_back ({ 6.0, 1.0, 48, 0.5f });
    stack.execute (std::make_unique<SetPattern> (edited), p);
    REQUIRE_EQ (p.findPattern (5)->notes.size(), std::size_t { 2 });
    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == added, "SetPattern undo must restore the notes");
    REQUIRE (stack.redo (p));

    // A referenced pattern cannot be removed.
    Clip clip = makeClip (1, 0, 1000);
    clip.content = { ContentKind::Pattern, 5 };
    stack.execute (std::make_unique<AddClip> (1, clip), p);
    REQUIRE_EQ (p.patternUseCount (5), std::size_t { 1 });
    const auto depth = stack.depth();
    stack.execute (std::make_unique<RemovePattern> (5), p);
    REQUIRE_EQ (stack.depth(), depth);
    REQUIRE (p.findPattern (5) != nullptr);

    stack.execute (std::make_unique<SetTrackInstrument> (1, "bass"), p);
    REQUIRE_EQ (p.findTrack (1)->instrument, std::string ("bass"));
    stack.execute (std::make_unique<SetTrackInstrument> (99, "bass"), p);
    REQUIRE_EQ (stack.depth(), depth + 1);
    REQUIRE (stack.undo (p));
    REQUIRE (p.findTrack (1)->instrument.empty());

    while (stack.undo (p)) {}
    REQUIRE_MSG (serialise (p) == empty, "full undo must restore the empty project");
}

PHREE_TEST (command_group_is_one_step_and_rolls_back)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;
    const std::string before = serialise (p);

    // "New clip with its own pattern" as one gesture.
    Pattern pattern;
    pattern.id = 9;
    Clip clip = makeClip (1, 0, 1000);
    clip.content = { ContentKind::Pattern, 9 };

    std::vector<std::unique_ptr<Command>> steps;
    steps.push_back (std::make_unique<AddPattern> (pattern));
    steps.push_back (std::make_unique<AddClip> (1, clip));
    stack.execute (std::make_unique<CommandGroup> ("NewClip", std::move (steps)), p);

    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE_EQ (stack.undoName(), std::string ("NewClip"));
    REQUIRE (p.findPattern (9) != nullptr && p.findClip (1) != nullptr);

    const std::string after = serialise (p);
    REQUIRE (stack.undo (p));
    REQUIRE (serialise (p) == before);
    REQUIRE (stack.redo (p));
    REQUIRE (serialise (p) == after);

    // Second step overlaps clip 1: the new pattern must be rolled back too.
    Pattern other;
    other.id = 10;
    Clip overlapping = makeClip (2, 500, 1000);
    std::vector<std::unique_ptr<Command>> failing;
    failing.push_back (std::make_unique<AddPattern> (other));
    failing.push_back (std::make_unique<AddClip> (1, overlapping));
    stack.execute (std::make_unique<CommandGroup> ("NewClip", std::move (failing)), p);

    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE (p.findPattern (10) == nullptr);
    REQUIRE (serialise (p) == after);
}

PHREE_TEST (remove_track_restores_position_clips_and_mix)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack (1);
    UndoStack stack;

    Track second;
    second.id = 2;
    second.name = "B";
    second.instrument = "bass";
    second.gainDb = -6.0;
    stack.execute (std::make_unique<AddTrack> (second), p);

    Track third;
    third.id = 3;
    third.name = "C";
    stack.execute (std::make_unique<AddTrack> (third), p);

    stack.execute (std::make_unique<AddClip> (2, makeClip (10, 0, 100)), p);
    stack.execute (std::make_unique<AddClip> (2, makeClip (11, 200, 100)), p);

    const std::string before = serialise (p);

    stack.execute (std::make_unique<RemoveTrack> (2), p);
    REQUIRE (p.findTrack (2) == nullptr);
    REQUIRE (p.findClip (10) == nullptr && p.findClip (11) == nullptr);
    REQUIRE_EQ (p.tracks().size(), std::size_t { 2 });
    REQUIRE_EQ (p.tracks()[1].id, TrackId { 3 });

    stack.execute (std::make_unique<RemoveTrack> (99), p);   // unknown: not recorded
    REQUIRE_EQ (stack.undoName(), std::string ("RemoveTrack"));

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == before, "undo must restore the track in place");
    REQUIRE_EQ (p.tracks()[1].id, TrackId { 2 });
    REQUIRE (p.trackOf (11) == std::optional<TrackId> (2));
}

PHREE_TEST (plugin_state_is_capped_and_transient_capture_keeps_history)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;
    stack.execute (std::make_unique<SetTrackInstrument> (1, "vst3:Test"), p);

    // Over the cap: the command fails, nothing changes, nothing is recorded.
    std::string tooBig (maxTrackPluginStateBytes + 1, 'x');
    stack.execute (std::make_unique<SetTrackPluginState> (1, tooBig), p);
    REQUIRE (p.findTrack (1)->pluginState.empty());
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE (stack.redoDepth() == 0);

    // A normal chunk is an undoable document change.
    const std::string before = serialise (p);
    stack.execute (std::make_unique<SetTrackPluginState> (1, std::string ("saved patch")), p);
    REQUIRE (p.findTrack (1)->pluginState == "saved patch");
    REQUIRE_EQ (stack.undoName(), std::string ("SetTrackPluginState"));

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == before, "undo must drop the captured patch");

    // Capture at save time is transient: it updates the document without
    // touching the undo stack or invalidating the redo entry.
    const std::string livePatch = "live patch";
    stack.executeTransient (std::make_unique<SetTrackPluginState> (1, livePatch), p);
    REQUIRE (p.findTrack (1)->pluginState == livePatch);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE_EQ (stack.redoDepth(), std::size_t { 1 });
    REQUIRE_EQ (stack.undoName(), std::string ("SetTrackInstrument"));

    // Redo still applies the user's command over the transient state.
    REQUIRE (stack.redo (p));
    REQUIRE (p.findTrack (1)->pluginState == "saved patch");

    // A transient command that cannot apply leaves both the project and the
    // history alone.
    stack.executeTransient (std::make_unique<SetTrackPluginState> (99, std::string ("x")), p);
    REQUIRE_EQ (stack.depth(), std::size_t { 2 });
}

PHREE_TEST (instrument_change_clears_plugin_state_and_undo_restores_it)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    stack.execute (std::make_unique<SetTrackInstrument> (1, "vst3:Old"), p);
    stack.execute (std::make_unique<SetTrackPluginState> (1, std::string ("old chunk")), p);

    const std::string before = serialise (p);

    stack.execute (std::make_unique<SetTrackInstrument> (1, "vst3:New"), p);
    REQUIRE (p.findTrack (1)->instrument == "vst3:New");
    REQUIRE_MSG (p.findTrack (1)->pluginState.empty(),
                 "a chunk from the old plugin must not follow the track");

    // Selecting the same instrument again keeps the state.
    stack.execute (std::make_unique<SetTrackPluginState> (1, std::string ("new chunk")), p);
    stack.execute (std::make_unique<SetTrackInstrument> (1, "vst3:New"), p);
    REQUIRE (p.findTrack (1)->pluginState == "new chunk");

    REQUIRE (stack.undo (p));   // same-instrument SetTrackInstrument
    REQUIRE (stack.undo (p));   // SetTrackPluginState("new chunk")
    REQUIRE (stack.undo (p));   // SetTrackInstrument("vst3:New")
    REQUIRE_MSG (serialise (p) == before, "undo must restore key and chunk together");
    REQUIRE (p.findTrack (1)->instrument == "vst3:Old");
    REQUIRE (p.findTrack (1)->pluginState == "old chunk");
}

PHREE_TEST (channel_strip_is_undoable_and_validated)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    const std::string before = serialise (p);

    ChannelStrip strip;
    strip.eq.on = true;
    strip.eq.state = "lowGain=2\n";
    strip.comp.state = "ratio=4\n";
    stack.execute (std::make_unique<SetTrackStrip> (1, strip), p);

    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE (p.tracks()[0].strip == strip);
    REQUIRE (p.tracks()[0].strip.eq.on);
    REQUIRE (! p.tracks()[0].strip.comp.on);

    // Unknown track and oversized state are rejected, so neither reaches the
    // history: an undo must never restore a strip that was never applied.
    ChannelStrip over;
    over.comp.state.assign (maxStripStateBytes + 1, 'x');
    stack.execute (std::make_unique<SetTrackStrip> (99, strip), p);
    stack.execute (std::make_unique<SetTrackStrip> (1, over), p);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE (p.tracks()[0].strip == strip);

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == before,
                 "undo must restore the strip byte-identically");
    REQUIRE (! p.tracks()[0].strip.eq.on);
    REQUIRE (p.tracks()[0].strip.eq.state.empty());

    REQUIRE (stack.redo (p));
    REQUIRE (p.tracks()[0].strip == strip);
}

PHREE_TEST (midi_cc_bindings_are_undoable_and_validated)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    const std::string before = serialise (p);
    const std::vector<MidiCCBinding> bindings { { 7, "volume" }, { 10, "pan" } };

    stack.execute (std::make_unique<SetTrackMidiCCBindings> (1, bindings), p);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });
    REQUIRE (p.tracks()[0].midiCCBindings == bindings);

    // Invalid lists are rejected before they reach the history: unsorted,
    // duplicate controller, duplicate parameter, unknown parameter, too many.
    const auto rejected = [&] (std::vector<MidiCCBinding> list)
    {
        const auto depth = stack.depth();
        stack.execute (std::make_unique<SetTrackMidiCCBindings> (1, std::move (list)), p);
        REQUIRE_EQ (stack.depth(), depth);
        REQUIRE (p.tracks()[0].midiCCBindings == bindings);
    };

    rejected ({ { 10, "volume" }, { 7, "pan" } });
    rejected ({ { 7, "volume" }, { 7, "pan" } });
    rejected ({ { 7, "volume" }, { 10, "volume" } });
    rejected ({ { 7, "notAParameter" } });
    rejected ({ { 128, "volume" } });

    std::vector<MidiCCBinding> tooMany;

    for (int cc = 0; cc <= (int) maxMidiCCBindings; ++cc)
        tooMany.push_back ({ cc, "sampler:p" + std::to_string (cc) });

    rejected (std::move (tooMany));

    // Unknown track: nothing to undo.
    stack.execute (std::make_unique<SetTrackMidiCCBindings> (99, bindings), p);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });

    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == before, "undo must restore the bindings byte-identically");
    REQUIRE (p.tracks()[0].midiCCBindings.empty());

    REQUIRE (stack.redo (p));
    REQUIRE (p.tracks()[0].midiCCBindings == bindings);
}

PHREE_TEST (audio_pool_commands_are_undoable_and_guarded)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;
    const auto empty = serialise (p);

    stack.execute (std::make_unique<AddAudioFile> (AudioFile { 1, "a.wav", 100, 48'000.0, 1 }), p);
    stack.execute (std::make_unique<AddAudioFile> (AudioFile { 1, "b.wav", 100, 48'000.0, 1 }), p);  // duplicate
    stack.execute (std::make_unique<AddAudioFile> (AudioFile { 2, "", 100, 48'000.0, 1 }), p);       // invalid
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });

    Clip clip = makeClip (1, 0, 100);
    clip.content = { ContentKind::Audio, 1 };
    stack.execute (std::make_unique<AddClip> (1, clip), p);

    stack.execute (std::make_unique<RemoveAudioFile> (1), p);   // in use
    REQUIRE (p.findAudioFile (1) != nullptr);
    REQUIRE_EQ (stack.depth(), std::size_t { 2 });

    REQUIRE (stack.undo (p));                                    // clip gone
    stack.execute (std::make_unique<RemoveAudioFile> (1), p);
    REQUIRE (p.findAudioFile (1) == nullptr);
    REQUIRE (stack.undo (p));
    REQUIRE (p.findAudioFile (1) != nullptr);
    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == empty, "full undo restores the empty pool");
}

PHREE_TEST (snapshot_capture_recall_is_one_undo)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack (1, "A");
    UndoStack stack;

    addTrack (p, stack, 2, "B");

    Track group;
    group.id = 50;
    group.name = "Group";
    group.kind = TrackKind::group;
    stack.execute (std::make_unique<AddTrack> (std::move (group)), p);

    Track returnTrack;
    returnTrack.id = 60;
    returnTrack.name = "Verb";
    returnTrack.kind = TrackKind::returnTrack;
    stack.execute (std::make_unique<AddTrack> (returnTrack), p);

    returnTrack.id = 61;
    returnTrack.name = "Delay";
    stack.execute (std::make_unique<AddTrack> (returnTrack), p);

    addClip (p, stack, 1, makeClip (1, 0, 1'000));

    stack.execute (std::make_unique<SetTrackGain> (1, -6.0), p);
    stack.execute (std::make_unique<SetTrackPan> (1, 0.25), p);
    stack.execute (std::make_unique<SetTrackMute> (2, true), p);
    stack.execute (std::make_unique<SetTrackSolo> (2, true), p);
    stack.execute (std::make_unique<SetTrackOutput> (1, 50), p);
    stack.execute (std::make_unique<SetTrackSend> (1, 60, 0.5), p);
    stack.execute (std::make_unique<SetTrackSend> (1, 61, 0.25), p);
    stack.execute (std::make_unique<SetTrackGain> (50, -3.0), p);
    stack.execute (std::make_unique<SetTrackSend> (50, 60, 0.4), p);
    stack.execute (std::make_unique<SetTrackInserts> (
        1, std::vector<Insert> { { 7, "vst3:eq", false, "chunk" } }), p);

    ChannelStrip strip;
    strip.eq.on = true;
    strip.eq.state = "lowGain=3\n";
    stack.execute (std::make_unique<SetTrackStrip> (1, strip), p);
    stack.execute (std::make_unique<SetMasterGain> (-2.0), p);

    stack.execute (std::make_unique<CaptureSnapshot> (1, "Mix A"), p);
    REQUIRE_EQ (p.snapshots().size(), std::size_t { 1 });
    REQUIRE (p.findSnapshot (1) != nullptr);
    REQUIRE_EQ (p.findSnapshot (1)->tracks.size(), std::size_t { 5 });

    // Capture is itself one undo step.
    REQUIRE (stack.undo (p));
    REQUIRE (p.snapshots().empty());
    REQUIRE (stack.redo (p));
    REQUIRE_EQ (p.snapshots().size(), std::size_t { 1 });

    // Change every captured field, plus the clip placement (which a recall
    // must leave alone) and add a send the snapshot never knew.
    Track newReturn;
    newReturn.id = 62;
    newReturn.name = "Room";
    newReturn.kind = TrackKind::returnTrack;
    stack.execute (std::make_unique<AddTrack> (std::move (newReturn)), p);

    stack.execute (std::make_unique<SetTrackGain> (1, 3.0), p);
    stack.execute (std::make_unique<SetTrackPan> (1, -0.5), p);
    stack.execute (std::make_unique<SetTrackMute> (1, true), p);
    stack.execute (std::make_unique<SetTrackSolo> (2, false), p);
    stack.execute (std::make_unique<SetTrackSolo> (50, true), p);
    stack.execute (std::make_unique<SetTrackOutput> (1, 0), p);
    stack.execute (std::make_unique<SetTrackSend> (1, 60, 0.0), p);
    stack.execute (std::make_unique<SetTrackSend> (1, 61, 1.0), p);
    stack.execute (std::make_unique<SetTrackSend> (1, 62, 0.3), p);
    stack.execute (std::make_unique<SetTrackInserts> (1, std::vector<Insert> {}), p);
    stack.execute (std::make_unique<SetTrackStrip> (1, ChannelStrip {}), p);
    stack.execute (std::make_unique<SetMasterGain> (4.0), p);

    Placement moved;
    moved.start = 5'000;
    moved.length = 1'000;
    stack.execute (std::make_unique<SetPlacement> (1, moved), p);

    const auto changed = serialise (p);
    const auto depth = stack.depth();

    stack.execute (std::make_unique<RecallSnapshot> (1), p);

    // One step, not one per track/field.
    REQUIRE_EQ (stack.depth(), depth + 1);
    REQUIRE_EQ (stack.undoName(), std::string ("RecallSnapshot"));
    REQUIRE (stack.redoName().empty());

    const Track* a = p.findTrack (1);
    REQUIRE (a != nullptr);
    REQUIRE_EQ (a->gainDb, -6.0);
    REQUIRE_EQ (a->pan, 0.25);
    REQUIRE (! a->mute);
    REQUIRE (! a->solo);
    REQUIRE_EQ (a->output, TrackId { 50 });
    REQUIRE_EQ (a->sends.size(), std::size_t { 2 });
    REQUIRE_EQ (a->sends[0].target, TrackId { 60 });
    REQUIRE_EQ (a->sends[0].gain, 0.5);
    REQUIRE_EQ (a->sends[1].target, TrackId { 61 });
    REQUIRE_EQ (a->sends[1].gain, 0.25);
    REQUIRE_EQ (a->inserts.size(), std::size_t { 1 });
    REQUIRE_EQ (a->inserts[0].id, InsertId { 7 });
    REQUIRE_EQ (a->inserts[0].state, std::string ("chunk"));
    REQUIRE (a->strip.eq.on);
    REQUIRE_EQ (a->strip.eq.state, std::string ("lowGain=3\n"));

    REQUIRE (p.findTrack (2)->mute);
    REQUIRE_EQ (p.findTrack (2)->solo, true);
    REQUIRE_EQ (p.findTrack (50)->gainDb, -3.0);
    REQUIRE_EQ (p.masterGainDb(), -2.0);

    // Clips are not part of a snapshot: the moved clip stays moved.
    REQUIRE_EQ (p.findClip (1)->placement.start, std::int64_t { 5'000 });
    REQUIRE_EQ (p.findSnapshot (1)->tracks.size(), std::size_t { 5 });

    // Undo is one step and restores every changed field byte-identically.
    REQUIRE (stack.undo (p));
    REQUIRE_MSG (serialise (p) == changed, "undo of a recall must restore the changed mix");

    // Redo puts the snapshot mix back.
    REQUIRE (stack.redo (p));
    REQUIRE_EQ (p.findTrack (1)->gainDb, -6.0);
    REQUIRE_EQ (p.masterGainDb(), -2.0);
    REQUIRE_EQ (p.findTrack (1)->output, TrackId { 50 });
}

PHREE_TEST (snapshot_recall_skips_deleted_tracks)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack (1, "A");
    UndoStack stack;

    addTrack (p, stack, 2, "B");

    Track group;
    group.id = 50;
    group.name = "Group";
    group.kind = TrackKind::group;
    stack.execute (std::make_unique<AddTrack> (std::move (group)), p);

    Track returnTrack;
    returnTrack.id = 60;
    returnTrack.name = "Verb";
    returnTrack.kind = TrackKind::returnTrack;
    stack.execute (std::make_unique<AddTrack> (std::move (returnTrack)), p);

    stack.execute (std::make_unique<SetTrackGain> (1, -6.0), p);
    stack.execute (std::make_unique<SetTrackGain> (2, -12.0), p);
    stack.execute (std::make_unique<SetTrackOutput> (1, 50), p);
    stack.execute (std::make_unique<SetTrackSend> (1, 60, 0.5), p);
    stack.execute (std::make_unique<CaptureSnapshot> (1, "Mix A"), p);

    // Remove B, then leave the group so it can be deleted, then delete the
    // return as well. The snapshot now names three tracks that are gone.
    stack.execute (std::make_unique<RemoveTrack> (2), p);
    stack.execute (std::make_unique<SetTrackOutput> (1, 0), p);
    stack.execute (std::make_unique<RemoveTrack> (50), p);
    stack.execute (std::make_unique<RemoveTrack> (60), p);
    stack.execute (std::make_unique<SetTrackGain> (1, 3.0), p);

    const auto depth = stack.depth();
    stack.execute (std::make_unique<RecallSnapshot> (1), p);

    REQUIRE_EQ (stack.depth(), depth + 1);
    REQUIRE_EQ (p.findTrack (1)->gainDb, -6.0);

    // Deleted output and send targets are dropped; nothing is resurrected.
    REQUIRE_EQ (p.findTrack (1)->output, TrackId { 0 });
    REQUIRE (p.findTrack (1)->sends.empty());
    REQUIRE (p.findTrack (2) == nullptr);
    REQUIRE (p.findTrack (50) == nullptr);
    REQUIRE (p.findTrack (60) == nullptr);

    REQUIRE (stack.undo (p));
    REQUIRE_EQ (p.findTrack (1)->gainDb, 3.0);
    REQUIRE_EQ (p.findTrack (1)->output, TrackId { 0 });
}

PHREE_TEST (snapshot_names_are_unique_and_bounded)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    const auto rejected = [&p, &stack] (std::unique_ptr<Command> command)
    {
        const auto depth = stack.depth();
        stack.execute (std::move (command), p);
        return stack.depth() == depth;
    };

    REQUIRE (rejected (std::make_unique<CaptureSnapshot> (1, "")));
    REQUIRE (rejected (std::make_unique<CaptureSnapshot> (0, "zero")));

    // 64 UTF-8 bytes is the cap (the same byte rule as a track name).
    const std::string name64 (64, 'a');
    stack.execute (std::make_unique<CaptureSnapshot> (1, name64), p);
    REQUIRE (p.findSnapshot (1) != nullptr);

    REQUIRE (rejected (std::make_unique<CaptureSnapshot> (2, name64)));   // duplicate name
    REQUIRE (rejected (std::make_unique<CaptureSnapshot> (1, "other")));  // duplicate id

    std::string name65 (65, 'b');
    REQUIRE (rejected (std::make_unique<CaptureSnapshot> (2, name65)));   // one byte too long

    // A multibyte name is bounded in bytes, not glyphs: 33 x U+015F = 66.
    std::string multibyte;
    for (int i = 0; i < 33; ++i)
        multibyte += "\xC5\x9F";
    REQUIRE_EQ (multibyte.size(), std::size_t { 66 });
    REQUIRE (rejected (std::make_unique<CaptureSnapshot> (2, multibyte)));

    // Fill to maxSnapshots; the next capture is rejected.
    for (SnapshotId id = 2; id <= static_cast<SnapshotId> (maxSnapshots); ++id)
        stack.execute (std::make_unique<CaptureSnapshot> (id, "Mix " + std::to_string (id)), p);

    REQUIRE_EQ (p.snapshots().size(), maxSnapshots);
    REQUIRE (rejected (std::make_unique<CaptureSnapshot> (maxSnapshots + 1, "One too many")));

    // Update recaptures in place (same id and name) and undoes.
    stack.execute (std::make_unique<SetTrackGain> (1, -9.0), p);
    stack.execute (std::make_unique<UpdateSnapshot> (1), p);
    REQUIRE_EQ (p.findSnapshot (1)->tracks[0].gainDb, -9.0);
    REQUIRE_EQ (p.findSnapshot (1)->name, name64);

    REQUIRE (stack.undo (p));
    REQUIRE_EQ (p.findSnapshot (1)->tracks[0].gainDb, 0.0);
    REQUIRE (stack.redo (p));
    REQUIRE_EQ (p.findSnapshot (1)->tracks[0].gainDb, -9.0);

    // Delete and undo bring the whole capture back.
    REQUIRE (stack.undo (p));   // undo the update again, so the deleted mix is 0 dB
    stack.execute (std::make_unique<DeleteSnapshot> (2), p);
    REQUIRE (p.findSnapshot (2) == nullptr);
    REQUIRE_EQ (p.snapshots().size(), maxSnapshots - 1);

    REQUIRE (stack.undo (p));
    REQUIRE (p.findSnapshot (2) != nullptr);
    REQUIRE_EQ (p.snapshots().size(), maxSnapshots);
}
