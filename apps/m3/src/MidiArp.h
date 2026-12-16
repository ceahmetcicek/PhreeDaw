#pragma once

#include "NoteInstrument.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

namespace phree::m3
{

enum class ArpMode { up, down, upDown, random };

/// Live arpeggiator settings (ADR 0106), stored as text in Track::arp. The empty
/// text means no device, so a track without one stays byte-identical; a device
/// that is switched off keeps its settings (`enabled` false).
struct ArpSettings
{
    bool enabled = false;
    ArpMode mode = ArpMode::up;
    double rateBeats = 0.25;   // a sixteenth
    int octaves = 1;           // 1..4
    double gate = 0.5;         // 0.05..1 of a step

    friend bool operator== (const ArpSettings&, const ArpSettings&) = default;
};

[[nodiscard]] std::string encodeArp (const ArpSettings&);
[[nodiscard]] ArpSettings decodeArp (const std::string&);

/// The device card's knobs: mode, rate index (1/4..1/32), octaves, gate %.
[[nodiscard]] float arpCardValue (const ArpSettings&, int param) noexcept;
void setArpCardValue (ArpSettings&, int param, float value) noexcept;

/// Lock-free live settings: a knob reaches the running node without a rebuild.
class ArpControls
{
public:
    void store (const ArpSettings&) noexcept;
    [[nodiscard]] ArpSettings load() const noexcept;

private:
    std::atomic<int> mode_ { 0 };
    std::atomic<double> rateBeats_ { 0.25 };
    std::atomic<int> octaves_ { 1 };
    std::atomic<double> gate_ { 0.5 };
};

/**
    Wraps a track's instrument and turns held notes into a stepped sequence on
    the song grid: a step lands on its exact sample (AGENTS.md rule 3), steps
    count from the timeline's zero, so a loop or an export replays the same
    notes. Latency is the instrument's own, so PDC does not change. Called like
    any NoteInstrument: nothing here allocates, locks or blocks after prepare.
*/
class ArpInstrument final : public NoteInstrument
{
public:
    ArpInstrument (std::unique_ptr<NoteInstrument> inner, const ArpControls& controls, double bpm);

    void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override;
    void noteOff (std::int64_t sample, int pitch) noexcept override;
    void allNotesOff() noexcept override;
    void setPosition (std::int64_t sample) noexcept override;
    void setTransport (double samplesPerBeat, bool playing) noexcept override { inner_->setTransport (samplesPerBeat, playing); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    int latencySamples() const noexcept override { return inner_->latencySamples(); }
    const char* name() const noexcept override { return "ArpInstrument"; }

private:
    struct Event
    {
        std::int64_t sample = 0;
        int pitch = 0;
        float velocity = 0.0f;
        bool on = false;
    };

    struct Held
    {
        int pitch = 0;
        float velocity = 0.0f;
    };

    static constexpr int maxHeld = 16;
    static constexpr int maxEvents = 256;

    void push (const Event&) noexcept;
    void hold (int pitch, float velocity) noexcept;
    void unhold (int pitch) noexcept;
    void playStep (std::int64_t at) noexcept;
    void releaseSounding (std::int64_t at) noexcept;
    void clear() noexcept;
    void seekGrid (std::int64_t sample) noexcept;
    [[nodiscard]] std::int64_t stepSample (std::int64_t step) const noexcept;

    std::unique_ptr<NoteInstrument> inner_;
    const ArpControls& controls_;
    ArpSettings settings_;
    double bpm_;
    double sampleRate_ = 48000.0;
    double stepSamples_ = 1.0;
    std::array<Event, maxEvents> events_ {};
    int eventCount_ = 0;
    std::array<Held, maxHeld> held_ {};   // sorted by pitch
    int heldCount_ = 0;
    std::int64_t position_ = 0;
    std::int64_t nextStep_ = 0;
    std::uint64_t counter_ = 0;
    std::uint32_t seed_ = 0x9e3779b9u;
    int soundingPitch_ = -1;
    std::int64_t releaseAt_ = 0;
};

} // namespace phree::m3
