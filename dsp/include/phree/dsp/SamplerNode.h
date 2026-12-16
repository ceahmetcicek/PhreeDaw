#pragma once

#include "phree/engine/AudioNode.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace phree::dsp
{

/**
    A preloaded sample. Owned via std::shared_ptr<const SampleBuffer>; the
    SamplerNode holds its own reference-counted copy through setBuffer().
    Buffers are non-interleaved stereo and were rendered at @c sampleRate.
*/
struct SampleBuffer
{
    std::vector<float> left;
    std::vector<float> right;   // same length as left; mono-safe fallback
    double sampleRate = 48000.0;

    int64_t numSamples() const noexcept { return (int64_t) left.size(); }
};

/**
    Sample player with sample-accurate note starts.

    Real-time contract:
      - setBuffer() is message thread only. The hand-off is lock free: the
        node keeps an internal pool of buffer slots, the audio thread pins
        one via an atomic counter, and old buffers are released back here on
        this (message) thread only.
      - scheduleNoteOn() is lock free and must be called from a *single*
        producer thread (the scheduling thread); events ride a fixed-size
        SPSC ring allocated once in the constructor. Ring-full drops the
        note rather than allocating or blocking.
      - allNotesOff()/setPosition() are plain atomics and audio-thread safe.
      - process() runs on the audio thread: no allocation, no locks, no
        exceptions. Everything (voices, pending events, the ring) is
        preallocated at construction.

    Sample accuracy: the node keeps an absolute sample position that advances
    by numSamples on every process() call. A note scheduled at absolute
    sample N starts *exactly* at N - the block containing N is split at N,
    never quantised to the block start.

    Voice policy: maxVoices voices maximum. When a note starts and all
    voices are busy, the oldest sounding voice is stolen (hard stop).
    Voice output is hard-clipped at +/-2.0 after summation as a stack
    protection, and denormals are flushed to zero.
*/
class SamplerNode final : public engine::AudioNode
{
public:
    static constexpr int maxVoices = 16;

    /// @param eventCapacity ring capacity (rounded up to a power of two).
    /// Storage for the SPSC event ring is allocated here, off the audio thread.
    explicit SamplerNode (size_t eventCapacity = 1024);

    /// Off the audio thread. The node keeps its own reference-counted copy;
    /// @c buffer may be released by the caller immediately afterwards.
    /// If the (small, fixed) slot pool is momentarily exhausted the new
    /// buffer is dropped and the previous one keeps playing. Ordinary
    /// message-thread usage cannot hit this with four slots.
    void setBuffer (std::shared_ptr<const SampleBuffer> buffer);

    /// Lock free. Safe from the scheduling thread (single producer).
    /// @param absoluteSample is in the node's absolute sample timeline
    /// (the counter advanced by process(), resynced by setPosition()).
    /// Notes scheduled in the past relative to it fire immediately at the
    /// next process() block start.
    /// @param playbackRate 1.0 = original pitch. 2.0 is one octave up;
    /// invalid (non-positive/non-finite) values are treated as 1.0. The voice
    /// resamples the buffer; it does not change the buffer or take a lock.
    void scheduleNoteOn (int64_t absoluteSample, float velocity,
                         double playbackRate = 1.0) noexcept;

    /// Force-stop everything sounding or waiting. Audio thread safe,
    /// no allocation. Notes still queued in the SPSC ring (scheduled after
    /// this call or still unread by it) are unaffected.
    void allNotesOff() noexcept;

    /// Resync the internal absolute position counter after a transport jump.
    /// Effective from the next process() block; like setPosition anywhere in
    /// a DAW, calling it while a block is in flight is inherently racy at
    /// block granularity (the finishing block wins the final write).
    void setPosition (int64_t absoluteSample) noexcept;

    // engine::AudioNode
    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels,
                  int numChannels,
                  int numSamples) noexcept override;
    const char* name() const noexcept override { return "SamplerNode"; }

private:
    // ------------------------------------------------------------------
    // Buffer slot hand-off (message thread <-> audio thread).
    //
    // Protocol (no locks, no shared_ptr copies on the audio thread):
    //   audio: pin() -- load published slot, ++readers, re-check published;
    //          only deref slot->buf when the re-check still says ours, and
    //          --readers at the end of process(). A failed re-check means
    //          the message thread replaced the publication mid-pin; retry.
    //   message: only write slot.buf when the slot is NOT published and its
    //          readers == 0, then atomically publish it. Because the audio
    //          thread only ever dereferences buf while readers > 0 and its
    //          publication re-check passed, a concurrent writer can only
    //          exist for a slot the audio thread cannot observe.
    // Old buffers are freed here on the message thread. maxSlots bounds the
    // transfer chatter; 4 is ample for one thread.
    //
    struct Slot
    {
        std::atomic<int> readers { 0 };
        std::shared_ptr<const SampleBuffer> buf;   // message-thread owned while unpublished
    };
    static constexpr int maxSlots = 4;
    Slot slots_[maxSlots];
    std::atomic<Slot*> published_ { nullptr };

    // ------------------------------------------------------------------
    // SPSC event ring, single producer (scheduling thread) -> single
    // consumer (audio thread). Allocated once in the constructor.
    struct NoteEvent
    {
        int64_t absoluteSample;
        float velocity;
        double playbackRate = 1.0;
    };
    std::vector<NoteEvent> ring_;
    std::atomic<size_t> ringWrite_ { 0 };
    std::atomic<size_t> ringRead_ { 0 };
    size_t ringMask_ = 0;

    // ------------------------------------------------------------------
    // Audio-thread-only state.
    static constexpr int maxPending = 1024;   // future-start events waiting
    NoteEvent pending_[maxPending] {};
    int numPending_ = 0;

    struct Voice
    {
        bool active = false;
        uint32_t seq = 0;     // allocation order; lowest is the oldest voice
        float velocity = 0.0f;
        double playPos = 0.0; // playback frame position inside the buffer
        double playbackRate = 1.0; // per-voice pitch ratio
    };
    Voice voices_[maxVoices] {};
    uint32_t stealSeq_ = 0;

    double sampleRate_ = 48000.0;
    std::atomic<int64_t> position_ { 0 };

    void allocateVoice (int64_t startAbs, float velocity, double playbackRate) noexcept;

    // Renders the currently sounding voices over [firstSample, firstSample + numSamples)
    // of this block, then overwrites the output with the summed voice output
    // (sampler output is a source: every sample of the port is written).
    void render (float* outL, float* outR, int firstSample,
                 int numSamples, const SampleBuffer* buf, double rate) noexcept;
};

} // namespace phree::dsp
