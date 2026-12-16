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

/// The multisample instrument key (ADR 0107). Zones live in pluginState.
inline constexpr const char* multiSampleInstrumentKey = "multisample";
[[nodiscard]] bool isMultiSampleInstrumentKey (const std::string& key) noexcept;

inline constexpr int multiZoneCount = 16;

enum class ZoneParam { root, level, release, count };

/// One recorded note. A played note uses the zone with the nearest root.
struct SampleZone
{
    std::string path;       // empty = unused
    float root = 60.0f;     // MIDI note, C3 = 60 like the sampler
    float levelDb = 0.0f;   // -48..+12
    float releaseMs = 150.0f;   // 5..3000

    friend bool operator== (const SampleZone&, const SampleZone&) = default;
};

using ZoneMap = std::array<SampleZone, multiZoneCount>;

[[nodiscard]] float zoneValue (const SampleZone&, ZoneParam) noexcept;
void setZoneValue (SampleZone&, ZoneParam, float value) noexcept;   // clamps
[[nodiscard]] const char* zoneParamId (ZoneParam) noexcept;
[[nodiscard]] std::string encodeZones (const ZoneMap&);
[[nodiscard]] ZoneMap decodeZones (const std::string&);

/// The note named in a file name such as "Piano_C#3.wav", or -1. Uses the last
/// name that stands alone, so "Choir" or "A_take" do not read as notes.
[[nodiscard]] int rootFromFileName (const std::string& stem) noexcept;

/// Index of the used zone whose root is nearest `note`, lower root on a tie; -1 if none.
[[nodiscard]] int nearestZone (const ZoneMap&, int note) noexcept;

/// Lock-free live zone settings. Message thread writes, audio thread reads.
class MultiSampleControls
{
public:
    MultiSampleControls() noexcept { store (ZoneMap {}); }

    void store (const ZoneMap&) noexcept;
    [[nodiscard]] float get (int zone, ZoneParam p) const noexcept
    {
        return values_[(std::size_t) zone * (std::size_t) ZoneParam::count + (std::size_t) p]
            .load (std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<float>, (std::size_t) multiZoneCount * (std::size_t) ZoneParam::count> values_ {};
};

/**
    Chromatic multisample player. Which zones are in use is fixed at build (a
    new file rebuilds the node); root and level are read at note-on and release
    at note-off. Notes land on their exact sample (AGENTS.md rule 3). The voice
    pool is fixed; process() does not allocate, lock or block.
*/
class MultiSampleNode final : public NoteInstrument
{
public:
    using Samples = std::array<std::shared_ptr<const dsp::SampleBuffer>, multiZoneCount>;

    MultiSampleNode (Samples samples, const MultiSampleControls& controls);

    void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override;
    void noteOff (std::int64_t sample, int pitch) noexcept override;
    void allNotesOff() noexcept override;
    void setPosition (std::int64_t sample) noexcept override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    const char* name() const noexcept override { return "MultiSampleNode"; }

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
        bool releasing = false;
        int pitch = 0;
        int zone = 0;
        double position = 0.0;
        double increment = 1.0;
        float gain = 0.0f;
        float envelope = 1.0f;
        float releaseCoeff = 0.0f;
        std::uint64_t startOrder = 0;
    };

    static constexpr int maxVoices = 32;
    static constexpr int maxEvents = 256;

    void start (int pitch, float velocity) noexcept;
    void release (int pitch) noexcept;
    [[nodiscard]] int zoneFor (int pitch) const noexcept;

    Samples samples_;
    const MultiSampleControls& controls_;
    std::array<Voice, maxVoices> voices_ {};
    std::array<Event, maxEvents> events_ {};
    int eventCount_ = 0;
    std::int64_t position_ = 0;
    std::uint64_t nextOrder_ = 0;
    double sampleRate_ = 48000.0;
};

} // namespace phree::m3
