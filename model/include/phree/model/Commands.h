#pragma once

#include <phree/model/Clip.h>
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace phree::model
{

/**
    Concrete commands. One undoable step each. Every clip/track mutation in
    the application must come from one of these (or a future command added
    under the same rules) — Project has no public setters.

    Failure semantics: if apply() would break a Project invariant (overlap,
    unknown id, invalid placement, invalid tempo, ...) it leaves the project
    untouched and succeeded() is false; UndoStack::execute() then discards the
    command.
*/

/// Insert `clip` on `track`. Rejected if the id is used, the track is
/// unknown, the clip is invalid, or it would overlap an existing clip.
class AddClip final : public Command
{
public:
    AddClip (TrackId track, Clip clip) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "AddClip"; }

private:
    TrackId track_;
    Clip clip_;
    bool applied_ = false;
};

/// Insert several clips as one undoable step (e.g. a recorded session take).
/// All-or-nothing: if any clip is rejected (same rules as AddClip, including
/// overlap with another clip of the same batch), every clip inserted so far
/// is removed again and the command fails. An empty batch fails.
class AddClips final : public Command
{
public:
    explicit AddClips (std::vector<std::pair<TrackId, Clip>> clips) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "AddClips"; }

private:
    std::vector<std::pair<TrackId, Clip>> clips_;
    bool applied_ = false;
};

/// Remove a clip by id. revert() restores the exact clip on the exact track.
class RemoveClip final : public Command
{
public:
    explicit RemoveClip (ClipId clip) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "RemoveClip"; }

private:
    ClipId clip_;
    std::optional<Clip> removed_;   // full copy for revert
    TrackId track_ = 0;
    bool applied_ = false;
};

/// Slide a clip along its own track (length unchanged). Rejected if the new
/// span would overlap a neighbour or run off the start of the timeline.
class MoveClip final : public Command
{
public:
    MoveClip (ClipId clip, std::int64_t newStart) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "MoveClip"; }

private:
    ClipId clip_;
    std::int64_t newStart_ = 0;
    std::int64_t oldStart_ = 0;
    bool applied_ = false;
};

/// Replace a clip's whole placement (timeline start and visible length).
/// This is the Arrangement View edit: moving keeps the length, trimming
/// changes one edge. Rejected if the result would overlap a neighbour.
class SetPlacement final : public Command
{
public:
    SetPlacement (ClipId clip, Placement placement) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetPlacement"; }

private:
    ClipId clip_;
    Placement placement_ {};
    std::optional<Placement> oldPlacement_;
    bool applied_ = false;
};

/// Replace a clip's loop settings. Rejected for unknown ids and for enabled
/// loops that select an empty or negative slice.
class SetLoop final : public Command
{
public:
    SetLoop (ClipId clip, Loop loop) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetLoop"; }

private:
    ClipId clip_;
    Loop loop_;
    std::optional<Loop> oldLoop_;
    bool applied_ = false;
};

/// Replace the project meter. Rejected for invalid meters (a discarded
/// command), so the project keeps its previous meter; revert restores it.
class SetTimeSignature final : public Command
{
public:
    explicit SetTimeSignature (TimeSignature timeSignature) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTimeSignature"; }

private:
    TimeSignature timeSignature_;
    TimeSignature old_ {};
    bool applied_ = false;
};

/// Change the project tempo. Rejected for non-finite or non-positive values;
/// a rejected command leaves the tempo untouched and is discarded.
class SetTempo final : public Command
{
public:
    explicit SetTempo (double bpm) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTempo"; }

private:
    double tempo_ = 0.0;
    double oldTempo_ = 0.0;
    bool applied_ = false;
};

/// Set the project sample rate (minProjectSampleRate..maxProjectSampleRate).
/// Only the number changes; positions are rescaled by the caller (ADR 0037).
class SetSampleRate final : public Command
{
public:
    explicit SetSampleRate (double hz) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetSampleRate"; }

private:
    double rate_ = 0.0;
    double oldRate_ = 0.0;
    bool applied_ = false;
};

/// Set a track's mixer gain in decibels (minTrackGainDb..maxTrackGainDb).
/// Rejected for unknown tracks and non-finite/out-of-range values.
class SetTrackGain final : public Command
{
public:
    SetTrackGain (TrackId track, double db) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackGain"; }

private:
    TrackId track_;
    double db_ = 0.0;
    double oldDb_ = 0.0;
    bool applied_ = false;
};

/// Set a track's stereo pan (-1 = hard left, +1 = hard right).
class SetTrackPan final : public Command
{
public:
    SetTrackPan (TrackId track, double pan) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackPan"; }

private:
    TrackId track_;
    double pan_ = 0.0;
    double oldPan_ = 0.0;
    bool applied_ = false;
};

/// Mute or unmute one track. Mute and solo are independent; a muted track is
/// silent even when soloed.
class SetTrackMute final : public Command
{
public:
    SetTrackMute (TrackId track, bool mute) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackMute"; }

private:
    TrackId track_;
    bool mute_ = false;
    bool oldMute_ = false;
    bool applied_ = false;
};

/// Solo or unsolo one track. While any track is soloed, every non-soloed
/// track is silent; soloing several tracks plays their sum.
class SetTrackSolo final : public Command
{
public:
    SetTrackSolo (TrackId track, bool solo) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackSolo"; }

private:
    TrackId track_;
    bool solo_ = false;
    bool oldSolo_ = false;
    bool applied_ = false;
};

/// Route a track's output (ADR 0047). `output` 0 means master, otherwise a
/// group track. Rejected for unknown tracks, non-group targets, self-routing
/// and cycles; revert() restores the previous output.
class SetTrackOutput final : public Command
{
public:
    SetTrackOutput (TrackId track, TrackId output) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackOutput"; }

private:
    TrackId track_;
    TrackId output_ = 0;
    TrackId oldOutput_ = 0;
    bool applied_ = false;
};

/// Set one post-fader send to a return track (ADR 0047). `gain` 0 removes the
/// send. Rejected for unknown tracks/targets, non-return targets, return
/// sources and gains below 0 or above maxSendGain; revert() restores the
/// previous gain (0 removes the send again).
class SetTrackSend final : public Command
{
public:
    SetTrackSend (TrackId track, TrackId target, double gain) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackSend"; }

private:
    TrackId track_;
    TrackId target_ = 0;
    double gain_ = 0.0;
    double oldGain_ = 0.0;
    bool applied_ = false;
};

/// Replace a track's fixed channel strip (ADR 0082). Rejected for unknown
/// tracks and state texts over maxStripStateBytes; revert() restores both
/// devices and their on flags.
class SetTrackStrip final : public Command
{
public:
    SetTrackStrip (TrackId track, ChannelStrip strip) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackStrip"; }

private:
    TrackId track_;
    ChannelStrip strip_;
    ChannelStrip oldStrip_;
    bool applied_ = false;
};

/// Freeze or unfreeze a track (ADR 0125). Rejected for unknown tracks, buses
/// and a freeze whose file is not in the pool; revert() restores the previous
/// freeze (or none). The pool entry itself is added by AddAudioFile.
class SetTrackFreeze final : public Command
{
public:
    SetTrackFreeze (TrackId track, std::optional<TrackFreeze> freeze) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackFreeze"; }

private:
    TrackId track_;
    std::optional<TrackFreeze> freeze_;
    std::optional<TrackFreeze> oldFreeze_;
    bool applied_ = false;
};

/// Replace a track's MIDI CC bindings (ADR 0083). Rejected for an unknown
/// track or an invalid list; revert() restores the previous bindings.
class SetTrackMidiCCBindings final : public Command
{
public:
    SetTrackMidiCCBindings (TrackId track, std::vector<MidiCCBinding> bindings) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackMidiCCBindings"; }

private:
    TrackId track_;
    std::vector<MidiCCBinding> bindings_;
    std::vector<MidiCCBinding> previous_;
    bool applied_ = false;
};

/// Add a named marker at an absolute sample. Rejected for id 0/duplicate,
/// negative samples, or names longer than 120 bytes.
class AddMarker final : public Command
{
public:
    explicit AddMarker (Marker marker) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "AddMarker"; }

private:
    Marker marker_;
    bool applied_ = false;
};

/// Replace a marker by id (move and/or rename). Rejected for an unknown id or
/// an invalid marker; revert() restores the old one.
class SetMarker final : public Command
{
public:
    explicit SetMarker (Marker marker) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetMarker"; }

private:
    Marker marker_;
    std::optional<Marker> previous_;
    bool applied_ = false;
};

/// Set the transport loop (ADR 0045). Rejected when invalid.
class SetLoopRegion final : public Command
{
public:
    explicit SetLoopRegion (LoopRegion loop) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetLoopRegion"; }

private:
    LoopRegion loop_;
    LoopRegion previous_;
    bool applied_ = false;
};

/// Remove a marker by id; revert() restores it exactly.
class RemoveMarker final : public Command
{
public:
    explicit RemoveMarker (MarkerId marker) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "RemoveMarker"; }

private:
    MarkerId marker_;
    std::optional<Marker> removed_;
    bool applied_ = false;
};

/// Create a track. revert() removes it again; this is only reversible while
/// the track is still empty, which the LIFO undo order guarantees.
class AddTrack final : public Command
{
public:
    explicit AddTrack (Track track) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "AddTrack"; }

private:
    Track track_;
    bool applied_ = false;
};

/// Remove a track and every clip on it. revert() puts the track back at its
/// old position with the exact same clips, mixer state, routing and
/// instrument. A group with children cannot be removed; removing a return
/// prunes every send that pointed at it, and revert() restores those sends.
class RemoveTrack final : public Command
{
public:
    explicit RemoveTrack (TrackId track) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "RemoveTrack"; }

private:
    TrackId track_;
    std::optional<Track> removed_;
    std::vector<Clip> clips_;
    std::vector<std::pair<TrackId, Send>> prunedSends_;
    std::size_t index_ = 0;
    bool applied_ = false;
};

/// Move a track to another position in the track list (ADR 0069): the drag
/// reorder in the arrangement and in the mixer. The track stays inside its own
/// kind block — normal tracks, then groups, then returns — so an index outside
/// that block is clamped to it rather than refused. The order *is* the saved
/// order: persistence writes tracks in list order, so no schema change.
class MoveTrack final : public Command
{
public:
    /// `index` is a position in Project::tracks().
    MoveTrack (TrackId track, std::size_t index) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "MoveTrack"; }

private:
    TrackId track_;
    std::size_t index_ = 0;
    std::size_t previous_ = 0;
    bool applied_ = false;
};

/// Add an automation lane to a track (ADR 0034). Rejected for an unknown
/// track, a duplicate id, a second lane for the same parameter, or an
/// invalid lane.
class AddAutomationLane final : public Command
{
public:
    AddAutomationLane (TrackId track, AutomationLane lane) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "AddAutomationLane"; }

private:
    TrackId track_;
    AutomationLane lane_;
    bool applied_ = false;
};

/// Remove an automation lane; revert() restores it exactly.
class RemoveAutomationLane final : public Command
{
public:
    RemoveAutomationLane (TrackId track, AutomationId lane) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "RemoveAutomationLane"; }

private:
    TrackId track_;
    AutomationId lane_;
    std::optional<AutomationLane> removed_;
    bool applied_ = false;
};

/// Replace a lane's points (same id and parameter). One envelope edit
/// gesture is one SetAutomationLane.
class SetAutomationLane final : public Command
{
public:
    SetAutomationLane (TrackId track, AutomationLane lane) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetAutomationLane"; }

private:
    TrackId track_;
    AutomationLane lane_;
    std::optional<AutomationLane> previous_;
    bool applied_ = false;
};

/// Point a clip at another content reference (ADR 0099). Rejected for an
/// unknown clip or an empty id; placement and loop are the caller's business.
class SetClipContent final : public Command
{
public:
    SetClipContent (ClipId clip, ContentRef content) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetClipContent"; }

private:
    ClipId clip_;
    ContentRef content_;
    ContentRef previous_;
    bool applied_ = false;
};

/// Change a clip's gain and fades (ADR 0033). Rejected for an unknown clip or
/// an invalid mix.
class SetClipMix final : public Command
{
public:
    SetClipMix (ClipId clip, ClipMix mix) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetClipMix"; }

private:
    ClipId clip_;
    ClipMix mix_;
    ClipMix previous_;
    bool applied_ = false;
};

/// Change a clip's tempo warp (ADR 0046). Rejected for an unknown clip or an
/// invalid originalBpm. This only stores the setting: the content-space fields
/// are rescaled by the caller (warp changes the length of the rendered
/// content), normally inside a CommandGroup.
class SetClipWarp final : public Command
{
public:
    SetClipWarp (ClipId clip, ClipWarp warp) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetClipWarp"; }

private:
    ClipId clip_;
    ClipWarp warp_;
    ClipWarp previous_;
    bool applied_ = false;
};

/// Make `takes[index]` the clip's active take, moving the current one into
/// that slot (ADR 0077). Nothing is copied: content, placement, loop, mix and
/// warp swap together, so a take keeps its own trim, fades and warp.
///
/// Rejected for an unknown clip or index, or when the chosen take's span would
/// overlap a neighbour on the track. The swap is its own inverse, so revert is
/// the same call and one Ctrl+Z puts the previous take back.
class SwitchClipTake final : public Command
{
public:
    SwitchClipTake (ClipId clip, int index) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SwitchClipTake"; }

private:
    ClipId clip_;
    int index_;
    bool applied_ = false;
};

/// Append `take` to a clip and make it the active one (ADR 0077): a new
/// recording that lands on an existing performance replaces what plays without
/// throwing the old one away. The previous active take moves to the end of the
/// list, so one Ctrl+Z restores the state byte for byte.
///
/// Rejected for an unknown clip, an invalid take (no content id), a span that
/// would overlap a neighbour, or a full list (maxClipTakes).
class AddClipTake final : public Command
{
public:
    AddClipTake (ClipId clip, ClipTake take) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "AddClipTake"; }

private:
    ClipId clip_;
    ClipTake take_;
    bool applied_ = false;
};

/// Add an entry to the audio pool. Rejected for id 0, a duplicate id or an
/// invalid entry (AudioFile.h).
class AddAudioFile final : public Command
{
public:
    explicit AddAudioFile (AudioFile file) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "AddAudioFile"; }

private:
    AudioFile file_;
    bool applied_ = false;
};

/// Remove an unused pool entry. Rejected while any clip still references it.
class RemoveAudioFile final : public Command
{
public:
    explicit RemoveAudioFile (AudioFileId file) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "RemoveAudioFile"; }

private:
    AudioFileId file_;
    std::optional<AudioFile> removed_;
    bool applied_ = false;
};

/// Add a pattern. Rejected for id 0, a duplicate id or invalid notes/length.
/// Notes are stored in canonical order (Pattern.h).
class AddPattern final : public Command
{
public:
    explicit AddPattern (Pattern pattern) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "AddPattern"; }

private:
    Pattern pattern_;
    bool applied_ = false;
};

/// Remove an unused pattern. Rejected while any clip still references it.
class RemovePattern final : public Command
{
public:
    explicit RemovePattern (PatternId pattern) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "RemovePattern"; }

private:
    PatternId pattern_;
    std::optional<Pattern> removed_;
    bool applied_ = false;
};

/// Replace a pattern's length and notes (same id). One piano-roll gesture is
/// one SetPattern. Rejected for an unknown id or an invalid pattern.
class SetPattern final : public Command
{
public:
    explicit SetPattern (Pattern pattern) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetPattern"; }

private:
    Pattern pattern_;
    std::optional<Pattern> previous_;
    bool applied_ = false;
};

/// Change which instrument a track plays (key of a built-in instrument or a
/// hosted plugin; empty = none). Rejected for unknown tracks or over-long
/// keys. Switching to a different key clears the track's plugin state: the
/// old chunk belongs to the old plugin. revert() restores both the key and
/// the state that went with it.
class SetTrackInstrument final : public Command
{
public:
    SetTrackInstrument (TrackId track, std::string key) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackInstrument"; }

private:
    TrackId track_;
    std::string key_;
    std::string previous_;
    std::string previousState_;
    bool applied_ = false;
};

/// Rename a track (1..maxTrackNameBytes). Rejected for unknown tracks.
class SetTrackName final : public Command
{
public:
    SetTrackName (TrackId track, std::string name) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackName"; }

private:
    TrackId track_;
    std::string name_;
    std::string previous_;
    bool applied_ = false;
};

/// Master fader gain (ADR 0069), the level every track passes through on its
/// way out. Undoable and saved with the project; the app pushes the value to
/// the engine's master fader live, so moving the mix never rebuilds a graph.
class SetMasterGain final : public Command
{
public:
    explicit SetMasterGain (double db) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetMasterGain"; }

private:
    double db_ = 0.0;
    double previous_ = 0.0;
    bool applied_ = false;
};

/// Replace a track's opaque plugin state (the chunk a hosted plugin wrote).
/// Rejected for unknown tracks or a state over the size cap. Undoable, but
/// the UI captures live patches at save time with UndoStack::executeTransient
/// so a patch tweak never becomes an undo step.
/// Sets a normal track's live arpeggiator text (ADR 0106).
class SetTrackArp final : public Command
{
public:
    SetTrackArp (TrackId track, std::string arp) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackArp"; }

private:
    TrackId track_;
    std::string arp_;
    std::string previous_;
    bool applied_ = false;
};

/// Replaces a normal track's live MIDI effect chain text (v26). One undo step:
/// adding, bypassing, removing or turning a knob is one command, and the
/// engine rebuilds only when the chain's shape changed.
class SetTrackMidiFx final : public Command
{
public:
    SetTrackMidiFx (TrackId track, std::string midiFx) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackMidiFx"; }

private:
    TrackId track_;
    std::string midiFx_;
    std::string previous_;
    bool applied_ = false;
};

class SetTrackPluginState final : public Command
{
public:
    SetTrackPluginState (TrackId track, std::string state) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackPluginState"; }

private:
    TrackId track_;
    std::string state_;
    std::string previous_;
    bool applied_ = false;
};

/// Replace a track's whole insert chain (ADR 0041): adding, removing,
/// reordering, bypassing an effect or storing its state are all one call.
class SetTrackInserts final : public Command
{
public:
    SetTrackInserts (TrackId track, std::vector<Insert> inserts) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackInserts"; }

private:
    TrackId track_;
    std::vector<Insert> inserts_;
    std::vector<Insert> previous_;
    std::vector<InsertGroup> previousGroups_;   // a removed member may prune a group
    bool applied_ = false;
};

/**
    Replace a track's insert chain and its device groups in one step
    (ADR 0120): grouping, ungrouping, renaming, folding, macro moves and
    mappings. Undo restores both.
*/
class SetTrackInsertChain final : public Command
{
public:
    SetTrackInsertChain (TrackId track, std::vector<Insert> inserts,
                         std::vector<InsertGroup> groups) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "SetTrackInsertChain"; }

private:
    TrackId track_;
    std::vector<Insert> inserts_;
    std::vector<InsertGroup> groups_;
    std::vector<Insert> previous_;
    std::vector<InsertGroup> previousGroups_;
    bool applied_ = false;
};

/**
    Capture the project's current mix as a new named snapshot (ADR 0085).
    The state is read in apply(), so the snapshot is what the mix was when the
    command ran. Rejected for an invalid id/name, a duplicate id or name, or
    when maxSnapshots already exist. Undo removes the snapshot.
*/
class CaptureSnapshot final : public Command
{
public:
    CaptureSnapshot (SnapshotId id, std::string name) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "CaptureSnapshot"; }

private:
    SnapshotId id_ = 0;
    std::string name_;
    bool applied_ = false;
};

/**
    Replace a snapshot's captured mix with the project's current mix (ADR
    0085). The id and name stay; undo restores the previous capture.
*/
class UpdateSnapshot final : public Command
{
public:
    explicit UpdateSnapshot (SnapshotId id) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "UpdateSnapshot"; }

private:
    SnapshotId id_ = 0;
    Snapshot previous_;
    bool applied_ = false;
};

/// Delete a snapshot (ADR 0085). Undo puts the captured state back.
class DeleteSnapshot final : public Command
{
public:
    explicit DeleteSnapshot (SnapshotId id) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "DeleteSnapshot"; }

private:
    SnapshotId id_ = 0;
    Snapshot removed_;
    bool applied_ = false;
};

/**
    Recall a snapshot as one undo step (ADR 0085). Every mutation goes through
    the normal per-track commands inside a single CommandGroup: gain, pan,
    mute, solo, output, sends, insert chain, channel strip and the master
    fader. Clips, automation and instruments are never touched.

    Tracks that no longer exist are skipped. A captured output/send whose
    target was deleted is dropped (an output falls back to the track's current
    routing). Insert ids are restored as captured; if one would collide with
    an insert on a track the snapshot does not cover, recall is rejected
    before anything changes.
*/
class RecallSnapshot final : public Command
{
public:
    explicit RecallSnapshot (SnapshotId id) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return "RecallSnapshot"; }

private:
    SnapshotId id_ = 0;
    std::unique_ptr<Command> group_;
    bool applied_ = false;
};

/// Several commands as one undo step, applied in order and reverted in
/// reverse. All-or-nothing: if one fails, the ones already applied are
/// reverted and the group fails. An empty group fails. `name` is what the
/// history shows ("NewClip", "MoveClipToTrack", ...).
class CommandGroup final : public Command
{
public:
    CommandGroup (std::string name,
                  std::vector<std::unique_ptr<Command>> commands) noexcept;

    void apply (Project&) override;
    void revert (Project&) override;

    [[nodiscard]] bool succeeded() const noexcept override { return applied_; }
    [[nodiscard]] std::string name() const override { return name_; }

private:
    std::string name_;
    std::vector<std::unique_ptr<Command>> commands_;
    bool applied_ = false;
};

} // namespace phree::model
