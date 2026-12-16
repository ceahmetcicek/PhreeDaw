#pragma once

#include <cstdint>

#include "phree/engine/Transport.h"

namespace phree::engine
{

/**
    Sample-accurate metronome.

    Output is a pure function of (transport position, block segmentation), so an
    offline render is bit-identical to the realtime stream. That property is the
    whole point of M0: it lets us test the engine without an audio device.

    Real-time contract: no allocation, no locks, fixed voice pool.
*/
class ClickSource
{
public:
    void prepare (double sampleRate) noexcept;

    /// Adds clicks into left/right. startSample is the absolute position of
    /// sample 0 of this block, before the transport advances.
    void render (float* left, float* right, int numSamples,
                 int64_t startSample, const Transport& transport) noexcept;

private:
    static constexpr int maxVoices = 8;
    static constexpr double tailSeconds = 0.06;
    static constexpr double decayTau = 0.008;
    static constexpr int beatsPerBar = 4; // M0: fixed 4/4

    struct Voice
    {
        int64_t startSample = 0;
        int64_t lengthSamples = 0;
        double frequency = 0.0;
        double gain = 0.0;
        bool active = false;
    };

    void trigger (int64_t sample, bool accent) noexcept;

    Voice voices_[maxVoices];
    int nextVoice_ = 0;
    double sampleRate_ = 48000.0;
    int64_t voiceLength_ = 2880;
};

} // namespace phree::engine
