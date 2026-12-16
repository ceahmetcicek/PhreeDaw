#pragma once

#include "phree/engine/AudioNode.h"

#include <atomic>
#include <cstdint>

namespace phree::dsp
{

/**
    Stereo gain/pan node.

    Real-time contract:
      - setGain()/setPan()/setGainDb() are message-thread only and lock free:
        they write the new target into an std::atomic<float> and return.
      - process() runs on the audio thread: no allocation, no locks. The ramp
        toward the target is computed and stepped in process() itself.

    Parameter changes are applied as a short linear ramp of at least 5 ms so
    they never click. Pan uses a constant-power law (cos/sin over a quarter
    turn), so hard-panning keeps the perceived loudness up.
*/
class GainNode final : public engine::AudioNode
{
public:
    /// Message thread. Linear gain factor.
    void setGain (float linearGain) noexcept;

    /// Message thread. Stereo position, -1 = hard left, +1 = hard right.
    /// Values outside [-1, 1] are clamped.
    ///
    /// Pan law: constant power with unity centre — cos/sin over a quarter
    /// turn scaled by sqrt(2), so pan 0 leaves channel gain at 1.0 and the
    /// summed energy is identical at every pan position.
    void setPan (float pan) noexcept;

    /// Message thread. Convenience for dB input.
    void setGainDb (float db) noexcept;

    // engine::AudioNode
    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels,
                  int numChannels,
                  int numSamples) noexcept override;
    const char* name() const noexcept override { return "GainNode"; }

private:
    // Message-thread targets. Written by setters, read every block.
    std::atomic<float> gainTarget_ { 1.0f };
    std::atomic<float> panTarget_ { 0.0f };

    // Audio-thread side state. Only ever touched from process()/prepare()/reset().
    float curL_ = 1.0f;      // current effective left-channel gain
    float curR_ = 1.0f;      // current effective right-channel gain
    float targetL_ = 1.0f;   // ramp destination
    float targetR_ = 1.0f;
    float stepL_ = 0.0f;     // per-sample ramp step
    float stepR_ = 0.0f;
    int rampLeft_ = 0;       // samples left in the current ramp
    int rampLen_ = 240;      // 5 ms at 48 kHz until prepare() knows better
    double sampleRate_ = 48000.0;
    bool prepared_ = false;
};

} // namespace phree::dsp
