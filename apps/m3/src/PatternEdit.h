#pragma once

#include "GenerateEdit.h"

#include <phree/model/Pattern.h>

#include <optional>
#include <vector>

namespace phree::m3
{

/**
    Pure note-editing rules shared by the piano roll and its tests. The piano
    roll edits a copy of a model::Pattern and hands the result to a
    model::SetPattern command; nothing here touches the project.
*/

/// Nearest grid line at or before `beat` (grid > 0). Tolerates the float
/// noise of a pixel -> beat conversion that lands a hair before a line.
[[nodiscard]] double snapBeatDown (double beat, double grid) noexcept;

/// Nearest grid line to `beat`.
[[nodiscard]] double snapBeatNearest (double beat, double grid) noexcept;

/// Index of the note on `pitch` whose span [beat, beat + length) contains
/// `beat`. When notes overlap, the one that starts latest wins (it is drawn
/// on top).
[[nodiscard]] std::optional<std::size_t> noteAt (const model::Pattern&,
                                                  double beat, int pitch) noexcept;

/// Keeps a dragged note inside the pattern: start in [0, lengthBeats - grid],
/// pitch in 0..127, length at least one grid step.
[[nodiscard]] model::Note clampNote (model::Note, double lengthBeats,
                                     double grid) noexcept;

/// The pattern with a new cycle length. Notes that would start at or after
/// the new end are dropped (the change is one undoable SetPattern, so they
/// come back on undo). Invalid lengths leave the pattern unchanged.
[[nodiscard]] model::Pattern withLength (model::Pattern, double lengthBeats);

/**
    A pattern built from imported notes (a dropped MIDI file). Timing is kept
    as-is from beat 0; the cycle is rounded up to whole bars of
    `beatsPerBar` (at least one bar) and capped at maxPatternBeats. Invalid
    notes are dropped, out-of-range pitches/velocities clamped, zero/negative
    lengths replaced by a sixteenth, and at most maxPatternNotes are kept
    (the earliest). The result is valid (model::isValid) for id != 0.
*/
[[nodiscard]] model::Pattern patternFromNotes (std::vector<model::Note> notes,
                                               double beatsPerBar,
                                               model::PatternId id);

/**
    Moves note starts toward the nearest grid line by `strength` (0..1; 1 =
    exactly on the grid), keeping lengths (ADR 0040). Only the notes in
    `selection`, or every note when it is empty. Notes stay inside the cycle.
    Note order is unchanged (indices stay valid); sort before storing.
*/
[[nodiscard]] model::Pattern quantizeNotes (model::Pattern, const std::vector<std::size_t>& selection,
                                            double grid, double strength);

/**
    Inserts `notes` (beats relative to 0) at `atBeat` (ADR 0039). The cycle
    grows to whole bars of `beatsPerBar` to fit them (capped at `maxBars`
    bars); notes that still start past the end are dropped. Returns the
    edited pattern and the indices of the inserted notes in it (unsorted
    order: the inserted notes are appended).
*/
struct NoteInsert
{
    model::Pattern pattern;
    std::vector<std::size_t> inserted;
};

[[nodiscard]] NoteInsert insertNotes (model::Pattern, const std::vector<model::Note>& notes,
                                      double atBeat, double beatsPerBar, int maxBars);

/// The selected notes as a block: moved to start at beat 0, plus the block
/// span from its first start to its last end rounded up to the grid (at
/// least one step). Ctrl+D places the copy one span later (ADR 0039).
struct NoteBlock
{
    std::vector<model::Note> notes;
    double startBeat = 0.0;
    double span = 0.0;
};

[[nodiscard]] NoteBlock noteBlock (const model::Pattern&, const std::vector<std::size_t>& selection,
                                   double grid);

// ------------------------------------------------------------ MIDI tools
// (ADR 0061) Pure edits on the selected notes (every note when `selection`
// is empty). Note order is kept and indices stay valid (sort before storing);
// added notes are appended. Results stay inside the cycle and 0..127.

/// Shift pitches by `semitones`, clamped to 0..127.
[[nodiscard]] model::Pattern transposeNotes (model::Pattern, const std::vector<std::size_t>& selection,
                                             int semitones);

/// Moves the selected notes by `beats` (the arrow keys). When any of them
/// would leave the pattern, nothing moves, so the group keeps its shape.
[[nodiscard]] model::Pattern shiftNotes (model::Pattern, const std::vector<std::size_t>& selection,
                                         double beats);

/// Lengthens (or shortens, `beats` < 0) the selected notes, each at least
/// `minimum` long and ending inside the pattern (SHIFT + arrow keys).
[[nodiscard]] model::Pattern resizeNotes (model::Pattern, const std::vector<std::size_t>& selection,
                                          double beats, double minimum);

/// Random start offsets up to +-timingBeats and velocity changes up to
/// +-velocityAmount (0..1), deterministic for a given seed.
[[nodiscard]] model::Pattern humanizeNotes (model::Pattern, const std::vector<std::size_t>& selection,
                                            double timingBeats, float velocityAmount, unsigned seed);

/// Adds, for every selected note, notes at `intervals` semitones above it
/// (e.g. {4, 7} major triad).
[[nodiscard]] model::Pattern addChordNotes (model::Pattern, const std::vector<std::size_t>& selection,
                                            const std::vector<int>& intervals);

/// Turns each chord (selected notes sharing a start) into a sequence of
/// stepBeats notes over the chord length. mode 0 up, 1 down, 2 up-down.
[[nodiscard]] model::Pattern arpeggiateNotes (model::Pattern, const std::vector<std::size_t>& selection,
                                              double stepBeats, int mode);

/// Extends every selected note to the start of the next later note.
[[nodiscard]] model::Pattern legatoNotes (model::Pattern, const std::vector<std::size_t>& selection);

/// Aynı perdede birbirine değen ya da üst üste binen seçili notaları tek
/// notada birleştirir (bağlama); zincir birden çok notayı kapsayabilir.
/// Birleşen notanın başlangıcı ilkinin, uzunluğu en son bitenin, velocity'si
/// ilkinin olur. Seçili olmayan notalar zinciri keser; farklı perdeler ve
/// aralık bırakan notalar birleşmez.
[[nodiscard]] model::Pattern joinNotes (model::Pattern, const std::vector<std::size_t>& selection);

/// Seçili notaları içlerinden geçen ızgara çizgilerinde böler (grid > 0).
/// Her parça en az bir ızgara adımı olmalı: kenarda daha kısa bir kırıntı
/// kalacaksa o çizgide bölünmez. Parçalar aynı perde ve velocity'yi taşır;
/// ilk parça notanın yerinde kalır, kalanlar sona eklenir. Sığmayan (döngü
/// ya da maxPatternNotes) notaya dokunulmaz.
[[nodiscard]] model::Pattern splitNotesAtGrid (model::Pattern, const std::vector<std::size_t>& selection,
                                               double grid);

// ------------------------------------------------- MIDI efektleri (ADR 0090)
// Yukarıdaki araçlarla aynı seçim kuralı (boş = tüm notalar); sıra korunur,
// eklenen notalar sona eklenir, bu yüzden yazmadan önce sırala.

/// Seçili notaların perdesini en yakın gam perdesine çeker
/// (`snapPitchToScale`, ADR 0090). Perde 0..127 aralığında kalır.
[[nodiscard]] model::Pattern snapNotesToScale (model::Pattern,
                                               const std::vector<std::size_t>& selection,
                                               int rootPitchClass, MelodyScale scale);

/// Her seçili notayı döngü sonuna kadar `stepBeats` aralıklarla tekrarlar.
/// Orijinal kalır; kopyalar +1, +2, ... adımlara aynı uzunluk ve velocity
/// ile eklenir. Döngü sonunda veya sonrasında başlayan kopya eklenmez.
/// Sonlu olmayan veya pozitif olmayan `stepBeats` no-op'tur.
[[nodiscard]] model::Pattern repeatNotes (model::Pattern,
                                          const std::vector<std::size_t>& selection,
                                          double stepBeats);

/// Seçili notaların başlangıcını `delayBeats` kadar ileri kaydırır; döngü
/// sonunu geçen başlangıç başa sarılır
/// (start = fmod(start + delayBeats, lengthBeats)). Uzunluk ve velocity
/// değişmez. Sonlu olmayan veya pozitif olmayan `delayBeats` no-op'tur.
[[nodiscard]] model::Pattern delayNotes (model::Pattern,
                                         const std::vector<std::size_t>& selection,
                                         double delayBeats);

} // namespace phree::m3
