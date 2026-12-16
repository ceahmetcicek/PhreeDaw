#pragma once

#include <phree/engine/AudioNode.h>

#include <cstdint>
#include <memory>
#include <utility>

namespace phree::m3
{

/**
    A graph node that plays notes: the track instrument when it is not the
    built-in sampler (ADR 0027). Implemented by the VST3 host node and by test
    doubles; ArrangementPlayer drives it.

    Timing: ArrangementPlayer calls noteOn()/noteOff() on the audio thread for
    events inside the block it is about to process, in the node's absolute
    sample timeline, then runs the graph for that block. The node must turn
    them into sample-accurate events inside that block (AGENTS.md rule 3).
    Note-offs for a sample come before note-ons for the same sample.

    Real-time: every member below is called on the audio thread (or on the
    message thread while the audio callback is detached) and must not
    allocate, lock or block. Capacity is fixed at construction; when it is
    full, events are dropped.
*/
class NoteInstrument : public engine::AudioNode
{
public:
    virtual void noteOn (std::int64_t sample, int pitch, float velocity) noexcept = 0;
    virtual void noteOff (std::int64_t sample, int pitch) noexcept = 0;

    /// Silence everything that is sounding (transport stop, seek, loop wrap).
    virtual void allNotesOff() noexcept = 0;

    /// Resync the node's absolute position after a transport jump.
    virtual void setPosition (std::int64_t sample) noexcept = 0;

    /// The project tempo and whether the transport runs, before each block, so
    /// a tempo-synced instrument (PhlySynth's arp and sequencer) follows the
    /// project instead of its own default. The beat position is the node's
    /// absolute sample over samplesPerBeat. Most instruments ignore it.
    virtual void setTransport (double samplesPerBeat, bool playing) noexcept
    {
        (void) samplesPerBeat;
        (void) playing;
    }
};

/**
    An instrument handed from one player to the next while it sounds. The graph
    prepares and resets every node it is given; this one has already been through
    that at the same rate and block size, and doing it again would silence it.
    Anything else goes straight to the instrument.
*/
class CarriedInstrument final : public NoteInstrument
{
public:
    CarriedInstrument (std::unique_ptr<NoteInstrument> inner, double sampleRate, int maxBlockSize)
        : inner_ (std::move (inner)), sampleRate_ (sampleRate), maxBlockSize_ (maxBlockSize)
    {
    }

    /// The instrument itself, so a second handover does not stack wrappers.
    [[nodiscard]] std::unique_ptr<NoteInstrument> takeInner() noexcept { return std::move (inner_); }

    void prepare (double sampleRate, int maxBlockSize) override
    {
        if (sampleRate == sampleRate_ && maxBlockSize == maxBlockSize_)
        {
            skipReset_ = true;
            return;
        }

        inner_->prepare (sampleRate, maxBlockSize);
        sampleRate_ = sampleRate;
        maxBlockSize_ = maxBlockSize;
    }

    void reset() noexcept override
    {
        if (skipReset_)
            skipReset_ = false;
        else
            inner_->reset();
    }

    void process (float* const* channels, int numChannels, int numSamples) noexcept override
    {
        inner_->process (channels, numChannels, numSamples);
    }

    int latencySamples() const noexcept override { return inner_->latencySamples(); }
    const char* name() const noexcept override { return inner_->name(); }

    void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override { inner_->noteOn (sample, pitch, velocity); }
    void noteOff (std::int64_t sample, int pitch) noexcept override { inner_->noteOff (sample, pitch); }
    void allNotesOff() noexcept override { inner_->allNotesOff(); }
    void setPosition (std::int64_t sample) noexcept override { inner_->setPosition (sample); }
    void setTransport (double samplesPerBeat, bool playing) noexcept override { inner_->setTransport (samplesPerBeat, playing); }

private:
    std::unique_ptr<NoteInstrument> inner_;
    double sampleRate_;
    int maxBlockSize_;
    bool skipReset_ = false;
};

} // namespace phree::m3
