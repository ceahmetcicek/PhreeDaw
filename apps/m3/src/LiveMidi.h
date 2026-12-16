#pragma once

#include <phree/model/Project.h>

#include <array>
#include <atomic>
#include <cstdint>

namespace phree::m3
{

/// One keyboard event, in the order the message thread saw it.
struct LiveNote
{
    int pitch = 60;
    float velocity = 1.0f;
    bool on = false;
};

/**
    Live keyboard bridge: MIDI callback (message thread) -> audio thread.

    Fixed ring, no allocation, no locks (AGENTS.md rules 1-2). The producer
    never blocks: when the ring is full the note is dropped - losing one note
    in a storm of unread events beats stalling the MIDI callback.

    Consumption is single-consumer: both players hold the same pointer, but
    only the active view's process() runs and drains it, so the SPSC contract
    holds. A note is applied at the next block start, which is also the
    physical limit of a live input path.
*/
class LiveMidi
{
public:
    static constexpr int capacity = 256;

    /// Message thread. `pitch` is clamped to 0..127, velocity to 0..1.
    void push (bool on, int pitch, float velocity) noexcept;

    /// Audio thread. Copies at most `max` events; returns how many.
    int drain (LiveNote* out, int max) noexcept;

    [[nodiscard]] bool hasPending() const noexcept
    {
        return write_.load (std::memory_order_acquire)
               != read_.load (std::memory_order_acquire);
    }

    /// True while a keyboard is open. Without it the players never touch the
    /// queue, so a DAW with no MIDI input behaves exactly as before.
    [[nodiscard]] bool isEnabled() const noexcept
    {
        return enabled_.load (std::memory_order_acquire);
    }

    void setEnabled (bool on) noexcept
    {
        enabled_.store (on, std::memory_order_release);
    }

    /// Track the notes play on (0 = none). UI state, so an atomic hand-off.
    void setTarget (model::TrackId id) noexcept
    {
        target_.store (id, std::memory_order_release);
    }

    [[nodiscard]] model::TrackId target() const noexcept
    {
        return target_.load (std::memory_order_acquire);
    }

private:
    std::array<LiveNote, capacity> ring_ {};
    std::atomic<std::uint32_t> write_ { 0 };
    std::atomic<std::uint32_t> read_ { 0 };
    std::atomic<bool> enabled_ { false };
    std::atomic<model::TrackId> target_ { 0 };
};

} // namespace phree::m3
