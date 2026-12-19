#pragma once

#include <phree/model/AudioFile.h>
#include <phree/model/Clip.h>
#include <phree/model/Pattern.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace phree::model
{

using TrackId = std::uint64_t;
using MarkerId = std::uint64_t;
using AutomationId = std::uint64_t;
using SnapshotId = std::uint64_t;

/**
    What a track is for (ADR 0047, schema v15).

    - normal: holds clips and an instrument; the tracks the arrangement and
      the Session View play.
    - group: a summing bus. Holds no clips and no instrument; other tracks
      route their output into it, and it has the same fader, pan, inserts,
      automation and sends as a normal track.
    - returnTrack: a send destination. Holds no clips and no instrument;
      normal/group tracks send into it post-fader, and it always outputs to
      the master.

    Normal tracks always precede group tracks, which precede return tracks in
    Project::tracks(); the timeline indexes lanes by position,
    so this keeps a lane index equal to its project-track index.
*/
enum class TrackKind : std::uint8_t
{
    normal = 0,
    group = 1,
    returnTrack = 2
};

/// One post-fader send from a track to a return track (ADR 0047). `gain` is
/// linear, (0, maxSendGain]; a zero send is not stored at all.
struct Send
{
    TrackId target = 0;   // a TrackKind::returnTrack
    double gain = 0.0;

    friend bool operator== (const Send&, const Send&) = default;
};

/// How the value moves from a point to the next one (ADR 0034).
enum class AutomationInterpolation
{
    Step,      // hold this point's value until the next point
    Linear     // straight line to the next point
};

/**
    One breakpoint of an automation envelope. `sample` is the absolute
    timeline position; `value` is in the lane parameter's own unit (dB for
    "volume", -1..+1 for "pan"); `interpolation` shapes the segment that
    starts at this point.
*/
struct AutomationPoint
{
    std::int64_t sample = 0;
    double value = 0.0;
    AutomationInterpolation interpolation = AutomationInterpolation::Linear;

    friend bool operator== (const AutomationPoint&, const AutomationPoint&) = default;
};

/**
    A track automation envelope (ADR 0034). While a lane exists it replaces
    the matching static mixer value of its track; before its first point the
    first value holds, after the last point the last value holds.

    Parameters: "volume" (dB, minTrackGainDb..maxTrackGainDb) and "pan"
    (-1..+1). At most one lane per parameter per track.

    The master (ADR 0124) takes lanes too, on masterTrackId: "volume" (the
    master fader, same range) and its devices' "insert:<id>:<param>". It has
    no pan, sampler or instrument, so those lanes are refused there.
*/
struct AutomationLane
{
    AutomationId id = 0;
    std::string parameter;                 // "volume" | "pan"
    std::vector<AutomationPoint> points;   // strictly increasing samples

    friend bool operator== (const AutomationLane&, const AutomationLane&) = default;
};

inline constexpr std::size_t maxAutomationPoints = 65536;

/// Known parameter, id != 0, points with strictly increasing samples >= 0,
/// finite values in the parameter's range, at most maxAutomationPoints.
[[nodiscard]] bool isValid (const AutomationLane&) noexcept;

/// A lane parameter name: "volume", "pan", or a device path (ADR 0057/0072/
/// 0073). The same names are used by MIDI CC bindings (ADR 0083).
[[nodiscard]] bool isValidAutomationParameter (std::string_view parameter) noexcept;

/// The parameters a master lane may automate (ADR 0124): "volume" and
/// "insert:<id>:<param>".
[[nodiscard]] bool isValidMasterAutomationParameter (std::string_view parameter) noexcept;

/**
    One MIDI controller binding (ADR 0083, schema v20): a controller number
    drives an automation lane's parameter on this track. `controller` is
    0..127; `parameter` uses the AutomationLane names. The MIDI channel is
    deliberately ignored: a controller that sends on another channel still
    drives the binding, which is what a one-keyboard setup expects.
*/
struct MidiCCBinding
{
    int controller = 0;
    std::string parameter;

    friend bool operator== (const MidiCCBinding&, const MidiCCBinding&) = default;
};

inline constexpr std::size_t maxMidiCCBindings = 16;

/// Sorted by controller without duplicates, every parameter valid and unique,
/// at most maxMidiCCBindings.
[[nodiscard]] bool isValid (const std::vector<MidiCCBinding>&) noexcept;

/**
    A named position on the arrangement timeline. Markers are project data:
    they are saved, undoable and ordered by sample. They do not affect
    playback; they are a navigation aid for the ruler.
*/
struct Marker
{
    MarkerId id = 0;
    std::int64_t sample = 0;
    std::string name;

    friend bool operator== (const Marker&, const Marker&) = default;
};

/**
    The arrangement's transport loop (ADR 0045): saved with the project and
    changed through SetLoopRegion. start >= 0 and end >= start; an enabled
    loop needs end > start. It may reach past the last clip.
*/
struct LoopRegion
{
    bool enabled = false;
    std::int64_t start = 0;
    std::int64_t end = 0;

    friend bool operator== (const LoopRegion&, const LoopRegion&) = default;
};

[[nodiscard]] bool isValid (const LoopRegion&) noexcept;

/**
    Project meter (M1: one fixed meter per project).

    A bar is numerator * 4 / denominator quarter-note beats, so 6/8 is three
    beats. Valid range: numerator 1..32, denominator a power of two from 1 to
    32. Changing the meter is a model mutation and therefore a command
    (SetTimeSignature), never a direct write.
*/
struct TimeSignature
{
    int numerator = 4;
    int denominator = 4;

    friend bool operator== (const TimeSignature&, const TimeSignature&) = default;
};

/// numerator 1..32, denominator 1/2/4/8/16/32.
[[nodiscard]] bool isValid (const TimeSignature&) noexcept;

class Project;
class AddClip;
class AddClips;
class AddPattern;
class AddAudioFile;
class RemoveAudioFile;
class RemovePattern;
class SetPattern;
class SetTrackInstrument;
class SetTrackName;
class SetTrackPluginState;
class SetTrackMidiFx;
class RemoveClip;
class AddMarker;
class RemoveMarker;
class SetMarker;
class SetLoopRegion;
class MoveClip;
class SetPlacement;
class SetLoop;
class SetClipMix;
class SetClipContent;
class SwitchClipTake;
class AddClipTake;
class AddTrack;
class RemoveTrack;
class MoveTrack;
class SetTrackGain;
class SetTrackPan;
class SetTrackMute;
class SetTrackSolo;
class SetTrackOutput;
class SetTrackSend;
class SetTrackStrip;
class SetTimeSignature;
class SetTempo;
class SetSampleRate;
class SetMasterGain;
class CaptureSnapshot;
class UpdateSnapshot;
class DeleteSnapshot;
class RecallSnapshot;
std::optional<Project> deserialise (const std::string&, std::string& error);

/// Mixer limits shared by the model, persistence, the commands and the UI.
/// Gain is in decibels and deliberately finite: mute and solo are separate
/// booleans, so "-inf dB" never has to be represented as a special number.
inline constexpr double minProjectSampleRate = 8000.0;
inline constexpr double maxProjectSampleRate = 384000.0;
inline constexpr double minTrackGainDb = -60.0;
inline constexpr double maxTrackGainDb = 6.0;

/// Send gain is linear: (0, maxSendGain] (0 dB = 1.0, +6 dB = 2.0). A gain of
/// zero means "no send" and is never stored (ADR 0047).
inline constexpr double maxSendGain = 2.0;
// Room for "sample:<absolute path>" (ADR 0054).
inline constexpr std::size_t maxInstrumentKeyBytes = 4200;
inline constexpr std::size_t maxTrackNameBytes = 64;

/// Upper bound for a track's live MIDI effect chain text (v26), in bytes: eight
/// devices of five values each, one line per device.
inline constexpr std::size_t maxMidiFxBytes = 1024;

/// Upper bound for one track's opaque plugin state (a VST3 chunk). Synth
/// patches with wavetables/samples can be a few MB; the cap keeps a broken
/// plugin from turning the document into a memory hazard.
inline constexpr std::size_t maxTrackPluginStateBytes = 4u * 1024u * 1024u;

using InsertId = std::uint64_t;

/// The master channel's own track (v28, ADR 0123). It is not in tracks() and
/// holds no clips; findTrack (masterTrackId) returns it so the device commands
/// (SetTrackInserts, SetTrackInsertChain, SetTrackStrip) edit its chain and
/// strip like any bus. 2^53 - 1: no project track id ever reaches it, and it
/// survives a round trip through a JSON number.
inline constexpr std::uint64_t masterTrackId = 0x1F'FFFF'FFFF'FFFFull;

/**
    One effect in a track's insert chain (ADR 0041), processed in list order
    after the instrument and before the fader. `key` is "vst3:<identifier>"
    (or a future "builtin:<name>"); `state` is the plugin's opaque chunk
    (stored base64). A bypassed insert is not in the signal path at all.
*/
struct Insert
{
    InsertId id = 0;          // unique in the project
    std::string key;
    bool bypass = false;
    std::string state;
    std::uint32_t group = 0;  // InsertGroup id on this track, 0 = none (ADR 0120)

    friend bool operator== (const Insert&, const Insert&) = default;
};

/// Macro knobs per device group (ADR 0120).
inline constexpr int macrosPerGroup = 8;
inline constexpr std::size_t maxGroupNameBytes = 64;
inline constexpr std::size_t maxMacroMappings = 256;

/// One parameter a group macro drives: at macro 0 it sits at `min`, at 1 at
/// `max` (plain units of the parameter; min > max turns it the other way).
struct MacroMapping
{
    int macro = 0;            // 0 .. macrosPerGroup - 1
    InsertId insert = 0;      // a member of the group
    std::string param;        // the device's parameter id
    double min = 0.0;
    double max = 1.0;

    friend bool operator== (const MacroMapping&, const MacroMapping&) = default;
};

/// Devices grouped on a track (ADR 0120): the inserts whose `group` is this
/// id, in chain order. A group is layout and control only; the audio runs
/// through its members exactly as through ungrouped inserts.
struct InsertGroup
{
    std::uint32_t id = 0;                  // unique on the track, != 0
    std::string name;                      // at most maxGroupNameBytes
    bool collapsed = false;
    std::array<double, macrosPerGroup> macros {};   // 0 .. 1
    std::vector<MacroMapping> mappings;    // at most maxMacroMappings

    friend bool operator== (const InsertGroup&, const InsertGroup&) = default;
};

/// Upper bound for one channel-strip device's state text. The built-in EQ3 and
/// COMP write a handful of "id=value" lines; the cap only keeps a corrupt
/// document from becoming a memory hazard.
inline constexpr std::size_t maxStripStateBytes = 64u * 1024u;

/// The two fixed devices of a channel strip, in signal order.
enum class StripSlot { eq = 0, comp = 1 };

/**
    One fixed channel-strip device (ADR 0082). `state` is the built-in
    device's parameter text ("id=value" lines, like an insert); empty means
    the device's defaults. `on` puts it in the track's signal path after the
    insert chain and before the fader.
*/
struct StripDevice
{
    bool on = false;
    std::string state;

    friend bool operator== (const StripDevice&, const StripDevice&) = default;
};

/**
    The channel strip every track carries: a three-band EQ and a compressor at
    fixed points in the chain. Both default off, so a track that never opens
    them renders exactly as it did before the strip existed.
*/
struct ChannelStrip
{
    StripDevice eq;
    StripDevice comp;

    [[nodiscard]] StripDevice& device (StripSlot slot) noexcept
    {
        return slot == StripSlot::eq ? eq : comp;
    }

    [[nodiscard]] const StripDevice& device (StripSlot slot) const noexcept
    {
        return slot == StripSlot::eq ? eq : comp;
    }

    friend bool operator== (const ChannelStrip&, const ChannelStrip&) = default;
};

[[nodiscard]] bool isValidTrackGainDb (double db) noexcept;
[[nodiscard]] bool isValidTrackPan (double pan) noexcept;
/// target != 0 and finite gain in (0, maxSendGain].
[[nodiscard]] bool isValidSend (const Send&) noexcept;

/// Upper bound for the name of a mix snapshot, in UTF-8 bytes (the same rule
/// track names follow). Empty names are rejected.
inline constexpr std::size_t maxSnapshotNameBytes = 64;
inline constexpr std::size_t maxSnapshots = 32;

/**
    One track's mixer state inside a mix snapshot (ADR 0085). `track` is the
    track id the state belongs to; a snapshot may outlive tracks, so recall
    skips entries whose track no longer exists. The insert chain keeps its ids
    (automation lanes and the mixer refer to "insert:<id>"); the instrument and
    its plugin state are deliberately not captured: a snapshot restores a mix,
    not a patch.

    `sends` is sorted by target without duplicates, exactly like Track.
*/
struct TrackSnapshot
{
    TrackId track = 0;
    double gainDb = 0.0;
    double pan = 0.0;
    bool mute = false;
    bool solo = false;
    TrackId output = 0;               // 0 = master
    std::vector<Send> sends;
    std::vector<Insert> inserts;
    ChannelStrip strip;

    friend bool operator== (const TrackSnapshot&, const TrackSnapshot&) = default;
};

/**
    A named mix snapshot (ADR 0085, schema v21): the mixer state of every track
    plus the master fader at the moment it was captured. Clips, placements,
    instruments and automation lanes are not part of it; recalling a snapshot
    never moves or edits a clip.

    `tracks` is sorted by track id, one entry per id. Names are non-empty,
    at most maxSnapshotNameBytes UTF-8 bytes and unique in the project.
*/
struct Snapshot
{
    SnapshotId id = 0;
    std::string name;
    double masterGainDb = 0.0;
    std::vector<TrackSnapshot> tracks;   // sorted by track id

    friend bool operator== (const Snapshot&, const Snapshot&) = default;
};

/// id != 0, name 1..maxSnapshotNameBytes bytes, a valid master gain, tracks
/// sorted by unique id with valid mixer/insert/strip state, insert ids unique
/// across the whole snapshot.
[[nodiscard]] bool isValid (const Snapshot&) noexcept;

/// A frozen track (ADR 0125): its instrument, MIDI effects, inserts and strip
/// were rendered to `audio`, a pool entry, which plays from timeline sample
/// `start` in place of that chain. The fader, pan, mute/solo, sends, output
/// and the volume/pan lanes stay live.
struct TrackFreeze
{
    AudioFileId audio = 0;
    std::int64_t start = 0;

    friend bool operator== (const TrackFreeze&, const TrackFreeze&) = default;
};

/**
    A track holds its clips as an ordered id list — the *only* source of truth
    for which clips belong to the track and in what order they sit on the
    timeline. The Clip objects themselves live in Project's id map.
*/
struct Track
{
    TrackId id = 0;
    std::string name;

    /// What the track's clips sound like: the key of a built-in instrument
    /// ("kick", "bass", ...) or "vst3:<identifier>"; empty means no
    /// instrument (silent). Changed only through SetTrackInstrument. At most
    /// maxInstrumentKeyBytes.
    std::string instrument;

    /// Opaque state of a hosted plugin instrument (raw VST3 chunk), so a
    /// saved project reopens with the same patch. Empty when the track has no
    /// plugin state or does not host a plugin. Changed only through
    /// SetTrackPluginState (undoable) or a transient apply on save; switching
    /// instruments clears it. Never read by the model; stored base64-encoded
    /// by persistence. At most maxTrackPluginStateBytes.
    std::string pluginState;

    /// Live arpeggiator settings as text (v23, ADR 0106); empty = no device.
    std::string arp;

    /// Live MIDI effect chain as text (v26): one line per device, kind and
    /// bypass included. Empty = no devices, so a track without one renders
    /// exactly as it did before the chain existed. At most maxMidiFxBytes.
    std::string midiFx;

    /// A normal track is a MIDI track (notes, one instrument) or an audio track
    /// (audio clips, no instrument) (v24, ADR 0109). The app keeps them apart;
    /// the engines still sum both, so an older mixed track keeps playing.
    bool audioTrack = false;

    /// Mixer state, changed only through SetTrackGain/SetTrackPan/
    /// SetTrackMute/SetTrackSolo. Stored with the project, so a mix survives
    /// save/load and is part of the undo history.
    double gainDb = 0.0;        // [minTrackGainDb, maxTrackGainDb]
    double pan = 0.0;           // -1 = hard left, +1 = hard right
    bool mute = false;
    bool solo = false;          // any solo silences every non-soloed track

    /// Clip ids sorted by placement.start (strictly increasing starts — the
    /// non-overlap invariant makes equal starts impossible).
    std::vector<ClipId> clipOrder;

    /// Automation lanes for this track (volume, pan, plugin params, etc.)
    std::vector<AutomationLane> automationLanes; // sorted by id

    /// MIDI controller bindings (ADR 0083, schema v20), sorted by controller.
    /// Changed only through SetTrackMidiCCBindings; they affect only how live
    /// MIDI CC is applied and recorded, never playback on their own.
    std::vector<MidiCCBinding> midiCCBindings;

    /// Insert chain, in signal order; changed only through SetTrackInserts
    /// or SetTrackInsertChain.
    std::vector<Insert> inserts;

    /// Device groups over `inserts` (ADR 0120), sorted by id; changed with the
    /// chain (SetTrackInsertChain) or pruned by SetTrackInserts.
    std::vector<InsertGroup> insertGroups;

    /// Routing (ADR 0047, schema v15). `kind` is fixed when the track is
    /// created; `output` and `sends` change through SetTrackOutput and
    /// SetTrackSend. Normal and group tracks may output to master (0) or to a
    /// group track; return tracks always output to master and have no sends.
    /// `sends` is sorted by target, one entry per return track.
    TrackKind kind = TrackKind::normal;
    TrackId output = 0;              // 0 = master
    std::vector<Send> sends;         // sorted by target; no zero gains

    /// Fixed channel strip (ADR 0082, schema v19): EQ then dynamics, after the
    /// insert chain and before the fader. Both devices default off. Changed
    /// only through SetTrackStrip.
    ChannelStrip strip;

    /// Freeze (ADR 0125, schema v30); empty = the live chain plays. Changed
    /// only through SetTrackFreeze. While set, UndoStack refuses commands
    /// that change what the frozen file stands for (clips, notes, devices).
    std::optional<TrackFreeze> freeze;

    friend bool operator== (const Track&, const Track&) = default;
};

/**
    The project document: tempo, tracks and every clip, indexed for fast
    lookup.

    Invariants (enforced on every insert/move, re-checked by persistence):

      1. Track ids and Clip ids are unique and non-zero.
      2. On one track no two clips overlap in time. Two clips overlap iff
         a.start < b.end && b.start < a.end (half-open intervals, samples).
         Clips may touch (one ends exactly where the next starts).
      3. Every placement is a positive-length span starting at or after 0;
         Enabled Loops follow Clip.h validity rules.

    Overlap policy: an operation that would break invariant 2 is *rejected*
    (returns false / the command is discarded). Nothing is silently shifted
    or resolved.

    Threading: message-thread only; may allocate. Never touch from the audio
    thread.

    Mutation: there are no public setters. Every mutation goes through a
    Command executed on an UndoStack (AGENTS.md rule 6). The mutating members
    are private and only the command classes and deserialise() are friends.
*/
class Project
{
public:
    // ---------------------------------------------------------------- read

    [[nodiscard]] bool empty() const noexcept;
    [[nodiscard]] std::size_t clipCount() const noexcept;

    /// O(1). Null if the id is unknown (or zero).
    [[nodiscard]] const Clip* findClip (ClipId) const noexcept;

    /// O(1). Null if the id is unknown (or zero). masterTrackId gives the
    /// master's track (ADR 0123).
    [[nodiscard]] const Track* findTrack (TrackId) const noexcept;

    /// The master channel (ADR 0123): a group-kind track with id masterTrackId
    /// whose inserts and strip process the whole mix before the master fader.
    /// Only its inserts, insertGroups, strip and automation lanes (ADR 0124)
    /// are ever set.
    [[nodiscard]] const Track& masterTrack() const noexcept { return master_; }

    /// Tracks in creation order.
    [[nodiscard]] const std::vector<Track>& tracks() const noexcept;

    /// The project tempo in BPM (default 120). Always finite and > 0;
    /// changing it is a model mutation and therefore a command (SetTempo),
    /// never a direct write.
    [[nodiscard]] double tempo() const noexcept { return tempo_; }

    /// The rate every sample position in the project is counted in (ADR
    /// 0037). Default 48000 (files before v11 were written at 48 kHz).
    /// Changed only through SetSampleRate, which does not move anything by
    /// itself: the app pairs it with a rescale of every position.
    [[nodiscard]] double sampleRate() const noexcept { return sampleRate_; }

    /// The project meter (default 4/4).
    [[nodiscard]] TimeSignature timeSignature() const noexcept { return timeSignature_; }

    /// Master fader gain in dB (default 0 = unity), the level every track's
    /// signal passes through on its way out. Same range as a track fader; a
    /// finite number, so mute is a separate idea that never needs "-inf dB".
    /// Changed only through SetMasterGain (undoable, saved with the project).
    [[nodiscard]] double masterGainDb() const noexcept { return masterGainDb_; }

    /// Ordered clip ids of a track, or null if the track is unknown.
    [[nodiscard]] const std::vector<ClipId>* clipsOn (TrackId) const noexcept;

    /// Markers sorted by sample (ties by id). Empty for projects without any.
    [[nodiscard]] const std::vector<Marker>& markers() const noexcept;

    /// Named mix snapshots (ADR 0085), sorted by id. Empty for projects
    /// without any; at most maxSnapshots.
    [[nodiscard]] const std::vector<Snapshot>& snapshots() const noexcept;

    /// Null if the id is unknown (or zero). O(n), n <= maxSnapshots.
    [[nodiscard]] const Snapshot* findSnapshot (SnapshotId) const noexcept;

    /// The transport loop (disabled and empty by default).
    [[nodiscard]] LoopRegion loopRegion() const noexcept { return loop_; }

    /// Patterns sorted by id. Clips reference them via ContentRef { Pattern, id }.
    [[nodiscard]] const std::vector<Pattern>& patterns() const noexcept;

    /// Null if the id is unknown (or zero). O(log n).
    [[nodiscard]] const Pattern* findPattern (PatternId) const noexcept;

    /// Number of clips whose content is this pattern.
    [[nodiscard]] std::size_t patternUseCount (PatternId) const noexcept;

    /// The audio pool, sorted by id (ADR 0031). Audio clips reference it via
    /// ContentRef { Audio, id }.
    [[nodiscard]] const std::vector<AudioFile>& audioFiles() const noexcept;
    [[nodiscard]] const AudioFile* findAudioFile (AudioFileId) const noexcept;
    [[nodiscard]] std::size_t audioFileUseCount (AudioFileId) const noexcept;

    /// O(1). The track a clip belongs to, or nullopt.
    [[nodiscard]] std::optional<TrackId> trackOf (ClipId) const noexcept;

    /**
        Would a clip of this length fit at this start on this track without
        overlapping anything? `ignore` names a clip to exclude from the check
        (used by MoveClip for the clip being moved; 0 = exclude nothing).
        Also returns false for invalid placements and unknown tracks.
    */
    [[nodiscard]] bool canPlace (TrackId track,
                                 std::int64_t start,
                                 std::int64_t length,
                                 ClipId ignore = 0) const noexcept;

    /// Writes `placement` into the clip and re-seats it in its track's
    /// clipOrder. Erase before writing: positionFor() finds a clip by its old
    /// placement, so assigning first would search for the new start among the
    /// old entries.
    void moveClipWithinTrack (ClipId, TrackId, Placement);

    /// Undo of addClipTake: the replaced take is the last entry of `takes`, so
    /// restoring it is "make it active and drop the tail". Private because a
    /// caller has no reason to drop the take it just played — only AddClipTake
    /// may walk the list backwards.
    [[nodiscard]] bool removeLastClipTake (ClipId);

    /// Number of TrackKind::normal tracks (the timeline lanes).
    /// Normal tracks always come first, so this is also the first bus index.
    [[nodiscard]] std::size_t normalTrackCount() const noexcept;

    /**
        Is this track heard right now? (ADR 0047.)

        - A return track ignores solo and is heard unless it is muted.
        - A normal/group track is heard when no track in its output chain is
          muted and either nothing is soloed, or it (or an ancestor, or — for
          a group — a descendant) is soloed.
        - A muted track is silent even when soloed, as before.

        The engines use this for the fader's mute state, so a silenced child's
        post-fader sends die with it.
    */
    [[nodiscard]] bool trackAudible (TrackId) const noexcept;

private:
    // Only commands and deserialise() may mutate. All of these return false
    // (and change nothing) when the operation would break an invariant.

    friend class AddClip;
    friend class AddClips;
    friend class AddPattern;
    friend class AddAudioFile;
    friend class RemoveAudioFile;
    friend class RemovePattern;
    friend class SetPattern;
    friend class AddAutomationLane;
    friend class RemoveAutomationLane;
    friend class SetAutomationLane;
    friend class SetTrackInstrument;
    friend class SetTrackName;
    friend class SetTrackPluginState;
    friend class SetTrackArp;
    friend class SetTrackMidiFx;
    friend class SetTrackInserts;
    friend class SetTrackInsertChain;
    friend class RemoveClip;
    friend class AddMarker;
    friend class RemoveMarker;
    friend class SetMarker;
    friend class SetLoopRegion;
    friend class MoveClip;
    friend class SetPlacement;
    friend class SetLoop;
    friend class SetClipMix;
    friend class SetClipContent;
    friend class SetClipWarp;
    friend class SwitchClipTake;
    friend class AddClipTake;
    friend class AddTrack;
    friend class RemoveTrack;
    friend class MoveTrack;
    friend class SetTrackGain;
    friend class SetTrackPan;
    friend class SetTrackMute;
    friend class SetTrackSolo;
    friend class SetTrackOutput;
    friend class SetTrackSend;
    friend class SetTrackStrip;
    friend class SetTrackMidiCCBindings;
    friend class SetTrackFreeze;
    friend class SetTimeSignature;
    friend class SetTempo;
    friend class SetSampleRate;
    friend class SetMasterGain;
    friend class CaptureSnapshot;
    friend class UpdateSnapshot;
    friend class DeleteSnapshot;
    friend std::optional<Project> deserialise (const std::string&, std::string&);
    friend Project withRewrittenMedia (Project,
                                       const std::function<std::string (const std::string&)>&,
                                       const std::function<std::string (const std::string&)>&,
                                       const std::function<std::string (const Insert&)>&,
                                       const std::function<std::string (const Track&)>&);

    [[nodiscard]] bool addTrack (Track track);
    /// Inserts an empty track at `index` (clamped to the end).
    [[nodiscard]] bool insertTrackAt (Track track, std::size_t index);
    [[nodiscard]] bool removeTrack (TrackId);
    /// Moves a track to position `index` in tracks(). The track stays inside
    /// its own kind block (normal tracks, then groups, then returns): an index
    /// outside that block is clamped to it, so a group can never be moved
    /// above a normal track and the lane-index invariant holds.
    [[nodiscard]] bool moveTrack (TrackId, std::size_t index);
    [[nodiscard]] bool setMasterGainDb (double db) noexcept;
    [[nodiscard]] bool addMarker (Marker marker);
    /// Append a snapshot (ADR 0085): valid, at most maxSnapshots, unique id
    /// and name. The list stays sorted by id.
    [[nodiscard]] bool addSnapshot (Snapshot snapshot);
    /// Replace the snapshot with the same id. Its name may change only to a
    /// name no other snapshot uses.
    [[nodiscard]] bool replaceSnapshot (Snapshot snapshot);
    [[nodiscard]] bool removeSnapshot (SnapshotId);
    [[nodiscard]] bool addPattern (Pattern pattern);
    [[nodiscard]] bool addAudioFile (AudioFile file);
    [[nodiscard]] bool removeAudioFile (AudioFileId);   // fails while in use
    [[nodiscard]] bool removePattern (PatternId);   // fails while in use
    [[nodiscard]] bool setPattern (Pattern pattern); // replaces by id
    [[nodiscard]] bool setTrackInstrument (TrackId, std::string key);
    /// Non-empty, at most maxTrackNameBytes (UTF-8).
    [[nodiscard]] bool setTrackName (TrackId, std::string name);
    [[nodiscard]] bool setTrackPluginState (TrackId, std::string state);
    [[nodiscard]] bool setTrackArp (TrackId, std::string arp);
    /// A normal track's live MIDI effect chain text, at most maxMidiFxBytes.
    [[nodiscard]] bool setTrackMidiFx (TrackId, std::string midiFx);
    /// Chain depth is not capped (ADR 0097); ids != 0 and unique across the
    /// project; keys 1..maxInstrumentKeyBytes; states at most
    /// maxTrackPluginStateBytes.
    [[nodiscard]] bool setTrackInserts (TrackId, std::vector<Insert> inserts);
    /// The chain and its groups together (ADR 0120). Every non-zero insert
    /// group names one of `groups`; group ids unique and != 0; names at most
    /// maxGroupNameBytes; macros finite in [0, 1]; mappings name a member of
    /// their group, a macro in range and a parameter id, at most
    /// maxMacroMappings per group. A group with no member is dropped.
    [[nodiscard]] bool setTrackInsertChain (TrackId, std::vector<Insert> inserts,
                                            std::vector<InsertGroup> groups);
    [[nodiscard]] bool removeMarker (MarkerId);
    [[nodiscard]] bool setLoopRegion (LoopRegion);
    [[nodiscard]] bool insertClip (TrackId, const Clip&);
    [[nodiscard]] bool removeClip (ClipId);
    [[nodiscard]] bool moveClip (ClipId, std::int64_t newStart);
    [[nodiscard]] bool setPlacement (ClipId, Placement);
    [[nodiscard]] bool setLoop (ClipId, const Loop&);
    [[nodiscard]] bool setClipMix (ClipId, const ClipMix&) noexcept;
    /// Point a clip at another pool entry without moving it (ADR 0099).
    [[nodiscard]] bool setClipContent (ClipId, ContentRef) noexcept;
    [[nodiscard]] bool setClipWarp (ClipId, const ClipWarp&) noexcept;
    /// Swap the active take with `takes[index]` (ADR 0077). Its own inverse,
    /// which is why SwitchClipTake's revert is the same call. Fails for an
    /// unknown clip or index, or when the chosen take's span would overlap a
    /// neighbour on the track (a take keeps its own placement).
    [[nodiscard]] bool switchClipTake (ClipId, int index);
    /// Append `take` and make it the active one (ADR 0077): what a recording
    /// does when it lands on an existing clip, so the performance you just
    /// played replaces the one that was there without losing it. The previous
    /// active take goes to the end of `takes`. Rejected for an unknown clip, an
    /// invalid take, a span that would overlap a neighbour, or a full list
    /// (maxClipTakes) — never silently.
    [[nodiscard]] bool addClipTake (ClipId, ClipTake take);
    [[nodiscard]] bool setTrackGainDb (TrackId, double db) noexcept;
    [[nodiscard]] bool setTrackPan (TrackId, double pan) noexcept;
    [[nodiscard]] bool setTrackMute (TrackId, bool mute) noexcept;
    [[nodiscard]] bool setTrackSolo (TrackId, bool solo) noexcept;
    /// Route a normal/group track into a group (or master with output 0).
    /// Rejected for unknown tracks, non-group targets, self-routing and
    /// cycles. A return track may only be set to master.
    [[nodiscard]] bool setTrackOutput (TrackId, TrackId output) noexcept;
    /// Set one post-fader send. `gain` 0 removes the send; otherwise the
    /// target must be a return track and gain in (0, maxSendGain]. Return
    /// tracks reject sends.
    [[nodiscard]] bool setTrackSend (TrackId, TrackId target, double gain) noexcept;
    /// Replace a track's fixed channel strip. Each device's state text is at
    /// most maxStripStateBytes; the on flags are independent of it.
    [[nodiscard]] bool setTrackStrip (TrackId, ChannelStrip strip);
    /// Replace a track's MIDI CC bindings (ADR 0083). Rejected for an unknown
    /// track or an invalid list (see isValid (const std::vector<MidiCCBinding>&)).
    [[nodiscard]] bool setTrackMidiCCBindings (TrackId, std::vector<MidiCCBinding> bindings);
    /// Freeze or unfreeze a normal track (ADR 0125). A freeze must name a
    /// pool entry and start at or after 0; buses and the master are refused.
    [[nodiscard]] bool setTrackFreeze (TrackId, std::optional<TrackFreeze> freeze);
    /// Full routing check run by deserialise(): every output names an
    /// existing group, no cycles, every send names an existing return track,
    /// buses hold no clips or instrument.
    [[nodiscard]] bool routingIsValid() const noexcept;
    [[nodiscard]] bool setTimeSignature (TimeSignature) noexcept;
    [[nodiscard]] bool setTempo (double bpm) noexcept;
    [[nodiscard]] bool setSampleRate (double hz) noexcept;

    // Automation (ADR 0034). All validate with isValid (AutomationLane).
    // masterTrackId is accepted for the master's own lanes (ADR 0124).
    [[nodiscard]] bool addAutomationLane (TrackId, AutomationLane lane);    // one per parameter
    [[nodiscard]] bool removeAutomationLane (TrackId, AutomationId);
    [[nodiscard]] bool setAutomationLane (TrackId, AutomationLane lane);    // replace by id

    /// The project track with this id, or the master for masterTrackId; for
    /// the device setters only (inserts, groups, strip).
    [[nodiscard]] Track* deviceTrack (TrackId) noexcept;

    std::unordered_map<ClipId, Clip> clips_;                  // O(1) by id
    std::unordered_map<ClipId, TrackId> clipTrack_;           // O(1) membership
    std::vector<Marker> markers_;                             // sorted by sample
    std::vector<Snapshot> snapshots_;                         // sorted by id
    LoopRegion loop_;
    std::vector<Pattern> patterns_;                           // sorted by id
    std::vector<AudioFile> audioFiles_;                       // sorted by id
    std::vector<Track> tracks_;                               // creation order
    std::unordered_map<TrackId, std::size_t> trackIndex_;     // O(1) by id
    TimeSignature timeSignature_ {};                          // default 4/4
    double tempo_ = 120.0;                                    // BPM, finite and > 0
    double sampleRate_ = 48000.0;                             // Hz, see sampleRate()
    double masterGainDb_ = 0.0;                               // master fader, 0 = unity
    Track master_ = makeMasterTrack();                        // master devices (ADR 0123)

    [[nodiscard]] static Track makeMasterTrack()
    {
        Track master;
        master.id = masterTrackId;
        master.name = "Master";
        master.kind = TrackKind::group;
        return master;
    }

    friend bool operator== (const Project&, const Project&) noexcept;
};

/// Full state equality (tempo, meter, markers, patterns, every track
/// including its mixer state and instrument, every clip). Used by tests to assert undo/redo and persistence round-trips
/// restore the exact model.
[[nodiscard]] bool operator== (const Project&, const Project&) noexcept;

/**
    A copy of `project` with its file references rewritten: pool paths, track
    instrument keys, track plugin state and insert state (also the inserts
    stored in snapshots).
    For writing the project somewhere else, such as a template; it never touches
    a live project, so it is not an undoable edit.
*/
[[nodiscard]] Project withRewrittenMedia (Project project,
                                          const std::function<std::string (const std::string&)>& audioPath,
                                          const std::function<std::string (const std::string&)>& instrument,
                                          const std::function<std::string (const Insert&)>& insertState,
                                          const std::function<std::string (const Track&)>& pluginState);

} // namespace phree::model
