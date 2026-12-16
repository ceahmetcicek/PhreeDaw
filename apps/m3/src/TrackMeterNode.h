#pragma once

#include "phree/engine/AudioNode.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace phree::m3
{

/**
    Pass-through stereo peak meter, one per track.

    The graph already sums the track's inputs into this node's buffers, so
    process() only has to read them; leaving the samples untouched makes the
    node transparent and adds no latency. The peak is published in two
    atomics, the same lock-free pattern as the master meter: the audio thread
    only raises them, the UI timer exchanges them for zero.

    Real-time contract: process() allocates nothing, locks nothing and does no
    I/O. reset() and prepare() are safe on the audio/message thread.
*/
class TrackMeterNode final : public engine::AudioNode
{
public:
    void prepare (double, int) override {}

    void reset() noexcept override
    {
        peakLeft_.store (0.0f, std::memory_order_relaxed);
        peakRight_.store (0.0f, std::memory_order_relaxed);
    }

    void process (float* const* channels,
                  int numChannels,
                  int numSamples) noexcept override
    {
        if (channels == nullptr || channels[0] == nullptr || numSamples <= 0)
            return;

        float peakLeft = 0.0f;
        float peakRight = 0.0f;
        const float* const ch0 = channels[0];

        if (numChannels > 1 && channels[1] != nullptr)
        {
            const float* const ch1 = channels[1];
            for (int i = 0; i < numSamples; ++i)
            {
                peakLeft = std::max (peakLeft, std::abs (ch0[i]));
                peakRight = std::max (peakRight, std::abs (ch1[i]));
            }
        }
        else
        {
            for (int i = 0; i < numSamples; ++i)
                peakLeft = std::max (peakLeft, std::abs (ch0[i]));
            peakRight = peakLeft;
        }

        if (peakLeft > peakLeft_.load (std::memory_order_relaxed))
            peakLeft_.store (peakLeft, std::memory_order_relaxed);

        if (peakRight > peakRight_.load (std::memory_order_relaxed))
            peakRight_.store (peakRight, std::memory_order_relaxed);
    }

    [[nodiscard]] float takePeakLeft() noexcept
    {
        return peakLeft_.exchange (0.0f, std::memory_order_relaxed);
    }

    [[nodiscard]] float takePeakRight() noexcept
    {
        return peakRight_.exchange (0.0f, std::memory_order_relaxed);
    }

    const char* name() const noexcept override { return "TrackMeterNode"; }

private:
    std::atomic<float> peakLeft_ { 0.0f };
    std::atomic<float> peakRight_ { 0.0f };
};

} // namespace phree::m3
