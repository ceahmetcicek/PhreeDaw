#include "StepGrid.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace phree::m3
{

namespace
{
    /// Piksel -> beat dönüşümünden kalan yuvarlama payı.
    constexpr double kBeatTolerance = 1.0e-6;

    bool validCell (int row, int bar, int step, double beatsPerBar) noexcept
    {
        if (row < 0 || row >= (int) stepGridPitches.size() || bar < 0 || step < 0)
            return false;

        if (! std::isfinite (beatsPerBar) || beatsPerBar <= 0.0)
            return false;

        return step < stepsInBar (beatsPerBar);
    }

    bool hasNoteAt (const model::Pattern& pattern, int pitch, double beat) noexcept
    {
        return std::any_of (pattern.notes.begin(), pattern.notes.end(),
                            [pitch, beat] (const model::Note& note)
                            {
                                return note.pitch == pitch
                                    && std::abs (note.beat - beat) <= kBeatTolerance;
                            });
    }

    /// "0.8 -> 0.4 -> 0.7 -> 1.0 -> 0.4": 0.4 ve 0.7 sınırlarından sonra
    /// sıradaki seviye; başka bir değer (piano roll'dan gelen 0.8 gibi)
    /// döngünün başına döner.
    float nextStepVelocity (float velocity) noexcept
    {
        if (velocity <= 0.4f + 1.0e-4f)
            return 0.7f;

        if (velocity <= 0.7f + 1.0e-4f)
            return 1.0f;

        return 0.4f;
    }
} // namespace

int stepsInBar (double beatsPerBar) noexcept
{
    if (! std::isfinite (beatsPerBar) || beatsPerBar <= 0.0)
        return 16;   // 4/4

    const int steps = (int) std::llround (beatsPerBar / stepGridBeats);
    return std::clamp (steps, 1, 32);
}

int barsInPattern (const model::Pattern& pattern, double beatsPerBar) noexcept
{
    const double barBeats = (std::isfinite (beatsPerBar) && beatsPerBar > 0.0)
                                ? beatsPerBar
                                : 4.0;

    if (! std::isfinite (pattern.lengthBeats) || pattern.lengthBeats <= 0.0)
        return 1;

    const double bars = std::ceil (pattern.lengthBeats / barBeats - 1.0e-9);
    return std::max (1, (int) bars);
}

double stepBeat (int bar, int step, double beatsPerBar) noexcept
{
    const double barBeats = (std::isfinite (beatsPerBar) && beatsPerBar > 0.0)
                                ? beatsPerBar
                                : 4.0;

    return (double) bar * barBeats + (double) step * stepGridBeats;
}

bool stepIsOn (const model::Pattern& pattern, int row, int bar, int step,
               double beatsPerBar, const StepRows& rows) noexcept
{
    if (! validCell (row, bar, step, beatsPerBar))
        return false;

    const double beat = stepBeat (bar, step, beatsPerBar);

    if (! std::isfinite (pattern.lengthBeats) || beat >= pattern.lengthBeats)
        return false;

    return hasNoteAt (pattern, rows[(std::size_t) row], beat);
}

float stepVelocity (const model::Pattern& pattern, int row, int bar, int step,
                    double beatsPerBar, const StepRows& rows) noexcept
{
    if (! validCell (row, bar, step, beatsPerBar))
        return 0.0f;

    const double beat = stepBeat (bar, step, beatsPerBar);
    const int pitch = rows[(std::size_t) row];

    if (! std::isfinite (pattern.lengthBeats) || beat >= pattern.lengthBeats)
        return 0.0f;

    for (const auto& note : pattern.notes)
        if (note.pitch == pitch && std::abs (note.beat - beat) <= kBeatTolerance)
            return note.velocity;

    return 0.0f;
}

model::Pattern toggleStep (model::Pattern pattern, int row, int bar, int step,
                           double beatsPerBar, const StepRows& rows)
{
    if (! validCell (row, bar, step, beatsPerBar)
        || ! std::isfinite (pattern.lengthBeats) || pattern.lengthBeats <= 0.0)
    {
        return pattern;
    }

    const double beat = stepBeat (bar, step, beatsPerBar);

    // Döngü sonunu aşan adım eklenmez.
    if (beat >= pattern.lengthBeats)
        return pattern;

    const int pitch = rows[(std::size_t) row];
    const bool on = hasNoteAt (pattern, pitch, beat);

    if (on)
    {
        pattern.notes.erase (std::remove_if (pattern.notes.begin(), pattern.notes.end(),
                                            [pitch, beat] (const model::Note& note)
                                            {
                                                return note.pitch == pitch
                                                    && std::abs (note.beat - beat) <= kBeatTolerance;
                                            }),
                             pattern.notes.end());
    }
    else
    {
        if (pattern.notes.size() >= model::maxPatternNotes)
            return pattern;

        model::Note note;
        note.beat = beat;
        note.length = std::min (stepGridBeats, pattern.lengthBeats - beat);
        note.pitch = pitch;
        note.velocity = 0.8f;
        pattern.notes.push_back (note);
    }

    model::sortNotes (pattern.notes);
    return pattern;
}

model::Pattern cycleStepVelocity (model::Pattern pattern, int row, int bar, int step,
                                  double beatsPerBar, const StepRows& rows)
{
    if (! validCell (row, bar, step, beatsPerBar)
        || ! std::isfinite (pattern.lengthBeats) || pattern.lengthBeats <= 0.0)
    {
        return pattern;
    }

    const double beat = stepBeat (bar, step, beatsPerBar);
    const int pitch = rows[(std::size_t) row];

    if (beat >= pattern.lengthBeats)
        return pattern;

    bool found = false;

    for (auto& note : pattern.notes)
        if (note.pitch == pitch && std::abs (note.beat - beat) <= kBeatTolerance)
        {
            note.velocity = nextStepVelocity (note.velocity);
            found = true;
        }

    if (! found)
        return pattern;

    model::sortNotes (pattern.notes);
    return pattern;
}

} // namespace phree::m3
