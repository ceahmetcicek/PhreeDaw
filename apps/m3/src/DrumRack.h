#pragma once

#include "NoteInstrument.h"

#include <phree/dsp/SamplerNode.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

namespace phree::m3
{

/// The drum rack instrument key (ADR 0105). Pad files live in the track's
/// pluginState, so one track keeps one ordinary instrument key.
inline constexpr const char* drumRackInstrumentKey = "drumrack";
[[nodiscard]] bool isDrumRackInstrumentKey (const std::string& key) noexcept;

inline constexpr int drumPadCount = 16;
inline constexpr int drumFirstNote = 36;   // C1, the General MIDI kick; pads are chromatic

/// -1 when `note` is outside the 16 pads.
[[nodiscard]] int drumPadForNote (int note) noexcept;

enum class DrumPadParam { level, tune, pan, count };

struct DrumPad
{
    std::string path;       // project-relative or absolute, empty = no sample
    float levelDb = 0.0f;   // -48..+12 dB
    float tune = 0.0f;      // -24..+24 semitones
    float pan = 0.0f;       // -1..+1

    friend bool operator== (const DrumPad&, const DrumPad&) = default;
};

using DrumKit = std::array<DrumPad, drumPadCount>;

[[nodiscard]] float drumPadValue (const DrumPad&, DrumPadParam) noexcept;
void setDrumPadValue (DrumPad&, DrumPadParam, float value) noexcept;   // clamps
[[nodiscard]] const char* drumPadParamId (DrumPadParam) noexcept;

/// "pad3.path=..." lines; a pad at its defaults writes nothing.
[[nodiscard]] std::string encodeDrumKit (const DrumKit&);
[[nodiscard]] DrumKit decodeDrumKit (const std::string&);

/// Lock-free live pad settings. Message thread writes, audio thread reads.
class DrumRackControls
{
public:
    DrumRackControls() noexcept { store (DrumKit {}); }

    void store (const DrumKit&) noexcept;
    [[nodiscard]] float get (int pad, DrumPadParam p) const noexcept
    {
        return values_[index (pad, p)].load (std::memory_order_relaxed);
    }

private:
    [[nodiscard]] static std::size_t index (int pad, DrumPadParam p) noexcept
    {
        return (std::size_t) pad * (std::size_t) DrumPadParam::count + (std::size_t) p;
    }

    std::array<std::atomic<float>, (std::size_t) drumPadCount * (std::size_t) DrumPadParam::count> values_ {};
};

/**
    One-shot sample pads. A note starts its pad on its exact sample (AGENTS.md
    rule 3) and plays to the end of the file; note-off is ignored, as on a drum
    machine. Retriggering layers a new voice over the ringing one. The voice
    pool is fixed: when it is full the oldest voice is stolen. process() does
    not allocate, lock or block, and it only reads the buffers it was built with.
*/
class DrumRackNode final : public NoteInstrument
{
public:
    using Samples = std::array<std::shared_ptr<const dsp::SampleBuffer>, drumPadCount>;

    DrumRackNode (Samples samples, const DrumRackControls& controls);

    void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override;
    void noteOff (std::int64_t, int) noexcept override {}
    void allNotesOff() noexcept override;
    void setPosition (std::int64_t sample) noexcept override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    const char* name() const noexcept override { return "DrumRackNode"; }

private:
    struct Event
    {
        std::int64_t sample = 0;
        int pad = 0;
        float velocity = 0.0f;
    };

    struct Voice
    {
        bool active = false;
        int pad = 0;
        double position = 0.0;
        double increment = 1.0;
        float gainLeft = 0.0f;
        float gainRight = 0.0f;
        std::uint64_t startOrder = 0;
    };

    static constexpr int maxVoices = 32;
    static constexpr int maxEvents = 256;

    void start (int pad, float velocity) noexcept;

    Samples samples_;
    const DrumRackControls& controls_;
    std::array<Voice, maxVoices> voices_ {};
    std::array<Event, maxEvents> events_ {};
    int eventCount_ = 0;
    std::int64_t position_ = 0;
    std::uint64_t nextOrder_ = 0;
    double sampleRate_ = 48000.0;
};

} // namespace phree::m3
