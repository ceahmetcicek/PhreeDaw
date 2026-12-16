#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace phree::model
{

using PatternId = std::uint64_t;

/**
    One MIDI-style note inside a pattern. Positions are in beats (quarter
    notes) relative to the pattern start, so a pattern survives tempo changes
    unchanged. `length` is the gate time; the built-in one-shot sampler ignores
    it, plugin instruments will use it for note-off.
*/
struct Note
{
    double beat = 0.0;        // [0, Pattern::lengthBeats)
    double length = 0.25;     // > 0, in beats
    int pitch = 60;           // MIDI 0..127
    float velocity = 1.0f;    // (0, 1]

    friend bool operator== (const Note&, const Note&) = default;
};

/**
    Note content referenced by clips through ContentRef { Pattern, id }.

    A pattern is one cycle of `lengthBeats`; a clip longer than that repeats
    it. Patterns carry notes only — the sound comes from the track the clip
    sits on (Track::instrument), so the same pattern plays with whichever
    instrument its clip's track has.

    Notes are kept in canonical order (beat, then pitch, then length, then
    velocity) so a project serialises to the same bytes however the notes
    were entered.
*/
struct Pattern
{
    PatternId id = 0;
    double lengthBeats = 4.0;
    std::vector<Note> notes;

    friend bool operator== (const Pattern&, const Pattern&) = default;
};

inline constexpr double maxPatternBeats = 4096.0;
inline constexpr std::size_t maxPatternNotes = 65536;

/// beat finite and >= 0, length finite and > 0, pitch 0..127,
/// velocity finite in (0, 1].
[[nodiscard]] bool isValid (const Note&) noexcept;

/// id != 0, lengthBeats finite in (0, maxPatternBeats], at most
/// maxPatternNotes notes, every note valid and starting before lengthBeats.
[[nodiscard]] bool isValid (const Pattern&) noexcept;

/// Sorts notes into the canonical order described on Pattern.
void sortNotes (std::vector<Note>&);

} // namespace phree::model
