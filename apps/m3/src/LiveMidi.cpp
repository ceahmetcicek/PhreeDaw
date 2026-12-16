#include "LiveMidi.h"

#include <algorithm>

namespace phree::m3
{

void LiveMidi::push (bool on, int pitch, float velocity) noexcept
{
    const std::uint32_t write = write_.load (std::memory_order_relaxed);
    const std::uint32_t read = read_.load (std::memory_order_acquire);

    if (write - read >= (std::uint32_t) capacity)
        return;   // full: drop, never block the MIDI thread

    LiveNote note;
    note.pitch = std::clamp (pitch, 0, 127);
    note.velocity = std::clamp (velocity, 0.0f, 1.0f);
    note.on = on;

    ring_[(std::size_t) (write % (std::uint32_t) capacity)] = note;
    write_.store (write + 1, std::memory_order_release);
}

int LiveMidi::drain (LiveNote* out, int max) noexcept
{
    if (out == nullptr || max <= 0)
        return 0;

    const std::uint32_t write = write_.load (std::memory_order_acquire);
    std::uint32_t read = read_.load (std::memory_order_relaxed);

    const std::uint32_t available = write - read;
    const int count = (int) std::min (available, (std::uint32_t) max);

    for (int i = 0; i < count; ++i)
    {
        out[i] = ring_[(std::size_t) ((read + (std::uint32_t) i)
                                      % (std::uint32_t) capacity)];
    }

    read_.store (read + (std::uint32_t) count, std::memory_order_release);
    return count;
}

} // namespace phree::m3
