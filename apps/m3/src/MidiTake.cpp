#include "MidiTake.h"

#include <algorithm>
#include <cmath>

namespace phree::m3
{

namespace
{
    /// A note shorter than this is not worth drawing; a released key also
    /// arrives a few milliseconds late, so anything below it would be a click.
    constexpr double minNoteBeats = 0.0625;   // a 1/64
} // namespace

void MidiTake::clear() noexcept
{
    notes_.clear();
    open_.fill (0);
    origin_ = 0.0;
    cycle_ = 0.0;
    openEnded_ = false;
}

void MidiTake::start (double originBeat, double cycleBeats) noexcept
{
    clear();

    if (std::isfinite (originBeat))
        origin_ = originBeat;

    if (std::isfinite (cycleBeats) && cycleBeats > 0.0)
        cycle_ = cycleBeats;
}

void MidiTake::startOpenEnded (double originBeat) noexcept
{
    start (originBeat, model::maxPatternBeats);
    openEnded_ = true;
}

double MidiTake::lastEndBeat() const noexcept
{
    double last = 0.0;

    for (const auto& note : notes_)
        last = std::max (last, note.start + std::max (note.length, minNoteBeats));

    return last;
}

double MidiTake::relativeBeat (double beat) const noexcept
{
    if (! (cycle_ > 0.0) || ! std::isfinite (beat))
        return 0.0;

    if (openEnded_)
        return std::clamp (beat - origin_, 0.0, cycle_);

    double relative = std::fmod (beat - origin_, cycle_);

    if (relative < 0.0)
        relative += cycle_;

    return relative;
}

void MidiTake::noteOn (int pitch, double beat, float velocity) noexcept
{
    if (pitch < 0 || pitch >= 128 || ! (cycle_ > 0.0))
        return;

    // A second note-on without a note-off (lost MIDI, stolen voice) replaces
    // the open one instead of leaking it.
    if (open_[(std::size_t) pitch] != 0)
        noteOff (pitch, beat);

    Note note;
    note.pitch = pitch;
    note.start = relativeBeat (beat);
    note.length = 0.0;
    note.velocity = std::clamp (velocity, 0.0f, 1.0f);

    notes_.push_back (note);
    open_[(std::size_t) pitch] = (int) notes_.size();
}

void MidiTake::noteOff (int pitch, double beat) noexcept
{
    if (pitch < 0 || pitch >= 128)
        return;

    const int index = open_[(std::size_t) pitch];

    if (index <= 0)
        return;

    open_[(std::size_t) pitch] = 0;

    if ((std::size_t) index > notes_.size())
        return;

    Note& note = notes_[(std::size_t) (index - 1)];
    double length = relativeBeat (beat) - note.start;

    // The key was released after the cycle wrapped: the note runs to the end
    // of the cycle rather than folding into a second note. An open-ended take
    // has no cycle to run to: the transport looped back under a held key, and
    // running to the "end" would make the clip as long as a pattern can be.
    if (length <= 0.0)
        length = openEnded_ ? 0.25 : length + cycle_;

    note.length = std::max (minNoteBeats, length);
}

void MidiTake::finishAll (double beat) noexcept
{
    for (int pitch = 0; pitch < 128; ++pitch)
        if (open_[(std::size_t) pitch] != 0)
            noteOff (pitch, beat);
}

void MidiTake::appendTo (model::Pattern& pattern) const
{
    if (! (pattern.lengthBeats > 0.0))
        return;

    const double cycle = pattern.lengthBeats;

    for (const auto& taken : notes_)
    {
        if (pattern.notes.size() >= model::maxPatternNotes)
            break;

        const double latest = std::max (0.0, cycle - minNoteBeats);

        model::Note note;
        note.pitch = std::clamp (taken.pitch, 0, 127);
        note.velocity = std::clamp (taken.velocity, 0.0f, 1.0f);
        note.beat = std::clamp (taken.start, 0.0, latest);
        note.length = std::clamp (taken.length > 0.0 ? taken.length : 0.25,
                                  minNoteBeats, std::max (minNoteBeats, cycle - note.beat));

        pattern.notes.push_back (note);
    }

    model::sortNotes (pattern.notes);
}

void TakeQueue::push (bool on, int pitch, float velocity, double beat) noexcept
{
    const std::uint32_t write = write_.load (std::memory_order_relaxed);
    const std::uint32_t read = read_.load (std::memory_order_acquire);

    if (write - read >= (std::uint32_t) capacity)
        return;   // full: drop, never stall the MIDI callback

    TakeEvent event;
    event.beat = beat;
    event.velocity = std::clamp (velocity, 0.0f, 1.0f);
    event.pitch = std::clamp (pitch, 0, 127);
    event.on = on;

    ring_[(std::size_t) (write % (std::uint32_t) capacity)] = event;
    write_.store (write + 1, std::memory_order_release);
}

int TakeQueue::drain (TakeEvent* out, int max) noexcept
{
    if (out == nullptr || max <= 0)
        return 0;

    const std::uint32_t write = write_.load (std::memory_order_acquire);
    std::uint32_t read = read_.load (std::memory_order_relaxed);

    const auto available = write - read;
    const int count = (int) std::min (available, (std::uint32_t) max);

    for (int i = 0; i < count; ++i)
        out[i] = ring_[(std::size_t) ((read + (std::uint32_t) i)
                                      % (std::uint32_t) capacity)];

    read_.store (read + (std::uint32_t) count, std::memory_order_release);
    return count;
}

} // namespace phree::m3
