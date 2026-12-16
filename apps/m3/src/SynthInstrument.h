#pragma once

#include "NoteInstrument.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace phly::core { class SynthEngine; struct ModuleType; }

namespace phree::m3
{

/// The built-in PhlySynth instrument key (ADR 0070).
inline constexpr const char* synthInstrumentKey = "phlysynth";
[[nodiscard]] bool isSynthInstrumentKey (const std::string& key) noexcept;

/// PhlySynth's full parameter list (SynthEngine::getParamType()).
[[nodiscard]] const phly::core::ModuleType& synthParamType();

/// Plain values a patch text stands for ("id=value" lines; defaults where silent).
[[nodiscard]] std::vector<float> decodeSynth (const std::string& state);
[[nodiscard]] std::string encodeSynth (const std::vector<float>& values);

/// The device card's parameters (ADR 0070): waves, levels, filter,
/// envelopes, unison, glide, output, and the arp and step sequencer. Card
/// index i is engine parameter synthCardParam (i); the rest is reachable
/// through presets.
[[nodiscard]] const phly::core::ModuleType& synthCardType();

/// The card has two pages: the sound (cells before synthCardArpFrom) and
/// ARP/SEQ (settings from synthCardArpFrom, then note / on pairs per step
/// from synthCardStepsFrom).
inline constexpr int synthCardArpFrom = 32;
inline constexpr int synthCardStepsFrom = 41;
[[nodiscard]] int synthCardParam (int cardIndex) noexcept;

/// PhlySynth's RANDOM (ADR 0070): `vary` nudges the current patch by
/// `amount` (0.05..1), otherwise a new sound. The step sequencer and the
/// output level are left alone, like the plugin's default scope.
[[nodiscard]] std::string synthRandomState (const std::string& current, bool vary,
                                            float amount, juce::int64 seed);

/// Patch text for factory preset `index` (synthPresets()).
[[nodiscard]] std::string synthPresetState (int index);

/**
    Lock-free live patch, one per synth track. The message thread writes (knobs,
    automation lanes), the node copies changed values into its engine once per
    block.
*/
class SynthControls
{
public:
    SynthControls();
    void store (const std::vector<float>& values) noexcept;
    void set (int param, float value) noexcept;
    [[nodiscard]] float get (int param) const noexcept;
    [[nodiscard]] int size() const noexcept;

private:
    std::unique_ptr<std::atomic<float>[]> values_;
    int count_ = 0;
};

/**
    PhlySynth as a track instrument (ADR 0070). Note events are queued with
    their sample and handed to the engine as a MidiBuffer at their exact
    offset (AGENTS.md rule 3); the buffer is reserved in prepare().
*/
class SynthInstrumentNode final : public NoteInstrument
{
public:
    explicit SynthInstrumentNode (const SynthControls& controls);
    ~SynthInstrumentNode() override;

    void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override;
    void noteOff (std::int64_t sample, int pitch) noexcept override;
    void allNotesOff() noexcept override;
    void setPosition (std::int64_t sample) noexcept override;
    void setTransport (double samplesPerBeat, bool playing) noexcept override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    const char* name() const noexcept override { return "SynthInstrumentNode"; }

private:
    struct Event
    {
        std::int64_t sample = 0;
        int pitch = 0;
        float velocity = 0.0f;
        bool on = false;
    };

    static constexpr int maxEvents = 256;

    void push (const Event&) noexcept;

    const SynthControls& controls_;
    std::unique_ptr<phly::core::SynthEngine> engine_;
    std::vector<float> applied_;          // last values copied into the engine
    std::array<Event, maxEvents> events_ {};
    int eventCount_ = 0;
    std::int64_t position_ = 0;
    double sampleRate_ = 48000.0;
    double samplesPerBeat_ = 0.0;         // 0 until the player says; engine keeps 120 BPM
    bool playing_ = false;
    juce::MidiBuffer midi_;
    bool panic_ = false;                  // allNotesOff on the next block
};

} // namespace phree::m3
