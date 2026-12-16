#pragma once

#include "NoteInstrument.h"

#include <phree/dsp/SamplerNode.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>

namespace phree::m3
{

/**
    The sampler device's settings (ADR 0055). Stored in Track::pluginState as
    "id=value" lines; the live copy is atomics so a knob reaches the running
    voice without an engine rebuild (the node reads them once per block).
*/
struct SamplerSettings
{
    float start = 0.0f;       // 0..1 of the file
    float end = 1.0f;         // 0..1, > start
    int root = 60;            // MIDI note that plays the file unpitched (C3)
    float attackMs = 1.0f;
    float decayMs = 200.0f;
    float sustain = 1.0f;     // 0..1
    float releaseMs = 60.0f;
    bool gate = false;        // false = one-shot (plays to the end), true = note length
    float gainDb = 0.0f;

    // Loop (ADR 0056): while the voice sounds it repeats [loopStart, loopEnd)
    // of the file; a note-off then releases it even in one-shot mode.
    bool loop = false;
    float loopStart = 0.0f;   // 0..1 of the file, inside start..end
    float loopEnd = 1.0f;

    // Per-voice state-variable filter: 0 off, 1 low-pass, 2 high-pass, 3 band-pass.
    int filter = 0;
    float cutoffHz = 20000.0f;
    float resonance = 0.0f;   // 0..1

    friend bool operator== (const SamplerSettings&, const SamplerSettings&) = default;
};

/// Parameter order shared by the UI and the state text.
enum class SamplerParam { start, end, root, attack, decay, sustain, release, gate, gain,
                          loop, loopStart, loopEnd, filter, cutoff, resonance, count };

[[nodiscard]] float samplerValue (const SamplerSettings&, SamplerParam) noexcept;
void setSamplerValue (SamplerSettings&, SamplerParam, float value) noexcept;   // clamps
[[nodiscard]] const char* samplerParamId (SamplerParam) noexcept;
[[nodiscard]] std::string encodeSampler (const SamplerSettings&);
[[nodiscard]] SamplerSettings decodeSampler (const std::string&);   // defaults where silent

/// Lock-free live settings. Message thread writes, audio thread reads.
class SamplerControls
{
public:
    void store (const SamplerSettings&) noexcept;
    [[nodiscard]] SamplerSettings load() const noexcept;
    /// One parameter (plain units); audio-thread safe (automation, ADR 0057).
    void set (SamplerParam p, float value) noexcept
    {
        values_[(std::size_t) p].store (value, std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<float>, (std::size_t) SamplerParam::count> values_ {};
};

/**
    Polyphonic sample player for "sample:" tracks: pitch from the root note,
    start/end window, ADSR, one-shot or gate. 16 voices, preallocated; events
    are applied at their exact sample (AGENTS.md rule 3).
*/
class SampleInstrumentNode final : public NoteInstrument
{
public:
    SampleInstrumentNode (std::shared_ptr<const dsp::SampleBuffer> sample,
                          const SamplerControls& controls) noexcept;

    void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override;
    void noteOff (std::int64_t sample, int pitch) noexcept override;
    void allNotesOff() noexcept override;
    void setPosition (std::int64_t sample) noexcept override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    const char* name() const noexcept override { return "SampleInstrumentNode"; }

private:
    struct Event
    {
        std::int64_t sample = 0;
        int pitch = 0;
        float velocity = 0.0f;
        bool on = false;
    };

    struct Voice
    {
        bool active = false;
        int pitch = 0;
        double position = 0.0;     // in source samples
        double ratio = 1.0;
        float velocity = 1.0f;
        int stage = 0;             // 0 attack, 1 decay, 2 sustain, 3 release
        float level = 0.0f;
        float ic1[2] {}, ic2[2] {};   // filter state per channel
    };

    static constexpr int maxVoices = 16;
    static constexpr int maxEvents = 256;

    void start (int pitch, float velocity) noexcept;
    void release (int pitch) noexcept;

    std::shared_ptr<const dsp::SampleBuffer> sample_;
    const SamplerControls& controls_;
    SamplerSettings settings_;
    std::array<Voice, maxVoices> voices_ {};
    std::array<Event, maxEvents> events_ {};
    int eventCount_ = 0;
    std::int64_t position_ = 0;
    double sampleRate_ = 48000.0;
    double rateRatio_ = 1.0;       // file rate / engine rate
};

} // namespace phree::m3
