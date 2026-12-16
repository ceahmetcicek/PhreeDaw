// Routing tests (ADR 0047): track kinds, group output, post-fader sends,
// solo/mute audibility and the removal rules that keep the graph acyclic.

#include "Helpers.h"
#include "Test.h"

#include <phree/model/Commands.h>
#include <phree/model/UndoStack.h>

#include <memory>
#include <string>

using namespace phree::model;
using namespace phree::test;

namespace
{

Track makeBus (TrackId id, TrackKind kind, std::string name)
{
    Track track;
    track.id = id;
    track.kind = kind;
    track.name = std::move (name);
    return track;
}

void addBus (Project& project, UndoStack& stack, TrackId id, TrackKind kind, std::string name)
{
    stack.execute (std::make_unique<AddTrack> (makeBus (id, kind, std::move (name))), project);
}

} // namespace

PHREE_TEST (track_kinds_are_ordered_normal_group_return)
{
    Project project;
    UndoStack stack;

    addTrack (project, stack, 1, "a");
    addTrack (project, stack, 2, "b");
    addBus (project, stack, 10, TrackKind::returnTrack, "return a");
    addBus (project, stack, 5, TrackKind::group, "group a");

    // A normal track added after the buses still lands before them, so a
    // timeline/launcher lane index stays equal to its project-track index.
    addTrack (project, stack, 3, "c");

    const auto& tracks = project.tracks();
    REQUIRE_EQ (tracks.size(), std::size_t { 5 });
    REQUIRE_EQ (tracks[0].id, TrackId { 1 });
    REQUIRE_EQ (tracks[1].id, TrackId { 2 });
    REQUIRE_EQ (tracks[2].id, TrackId { 3 });
    REQUIRE_EQ (tracks[3].id, TrackId { 5 });
    REQUIRE_EQ (tracks[4].id, TrackId { 10 });

    REQUIRE_EQ (project.normalTrackCount(), std::size_t { 3 });
    REQUIRE (tracks[3].kind == TrackKind::group);
    REQUIRE (tracks[4].kind == TrackKind::returnTrack);
    REQUIRE_EQ (tracks[0].output, TrackId { 0 });
    REQUIRE (tracks[0].sends.empty());

    // A bus cannot carry an instrument; clips are rejected by AddClip.
    Track withInstrument = makeBus (20, TrackKind::group, "bad");
    withInstrument.instrument = "kick";
    stack.execute (std::make_unique<AddTrack> (std::move (withInstrument)), project);
    REQUIRE (project.findTrack (20) == nullptr);

    addClip (project, stack, 5, makeClip (1, 0, 100));
    REQUIRE (project.findClip (1) == nullptr);

    // The AddTrack undo removes the normal track again; order stays valid.
    REQUIRE (stack.undo (project));
    REQUIRE (project.findTrack (3) == nullptr);
    REQUIRE_EQ (project.normalTrackCount(), std::size_t { 2 });
}

PHREE_TEST (group_output_is_validated_and_acyclic)
{
    Project project;
    UndoStack stack;

    addTrack (project, stack, 1, "a");
    addTrack (project, stack, 2, "b");
    addBus (project, stack, 5, TrackKind::group, "group a");
    addBus (project, stack, 6, TrackKind::group, "group b");
    addBus (project, stack, 10, TrackKind::returnTrack, "return");

    stack.execute (std::make_unique<SetTrackOutput> (1, 5), project);
    REQUIRE_EQ (project.findTrack (1)->output, TrackId { 5 });

    // Groups may feed groups, but not themselves or a cycle.
    stack.execute (std::make_unique<SetTrackOutput> (5, 6), project);
    REQUIRE_EQ (project.findTrack (5)->output, TrackId { 6 });

    const std::string beforeCycle = serialise (project);
    const auto depth = stack.depth();
    stack.execute (std::make_unique<SetTrackOutput> (6, 5), project);
    REQUIRE_EQ (stack.depth(), depth);                       // rejected
    REQUIRE_EQ (serialise (project), beforeCycle);           // unchanged

    stack.execute (std::make_unique<SetTrackOutput> (5, 5), project);
    REQUIRE_EQ (project.findTrack (5)->output, TrackId { 6 });

    // Targets must be groups; returns always go to master.
    stack.execute (std::make_unique<SetTrackOutput> (2, 1), project);
    REQUIRE_EQ (project.findTrack (2)->output, TrackId { 0 });
    stack.execute (std::make_unique<SetTrackOutput> (2, 999), project);
    REQUIRE_EQ (project.findTrack (2)->output, TrackId { 0 });
    stack.execute (std::make_unique<SetTrackOutput> (10, 5), project);
    REQUIRE_EQ (project.findTrack (10)->output, TrackId { 0 });

    // Undo restores the exact previous output; redo applies the new one.
    REQUIRE (stack.undo (project));
    REQUIRE_EQ (project.findTrack (5)->output, TrackId { 0 });

    REQUIRE (stack.redo (project));
    REQUIRE_EQ (project.findTrack (5)->output, TrackId { 6 });
}

PHREE_TEST (sends_are_sorted_bounded_and_reversible)
{
    Project project;
    UndoStack stack;

    addTrack (project, stack, 1, "a");
    addBus (project, stack, 5, TrackKind::group, "group");
    addBus (project, stack, 10, TrackKind::returnTrack, "return a");
    addBus (project, stack, 11, TrackKind::returnTrack, "return b");

    // Inserted out of order; the list stays sorted by target.
    stack.execute (std::make_unique<SetTrackSend> (1, 11, 1.5), project);
    stack.execute (std::make_unique<SetTrackSend> (1, 10, 0.5), project);

    const auto& sends = project.findTrack (1)->sends;
    REQUIRE_EQ (sends.size(), std::size_t { 2 });
    REQUIRE_EQ (sends[0].target, TrackId { 10 });
    REQUIRE (sends[0].gain == 0.5);
    REQUIRE_EQ (sends[1].target, TrackId { 11 });
    REQUIRE (sends[1].gain == 1.5);

    // Re-setting one send replaces its gain without duplicating it.
    stack.execute (std::make_unique<SetTrackSend> (1, 10, 0.75), project);
    REQUIRE_EQ (project.findTrack (1)->sends.size(), std::size_t { 2 });
    REQUIRE (project.findTrack (1)->sends[0].gain == 0.75);

    // Invalid sources/targets/gains are rejected.
    const auto depth = stack.depth();
    stack.execute (std::make_unique<SetTrackSend> (1, 5, 0.5), project);   // group target
    stack.execute (std::make_unique<SetTrackSend> (10, 11, 0.5), project); // return source
    stack.execute (std::make_unique<SetTrackSend> (1, 999, 0.5), project);
    stack.execute (std::make_unique<SetTrackSend> (1, 10, -0.1), project);
    stack.execute (std::make_unique<SetTrackSend> (1, 10, maxSendGain + 0.1), project);
    REQUIRE_EQ (stack.depth(), depth);

    // Gain 0 removes the send; undo restores it.
    stack.execute (std::make_unique<SetTrackSend> (1, 10, 0.0), project);
    REQUIRE_EQ (project.findTrack (1)->sends.size(), std::size_t { 1 });
    REQUIRE_EQ (project.findTrack (1)->sends[0].target, TrackId { 11 });

    REQUIRE (stack.undo (project));
    REQUIRE_EQ (project.findTrack (1)->sends.size(), std::size_t { 2 });
    REQUIRE (project.findTrack (1)->sends[0].gain == 0.75);

    REQUIRE (stack.redo (project));
    REQUIRE_EQ (project.findTrack (1)->sends.size(), std::size_t { 1 });

    // Groups may send too; returns may not.
    stack.execute (std::make_unique<SetTrackSend> (5, 10, 0.25), project);
    REQUIRE_EQ (project.findTrack (5)->sends.size(), std::size_t { 1 });
}

PHREE_TEST (solo_and_mute_follow_the_output_chain)
{
    Project project;
    UndoStack stack;

    addTrack (project, stack, 1, "a");
    addTrack (project, stack, 2, "b");
    addBus (project, stack, 5, TrackKind::group, "group");
    addBus (project, stack, 10, TrackKind::returnTrack, "return");

    stack.execute (std::make_unique<SetTrackOutput> (1, 5), project);
    stack.execute (std::make_unique<SetTrackOutput> (2, 5), project);
    stack.execute (std::make_unique<SetTrackSend> (1, 10, 1.0), project);

    REQUIRE (project.trackAudible (1));
    REQUIRE (project.trackAudible (2));
    REQUIRE (project.trackAudible (5));
    REQUIRE (project.trackAudible (10));

    // Soloing a child keeps its group open and silences its sibling.
    stack.execute (std::make_unique<SetTrackSolo> (1, true), project);
    REQUIRE (project.trackAudible (1));
    REQUIRE (! project.trackAudible (2));
    REQUIRE (project.trackAudible (5));
    REQUIRE (project.trackAudible (10)); // returns ignore solo

    // Soloing the group opens both children.
    stack.execute (std::make_unique<SetTrackSolo> (1, false), project);
    stack.execute (std::make_unique<SetTrackSolo> (5, true), project);
    REQUIRE (project.trackAudible (1));
    REQUIRE (project.trackAudible (2));
    REQUIRE (project.trackAudible (5));

    // Muting the group silences every descendant, solo or not.
    stack.execute (std::make_unique<SetTrackMute> (5, true), project);
    REQUIRE (! project.trackAudible (1));
    REQUIRE (! project.trackAudible (2));
    REQUIRE (! project.trackAudible (5));
    REQUIRE (project.trackAudible (10));

    // Mute wins over solo; a muted return is silent.
    stack.execute (std::make_unique<SetTrackMute> (5, false), project);
    stack.execute (std::make_unique<SetTrackMute> (1, true), project);
    REQUIRE (! project.trackAudible (1));
    REQUIRE (project.trackAudible (2));

    stack.execute (std::make_unique<SetTrackMute> (10, true), project);
    REQUIRE (! project.trackAudible (10));
}

PHREE_TEST (removing_buses_respects_children_and_sends)
{
    Project project;
    UndoStack stack;

    addTrack (project, stack, 1, "a");
    addBus (project, stack, 5, TrackKind::group, "group");
    addBus (project, stack, 10, TrackKind::returnTrack, "return");

    stack.execute (std::make_unique<SetTrackOutput> (1, 5), project);
    stack.execute (std::make_unique<SetTrackSend> (1, 10, 0.5), project);

    // A group with a child cannot be removed.
    const std::string before = serialise (project);
    stack.execute (std::make_unique<RemoveTrack> (5), project);
    REQUIRE (project.findTrack (5) != nullptr);
    REQUIRE_EQ (serialise (project), before);

    // Removing a return prunes the sends that pointed at it...
    stack.execute (std::make_unique<RemoveTrack> (10), project);
    REQUIRE (project.findTrack (10) == nullptr);
    REQUIRE (project.findTrack (1)->sends.empty());

    // ...and undo restores both the return and the exact send.
    REQUIRE (stack.undo (project));
    REQUIRE (project.findTrack (10) != nullptr);
    REQUIRE_EQ (project.findTrack (1)->sends.size(), std::size_t { 1 });
    REQUIRE_EQ (project.findTrack (1)->sends[0].target, TrackId { 10 });
    REQUIRE (project.findTrack (1)->sends[0].gain == 0.5);

    // Removing the child frees the group; undo restores its routing.
    stack.execute (std::make_unique<RemoveTrack> (1), project);
    REQUIRE (project.findTrack (1) == nullptr);
    REQUIRE (project.findTrack (5) != nullptr);

    REQUIRE (stack.undo (project));
    REQUIRE_EQ (project.findTrack (1)->output, TrackId { 5 });
    REQUIRE_EQ (project.findTrack (1)->sends.size(), std::size_t { 1 });
}
