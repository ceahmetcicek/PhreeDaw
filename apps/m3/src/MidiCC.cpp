#include "MidiCC.h"

#include <algorithm>

namespace phree::m3
{

double ccLaneValue (const std::string& parameter, int controllerValue) noexcept
{
    const double t = (double) std::clamp (controllerValue, 0, 127) / 127.0;

    if (parameter == "volume")
        return model::minTrackGainDb + t * (model::maxTrackGainDb - model::minTrackGainDb);

    if (parameter == "pan")
        return -1.0 + 2.0 * t;

    return t;   // device parameters are normalised (ADR 0057)
}

void CCQueue::push (int controller, int value, std::int64_t sample) noexcept
{
    const std::uint32_t write = write_.load (std::memory_order_relaxed);
    const std::uint32_t read = read_.load (std::memory_order_acquire);

    if (write - read >= (std::uint32_t) capacity)
        return;   // full: drop, never stall the MIDI callback

    CCEvent event;
    event.controller = std::clamp (controller, 0, 127);
    event.value = std::clamp (value, 0, 127);
    event.sample = std::max<std::int64_t> (0, sample);

    ring_[(std::size_t) (write % (std::uint32_t) capacity)] = event;
    write_.store (write + 1, std::memory_order_release);
}

int CCQueue::drain (CCEvent* out, int max) noexcept
{
    if (out == nullptr || max <= 0)
        return 0;

    const std::uint32_t write = write_.load (std::memory_order_acquire);
    std::uint32_t read = read_.load (std::memory_order_relaxed);
    int count = 0;

    while (read != write && count < max)
    {
        out[count++] = ring_[(std::size_t) (read % (std::uint32_t) capacity)];
        ++read;
    }

    read_.store (read, std::memory_order_release);
    return count;
}

void CCTake::clear() noexcept
{
    groups_.clear();
    overflow_ = false;
}

std::size_t CCTake::pointCount() const noexcept
{
    std::size_t total = 0;

    for (const auto& group : groups_)
        total += group.points.size();

    return total;
}

void CCTake::record (model::TrackId track, const std::string& parameter,
                     std::int64_t sample, int controllerValue)
{
    if (track == 0 || ! model::isValidAutomationParameter (parameter))
        return;

    Group* group = nullptr;

    for (auto& candidate : groups_)
        if (candidate.track == track && candidate.parameter == parameter)
        {
            group = &candidate;
            break;
        }

    if (group == nullptr)
    {
        groups_.push_back ({ track, parameter, {} });
        group = &groups_.back();
    }

    if (group->points.size() >= model::maxAutomationPoints)
    {
        overflow_ = true;
        return;
    }

    const auto position = std::max<std::int64_t> (0, sample);
    const double value = ccLaneValue (parameter, controllerValue);

    // Two events can land on the same sample between two timer ticks; the
    // later value is the one the user heard.
    if (! group->points.empty() && group->points.back().sample == position)
    {
        group->points.back().value = value;
        return;
    }

    group->points.push_back ({ position, value });
}

std::vector<CCTake::Lane> CCTake::merge (const model::Project& project)
{
    std::vector<Lane> lanes;

    if (overflow_)
        return lanes;

    for (const auto& group : groups_)
    {
        auto points = group.points;
        std::stable_sort (points.begin(), points.end(),
                          [] (const Point& a, const Point& b) { return a.sample < b.sample; });

        std::vector<Point> recorded;

        for (const auto& point : points)
        {
            if (! recorded.empty() && recorded.back().sample == point.sample)
                recorded.back().value = point.value;
            else
                recorded.push_back (point);
        }

        if (recorded.empty())
            continue;

        const auto first = recorded.front().sample;
        const auto last = recorded.back().sample;

        std::vector<model::AutomationPoint> merged;
        const model::AutomationLane* existing = nullptr;

        if (const auto* track = project.findTrack (group.track))
            for (const auto& lane : track->automationLanes)
                if (lane.parameter == group.parameter)
                {
                    existing = &lane;
                    break;
                }

        if (existing != nullptr)
            for (const auto& point : existing->points)
                if (point.sample < first)
                    merged.push_back (point);

        for (const auto& point : recorded)
            merged.push_back ({ point.sample, point.value,
                                model::AutomationInterpolation::Linear });

        if (existing != nullptr)
            for (const auto& point : existing->points)
                if (point.sample > last)
                    merged.push_back (point);

        if (merged.size() > model::maxAutomationPoints)
        {
            overflow_ = true;
            return {};
        }

        lanes.push_back ({ group.track, group.parameter, std::move (merged) });
    }

    return lanes;
}

std::unique_ptr<model::Command>
makeCCAutomationCommand (const model::Project& project, std::vector<CCTake::Lane> lanes)
{
    if (lanes.empty())
        return nullptr;

    model::AutomationId nextId = 1;

    for (const auto& track : project.tracks())
        for (const auto& lane : track.automationLanes)
            nextId = std::max (nextId, lane.id + 1);

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.reserve (lanes.size());

    for (auto& lane : lanes)
    {
        model::AutomationId id = 0;

        if (const auto* track = project.findTrack (lane.track))
            for (const auto& existing : track->automationLanes)
                if (existing.parameter == lane.parameter)
                {
                    id = existing.id;
                    break;
                }

        if (id != 0)
            steps.push_back (std::make_unique<model::SetAutomationLane> (
                lane.track,
                model::AutomationLane { id, lane.parameter, std::move (lane.points) }));
        else
            steps.push_back (std::make_unique<model::AddAutomationLane> (
                lane.track,
                model::AutomationLane { nextId++, lane.parameter, std::move (lane.points) }));
    }

    return std::make_unique<model::CommandGroup> ("MIDI CC", std::move (steps));
}

} // namespace phree::m3
