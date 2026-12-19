#pragma once

#include <phree/dsp/SamplerNode.h>
#include <phree/engine/AudioNode.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace phree::m3
{

/**
    Plays a track's audio clips (ADR 0031): each segment copies its buffer to
    the timeline at [start, start + length), reading from `offset` into the
    audio. Buffers are already at the engine sample rate (the app converts on
    import/load), immutable and shared; the node only reads them.

    A segment with a loop slice (ADR 0068) repeats [loopStart, loopEnd) of its
    content for the whole placement: the clip plays from `offset` up to
    loopEnd, then wraps to loopStart and keeps cycling. The last fadeSamples
    of every cycle crossfade into the slice start, so the wrap does not click.

    Sample accurate: a segment boundary inside a block lands on its exact
    sample. A 32-sample linear fade at every segment edge avoids clicks when a
    clip cuts into audio.

    An audio clip is timeline content, not a voice: `setActive(false)` parks it
    so it neither sounds nor advances. The arrangement player uses that while
    the transport is stopped, because input monitoring keeps the graph
    rendering (ADR 0074) and the clip must not play on its own.

    Real time: process() reads preallocated, immutable data only — no
    allocation, locks or shared_ptr copies. setPosition() is called by the
    player on the audio thread (seek/loop) or while the callback is detached.
*/
class AudioClipNode final : public engine::AudioNode
{
public:
    struct Segment
    {
        std::int64_t start = 0;
        std::int64_t length = 0;
        std::int64_t offset = 0;
        std::shared_ptr<const dsp::SampleBuffer> audio;
        float gain = 1.0f;            // linear clip gain (ADR 0033)
        std::int64_t fadeIn = 0;      // samples; at least fadeSamples is applied
        std::int64_t fadeOut = 0;

        /// Content slice the segment repeats, in content samples (ADR 0068).
        /// loopEnd <= loopStart means "no loop": play the file straight
        /// through, the behaviour before audio clip loops existed.
        std::int64_t loopStart = 0;
        std::int64_t loopEnd = 0;

        /// No fades at all, not even the anti-click one: a freeze file
        /// (ADR 0125) is the track's own render, so its first and last
        /// samples must come out exactly as rendered.
        bool exactEdges = false;
    };

    static constexpr int fadeSamples = 32;

    /// Message thread. Segments with no audio or no length are dropped.
    explicit AudioClipNode (std::vector<Segment> segments);

    /// Message thread. What the node can play: valid segments, sorted by start.
    [[nodiscard]] static std::vector<Segment> usable (std::vector<Segment> segments);

    /// Audio thread. New segments from usable(), no allocation; the old ones leave
    /// in `other` to be freed on the message thread. The position carries on.
    void swapSegments (std::vector<Segment>& other) noexcept { segments_.swap (other); }

    void setPosition (std::int64_t sample) noexcept { position_ = sample; }

    /// Audio thread. A stopped transport parks the node: it outputs silence and
    /// does not advance, so a graph kept alive by monitoring cannot play it.
    void setActive (bool active) noexcept { active_ = active; }

    void prepare (double, int) override {}
    void reset() noexcept override {}
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    const char* name() const noexcept override { return "AudioClipNode"; }

private:
    std::vector<Segment> segments_;   // sorted by start
    std::int64_t position_ = 0;
    bool active_ = false;             // starts parked: nothing plays until Play
};

} // namespace phree::m3
