// Project document tests: the non-overlap invariant, lookup, ordering,
// canPlace. Policy note: this stream *rejects* overlapping operations
// (the command is discarded and the project is unchanged) — it never
// silently shifts or resolves them.

#include "Helpers.h"
#include "Test.h"

#include <phree/model/Clip.h>
#include <phree/model/Commands.h>
#include <phree/model/UndoStack.h>

#include <memory>

using namespace phree::model;

PHREE_TEST (overlap_policy_is_reject_not_resolve)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    stack.execute (std::make_unique<AddClip> (1, makeClip (1, 0, 1000)), p);
    REQUIRE (p.findClip (1) != nullptr);
    const std::string afterFirst = serialise (p);

    // Half-overlapping: rejected. The test states the policy explicitly —
    // nothing is trimmed, moved or split.
    stack.execute (std::make_unique<AddClip> (1, makeClip (2, 500, 1000)), p);
    REQUIRE_MSG (p.findClip (2) == nullptr,
                 "overlapping add must be REJECTED (policy: reject, not resolve)");
    REQUIRE_EQ (p.clipCount(), std::size_t { 1 });
    REQUIRE_EQ (stack.depth(), std::size_t { 1 }); // rejected command is not on the stack
    REQUIRE_EQ (serialise (p), afterFirst);        // first clip untouched

    // Fully containing: rejected.
    stack.execute (std::make_unique<AddClip> (1, makeClip (3, -0, 50'000)), p);
    REQUIRE (p.findClip (3) == nullptr);

    // Identical span: rejected.
    stack.execute (std::make_unique<AddClip> (1, makeClip (4, 0, 1000)), p);
    REQUIRE (p.findClip (4) == nullptr);

    // Touching edges is legal (half-open intervals).
    stack.execute (std::make_unique<AddClip> (1, makeClip (5, 1000, 500)), p);
    REQUIRE_MSG (p.findClip (5) != nullptr, "touching clips must be allowed");

    // Zero-length clip: invalid placement, rejected.
    stack.execute (std::make_unique<AddClip> (1, makeClip (6, 2000, 0)), p);
    REQUIRE (p.findClip (6) == nullptr);

    // Negative start: rejected.
    stack.execute (std::make_unique<AddClip> (1, makeClip (7, -10, 100)), p);
    REQUIRE (p.findClip (7) == nullptr);

    // Moving into an overlap is equally rejected, with the clip staying put.
    const std::string beforeBadMove = serialise (p);
    stack.execute (std::make_unique<MoveClip> (1, 600), p); // inside clip 1's old... clip 1 is [0,1000)
    REQUIRE_MSG (p.findClip (1)->placement.start == 0, "overlapping move must be rejected");
    REQUIRE_EQ (serialise (p), beforeBadMove);
}

PHREE_TEST (overlap_invariant_holds_per_track)
{
    using namespace phree::test;

    Project p;
    UndoStack stack;
    addTrack (p, stack, 1, "a");
    addTrack (p, stack, 2, "b");

    // Same span on different tracks is fine — the invariant is per track.
    addClip (p, stack, 1, makeClip (1, 0, 500));
    addClip (p, stack, 2, makeClip (2, 0, 500));
    REQUIRE (p.findClip (1) != nullptr);
    REQUIRE (p.findClip (2) != nullptr);

    // ...but not on the same track.
    stack.execute (std::make_unique<AddClip> (2, makeClip (3, 250, 500)), p);
    REQUIRE (p.findClip (3) == nullptr);

    // Removing the occupant frees the span again.
    stack.execute (std::make_unique<RemoveClip> (1), p);
    stack.execute (std::make_unique<AddClip> (1, makeClip (4, 250, 500)), p);
    REQUIRE (p.findClip (4) != nullptr);
}

PHREE_TEST (clip_lookup_and_track_membership)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;

    // Insert out of timeline order; the track's clip list must come out
    // sorted by start regardless of insertion order.
    addClip (p, stack, 1, makeClip (7, 400, 100));
    addClip (p, stack, 1, makeClip (3, 0, 100));
    addClip (p, stack, 1, makeClip (5, 200, 100));

    const auto* order = p.clipsOn (1);
    REQUIRE (order != nullptr);
    REQUIRE_EQ (order->size(), std::size_t { 3 });
    REQUIRE_EQ ((*order)[0], ClipId { 3 });
    REQUIRE_EQ ((*order)[1], ClipId { 5 });
    REQUIRE_EQ ((*order)[2], ClipId { 7 });

    // findClip / trackOf answers for known and unknown ids.
    REQUIRE (p.findClip (5) != nullptr);
    REQUIRE_EQ (p.findClip (5)->placement.start, std::int64_t { 200 });
    REQUIRE (p.findClip (999) == nullptr);
    REQUIRE (p.findClip (0) == nullptr);

    const auto trackOfFive = p.trackOf (5);
    REQUIRE (trackOfFive.has_value());
    REQUIRE_EQ (*trackOfFive, TrackId { 1 });
    REQUIRE (! p.trackOf (999).has_value());

    // Removing the middle clip keeps the list sorted and neighbours intact.
    stack.execute (std::make_unique<RemoveClip> (5), p);
    order = p.clipsOn (1);
    REQUIRE_EQ (order->size(), std::size_t { 2 });
    REQUIRE_EQ ((*order)[0], ClipId { 3 });
    REQUIRE_EQ ((*order)[1], ClipId { 7 });

    // The freed span can be reused.
    addClip (p, stack, 1, makeClip (9, 200, 100));
    REQUIRE (p.findClip (9) != nullptr);
}

PHREE_TEST (canPlace_answers_without_mutating)
{
    using namespace phree::test;

    Project p = projectWithEmptyTrack();
    UndoStack stack;
    addClip (p, stack, 1, makeClip (1, 0, 1000));

    REQUIRE (p.canPlace (1, 1000, 500));          // after: fits
    REQUIRE (! p.canPlace (1, 500, 1000));        // overlaps
    REQUIRE (! p.canPlace (1, 0, 1000));          // identical span
    REQUIRE (p.canPlace (1, 1000, 500, 1));       // ignoring clip 1 itself: fits

    REQUIRE (! p.canPlace (99, 0, 10));           // unknown track
    REQUIRE (! p.canPlace (1, -5, 10));           // negative start
    REQUIRE (! p.canPlace (1, 0, 0));             // zero length

    // canPlace must not have touched the project.
    REQUIRE_EQ (p.clipCount(), std::size_t { 1 });
    REQUIRE_EQ (p.findClip (1)->placement.start, std::int64_t { 0 });
}

PHREE_TEST (clip_field_validity_rules)
{
    // Loop: inert while disabled, strict while enabled.
    REQUIRE (isValid (Loop { false, 0, 0 }));
    REQUIRE (isValid (Loop { false, 999, -5 }));   // inert garbage still inert
    REQUIRE (isValid (Loop { true, 0, 1 }));
    REQUIRE (! isValid (Loop { true, 10, 10 }));   // empty slice
    REQUIRE (! isValid (Loop { true, -1, 10 }));   // negative start
    REQUIRE (! isValid (Loop { true, 10, 5 }));    // inverted

    // Placement: positive length, non-negative start, no end overflow.
    REQUIRE (isValid (Placement { 0, 1 }));
    REQUIRE (! isValid (Placement { 0, 0 }));
    REQUIRE (! isValid (Placement { -1, 10 }));
    REQUIRE (! isValid (Placement { 9'000'000'000'000'000'000LL, 9'000'000'000'000'000'000LL }));
}
