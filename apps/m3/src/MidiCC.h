#pragma once

#include <phree/model/Commands.h>
#include <phree/model/Project.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace phree::m3
{

/**
    One MIDI controller event as the MIDI thread saw it (ADR 0083). `sample`
    is the arrangement playhead at that moment; the message thread resolves
    the binding and applies/records it later.
*/
struct CCEvent
{
    int controller = 0;
    int value = 0;
    std::int64_t sample = 0;
};

/**
    MIDI callback thread -> message thread, for MIDI CC automation.

    Fixed-ring SPSC, the same contract as TakeQueue: the callback never
    allocates or blocks, and a full ring drops events instead of stalling
    (AGENTS.md rules 1-2).
*/
class CCQueue
{
public:
    static constexpr int capacity = 512;

    /// MIDI thread. Controller clamps to 0..127, value to 0..127, sample to
    /// >= 0.
    void push (int controller, int value, std::int64_t sample) noexcept;

    /// Message thread. Copies at most `max` events; returns how many.
    int drain (CCEvent* out, int max) noexcept;

    [[nodiscard]] bool hasPending() const noexcept
    {
        return write_.load (std::memory_order_acquire)
               != read_.load (std::memory_order_acquire);
    }

private:
    std::array<CCEvent, capacity> ring_ {};
    std::atomic<std::uint32_t> write_ { 0 };
    std::atomic<std::uint32_t> read_ { 0 };
};

/**
    Controller value (0..127) in the lane parameter's own unit: dB for
    "volume", -1..+1 for "pan", normalised 0..1 for device parameters
    (ADR 0034/0057). Linear in the unit the lane already uses, so a CC ride
    draws the same shape the lane editor would.
*/
[[nodiscard]] double ccLaneValue (const std::string& parameter, int controllerValue) noexcept;

/**
    One MIDI CC pass, collected on the message thread (ADR 0083).

    Points are appended as events arrive; merge() turns them into final lane
    envelopes against the project's existing lanes. The recorded span
    replaces the old points inside it, so a second pass over the same bars
    rewrites those bars instead of stacking two envelopes on top of each
    other. The result is one CommandGroup: a CC pass is one undo step.
*/
class CCTake
{
public:
    void clear() noexcept;
    [[nodiscard]] bool empty() const noexcept { return groups_.empty(); }
    [[nodiscard]] bool overflow() const noexcept { return overflow_; }
    [[nodiscard]] std::size_t pointCount() const noexcept;

    /// Message thread. `controllerValue` is converted with ccLaneValue().
    void record (model::TrackId track, const std::string& parameter,
                 std::int64_t sample, int controllerValue);

    struct Lane
    {
        model::TrackId track = 0;
        std::string parameter;
        std::vector<model::AutomationPoint> points;
    };

    /// Final envelopes: existing points outside each recorded span plus the
    /// recorded points, linear, strictly increasing. Sets overflow() and
    /// returns {} if a merged lane would exceed maxAutomationPoints.
    [[nodiscard]] std::vector<Lane> merge (const model::Project& project);

private:
    struct Point
    {
        std::int64_t sample = 0;
        double value = 0.0;
    };

    struct Group
    {
        model::TrackId track = 0;
        std::string parameter;
        std::vector<Point> points;
    };

    std::vector<Group> groups_;
    bool overflow_ = false;
};

/// One CommandGroup that adds/replaces every lane in `lanes` (one undo
/// step). Null when `lanes` is empty. `project` is only read (ids and
/// existing lanes).
[[nodiscard]] std::unique_ptr<model::Command>
makeCCAutomationCommand (const model::Project& project, std::vector<CCTake::Lane> lanes);

} // namespace phree::m3
