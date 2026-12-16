// Adım sekanslayıcı ızgarasının saf mantık testleri (ADR 0089).

#include "StepGrid.h"

#include "Test.h"

#include <cmath>
#include <cstddef>

namespace model = phree::model;

using namespace phree::m3;
using namespace phree::test;

namespace
{
    constexpr double kTolerance = 1.0e-9;

    model::Pattern makePattern (double lengthBeats = 4.0)
    {
        model::Pattern pattern;
        pattern.id = 42;
        pattern.lengthBeats = lengthBeats;
        return pattern;
    }

    model::Note makeNote (double beat, double length, int pitch, float velocity)
    {
        model::Note note;
        note.beat = beat;
        note.length = length;
        note.pitch = pitch;
        note.velocity = velocity;
        return note;
    }

    bool nearlyEqual (double a, double b)
    {
        return std::abs (a - b) <= kTolerance;
    }
} // namespace

PHREE_TEST (step_grid_toggles_notes_on_and_off)
{
    const auto pattern = makePattern (4.0);
    REQUIRE (! stepIsOn (pattern, 0, 0, 0, 4.0));

    const auto added = toggleStep (pattern, 0, 0, 0, 4.0);

    REQUIRE (added.notes.size() == 1);
    REQUIRE (added.notes[0].pitch == 60);
    REQUIRE_MSG (nearlyEqual (added.notes[0].beat, 0.0), "nota 0.0 beat'te başlamalı");
    REQUIRE_MSG (nearlyEqual (added.notes[0].length, 0.25), "nota 16'lık olmalı");
    REQUIRE_MSG (std::abs (added.notes[0].velocity - 0.8f) <= 1.0e-5f,
                 "yeni adımın hızı 0.8 olmalı");
    REQUIRE (stepIsOn (added, 0, 0, 0, 4.0));
    REQUIRE (! stepIsOn (added, 1, 0, 0, 4.0));

    REQUIRE (added.id == pattern.id);
    REQUIRE (nearlyEqual (added.lengthBeats, pattern.lengthBeats));

    const auto removed = toggleStep (added, 0, 0, 0, 4.0);

    REQUIRE (removed.notes.empty());
    REQUIRE (! stepIsOn (removed, 0, 0, 0, 4.0));
    REQUIRE (removed.id == pattern.id);
    REQUIRE (nearlyEqual (removed.lengthBeats, pattern.lengthBeats));
}

PHREE_TEST (step_grid_maps_bars_and_time_signatures)
{
    REQUIRE (stepsInBar (4.0) == 16);
    REQUIRE (stepsInBar (3.0) == 12);

    REQUIRE_MSG (nearlyEqual (stepBeat (1, 0, 3.0), 3.0),
                 "3/4'te ikinci ölçünün ilk adımı 3.0 beat olmalı");
    REQUIRE_MSG (nearlyEqual (stepBeat (1, 11, 3.0), 5.75),
                 "3/4'te ikinci ölçünün son adımı 5.75 beat olmalı");

    const auto pattern = makePattern (6.0);
    REQUIRE (barsInPattern (pattern, 3.0) == 2);
    REQUIRE (barsInPattern (pattern, 4.0) == 2);

    // Kabul ölçütü 4: iki barlık 4/4 pattern'de BAR 2 / adım 0 -> 4.0 beat.
    const auto twoBars = toggleStep (makePattern (8.0), 0, 1, 0, 4.0);
    REQUIRE (twoBars.notes.size() == 1);
    REQUIRE_MSG (nearlyEqual (twoBars.notes[0].beat, 4.0),
                 "ikinci ölçünün ilk adımı 4/4'te 4.0 beat olmalı");
    REQUIRE (stepIsOn (twoBars, 0, 1, 0, 4.0));
}

PHREE_TEST (step_grid_velocity_cycles_and_only_when_on)
{
    const auto pattern = makePattern (4.0);

    // Kapalı adımda sağ tık no-op.
    REQUIRE (cycleStepVelocity (pattern, 0, 0, 0, 4.0) == pattern);

    auto edited = toggleStep (pattern, 0, 0, 0, 4.0);
    REQUIRE_MSG (std::abs (stepVelocity (edited, 0, 0, 0, 4.0) - 0.8f) <= 1.0e-5f,
                 "yeni adım 0.8 ile başlamalı");

    // 0.8 -> 0.4 -> 0.7 -> 1.0 -> 0.4
    const float expected[] = { 0.4f, 0.7f, 1.0f, 0.4f };

    for (const float velocity : expected)
    {
        edited = cycleStepVelocity (edited, 0, 0, 0, 4.0);

        REQUIRE_MSG (std::abs (stepVelocity (edited, 0, 0, 0, 4.0) - velocity) <= 1.0e-5f,
                     "velocity döngüsü 0.4 -> 0.7 -> 1.0 -> 0.4 olmalı");
    }
}

PHREE_TEST (step_grid_toggle_off_removes_longer_notes)
{
    auto pattern = makePattern (4.0);
    pattern.notes.push_back (makeNote (0.0, 1.0, 60, 0.9f));

    REQUIRE_MSG (stepIsOn (pattern, 0, 0, 0, 4.0),
                 "uzun nota da adımı açık göstermeli");

    const auto edited = toggleStep (pattern, 0, 0, 0, 4.0);

    REQUIRE_MSG (edited.notes.empty(),
                 "adım kapatılınca o başlangıçtaki uzun nota da silinmeli");
    REQUIRE (edited.id == pattern.id);
    REQUIRE (nearlyEqual (edited.lengthBeats, pattern.lengthBeats));
}

PHREE_TEST (step_grid_keeps_pattern_valid)
{
    auto pattern = makePattern (4.0);
    pattern.notes.push_back (makeNote (0.25, 0.5, 62, 0.3f));
    pattern.notes.push_back (makeNote (1.5, 0.25, 64, 0.6f));
    pattern.notes.push_back (makeNote (2.0, 1.0, 60, 0.9f));

    auto edited = toggleStep (pattern, 1, 0, 9, 4.0);       // D4, 2.25 beat
    edited = cycleStepVelocity (edited, 1, 0, 9, 4.0);
    edited = toggleStep (edited, 3, 0, 15, 4.0);            // F4, 3.75 beat

    REQUIRE_MSG (model::isValid (edited), "sonuç geçerli bir pattern olmalı");

    auto canonical = edited;
    model::sortNotes (canonical.notes);
    REQUIRE_MSG (edited == canonical, "notalar kanonik sırada olmalı");
}
