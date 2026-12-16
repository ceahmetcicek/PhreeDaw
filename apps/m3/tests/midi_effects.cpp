// MIDI efektleri (ADR 0090): ölçek sabitleme, nota tekrarı ve gecikme,
// model::Pattern üzerinde saf düzenlemelerdir. Geçerli kalmalı, döngüyü
// korumalı ve proje/undo yolunu piano roll'un tek SetPattern commit'ine
// bırakmalıdır.

#include "PatternEdit.h"

#include "Test.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    model::Pattern makePattern (std::initializer_list<model::Note> notes,
                                double lengthBeats = 4.0)
    {
        model::Pattern pattern;
        pattern.id = 1;
        pattern.lengthBeats = lengthBeats;
        pattern.notes = notes;
        return pattern;
    }
} // namespace

PHREE_TEST (midi_effects_scale_snap_moves_to_nearest_degree)
{
    const auto pattern = makePattern ({ { 0.0, 0.25, 61, 0.8f },
                                        { 0.5, 0.25, 63, 0.8f },
                                        { 1.0, 0.25, 66, 0.8f },
                                        { 1.5, 0.25, 68, 0.8f } });

    const auto snapped = snapNotesToScale (pattern, {}, 0, MelodyScale::major);

    // Eşit uzaklık (iki komşudan da yarım ses) aşağı yuvarlanır.
    REQUIRE_EQ (snapped.notes[0].pitch, 60);
    REQUIRE_EQ (snapped.notes[1].pitch, 62);
    REQUIRE_EQ (snapped.notes[2].pitch, 65);
    REQUIRE_EQ (snapped.notes[3].pitch, 67);
}

PHREE_TEST (midi_effects_scale_snap_leaves_scale_notes_alone)
{
    static const int pitches[] { 60, 62, 64, 65, 67, 69, 71, 72 };

    model::Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 4.0;

    for (int i = 0; i < 8; ++i)
        pattern.notes.push_back ({ (double) i * 0.25, 0.25, pitches[i], 0.8f });

    const auto snapped = snapNotesToScale (pattern, {}, 0, MelodyScale::major);

    for (int i = 0; i < 8; ++i)
        REQUIRE_EQ (snapped.notes[(std::size_t) i].pitch, pitches[i]);

    REQUIRE (snapped == pattern);
}

PHREE_TEST (midi_effects_scale_snap_honours_root_and_scale)
{
    // D major: D and E are 62 and 64, C# (61) is the leading tone.
    const auto dMajor = snapNotesToScale (makePattern ({ { 0.0, 0.25, 62, 0.8f },
                                                         { 0.5, 0.25, 61, 0.8f },
                                                         { 1.0, 0.25, 63, 0.8f } }),
                                          {}, 2, MelodyScale::major);

    REQUIRE_EQ (dMajor.notes[0].pitch, 62);
    REQUIRE_EQ (dMajor.notes[1].pitch, 61);
    // D#, D ve E'ye birer yarım ses uzaklıktadır: eşitlik aşağı, D'ye (62)
    // yuvarlanır. (Görev metnindeki örnek 64 diyor; kural 62 verir.)
    REQUIRE_EQ (dMajor.notes[2].pitch, 62);

    // C pentatonik: C D E G A. F# (66) en yakın G (67).
    const auto pentatonic = snapNotesToScale (makePattern ({ { 0.0, 0.25, 66, 0.8f },
                                                             { 0.5, 0.25, 65, 0.8f } }),
                                              {}, 0, MelodyScale::pentatonic);

    REQUIRE_EQ (pentatonic.notes[0].pitch, 67);
    REQUIRE_EQ (pentatonic.notes[1].pitch, 64);
}

PHREE_TEST (midi_effects_scale_snap_only_selected)
{
    const auto pattern = makePattern ({ { 0.0, 0.25, 61, 0.8f },
                                        { 0.5, 0.25, 63, 0.8f } });

    const auto snapped = snapNotesToScale (pattern, { 0 }, 0, MelodyScale::major);

    REQUIRE_EQ (snapped.notes[0].pitch, 60);
    REQUIRE_EQ (snapped.notes[1].pitch, 63);
}

PHREE_TEST (midi_effects_repeat_adds_copies_to_cycle_end)
{
    const auto pattern = makePattern ({ { 0.0, 0.5, 60, 0.7f } });

    const auto quarter = repeatNotes (pattern, {}, 1.0);
    REQUIRE_EQ (quarter.notes.size(), (std::size_t) 4);

    for (int i = 0; i < 4; ++i)
    {
        REQUIRE_EQ (quarter.notes[(std::size_t) i].beat, (double) i);
        REQUIRE_EQ (quarter.notes[(std::size_t) i].length, 0.5);
        REQUIRE_EQ (quarter.notes[(std::size_t) i].velocity, 0.7f);
        REQUIRE_EQ (quarter.notes[(std::size_t) i].pitch, 60);
    }

    const auto eighth = repeatNotes (pattern, {}, 0.5);
    REQUIRE_EQ (eighth.notes.size(), (std::size_t) 8);

    for (int i = 0; i < 8; ++i)
        REQUIRE_EQ (eighth.notes[(std::size_t) i].beat, (double) i * 0.5);
}

PHREE_TEST (midi_effects_repeat_skips_copies_that_land_on_a_note)
{
    // S1'de görüldü: iki kaynak notanın kopyaları aynı başlangıca düşünce
    // nota iki kez çalıyordu.
    const auto pattern = makePattern ({ { 1.0, 0.25, 38, 0.8f },
                                        { 3.0, 0.25, 38, 0.8f } });

    const auto repeated = repeatNotes (pattern, {}, 0.5);

    REQUIRE_EQ (repeated.notes.size(), (std::size_t) 6);

    for (std::size_t i = 0; i < repeated.notes.size(); ++i)
        for (std::size_t j = i + 1; j < repeated.notes.size(); ++j)
            REQUIRE_MSG (! (repeated.notes[i].pitch == repeated.notes[j].pitch
                            && std::abs (repeated.notes[i].beat - repeated.notes[j].beat) < 1.0e-9),
                         "aynı pitch ve başlangıçta iki nota kaldı");

    for (const double beat : { 1.0, 1.5, 2.0, 2.5, 3.0, 3.5 })
        REQUIRE_MSG (std::any_of (repeated.notes.begin(), repeated.notes.end(),
                                  [beat] (const model::Note& note)
                                  {
                                      return note.pitch == 38
                                          && std::abs (note.beat - beat) < 1.0e-9;
                                  }),
                     "beklenen nota başlangıcı yok");
}

PHREE_TEST (midi_effects_repeat_skips_copies_past_the_end)
{
    const auto pattern = makePattern ({ { 3.5, 0.25, 60, 0.8f } });

    const auto quarter = repeatNotes (pattern, {}, 1.0);
    REQUIRE_EQ (quarter.notes.size(), (std::size_t) 1);
    REQUIRE_EQ (quarter.notes[0].beat, 3.5);

    // The copy at 4.0 is exactly on the cycle end: still not a start.
    const auto eighth = repeatNotes (pattern, {}, 0.5);
    REQUIRE_EQ (eighth.notes.size(), (std::size_t) 1);
}

PHREE_TEST (midi_effects_delay_wraps_into_cycle)
{
    const auto pattern = makePattern ({ { 3.0, 0.5, 60, 0.8f },
                                        { 0.5, 0.25, 64, 0.6f } });

    const auto delayed = delayNotes (pattern, {}, 1.0);

    REQUIRE_EQ (delayed.notes[0].beat, 0.0);
    REQUIRE_EQ (delayed.notes[0].length, 0.5);
    REQUIRE_EQ (delayed.notes[0].velocity, 0.8f);
    REQUIRE_EQ (delayed.notes[1].beat, 1.5);
    REQUIRE_EQ (delayed.notes[1].length, 0.25);
    REQUIRE_EQ (delayed.notes[1].velocity, 0.6f);
}

PHREE_TEST (midi_effects_delay_is_noop_for_zero)
{
    const auto pattern = makePattern ({ { 3.0, 0.5, 60, 0.8f },
                                        { 0.5, 0.25, 64, 0.6f } });

    REQUIRE (delayNotes (pattern, {}, 0.0) == pattern);
    REQUIRE (delayNotes (pattern, {}, -1.0) == pattern);
    REQUIRE (delayNotes (pattern, {}, std::numeric_limits<double>::quiet_NaN()) == pattern);
    REQUIRE (delayNotes (pattern, {}, std::numeric_limits<double>::infinity()) == pattern);
}

PHREE_TEST (midi_effects_delay_only_selected)
{
    const auto pattern = makePattern ({ { 3.0, 0.5, 60, 0.8f },
                                        { 0.5, 0.25, 64, 0.6f } });

    const auto delayed = delayNotes (pattern, { 1 }, 1.0);

    REQUIRE_EQ (delayed.notes[0].beat, 3.0);
    REQUIRE_EQ (delayed.notes[1].beat, 1.5);
}

PHREE_TEST (midi_effects_repeat_rejects_bad_steps)
{
    const auto pattern = makePattern ({ { 0.0, 0.25, 60, 0.8f } });

    REQUIRE (repeatNotes (pattern, {}, 0.0) == pattern);
    REQUIRE (repeatNotes (pattern, {}, -0.5) == pattern);
    REQUIRE (repeatNotes (pattern, {}, std::numeric_limits<double>::quiet_NaN()) == pattern);
    REQUIRE (repeatNotes (pattern, {}, std::numeric_limits<double>::infinity()) == pattern);
}

PHREE_TEST (midi_effects_results_stay_valid)
{
    auto pattern = makePattern ({ { 0.0, 1.0, 61, 0.8f },
                                  { 1.5, 0.5, 63, 0.5f },
                                  { 3.0, 0.75, 66, 1.0f } });

    auto snapped = snapNotesToScale (pattern, {}, 7, MelodyScale::minor);
    model::sortNotes (snapped.notes);
    REQUIRE (model::isValid (snapped));

    auto repeated = repeatNotes (pattern, {}, 0.25);
    model::sortNotes (repeated.notes);
    REQUIRE (model::isValid (repeated));

    auto delayed = delayNotes (pattern, {}, 2.5);
    model::sortNotes (delayed.notes);
    REQUIRE (model::isValid (delayed));

    // Nota sınırı, orijinalleri bozmak yerine kopya eklemeyi durdurur.
    model::Pattern full;
    full.id = 1;
    full.lengthBeats = 4.0;
    full.notes.assign (model::maxPatternNotes - 1, model::Note { 0.0, 0.25, 60, 0.8f });

    const auto capped = repeatNotes (full, {}, 0.25);
    REQUIRE_EQ (capped.notes.size(), model::maxPatternNotes);
    REQUIRE (model::isValid (capped));
}
