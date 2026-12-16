#include "ClipNotes.h"

#include "ClipLoop.h"

#include <algorithm>
#include <cmath>

namespace phree::m3
{

ClipPitchRange clipPitchRange (const model::Pattern& pattern, const model::Clip& clip,
                               double samplesPerBeat)
{
    const auto window = loopWindowFor (clip.loop, pattern.lengthBeats, samplesPerBeat);
    ClipPitchRange range;

    for (const auto& note : pattern.notes)
    {
        if (note.beat < window.startBeat || note.beat >= window.endBeat)
            continue;

        range.low = range.valid ? std::min (range.low, note.pitch) : note.pitch;
        range.high = range.valid ? std::max (range.high, note.pitch) : note.pitch;
        range.valid = true;
    }

    return range;
}

std::vector<ClipNoteSpan> clipNoteSpans (const model::Pattern& pattern, const model::Clip& clip,
                                         double samplesPerBeat,
                                         std::int64_t from, std::int64_t to,
                                         std::size_t maxNotes)
{
    std::vector<ClipNoteSpan> spans;

    const auto window = loopWindowFor (clip.loop, pattern.lengthBeats, samplesPerBeat);
    const double cycleSamples = (window.endBeat - window.startBeat) * samplesPerBeat;

    if (! (cycleSamples > 0.0) || ! std::isfinite (cycleSamples))
        return spans;

    const std::int64_t clipStart = clip.placement.start;
    const std::int64_t clipEnd = clipStart + clip.placement.length;
    const std::int64_t origin = clipStart - clip.placement.offset;

    // Onsets can only be inside the placement; a note that began before `from`
    // can still be sounding there, so the first cycle looks back one note.
    double longest = 0.0;

    for (const auto& note : pattern.notes)
        longest = std::max (longest, note.length);

    const auto earliest = std::max (clipStart, from - (std::int64_t) std::ceil (longest * samplesPerBeat));
    const auto latest = std::min (clipEnd, to);

    if (latest <= earliest)
        return spans;

    const auto firstCycle = std::max<std::int64_t> (
        0, (std::int64_t) std::floor ((double) (earliest - origin) / cycleSamples) - 1);
    auto lastCycle = (std::int64_t) std::floor ((double) (latest - origin) / cycleSamples) + 1;

    if (clip.loop.once)
        lastCycle = std::min<std::int64_t> (lastCycle, 0);

    for (auto cycle = firstCycle; cycle <= lastCycle; ++cycle)
    {
        const double cycleBase = (double) origin + (double) cycle * cycleSamples;

        for (const auto& note : pattern.notes)
        {
            if (note.beat < window.startBeat || note.beat >= window.endBeat)
                continue;

            const auto on = (std::int64_t) std::llround (
                cycleBase + (note.beat - window.startBeat) * samplesPerBeat);

            if (on < clipStart || on >= clipEnd || on >= to)
                continue;

            const auto off = std::min (clipEnd, (std::int64_t) std::llround (
                (double) on + note.length * samplesPerBeat));

            if (off <= from)
                continue;

            if (spans.size() >= maxNotes)
                return spans;

            spans.push_back ({ on, off, note.pitch });
        }
    }

    return spans;
}

} // namespace phree::m3
