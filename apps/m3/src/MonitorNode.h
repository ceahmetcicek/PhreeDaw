#pragma once

#include "phree/engine/AudioNode.h"

namespace phree::m3
{

/**
    Live input monitoring (ADR 0074): the device input as a track's source.

    The graph has no notion of a device, so the owner hands the node this
    block's input immediately before process() and the node writes it as its
    own output. Sitting on the track's summing point means the input goes
    through exactly what the recorded take will: inserts in order, fader, pan,
    post-fader sends and the master, with the graph's PDC aligning it like any
    other source.

    Real-time contract:
      - setInput() is audio thread and runs immediately before process() for
        the same block. It stores pointers; nothing is copied or allocated.
      - The pointers are read during that process() and are dead afterwards,
        so every block needs a fresh setInput(). A block without one is
        silence, never the previous block replayed.
      - A null right channel means mono: the left one feeds both sides.
      - process() adds into its buffer like every other source node, because
        the graph zeroes the buffer and sums incoming edges first.
*/
class MonitorNode final : public engine::AudioNode
{
public:
    /// Audio thread, before process(). `samples` is clamped to the prepared
    /// block size; a null left channel, or zero samples, means silence.
    void setInput (const float* left, const float* right, int samples) noexcept;

    // engine::AudioNode
    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels,
                  int numChannels,
                  int numSamples) noexcept override;
    const char* name() const noexcept override { return "MonitorNode"; }

private:
    const float* left_ = nullptr;
    const float* right_ = nullptr;
    int samples_ = 0;
    int maxBlockSize_ = 0;
};

} // namespace phree::m3
