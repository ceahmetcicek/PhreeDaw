// MIDI dönüşümleri (ADR 0093): nota bağlama ve ızgarada ayırma.
// İkisi de model::Pattern üzerinde saf düzenlemedir; geçerli kalmalı,
// döngüyü korumalı ve piano roll'un tek SetPattern commit'ine bırakmalıdır.

#include "PatternEdit.h"

#include "Test.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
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

PHREE_TEST (note_join_merges_touching_same_pitch_notes)
{
    const auto pattern = makePattern ({ { 0.0, 0.5, 60, 0.6f },
                                        { 0.5, 0.5, 60, 0.9f } });

    const auto joined = joinNotes (pattern, {});

    REQUIRE_EQ (joined.notes.size(), (std::size_t) 1);
    REQUIRE_EQ (joined.notes[0].pitch, 60);
    REQUIRE (std::abs (joined.notes[0].beat - 0.0) < 1.0e-9);
    REQUIRE (std::abs (joined.notes[0].length - 1.0) < 1.0e-9);
    // Birleşen nota ilkinin velocity'sini taşır.
    REQUIRE (std::abs (joined.notes[0].velocity - 0.6f) < 1.0e-6f);
    REQUIRE (model::isValid (joined));
}

PHREE_TEST (note_join_merges_overlaps_and_chains)
{
    const auto pattern = makePattern ({ { 0.0, 0.5, 60, 0.8f },
                                        { 0.4, 0.5, 60, 0.8f },
                                        { 0.85, 0.35, 60, 0.8f } });

    const auto joined = joinNotes (pattern, {});

    REQUIRE_EQ (joined.notes.size(), (std::size_t) 1);
    REQUIRE (std::abs (joined.notes[0].beat) < 1.0e-9);
    REQUIRE (std::abs (joined.notes[0].length - 1.2) < 1.0e-9);
}

PHREE_TEST (note_join_leaves_gaps_and_other_pitches_alone)
{
    // Aralık var: birleşmez.
    const auto gapped = joinNotes (makePattern ({ { 0.0, 0.25, 60, 0.8f },
                                                  { 0.5, 0.25, 60, 0.8f } }), {});
    REQUIRE_EQ (gapped.notes.size(), (std::size_t) 2);

    // Uç uca ama farklı perde: birleşmez.
    const auto different = joinNotes (makePattern ({ { 0.0, 0.5, 60, 0.8f },
                                                     { 0.5, 0.5, 62, 0.8f } }), {});
    REQUIRE_EQ (different.notes.size(), (std::size_t) 2);
    REQUIRE_EQ (different.notes[1].pitch, 62);
}

PHREE_TEST (note_join_honours_selection)
{
    const auto pattern = makePattern ({ { 0.0, 0.5, 60, 0.8f },
                                        { 0.5, 0.5, 60, 0.8f },
                                        { 1.0, 0.5, 60, 0.8f } });

    // Yalnız ilk ikisi seçili: üçüncü ayrı kalır.
    const auto part = joinNotes (pattern, { 0, 1 });
    REQUIRE_EQ (part.notes.size(), (std::size_t) 2);
    REQUIRE (std::abs (part.notes[0].length - 1.0) < 1.0e-9);
    REQUIRE (std::abs (part.notes[1].beat - 1.0) < 1.0e-9);

    // Ortadaki seçili değilse zinciri keser: 0 ve 1 birleşmez.
    const auto barrier = joinNotes (pattern, { 0, 2 });
    REQUIRE_EQ (barrier.notes.size(), (std::size_t) 3);
}

PHREE_TEST (note_split_divides_a_note_at_each_grid_line)
{
    const auto pattern = makePattern ({ { 0.0, 1.0, 60, 0.7f } });

    const auto split = splitNotesAtGrid (pattern, {}, 0.25);

    REQUIRE_EQ (split.notes.size(), (std::size_t) 4);

    for (std::size_t i = 0; i < split.notes.size(); ++i)
    {
        REQUIRE_EQ (split.notes[i].pitch, 60);
        REQUIRE (std::abs (split.notes[i].velocity - 0.7f) < 1.0e-6f);
        REQUIRE (std::abs (split.notes[i].beat - (double) i * 0.25) < 1.0e-9);
        REQUIRE (std::abs (split.notes[i].length - 0.25) < 1.0e-9);
    }

    REQUIRE (model::isValid (split));
    REQUIRE_EQ (split.lengthBeats, pattern.lengthBeats);
}

PHREE_TEST (note_split_keeps_short_notes_and_stubs)
{
    // Izgara 1/4: 0.3 beat'lik nota bölünmez (kalan 0.05'lik kırıntı olurdu).
    const auto shortNote = splitNotesAtGrid (makePattern ({ { 0.0, 0.3, 60, 0.8f } }), {}, 0.25);
    REQUIRE_EQ (shortNote.notes.size(), (std::size_t) 1);

    // Izgara dışı başlangıç: parçalar yine en az bir adım olur.
    const auto offGrid = splitNotesAtGrid (makePattern ({ { 0.1, 0.8, 60, 0.8f } }), {}, 0.25);
    REQUIRE_EQ (offGrid.notes.size(), (std::size_t) 2);
    REQUIRE (std::abs (offGrid.notes[0].beat - 0.1) < 1.0e-9);
    REQUIRE (std::abs (offGrid.notes[0].length - 0.4) < 1.0e-9);
    REQUIRE (std::abs (offGrid.notes[1].beat - 0.5) < 1.0e-9);
    REQUIRE (std::abs (offGrid.notes[1].length - 0.4) < 1.0e-9);

    // Geçersiz ızgara dokunmaz.
    REQUIRE (splitNotesAtGrid (makePattern ({ { 0.0, 1.0, 60, 0.8f } }), {}, 0.0).notes.size() == 1);
}

PHREE_TEST (note_split_honours_selection)
{
    const auto pattern = makePattern ({ { 0.0, 1.0, 60, 0.8f },
                                        { 1.0, 1.0, 62, 0.8f } });

    const auto split = splitNotesAtGrid (pattern, { 0 }, 0.5);

    REQUIRE_EQ (split.notes.size(), (std::size_t) 3);
    // Seçili olmayan nota yerinde; ilk parça da yerinde, kuyruk sona eklenir.
    REQUIRE_EQ (split.notes[1].pitch, 62);
    REQUIRE (std::abs (split.notes[1].length - 1.0) < 1.0e-9);
    REQUIRE (std::abs (split.notes[0].length - 0.5) < 1.0e-9);
    REQUIRE_EQ (split.notes[2].pitch, 60);
    REQUIRE (std::abs (split.notes[2].beat - 0.5) < 1.0e-9);
    REQUIRE (std::abs (split.notes[2].length - 0.5) < 1.0e-9);
}

// The arrow keys: a move keeps the group inside the pattern or does not
// happen; a resize stays between one grid step and the pattern's end.
PHREE_TEST (arrow_keys_move_and_resize_selected_notes)
{
    model::Pattern pattern;
    pattern.lengthBeats = 4.0;
    pattern.notes = { { 0.0, 0.5, 60, 1.0f }, { 1.0, 0.5, 64, 1.0f }, { 3.0, 0.5, 67, 1.0f } };

    auto moved = m3::shiftNotes (pattern, { 0, 1 }, 0.25);
    REQUIRE_EQ (moved.notes[0].beat, 0.25);
    REQUIRE_EQ (moved.notes[1].beat, 1.25);
    REQUIRE_EQ (moved.notes[2].beat, 3.0);   // not selected

    // The first note cannot go before 0: the whole selection stays.
    REQUIRE (m3::shiftNotes (pattern, { 0, 1 }, -0.25) == pattern);
    // The last cannot run past the end.
    REQUIRE (m3::shiftNotes (pattern, { 2 }, 0.75) == pattern);
    REQUIRE (m3::shiftNotes (pattern, {}, 0.25) == pattern);

    auto longer = m3::resizeNotes (pattern, { 1 }, 0.25, 0.25);
    REQUIRE_EQ (longer.notes[1].length, 0.75);
    auto shorter = m3::resizeNotes (pattern, { 1 }, -1.0, 0.25);
    REQUIRE_EQ (shorter.notes[1].length, 0.25);
    auto clipped = m3::resizeNotes (pattern, { 2 }, 4.0, 0.25);
    REQUIRE_EQ (clipped.notes[2].length, 1.0);
}
