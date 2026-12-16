#pragma once

#include "ContentBank.h"
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <optional>
#include <string>
#include <vector>

namespace phree::m3
{
class MidiTake;


constexpr int numDemoTracks = 4;
constexpr int numDemoPatterns = 4;

// Track counts are not capped (ADR 0097): the engine and the timeline size
// their tables from the project. These two only size the built-in demo content.

/**
    A project and the note content the engine plays from it. makeDemoProject()
    builds the demo: four tracks by four patterns, using each track's instrument,
    so the samples in the bank and the model clips cannot drift apart. FOUR,
    HALF, BREAK and ROLL occupy one bar each on all tracks.
*/
struct SessionProject
{
    model::Project project;
    m3::ContentBank bank;
};

[[nodiscard]] SessionProject makeDemoProject (double sampleRate, double bpm = 124.0);

/// File -> New: one empty track (built-in kick), no clips, 4/4 at `bpm`.
[[nodiscard]] SessionProject makeEmptyProject (double sampleRate, double bpm = 120.0);

/**
    The demo content bank on its own: contentFromProject() of the demo
    project. Pattern id `100 + track * 10 + scene` names the same notes as
    before patterns became model data, so pre-v6 files upgrade cleanly.
*/
[[nodiscard]] m3::ContentBank makeSessionBank (double sampleRate);

/// A built-in instrument: one sample, played at `rootNote` for pitch 1x.
struct Instrument
{
    std::shared_ptr<const dsp::SampleBuffer> sample;
    int rootNote = 60;
};

/**
    The built-in instruments a Track::instrument key can name (ADR 0024):
    "kick", "snare", "hat", "bass". Samples are generated deterministically
    once per sample rate. Message thread only.
*/
class InstrumentBank
{
public:
    explicit InstrumentBank (double sampleRate);

    /// Null for an unknown key. The empty key is "no instrument" and also
    /// returns null; callers treat it as silence.
    [[nodiscard]] const Instrument* find (const std::string& key) const noexcept;

    /// Built-in keys in display order.
    [[nodiscard]] static const std::vector<std::string>& keys();

    /// Registers a user sample instrument ("sample:<path>", ADR 0054). The
    /// sample plays unpitched at `rootNote` (MIDI 60 = Live's C3).
    void addSample (const std::string& key, std::shared_ptr<const dsp::SampleBuffer> sample,
                    int rootNote = 60);
    [[nodiscard]] bool contains (const std::string& key) const noexcept
    {
        return byKey_.count (key) != 0;
    }

    /// A silent one-sample buffer for tracks without an instrument, so the
    /// engines still have a sampler per track.
    [[nodiscard]] const Instrument& silence() const noexcept { return silence_; }

private:
    std::map<std::string, Instrument> byKey_;
    Instrument silence_;
};

/// True for a hosted-plugin instrument key ("vst3:<plugin id>", ADR 0027).
[[nodiscard]] bool isPluginInstrumentKey (const std::string& key) noexcept;

/// "sample:<path>": the track plays one audio file chromatically, like Live's
/// Simpler (ADR 0054). The path is project-relative for user files (ADR 0104);
/// absolute paths from older projects still load.
[[nodiscard]] bool isSampleInstrumentKey (const std::string& key) noexcept;
[[nodiscard]] std::string sampleInstrumentKey (const std::string& path);
[[nodiscard]] std::string sampleInstrumentPath (const std::string& key);

/**
    Derives the engines' content bank from the model (ADR 0024): one entry
    per pattern id, with that pattern's notes and length and the instrument
    of the track its clips sit on. The engines are unchanged — they still
    read ContentBank by ContentRef::id.

    Tracks with a plugin key get the silent sample: their sound comes from the
    hosted instrument node, not from the bank.

    Fails (with `why`) for a clip that is not pattern content, a missing
    pattern, an unknown instrument key, or a pattern whose clips sit on
    tracks with different instruments (one bank entry can only carry one
    sample; the app keeps patterns per-instrument when moving clips).
*/
[[nodiscard]] bool contentFromProject (const model::Project&,
                                       const InstrumentBank&,
                                       m3::ContentBank& out,
                                       std::string& why);

/**
    Brings a pre-v6 M3 file up to the pattern model: tracks 0..3 without an
    instrument get the demo instrument for that slot, and clips that
    reference a demo content id without a pattern get that demo pattern.
    Applied through commands on a throwaway history, like loading. Returns
    true if anything changed.
*/
bool upgradeLegacyDemo (model::Project&);

/**
    Pluck, Wave/FM, PhlyWave and the granular sampler were removed on 9 Nov
    2026. A saved track that played one of them keeps its clips: a granular
    track plays the same file in the Sampler, the others play nothing until
    an instrument is chosen. Applied on a throwaway history, like loading.
    Returns the number of tracks changed.
*/
int retireRemovedInstruments (model::Project&);

/**
    One undoable "move this clip to track N at this placement" (a
    model::CommandGroup named "MoveClipToTrack"). The sound comes from the
    track, so when the clip's pattern is shared with clips that stay on a
    track with a different instrument, the moved clip gets its own copy of the
    pattern. A session slot already taken on the target track turns the moved
    clip into an arrangement-only clip (scene -1). Returns null for an unknown
    clip or track. Applying it can still fail (overlap); the group then leaves
    the project untouched.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeMoveClipToTrack (
    const model::Project&, model::ClipId, int track, model::Placement);

/**
    One neighbour a placement covers: the span it loses, and whether it goes
    entirely. `from`/`to` are timeline samples and `to` is always > `from`.
*/
struct SpanCut
{
    model::ClipId clip = 0;
    std::int64_t from = 0;
    std::int64_t to = 0;
    bool removed = false;
};

/**
    What makePlacementReplacing would take from the other clips on `track` if
    `placed` landed there with `placement`. The view paints these while a clip
    is dragged, so the preview and the commit cannot disagree about what is
    about to be cut. Empty for an unknown track or an empty placement.
*/
[[nodiscard]] std::vector<SpanCut> clipsCutByPlacement (const model::Project&,
                                                        model::ClipId placed, int track,
                                                        model::Placement);

/**
    The commands that clear `placement` on `track` so something can land there:
    every neighbour clipsCutByPlacement reports is trimmed, split or removed,
    and the clip that will occupy the span keeps its own old span. Pass 0 as
    `placed` for new content (an import) so nothing on the track is exempt.

    Split out of makePlacementReplacing because the import paths build their
    own group (audio file or pattern + clip) and have to obey the same rule:
    what is dropped wins. Append the AddClip after these.
*/
[[nodiscard]] std::vector<std::unique_ptr<model::Command>> spanClearingSteps (
    const model::Project&, model::ClipId placed, int track, model::Placement);

/**
    The same, but taking new clip ids from `nextId` and advancing it.

    A split neighbour needs an id of its own, and the caller usually adds a
    clip to the same span in the same group. Sharing one counter is what stops
    those two ids from colliding: with a separate nextClipId() per call the
    take of a punch (or a drop, or an import) over the middle of a clip was
    given the split tail's id and was silently rejected (found 28 Oct 2026
    while checking punch in the window).
*/
[[nodiscard]] std::vector<std::unique_ptr<model::Command>> spanClearingSteps (
    const model::Project&, model::ClipId placed, int track, model::Placement,
    model::ClipId& nextId);

/**
    The clip a recorded take belongs to (ADR 0077): on `track`, an **audio**
    clip whose placement covers exactly `span` — same start, same length. A
    punch or loop take over that clip becomes a take of it instead of a new
    clip, so the performance it replaces stays one click away in the TAKES row.

    Null when nothing matches, and the take then lands as a new clip as before
    (ADR 0051/0076, "what is recorded wins"): a take that covers only part of a
    clip cannot become a take, because a take is the whole clip's performance.
*/
[[nodiscard]] const model::Clip* clipForRecordedTake (const model::Project&,
                                                      model::TrackId, model::Placement span);

/**
    The range a recorded take is measured against (ADR 0077). A punched take is
    measured by the region the user marked: the audio thread's gate closes on a
    block boundary, so a 1-bar punch came back 768 samples short and matched no
    clip. A plain recording returns `captured` (and an empty `punchRegion`),
    because there the frames are the only statement of what was played.
*/
[[nodiscard]] model::Placement takeCompSpan (model::Placement punchRegion,
                                             model::Placement captured) noexcept;

/**
    Where a count-in starts playback and where the take's gate opens (ADR 0078).

    A count-in is the bars *before* the record point: playback starts early and
    the take is gated to open exactly on the record point, the same
    sample-accurate gate punch uses (ADR 0076), so the counted-in bars are heard
    but never written. At the very start of the timeline there is nothing before
    the record point, so what did not fit is taken out of the record point
    instead: the count-in keeps its full length either way, and `shortened`
    says the take moved later than the playhead.

    `gateSample` is meaningless when `countInSamples` is 0 — there is no gate
    then and the take starts as soon as the transport runs.
*/
struct CountInPlan
{
    std::int64_t seekSample = 0;
    std::int64_t gateSample = 0;
    bool shortened = false;
};

[[nodiscard]] CountInPlan planCountIn (std::int64_t recordSample,
                                       std::int64_t countInSamples) noexcept;

/**
    "Put this clip here, it wins": the timeline edit. Same as
    SetPlacement/makeMoveClipToTrack, except the span is *cleared* first —
    whatever sits under the new placement on the target track is trimmed,
    split or removed so the dragged clip lands where it was dropped. One undo
    step ("PlaceClip"), and the project's non-overlap invariant still holds
    because every removal happens before the placement.

    Returns null for an unknown clip/track or an invalid placement. Applying
    can still fail (and then leaves the project untouched) when a half of a
    split neighbour cannot be represented.
*/
[[nodiscard]] std::unique_ptr<model::Command> makePlacementReplacing (
    const model::Project&, model::ClipId, int track, model::Placement);

/**
    A new empty track appended after the others, playing `instrumentKey`
    ("" = none). It is named after `label` (the instrument's display name,
    e.g. "Serum 2"), or the capitalised key when `label` is empty, plus a
    number when needed ("Bass", "Bass 2"). Null only for an invalid kind.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeAddTrack (const model::Project&,
                                                           const std::string& instrumentKey,
                                                           const std::string& label = {},
                                                           bool audioTrack = false);

/**
    A new group (summing bus) or return (send destination) track, ADR 0047.
    Null for a normal track. Names are "Group" / "Return" plus a number when
    needed; group and return counts are not capped (ADR 0097).
*/
[[nodiscard]] std::unique_ptr<model::Command> makeAddBus (const model::Project&,
                                                          model::TrackKind kind);

/// `base`, or `base N` with the smallest N >= 2 no other track uses.
/// `except` is ignored (the track being renamed may keep its own name).
[[nodiscard]] std::string uniqueTrackName (const model::Project&, const std::string& base,
                                           model::TrackId except = 0);

/// True when `name` is still automatic: "Track" / "Track N", or `label` /
/// `label N` (case-insensitive). A name the user typed is never automatic.
[[nodiscard]] bool isAutomaticTrackName (const std::string& name, const std::string& label);

/**
    Removes track `track` (index) with its clips and every pattern that only
    those clips used, as one undo step ("DeleteTrack"). Null for an unknown
    index or the last remaining track.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeRemoveTrack (const model::Project&,
                                                              int track);

/**
    Removes several tracks as one undo step ("DeleteTracks"). Selecting a
    group also selects its whole child subtree; selected normal tracks may not
    remove the last remaining normal track. Returns null when the selection is
    empty or would leave no normal track.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeRemoveTracks (
    const model::Project&, std::vector<int> tracks);

/**
    Gives track `track` (index) a new instrument ("SetInstrument"). The sound
    comes from the track, so a pattern this track shares with clips on other
    tracks is copied first and this track's clips are pointed at the copy —
    the other tracks keep sounding as before. Null for an unknown index or an
    unchanged key.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeSetTrackInstrument (
    const model::Project&, int track, const std::string& instrumentKey,
    const std::string& newLabel = {}, const std::string& oldLabel = {});

/**
    A tempo change that keeps the music on its bars (ADR 0036): one
    "SetTempo" group that sets the tempo and rescales every timeline position
    stored in samples by old/new tempo — clip starts, pattern clip lengths and
    loops, markers and automation points. Warped audio clips follow the tempo
    too: their rendered content is `originalBpm / tempo` long, so length,
    offset, loop and fades scale with it (ADR 0046). Plain audio clips are not
    time-stretched: they keep their length and offset (only their start moves),
    and are shortened if that would run into the next clip. Null for an
    invalid or unchanged tempo.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeTempoChange (const model::Project&, double bpm);

/**
    A warp change that keeps the clip playing the same slice of its content
    (ADR 0046): one "SetClipWarp" group that sets the flag/original tempo and
    rescales placement offset/length, loop and fades by the ratio between the
    old and new `originalBpm / projectTempo`. The start does not move; a clip
    that grows into the next one is trimmed to its start. Null for an unknown
    or non-audio clip, an invalid warp, or no change.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeWarpChange (const model::Project&,
                                                              model::ClipId, model::ClipWarp);

/**
    Splits a clip at timeline sample `at` (strictly inside it) into two clips
    that play exactly as before (ADR 0038): the left keeps its id, fade-in
    and session slot; the right (`newId`) continues the content through
    Placement::offset and keeps the fade-out. One "SplitClip" group; null
    when `at` is not inside the clip or `newId` is taken.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeClipSplit (const model::Project&, model::ClipId,
                                                             std::int64_t at, model::ClipId newId);

/**
    Slices a clip at every timeline sample in `points` (ADR 0084): one
    "SliceClip" group that splits right to left, so the left piece keeps the
    original id and the pieces continue the content through Placement::offset.
    `points` must be ascending and unique and strictly inside the clip; new
    ids are `firstNewId`, `firstNewId + 1`, ... Null for an empty list or when
    a split is rejected (a point outside the clip, an id already taken), so a
    bad plan leaves the project and the undo history untouched.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeClipSlice (const model::Project&, model::ClipId,
                                                             const std::vector<std::int64_t>& points,
                                                             model::ClipId firstNewId);

/**
    A copy of `source` on `track` at `start` (paste / duplicate, ADR 0039).
    Pattern clips get their own copy of `pattern` as `newPattern`, so the
    copy is independent; audio clips share the pool file. The copy has no
    session slot. One "CopyClip" group; it fails (no undo entry) when the
    place is taken.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeClipCopy (const model::Clip& source,
                                                            const model::Pattern* pattern,
                                                            model::TrackId track, std::int64_t start,
                                                            model::ClipId newClip,
                                                            model::PatternId newPattern);

/// A new clip and the command that adds it. `command` is null when it cannot be made.
struct RecordedClip
{
    std::unique_ptr<model::Command> command;
    model::ClipId clip = 0;
};

/**
    The clip a MIDI take becomes when it had no clip to land in. It starts at
    `startSample` and runs in whole bars, at least one, to the bar the last note
    ends in. Whatever sits under it gives way, like a dropped clip (ADR 0051).
    One "RecordMidi" group, so CTRL+Z drops the whole take. Null for an empty
    take, an audio track or an unknown track.
*/
[[nodiscard]] RecordedClip makeRecordedClip (const model::Project&, int track, std::int64_t startSample,
                                             double samplesPerBeat, const MidiTake&);

/// Joins a clip with the one starting exactly at its end when that is a
/// continuation of the same content (what a split leaves). Null otherwise.
[[nodiscard]] std::unique_ptr<model::Command> makeClipJoin (const model::Project&, model::ClipId);

/**
    Moves the project to another sample rate (ADR 0037): one "SetSampleRate"
    group that sets Project::sampleRate and rescales every position stored in
    samples by new/old rate, so everything keeps its time in seconds — clip
    start / length / offset (audio included), loops, fades, markers and
    automation. Null for an invalid or unchanged rate.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeSampleRateChange (const model::Project&, double hz);

/// Smallest unused pattern id (1 for a project without patterns).
[[nodiscard]] model::PatternId nextPatternId (const model::Project&) noexcept;

/**
    The pattern a clip plays, or null when it is not pattern content.

    Audio file ids and pattern ids are separate namespaces, so a clip's
    ContentRef::id alone does not say what it is: an audio clip can carry the
    same number as an unrelated pattern. Every pattern lookup goes through
    here so that collision can never turn an audio clip into notes.
*/
[[nodiscard]] const model::Pattern* clipPattern (const model::Project&,
                                                 const model::Clip&) noexcept;

/**
    Could this project be played by the M3 engines with this bank?

    Checks the M3 shape (at least one normal track), that every clip's content
    id exists, and that all clips on one track use the same sample (one sampler
    per track). On failure `why` names the first problem.
*/
[[nodiscard]] bool sessionProjectIsPlayable (const model::Project&,
                                             const m3::ContentBank&,
                                             std::string& why);

/// Smallest unused clip id (1 for an empty project).
[[nodiscard]] model::ClipId nextClipId (const model::Project&) noexcept;

/// Smallest unused marker id (1 for a project without markers).
[[nodiscard]] model::MarkerId nextMarkerId (const model::Project&) noexcept;

/**
    The marker closest to `sample`, or nullopt for a marker-less project.

    The caller decides how far is too far: the view uses this to act on the
    marker near the playhead instead of an arbitrary one elsewhere.
*/
[[nodiscard]] std::optional<model::Marker> nearestMarker (const model::Project&,
                                                          std::int64_t sample);

/**
    A new arrangement-only clip for `track`.

    It shares the content ref (pattern) of the track's first clip; a session
    take uses this so recorded clips stay linked to their slot's pattern.
    New empty clips drawn on the timeline get their own pattern instead
    (MainComponent::createClipAt). Returns nullopt
    for an unknown or empty track, an invalid placement, or id 0.
*/
[[nodiscard]] std::optional<model::Clip> makeArrangementClip (
    const model::Project&, model::TrackId, std::int64_t start,
    std::int64_t length, model::ClipId id);

/**
    One row of the arrangement's track list (ADR 0067). Display order is a
    tree like Live's: a group sits where its first child is, its children
    follow indented, nested groups nest further; a folded group hides its
    descendants; returns come last. `track` is the project track index.
*/
struct TrackRow
{
    int track = 0;
    int depth = 0;
    bool hasChildren = false;
    bool folded = false;
};

[[nodiscard]] std::vector<TrackRow> trackRows (const model::Project&,
                                               const std::set<model::TrackId>& folded);

/**
    CTRL+G (ADR 0067): one "GroupTracks" step that adds a group and routes the
    given tracks (project indices) into it. The group goes where the topmost
    selected track was routed (so groups nest); a track whose ancestor is also
    selected stays under that ancestor. Returns are ignored. Null when nothing
    can be grouped or the group limit is reached.
*/
[[nodiscard]] std::unique_ptr<model::Command> makeGroupTracks (const model::Project&,
                                                               const std::vector<int>& tracks);

/// CTRL+SHIFT+G: one "UngroupTracks" step that routes a group's children to
/// the group's own output and removes the group. Null for a non-group.
[[nodiscard]] std::unique_ptr<model::Command> makeUngroup (const model::Project&, int group);

} // namespace phree::m3
