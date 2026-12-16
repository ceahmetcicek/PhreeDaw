#pragma once

#include <phree/model/Pattern.h>

namespace phree::m3
{

/**
    MIDI generators (ADR 0087): a melody, a rhythm or a chord progression in
    the pattern's own cycle. Each generator replaces the notes, keeps the
    pattern's id and cycle length, and is deterministic for a given seed, so
    the result is one undoable SetPattern and redo repeats it exactly. Nothing
    here touches the project.
*/

enum class GeneratorKind
{
    melody,
    rhythm,
    chords
};

enum class MelodyScale
{
    major,
    minor,
    pentatonic
};

enum class RhythmStyle
{
    fourOnTheFloor,
    breakbeat,
    halfTime
};

enum class ChordProgression
{
    majorPop,          // I - V - vi - IV
    majorTwoFiveOne,   // ii - V - I - vi
    minorPop           // i - VI - III - VII
};

struct GenerateSettings
{
    GeneratorKind kind = GeneratorKind::melody;
    int rootPitchClass = 0;          // 0 = C .. 11 = B; the melody sits at C4 and up
    MelodyScale scale = MelodyScale::major;
    RhythmStyle rhythm = RhythmStyle::fourOnTheFloor;
    ChordProgression progression = ChordProgression::majorPop;
    double density = 0.45;           // melody: chance of a note on a 16th step, 0..1
    unsigned seed = 1;
};

/**
    The pattern with generated notes in canonical order. Pitches stay in
    0..127, beats inside the cycle, velocity in (0, 1]; at most
    model::maxPatternNotes notes. An empty or invalid cycle leaves it empty.
*/
[[nodiscard]] model::Pattern generateNotes (const model::Pattern&, const GenerateSettings&);

/// `pitch`e en yakın gam perdesi (eşit uzaklıkta aşağı yuvarlanır), 0..127.
/// Gam tabloları ve kök normalizasyonu jeneratörlerle aynıdır; sonuç her
/// zaman geçerli bir MIDI perdesidir (ADR 0090).
[[nodiscard]] int snapPitchToScale (int pitch, int rootPitchClass,
                                    MelodyScale scale) noexcept;

} // namespace phree::m3
