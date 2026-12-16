#pragma once

#include "phree/engine/ClickSource.h"
#include "phree/engine/Transport.h"

namespace phree::engine
{

/**
    Minimal render engine: transport + metronome.

    This is the seam that later grows into the audio graph. Everything above it
    (offline render, realtime callback) feeds the same process() call, which is
    what guarantees bounce == playback.
*/
class Engine
{
public:
    void prepare (double sampleRate, int maxBlockSize) noexcept;

    Transport& transport() noexcept             { return transport_; }
    const Transport& transport() const noexcept { return transport_; }

    /// Renders numSamples of stereo audio, then advances the transport.
    void process (float* left, float* right, int numSamples) noexcept;

private:
    Transport transport_;
    ClickSource click_;
};

} // namespace phree::engine
