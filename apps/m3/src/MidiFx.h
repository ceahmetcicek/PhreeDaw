#pragma once

#include "NoteInstrument.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace phree::m3
{

/**
    One live MIDI effect in a track's chain. The first seven devices are
    Ableton's MIDI effect set; the step sequencer (ADR 0122) plays a 16-step
    pattern. They wrap the track's NoteInstrument, so a sampler, a built-in
    sound, PhlySynth, Drum Rack and a VST3 instrument all behave the same
    (ADR 0106 established the pattern with the arpeggiator).
*/
enum class MidiFxKind { chord, pitch, scale, velocity, length, random, echo, sequencer };

/// A chain holds at most this many devices (the card strip's fixed slots).
inline constexpr int midiFxMaxDevices = 8;

/// The knob devices use up to five values and store exactly five, so their
/// saved text never changed; the sequencer stores all of midiFxParamCount.
inline constexpr int midiFxKnobCount = 5;

/// The sequencer (ADR 0122): five settings, then a note / on pair per step.
inline constexpr int midiFxSeqSteps = 16;
inline constexpr int midiFxSeqStepsFrom = midiFxKnobCount;
enum class SeqParam { mode, rate, length, gate, root };   // the five settings
[[nodiscard]] constexpr int seqNoteParam (int step) noexcept { return midiFxSeqStepsFrom + 2 * step; }
[[nodiscard]] constexpr int seqOnParam (int step) noexcept { return midiFxSeqStepsFrom + 2 * step + 1; }

/// Room for every device's values: the sequencer's are the most.
inline constexpr int midiFxParamCount = midiFxSeqStepsFrom + 2 * midiFxSeqSteps;

/**
    One device in a track's chain. `values` are the card's knob values in the
    kind's own units (see midiFxParamMin/Max/Step/Default); a value the kind
    does not use stays at its default. `enabled` false keeps the device and its
    settings but leaves it out of the signal path.
*/
struct MidiFxDevice
{
    MidiFxKind kind = MidiFxKind::chord;
    bool enabled = true;
    std::array<float, midiFxParamCount> values {};

    friend bool operator== (const MidiFxDevice&, const MidiFxDevice&) = default;
};

/// "chord", "pitch", ... and the reverse; unknown text has no kind.
[[nodiscard]] const char* midiFxKindId (MidiFxKind) noexcept;
[[nodiscard]] std::optional<MidiFxKind> midiFxKindFromId (std::string_view) noexcept;

/// Knobs a kind uses (1..midiFxParamCount).
[[nodiscard]] int midiFxParamsFor (MidiFxKind) noexcept;
[[nodiscard]] float midiFxParamMin (MidiFxKind, int param) noexcept;
[[nodiscard]] float midiFxParamMax (MidiFxKind, int param) noexcept;
[[nodiscard]] float midiFxParamStep (MidiFxKind, int param) noexcept;
[[nodiscard]] float midiFxParamDefault (MidiFxKind, int param) noexcept;

/// Clamped to the knob's range and rounded to its step.
[[nodiscard]] float clampMidiFxValue (MidiFxKind, int param, float value) noexcept;

/// A device with its knobs at their defaults, enabled.
[[nodiscard]] MidiFxDevice defaultMidiFxDevice (MidiFxKind) noexcept;

/**
    One factory preset of a live MIDI effect: a name and the knob values a
    device of that kind takes. Values are in the kind's own units and inside
    the knob ranges; the slots the kind does not use hold their defaults.
*/
struct MidiFxPreset
{
    std::string name;
    std::array<float, midiFxParamCount> values {};
};

/// Factory presets for `kind`, in menu order. Always non-empty for the eight
/// devices (the arpeggiator is not one of them and has no bank).
[[nodiscard]] const std::vector<MidiFxPreset>& midiFxPresets (MidiFxKind);

/**
    A sequencer device with a fresh pattern drawn from `seed` (ADR 0122).
    `base`'s mode and root stay as the user set them; rate, length and gate are
    drawn, and every step gets an on switch and a note from a minor-pentatonic
    spread, so a random pattern is still playable. The same seed always gives
    the same device. A kind other than sequencer comes back untouched.
*/
[[nodiscard]] MidiFxDevice randomSequencerPattern (const MidiFxDevice& base, std::uint32_t seed);

/**
    Text form, one line per device: `type|0or1 bypass|v0,v1,...` (five values
    for a knob device, midiFxParamCount for the sequencer). Encoding no
    devices gives empty text, which is what "this track has no chain" means.
    Decoding is forgiving: unknown types and malformed lines are dropped, every
    value is clamped to its knob's range, missing values take their defaults
    and at most midiFxMaxDevices are kept.

    The arpeggiator's slot is an `arp|0|` marker line: its position is its place
    in the chain and it is not a device (it does not count toward
    midiFxMaxDevices). `arpSlot` outside 0..devices.size()-1 writes no marker,
    and no marker means the arpeggiator is last, so every text written before
    the marker existed still means what it did.
*/
[[nodiscard]] std::string encodeMidiFx (const std::vector<MidiFxDevice>& devices,
                                        int arpSlot = -1);
[[nodiscard]] std::vector<MidiFxDevice> decodeMidiFx (const std::string&);

/// Where the arpeggiator sits in `text`: how many devices precede the marker.
/// Without a marker it is last, so this is the device count; an empty text is 0.
[[nodiscard]] int midiFxArpSlot (const std::string& text) noexcept;

/**
    The chain's identity for an engine build: kinds, order, bypass flags and
    the arpeggiator's slot, never knob values. A knob edit reaches the running
    node through MidiFxControls and must not rebuild the graph; toggling,
    reordering or moving the arpeggiator must.
*/
[[nodiscard]] std::string midiFxStructureKey (const std::vector<MidiFxDevice>&,
                                              int arpSlot = -1);
[[nodiscard]] std::string midiFxStructureKey (const std::string& text);

/// Lock-free live knob values: a drag reaches the running node without a rebuild.
class MidiFxControls
{
public:
    MidiFxControls() noexcept;

    void store (const MidiFxDevice&) noexcept;
    [[nodiscard]] std::array<float, midiFxParamCount> load() const noexcept;

private:
    std::array<std::atomic<float>, midiFxParamCount> values_;
};

/**
    `kind`'s effect wrapping `inner`. Note-ons and note-offs are turned into the
    inner node's events with their exact samples (AGENTS.md rule 3); timing is
    queued so a delayed note or a scheduled release keeps its sample even when
    it lands in a later block. Latency is always the inner node's, so PDC does
    not change. Nothing here allocates, locks or blocks after construction.

    `bpm` is read once, at build time, like the arpeggiator: a tempo change
    rebuilds the engine, so the device picks the new tempo up then.
*/
[[nodiscard]] std::unique_ptr<NoteInstrument> makeMidiFx (MidiFxKind kind,
                                                          std::unique_ptr<NoteInstrument> inner,
                                                          const MidiFxControls& controls,
                                                          double bpm);

class ArpControls;

/**
    Wraps `instrument` in a track's chain, in the order its text stores: the
    arpeggiator where its marker sits (last without one) and the enabled devices
    around it, first entry outermost. An effect after the arpeggiator therefore
    processes the notes the arpeggiator plays. An empty `arpText` means there is
    no arpeggiator and a marker is ignored; a disabled arpeggiator is not built,
    like a bypassed device. `controls` is indexed by device slot, the same block
    the device cards write. Message thread only: it allocates, like every other
    graph build.
*/
[[nodiscard]] std::unique_ptr<NoteInstrument> buildMidiFxChain (
    std::unique_ptr<NoteInstrument> instrument,
    const std::string& midiFxText,
    const std::array<MidiFxControls, midiFxMaxDevices>& controls,
    const std::string& arpText,
    const ArpControls& arpControls,
    double bpm);

} // namespace phree::m3
