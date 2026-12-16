#pragma once

#include <phree/model/Pattern.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace phree::m3
{

/**
    One recorded keyboard take, in the target clip's cycle.

    The MIDI callback (message thread) reports raw transport beats; this class
    turns them into note positions inside the clip's cycle, pairs note-ons with
    note-offs, and finally appends them to a pattern. Keeping the arithmetic
    here - away from the window - is what makes it testable: the window only
    supplies "what beat is it now" and "which pattern".

    A take that ends with keys still down is closed with finishAll(): those
    notes get whatever length they had, never dropped.
*/
class MidiTake
{
public:
    void clear() noexcept;
    [[nodiscard]] bool empty() const noexcept { return notes_.empty(); }
    [[nodiscard]] int noteCount() const noexcept { return (int) notes_.size(); }

    /// `originBeat` is where the clip's cycle starts on the timeline;
    /// `cycleBeats` is the pattern length.
    void start (double originBeat, double cycleBeats) noexcept;
    /// A take with no clip yet (ADR 0050): notes keep their place after
    /// `originBeat` and nothing wraps. The clip is cut to fit afterwards.
    void startOpenEnded (double originBeat) noexcept;
    void noteOn (int pitch, double beat, float velocity) noexcept;
    void noteOff (int pitch, double beat) noexcept;
    /// Closes every held note at `beat` (transport stopped, REC pressed again).
    void finishAll (double beat) noexcept;

    /// Where the latest note ends, in beats after the origin. 0 when empty.
    [[nodiscard]] double lastEndBeat() const noexcept;

    /// Appends the take to `pattern`, clamped into its cycle and sorted into
    /// the model's canonical order. Appends only: the pattern's own notes stay.
    void appendTo (model::Pattern& pattern) const;

private:
    struct Note
    {
        int pitch = 60;
        double start = 0.0;
        double length = 0.0;
        float velocity = 1.0f;
    };

    /// Beat inside the cycle; `beat` may be before the origin (wrapped).
    [[nodiscard]] double relativeBeat (double beat) const noexcept;

    std::vector<Note> notes_;
    std::array<int, 128> open_ {};   // index + 1 into notes_, 0 = not held
    double origin_ = 0.0;
    double cycle_ = 0.0;
    bool openEnded_ = false;
};

/// One keyboard event as the MIDI thread saw it, already stamped with the
/// transport beat of that moment.
struct TakeEvent
{
    double beat = 0.0;
    float velocity = 1.0f;
    int pitch = 60;
    bool on = false;
};

/**
    MIDI callback thread -> message thread, for the take being recorded.

    The beat is stamped on the MIDI thread, where the timing is accurate, and
    the note arithmetic runs later on the message thread, where growing a
    vector is allowed. Same fixed-ring SPSC contract as LiveMidi (AGENTS.md
    rules 1-2): the callback never blocks and never touches the take.
*/
class TakeQueue
{
public:
    static constexpr int capacity = 256;

    /// MIDI thread. `pitch` clamps to 0..127, velocity to 0..1.
    void push (bool on, int pitch, float velocity, double beat) noexcept;

    /// Message thread. Copies at most `max` events; returns how many.
    int drain (TakeEvent* out, int max) noexcept;

    [[nodiscard]] bool hasPending() const noexcept
    {
        return write_.load (std::memory_order_acquire)
               != read_.load (std::memory_order_acquire);
    }

private:
    std::array<TakeEvent, capacity> ring_ {};
    std::atomic<std::uint32_t> write_ { 0 };
    std::atomic<std::uint32_t> read_ { 0 };
};

} // namespace phree::m3
