#include "AutomationNode.h"

#include <algorithm>
#include <cmath>

namespace phree::m3
{

namespace
{
    constexpr double kQuarterPi = 0.78539816339744830962;
    constexpr double kSqrt2 = 1.41421356237309504880;

    double segmentValue (const model::AutomationPoint& a, const model::AutomationPoint* b,
                         std::int64_t sample) noexcept
    {
        if (b == nullptr || a.interpolation == model::AutomationInterpolation::Step
            || b->sample <= a.sample)
            return a.value;

        const double t = (double) (sample - a.sample) / (double) (b->sample - a.sample);
        return a.value + (b->value - a.value) * std::clamp (t, 0.0, 1.0);
    }
}

AutomationNode::AutomationNode (std::vector<model::AutomationPoint> volume,
                                std::vector<model::AutomationPoint> pan)
{
    volume_.points = std::move (volume);
    pan_.points = std::move (pan);
    setPosition (0);
}

double AutomationNode::valueAt (const std::vector<model::AutomationPoint>& points,
                                std::int64_t sample, double fallback) noexcept
{
    if (points.empty())
        return fallback;

    if (sample <= points.front().sample)
        return points.front().value;

    const auto it = std::upper_bound (points.begin(), points.end(), sample,
                                      [] (std::int64_t s, const model::AutomationPoint& p) { return s < p.sample; });
    const auto& a = *(it - 1);
    return segmentValue (a, it == points.end() ? nullptr : &*it, sample);
}

void AutomationNode::Envelope::seek (std::int64_t sample) noexcept
{
    const auto it = std::upper_bound (points.begin(), points.end(), sample,
                                      [] (std::int64_t s, const model::AutomationPoint& p) { return s < p.sample; });
    cursor = it == points.begin() ? 0 : (std::size_t) (it - points.begin()) - 1;
}

double AutomationNode::Envelope::next (std::int64_t sample, double fallback) noexcept
{
    if (points.empty())
        return fallback;

    if (sample <= points.front().sample)
        return points.front().value;

    // Positions only move forward between seeks, so the cursor walks.
    while (cursor + 1 < points.size() && points[cursor + 1].sample <= sample)
        ++cursor;

    return segmentValue (points[cursor], cursor + 1 < points.size() ? &points[cursor + 1] : nullptr,
                         sample);
}

void AutomationNode::setPosition (std::int64_t sample) noexcept
{
    position_ = sample;
    volume_.seek (sample);
    pan_.seek (sample);
}

void AutomationNode::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    // No lanes: unity gain and a centred pan multiply by exactly 1.0f.
    if (volume_.points.empty() && pan_.points.empty())
    {
        position_ += numSamples;
        return;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        const auto t = position_ + i;
        const double volume = volume_.next (t, 0.0);
        const double pan = pan_.next (t, 0.0);

        if (volume != lastVolume_ || pan != lastPan_)
        {
            if (volume != lastVolume_)
            {
                lastVolume_ = volume;
                gain_ = std::pow (10.0, volume / 20.0);
            }

            if (pan != lastPan_)
            {
                lastPan_ = pan;
                const double angle = (std::clamp (pan, -1.0, 1.0) + 1.0) * kQuarterPi;
                cos_ = std::cos (angle);
                sin_ = std::sin (angle);
            }

            leftGain_ = (float) (gain_ * cos_ * kSqrt2);
            rightGain_ = (float) (gain_ * sin_ * kSqrt2);
        }

        channels[0][i] *= leftGain_;

        if (numChannels > 1)
            channels[1][i] *= rightGain_;
    }

    position_ += numSamples;
}

} // namespace phree::m3
