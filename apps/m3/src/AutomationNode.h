#pragma once

#include <phree/engine/AudioNode.h>
#include <phree/model/Project.h>

#include <cstdint>
#include <limits>
#include <vector>

namespace phree::m3
{

/**
    Applies a track's volume and pan automation (ADR 0034), sample by sample,
    after the track's fader node. An empty envelope is neutral (0 dB / centre),
    so the owner sets the fader to unity for every automated parameter and
    lets this node carry the value. Pan uses the GainNode law (ADR 0001):
    cos/sin quarter turn scaled by sqrt(2), unity at centre.

    Real time: the envelopes are copied at construction; process() only reads
    them and walks a cursor, no allocation or locks. setPosition() re-seeks the
    cursors (audio thread on seek/loop, or with the callback detached).
*/
class AutomationNode final : public engine::AudioNode
{
public:
    AutomationNode (std::vector<model::AutomationPoint> volume,
                    std::vector<model::AutomationPoint> pan);

    void setPosition (std::int64_t sample) noexcept;

    /// Envelope value at `sample` (headless tests, drawing). `fallback` for
    /// an empty envelope.
    [[nodiscard]] static double valueAt (const std::vector<model::AutomationPoint>&,
                                         std::int64_t sample, double fallback) noexcept;

    void prepare (double, int) override {}
    void reset() noexcept override {}
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    const char* name() const noexcept override { return "AutomationNode"; }

private:
    struct Envelope
    {
        std::vector<model::AutomationPoint> points;
        std::size_t cursor = 0;   // index of the last point at or before the position

        void seek (std::int64_t sample) noexcept;
        [[nodiscard]] double next (std::int64_t sample, double fallback) noexcept;
    };

    Envelope volume_, pan_;
    std::int64_t position_ = 0;

    // The multipliers of the last sample and the lane values they came from:
    // pow, cos and sin run only when a value moves, so a flat stretch, a step
    // or a missing lane costs a compare. NaN never matches, so the first
    // sample computes. Same expressions as before, so the same bits.
    double lastVolume_ = std::numeric_limits<double>::quiet_NaN();
    double lastPan_ = std::numeric_limits<double>::quiet_NaN();
    double gain_ = 1.0, cos_ = 1.0, sin_ = 0.0;
    float leftGain_ = 1.0f, rightGain_ = 1.0f;
};

} // namespace phree::m3
