#include "PatternEdit.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace phree::m3
{

namespace
{
    constexpr double kSnapEpsilon = 1.0e-6;   // beats
}

double snapBeatDown (double beat, double grid) noexcept
{
    if (! (grid > 0.0) || ! std::isfinite (beat))
        return beat;

    return std::floor (beat / grid + kSnapEpsilon) * grid;
}

double snapBeatNearest (double beat, double grid) noexcept
{
    if (! (grid > 0.0) || ! std::isfinite (beat))
        return beat;

    return std::round (beat / grid) * grid;
}

std::optional<std::size_t> noteAt (const model::Pattern& pattern,
                                   double beat, int pitch) noexcept
{
    std::optional<std::size_t> hit;

    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
    {
        const auto& note = pattern.notes[i];

        if (note.pitch == pitch && beat >= note.beat && beat < note.beat + note.length)
            if (! hit.has_value() || note.beat >= pattern.notes[*hit].beat)
                hit = i;
    }

    return hit;
}

model::Note clampNote (model::Note note, double lengthBeats, double grid) noexcept
{
    const double step = grid > 0.0 ? grid : 0.25;
    const double lastStart = std::max (0.0, lengthBeats - std::min (step, lengthBeats));

    note.beat = std::clamp (note.beat, 0.0, lastStart);
    note.pitch = std::clamp (note.pitch, 0, 127);
    note.length = std::max (note.length, step);
    note.velocity = std::clamp (note.velocity, 0.01f, 1.0f);
    return note;
}

model::Pattern withLength (model::Pattern pattern, double lengthBeats)
{
    if (! std::isfinite (lengthBeats) || ! (lengthBeats > 0.0)
        || lengthBeats > model::maxPatternBeats)
        return pattern;

    pattern.lengthBeats = lengthBeats;
    std::erase_if (pattern.notes, [lengthBeats] (const model::Note& note)
    {
        return note.beat >= lengthBeats;
    });
    return pattern;
}

model::Pattern patternFromNotes (std::vector<model::Note> notes, double beatsPerBar,
                                 model::PatternId id)
{
    const double bar = beatsPerBar > 0.0 && std::isfinite (beatsPerBar) ? beatsPerBar : 4.0;
    const double maxBeats = std::floor (model::maxPatternBeats / bar) * bar;

    std::vector<model::Note> kept;
    kept.reserve (std::min (notes.size(), model::maxPatternNotes));
    double end = 0.0;

    model::sortNotes (notes);

    for (auto note : notes)
    {
        if (! std::isfinite (note.beat) || note.beat < 0.0 || note.beat >= maxBeats)
            continue;

        note.pitch = std::clamp (note.pitch, 0, 127);
        note.velocity = std::isfinite (note.velocity) ? std::clamp (note.velocity, 0.01f, 1.0f) : 0.8f;

        if (! std::isfinite (note.length) || ! (note.length > 0.0))
            note.length = 0.25;

        kept.push_back (note);
        end = std::max (end, note.beat + note.length);

        if (kept.size() >= model::maxPatternNotes)
            break;
    }

    model::Pattern pattern;
    pattern.id = id;
    pattern.lengthBeats = std::clamp (std::ceil (end / bar - 1.0e-9) * bar, bar, maxBeats);
    pattern.notes = std::move (kept);
    return pattern;
}

NoteInsert insertNotes (model::Pattern pattern, const std::vector<model::Note>& notes,
                        double atBeat, double beatsPerBar, int maxBars)
{
    NoteInsert result;

    if (! (beatsPerBar > 0.0) || ! std::isfinite (atBeat) || atBeat < 0.0)
    {
        result.pattern = std::move (pattern);
        return result;
    }

    double end = pattern.lengthBeats;

    for (const auto& note : notes)
        end = std::max (end, atBeat + note.beat + note.length);

    const double cap = std::min (model::maxPatternBeats, beatsPerBar * std::max (1, maxBars));
    const double bars = std::ceil (end / beatsPerBar - 1.0e-9);
    const double length = std::clamp (bars * beatsPerBar, pattern.lengthBeats, std::max (cap, pattern.lengthBeats));

    if (length > pattern.lengthBeats + 1.0e-9)
        pattern = withLength (std::move (pattern), length);

    for (auto note : notes)
    {
        note.beat += atBeat;

        if (note.beat >= pattern.lengthBeats || pattern.notes.size() >= model::maxPatternNotes)
            continue;

        note.length = std::min (note.length, pattern.lengthBeats - note.beat);
        result.inserted.push_back (pattern.notes.size());
        pattern.notes.push_back (note);
    }

    result.pattern = std::move (pattern);
    return result;
}

NoteBlock noteBlock (const model::Pattern& pattern, const std::vector<std::size_t>& selection,
                     double grid)
{
    NoteBlock block;
    double first = std::numeric_limits<double>::max();
    double last = 0.0;

    for (const auto index : selection)
        if (index < pattern.notes.size())
        {
            const auto& note = pattern.notes[index];
            first = std::min (first, note.beat);
            last = std::max (last, note.beat + note.length);
        }

    if (first == std::numeric_limits<double>::max())
        return block;

    for (const auto index : selection)
        if (index < pattern.notes.size())
        {
            auto note = pattern.notes[index];
            note.beat -= first;
            block.notes.push_back (note);
        }

    const double step = grid > 0.0 ? grid : 0.25;
    block.startBeat = first;
    block.span = std::max (step, std::ceil ((last - first) / step - 1.0e-9) * step);
    return block;
}

model::Pattern quantizeNotes (model::Pattern pattern, const std::vector<std::size_t>& selection,
                              double grid, double strength)
{
    if (! (grid > 0.0) || ! std::isfinite (strength))
        return pattern;

    strength = std::clamp (strength, 0.0, 1.0);

    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
    {
        if (! selection.empty()
            && std::find (selection.begin(), selection.end(), i) == selection.end())
            continue;

        auto& note = pattern.notes[i];
        const double target = snapBeatNearest (note.beat, grid);
        double beat = note.beat + (target - note.beat) * strength;

        // A note snapping onto the cycle end wraps nowhere: keep the last line before it.
        if (beat >= pattern.lengthBeats)
            beat = std::max (0.0, std::ceil (pattern.lengthBeats / grid - 1.0e-6) - 1.0) * grid;

        note.beat = std::max (0.0, beat);
        note.length = std::min (note.length, pattern.lengthBeats - note.beat);
    }

    return pattern;
}

namespace
{
    bool chosen (const std::vector<std::size_t>& selection, std::size_t index)
    {
        return selection.empty()
            || std::find (selection.begin(), selection.end(), index) != selection.end();
    }

    void fitInCycle (model::Note& note, double lengthBeats)
    {
        note.beat = std::clamp (note.beat, 0.0, std::max (0.0, lengthBeats - 1.0e-6));
        note.length = std::max (1.0e-3, std::min (note.length, lengthBeats - note.beat));
        note.pitch = std::clamp (note.pitch, 0, 127);
        note.velocity = std::clamp (note.velocity, 0.01f, 1.0f);
    }
}

model::Pattern transposeNotes (model::Pattern pattern, const std::vector<std::size_t>& selection,
                               int semitones)
{
    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
        if (chosen (selection, i))
            pattern.notes[i].pitch = std::clamp (pattern.notes[i].pitch + semitones, 0, 127);

    return pattern;
}

model::Pattern shiftNotes (model::Pattern pattern, const std::vector<std::size_t>& selection,
                           double beats)
{
    if (selection.empty())
        return pattern;

    for (const auto i : selection)
        if (i < pattern.notes.size())
        {
            const auto& note = pattern.notes[i];

            if (note.beat + beats < -1.0e-9 || note.beat + beats + note.length > pattern.lengthBeats + 1.0e-9)
                return pattern;
        }

    for (const auto i : selection)
        if (i < pattern.notes.size())
            pattern.notes[i].beat = std::max (0.0, pattern.notes[i].beat + beats);

    return pattern;
}

model::Pattern resizeNotes (model::Pattern pattern, const std::vector<std::size_t>& selection,
                            double beats, double minimum)
{
    for (const auto i : selection)
        if (i < pattern.notes.size())
        {
            auto& note = pattern.notes[i];
            const auto room = std::max (minimum, pattern.lengthBeats - note.beat);
            note.length = std::clamp (note.length + beats, std::min (minimum, room), room);
        }

    return pattern;
}

model::Pattern humanizeNotes (model::Pattern pattern, const std::vector<std::size_t>& selection,
                              double timingBeats, float velocityAmount, unsigned seed)
{
    // xorshift: deterministic, so redo gives the same edit.
    unsigned state = seed == 0 ? 0x9e3779b9u : seed;
    const auto next = [&state]
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (double) (state & 0xffffff) / (double) 0xffffff * 2.0 - 1.0;   // -1..1
    };

    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
    {
        if (! chosen (selection, i))
            continue;

        auto& note = pattern.notes[i];
        note.beat += next() * timingBeats;
        note.velocity += (float) next() * velocityAmount;
        fitInCycle (note, pattern.lengthBeats);
    }

    return pattern;
}

model::Pattern addChordNotes (model::Pattern pattern, const std::vector<std::size_t>& selection,
                              const std::vector<int>& intervals)
{
    const auto count = pattern.notes.size();

    for (std::size_t i = 0; i < count; ++i)
    {
        if (! chosen (selection, i))
            continue;

        for (const int interval : intervals)
        {
            auto note = pattern.notes[i];
            note.pitch += interval;

            if (note.pitch >= 0 && note.pitch <= 127 && pattern.notes.size() < model::maxPatternNotes)
                pattern.notes.push_back (note);
        }
    }

    return pattern;
}

model::Pattern arpeggiateNotes (model::Pattern pattern, const std::vector<std::size_t>& selection,
                                double stepBeats, int mode)
{
    if (! (stepBeats > 0.0))
        return pattern;

    // Group the selected notes by start: a chord is notes on the same beat.
    std::map<double, std::vector<model::Note>> chords;
    std::vector<model::Note> kept;

    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
    {
        if (chosen (selection, i))
            chords[std::round (pattern.notes[i].beat * 1.0e6) / 1.0e6].push_back (pattern.notes[i]);
        else
            kept.push_back (pattern.notes[i]);
    }

    for (auto& [beat, notes] : chords)
    {
        std::sort (notes.begin(), notes.end(),
                   [] (const model::Note& a, const model::Note& b) { return a.pitch < b.pitch; });
        double span = 0.0;

        for (const auto& n : notes)
            span = std::max (span, n.length);

        std::vector<int> order;

        for (std::size_t k = 0; k < notes.size(); ++k)
            order.push_back ((int) k);

        if (mode == 1)
            std::reverse (order.begin(), order.end());
        else if (mode == 2)
            for (int k = (int) notes.size() - 2; k > 0; --k)
                order.push_back (k);

        const int steps = std::max (1, (int) std::floor (span / stepBeats + 1.0e-9));

        for (int s = 0; s < steps && kept.size() < model::maxPatternNotes; ++s)
        {
            auto note = notes[(std::size_t) order[(std::size_t) s % order.size()]];
            note.beat = beat + s * stepBeats;
            note.length = stepBeats;

            if (note.beat >= pattern.lengthBeats)
                break;

            fitInCycle (note, pattern.lengthBeats);
            kept.push_back (note);
        }
    }

    pattern.notes = std::move (kept);
    return pattern;
}

model::Pattern legatoNotes (model::Pattern pattern, const std::vector<std::size_t>& selection)
{
    const auto original = pattern.notes;

    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
    {
        if (! chosen (selection, i))
            continue;

        auto& note = pattern.notes[i];
        double nextStart = pattern.lengthBeats;

        for (const auto& other : original)
            if (other.beat > note.beat + 1.0e-9)
                nextStart = std::min (nextStart, other.beat);

        note.length = std::max (1.0e-3, nextStart - note.beat);
    }

    return pattern;
}

model::Pattern joinNotes (model::Pattern pattern, const std::vector<std::size_t>& selection)
{
    constexpr std::size_t none = std::numeric_limits<std::size_t>::max();
    const auto count = pattern.notes.size();

    std::vector<std::size_t> order (count);

    for (std::size_t i = 0; i < count; ++i)
        order[i] = i;

    std::stable_sort (order.begin(), order.end(), [&pattern] (std::size_t a, std::size_t b)
    {
        if (pattern.notes[a].pitch != pattern.notes[b].pitch)
            return pattern.notes[a].pitch < pattern.notes[b].pitch;

        return pattern.notes[a].beat < pattern.notes[b].beat;
    });

    std::vector<bool> merged (count, false);
    std::size_t first = none;

    for (const auto index : order)
    {
        if (! chosen (selection, index))
        {
            first = none;   // seçili olmayan nota zinciri keser
            continue;
        }

        if (first == none)
        {
            first = index;
            continue;
        }

        auto& head = pattern.notes[first];
        const auto& next = pattern.notes[index];

        if (next.pitch == head.pitch && next.beat <= head.beat + head.length + kSnapEpsilon)
        {
            head.length = std::max (head.length, next.beat + next.length - head.beat);
            merged[index] = true;
        }
        else
        {
            first = index;
        }
    }

    std::vector<model::Note> joined;
    joined.reserve (count);

    for (std::size_t i = 0; i < count; ++i)
        if (! merged[i])
            joined.push_back (pattern.notes[i]);

    pattern.notes = std::move (joined);
    return pattern;
}

model::Pattern splitNotesAtGrid (model::Pattern pattern, const std::vector<std::size_t>& selection,
                                 double grid)
{
    if (! std::isfinite (grid) || ! (grid > 0.0))
        return pattern;

    const auto count = pattern.notes.size();

    for (std::size_t i = 0; i < count; ++i)
    {
        if (! chosen (selection, i))
            continue;

        const auto note = pattern.notes[i];   // not kopyası: pattern.notes büyüyor
        const double end = note.beat + note.length;
        const double firstCut = std::ceil ((note.beat + grid) / grid - kSnapEpsilon) * grid;

        // Kalan parça bir sonraki kesimde en az bir adım kalacak kadar uzun
        // değilse kesilmez; böylece ızgara dışı kenarlarda kırıntı oluşmaz.
        std::size_t cuts = 0;

        while (cuts < model::maxPatternNotes)
        {
            const double cut = firstCut + (double) cuts * grid;

            if (! (cut <= end - grid + kSnapEpsilon))
                break;

            ++cuts;
        }

        if (cuts == 0 || pattern.notes.size() + cuts > model::maxPatternNotes)
            continue;

        std::vector<model::Note> pieces;
        pieces.reserve (cuts + 1);
        double start = note.beat;

        for (std::size_t k = 0; k < cuts; ++k)
        {
            auto head = note;
            head.beat = start;
            head.length = firstCut + (double) k * grid - start;
            pieces.push_back (head);
            start = firstCut + (double) k * grid;
        }

        auto tail = note;
        tail.beat = start;
        tail.length = end - start;
        pieces.push_back (tail);

        pattern.notes[i] = pieces.front();

        for (std::size_t k = 1; k < pieces.size(); ++k)
            pattern.notes.push_back (pieces[k]);
    }

    return pattern;
}

model::Pattern snapNotesToScale (model::Pattern pattern, const std::vector<std::size_t>& selection,
                                 int rootPitchClass, MelodyScale scale)
{
    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
        if (chosen (selection, i))
            pattern.notes[i].pitch = snapPitchToScale (pattern.notes[i].pitch, rootPitchClass, scale);

    return pattern;
}

model::Pattern repeatNotes (model::Pattern pattern, const std::vector<std::size_t>& selection,
                            double stepBeats)
{
    if (! std::isfinite (stepBeats) || ! (stepBeats > 0.0)
        || ! std::isfinite (pattern.lengthBeats) || ! (pattern.lengthBeats > 0.0))
        return pattern;

    const auto count = pattern.notes.size();
    const auto source = pattern.notes;   // push_back reallocates: copy up front

    for (std::size_t i = 0; i < count; ++i)
    {
        if (! chosen (selection, i) || ! model::isValid (source[i])
            || source[i].beat >= pattern.lengthBeats)
            continue;

        for (int copy = 1; pattern.notes.size() < model::maxPatternNotes; ++copy)
        {
            const double beat = source[i].beat + (double) copy * stepBeats;

            if (! (beat < pattern.lengthBeats))
                break;

            // Başka bir notanın tam üstüne düşen kopya onu iki kez çalardı:
            // aynı pitch ve aynı başlangıç varsa kopyayı atla.
            const bool taken = std::any_of (pattern.notes.begin(), pattern.notes.end(),
                                            [&] (const model::Note& note)
                                            {
                                                return note.pitch == source[i].pitch
                                                    && std::abs (note.beat - beat) <= kSnapEpsilon;
                                            });

            if (taken)
                continue;

            auto note = source[i];
            note.beat = beat;
            pattern.notes.push_back (note);
        }
    }

    return pattern;
}

model::Pattern delayNotes (model::Pattern pattern, const std::vector<std::size_t>& selection,
                           double delayBeats)
{
    if (! std::isfinite (delayBeats) || ! (delayBeats > 0.0)
        || ! std::isfinite (pattern.lengthBeats) || ! (pattern.lengthBeats > 0.0))
        return pattern;

    // Wrapping the delay first keeps start + delay finite for huge inputs.
    const double wrapped = std::fmod (delayBeats, pattern.lengthBeats);

    for (std::size_t i = 0; i < pattern.notes.size(); ++i)
    {
        if (! chosen (selection, i))
            continue;

        auto& note = pattern.notes[i];

        if (! std::isfinite (note.beat))
            continue;

        double beat = std::fmod (note.beat + wrapped, pattern.lengthBeats);

        if (beat < 0.0)
            beat += pattern.lengthBeats;

        note.beat = beat;
    }

    return pattern;
}

} // namespace phree::m3
