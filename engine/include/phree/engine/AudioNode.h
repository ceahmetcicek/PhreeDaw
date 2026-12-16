#pragma once

#include <cstdint>

namespace phree::engine
{

/**
    FROZEN CONTRACT — do not modify.

    Owned by the human. Streams 2 (graph) and 3 (dsp) both compile against this
    header. If you think it needs a change, stop and report it; do not edit it.

    Real-time contract:
      - prepare() may allocate and is called off the audio thread.
      - reset() may be called on the audio thread but must not allocate.
      - process() runs on the audio thread: no allocation, no locks, no I/O,
        no exceptions, bounded time.

    Buffers are non-interleaved float, owned by the caller (the graph). A node
    must write every sample of every output channel it is given.
*/
class AudioNode
{
public:
    virtual ~AudioNode() = default;

    /// Called before playback and on sample-rate / block-size change.
    virtual void prepare (double sampleRate, int maxBlockSize) = 0;

    /// Clears internal state (voices, envelopes, delay lines). No allocation.
    virtual void reset() noexcept = 0;

    /// In-place processing of one stereo port. channels[0] = left, [1] = right.
    /// Guaranteed: numChannels == 2, numSamples <= maxBlockSize from prepare().
    virtual void process (float* const* channels,
                          int numChannels,
                          int numSamples) noexcept = 0;

    /// Reported latency in samples at the current sample rate. The graph uses
    /// this for plug-in delay compensation. Must be constant between prepare()
    /// calls.
    virtual int latencySamples() const noexcept { return 0; }

    /// Diagnostic label. Must point to static storage.
    virtual const char* name() const noexcept { return "node"; }
};

} // namespace phree::engine
