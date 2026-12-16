// AutomationNode against its own definition: every sample must be exactly
// what the per-sample formula gives (pow for the volume, the cos/sin pan law
// of ADR 0001), whatever the node caches. Flat stretches, steps, the ground
// before the first point and after the last, a lane that is missing, seeks
// and odd block sizes are where a cache would show.

#include "AutomationNode.h"
#include "Test.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    using Points = std::vector<model::AutomationPoint>;

    /// The node's contract, written out the slow way.
    void reference (const Points& volume, const Points& pan, std::int64_t start,
                    float* left, float* right, int numSamples)
    {
        constexpr double quarterPi = 0.78539816339744830962;
        constexpr double sqrt2 = 1.41421356237309504880;

        for (int i = 0; i < numSamples; ++i)
        {
            const auto t = start + i;
            const double gain = std::pow (10.0, AutomationNode::valueAt (volume, t, 0.0) / 20.0);
            const double angle = (std::clamp (AutomationNode::valueAt (pan, t, 0.0), -1.0, 1.0) + 1.0) * quarterPi;
            left[i] *= (float) (gain * std::cos (angle) * sqrt2);
            right[i] *= (float) (gain * std::sin (angle) * sqrt2);
        }
    }

    float input (int channel, std::int64_t t)
    {
        return (float) std::sin (0.013 * (double) t + channel) * 0.5f;
    }

    /// Renders [0, length) in blocks of `block`, seeking to `seekTo` once the
    /// position passes `seekAt`; compares every sample with the reference.
    void check (const Points& volume, const Points& pan, int block, std::int64_t length,
                std::int64_t seekAt = -1, std::int64_t seekTo = 0)
    {
        AutomationNode node (volume, pan);
        node.setPosition (0);

        std::vector<float> l ((std::size_t) block), r ((std::size_t) block);
        std::vector<float> el ((std::size_t) block), er ((std::size_t) block);
        std::int64_t position = 0;
        bool seeked = false;

        for (std::int64_t done = 0; done < length; done += block)
        {
            if (! seeked && seekAt >= 0 && position >= seekAt)
            {
                position = seekTo;
                node.setPosition (seekTo);
                seeked = true;
            }

            for (int i = 0; i < block; ++i)
            {
                l[(std::size_t) i] = el[(std::size_t) i] = input (0, position + i);
                r[(std::size_t) i] = er[(std::size_t) i] = input (1, position + i);
            }

            float* channels[2] = { l.data(), r.data() };
            node.process (channels, 2, block);
            reference (volume, pan, position, el.data(), er.data(), block);

            for (int i = 0; i < block; ++i)
            {
                REQUIRE_MSG (l[(std::size_t) i] == el[(std::size_t) i] && r[(std::size_t) i] == er[(std::size_t) i],
                             "block " << block << " sample " << position + i);
            }

            position += block;
        }
    }
}

PHREE_TEST (automation_node_matches_its_per_sample_formula)
{
    using model::AutomationInterpolation;
    const auto linear = AutomationInterpolation::Linear;
    const auto step = AutomationInterpolation::Step;

    // A ramp, a flat stretch, a step, and ground after the last point.
    const Points volume {
        { 200, -12.0, linear }, { 1200, 0.0, linear }, { 2000, 0.0, linear },
        { 2600, -6.0, step }, { 3400, 3.0, linear }, { 4100, -24.0, linear }
    };
    const Points pan {
        { 0, -1.0, linear }, { 900, 1.0, step }, { 1700, 0.25, linear },
        { 2900, 0.25, linear }, { 3600, -0.6, linear }
    };

    for (const int block : { 1, 7, 64, 512 })
    {
        check (volume, {}, block, 5000);      // volume only: pan stays centred
        check ({}, pan, block, 5000);         // pan only: 0 dB throughout
        check (volume, pan, block, 5000);     // both
        check (volume, pan, block, 5000, 3000, 150);   // seek back mid-song
    }

    // One point: flat everywhere, before and after it.
    check ({ { 300, -3.5, linear } }, { { 300, 0.4, step } }, 128, 2000);
}
