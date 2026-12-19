#pragma once

#include "RangeEdit.h"

#include <phree/model/Project.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace phree::m3
{

struct TrackRow;

/**
    Arrangement timeline.

    This is a view, not a model: every block is read from a model::Clip's
    placement.

    Editing is local until the mouse is released. Dragging a clip body moves
    it, dragging within a few pixels of either edge trims that edge. Both snap
    to the beat grid; an overlap is not refused — the owner's command trims,
    splits or removes whatever the new span lands on (ADR 0051). On release the
    view calls onClipEdited with the final Placement; the owner applies it
    through a model command and rebuilds the player from the model. The view
    never writes to the project.

    Only the ruler seeks (bar numbers and the scrub strip), including the
    empty bars past the last clip. A click in the lanes never moves the
    playhead: it either picks the clip (title bar) or the time range.

    The visible window is a viewport onto a canvas that extends well past the
    last clip, so clips can be drawn, moved and stretched into empty bars.
    CTRL + wheel zooms around the mouse, the wheel (or the scroll bar) scrolls
    in time, and while playing the view pages to keep the playhead visible.

    Clicking a clip's title bar selects the clip (Ableton's habit); the clip
    body below the title belongs to the timeline and starts a time selection.
    Dragging the title bar moves the clip, across tracks too; the left/right
    edges trim it and the top corners are the fade handles. Clicking an empty
    lane selects time as well and never moves the playhead: only the ruler
    seeks, so the timeline can be selected without the transport jumping.

    Tracks are rows in group-tree order (ADR 0067): a group's tracks sit
    under it, indented, and fold away with its triangle. The vertical wheel
    scrolls the rows; a horizontal swipe or SHIFT+wheel scrolls time.
*/
class ArrangementView final : public juce::Component,
                              public juce::FileDragAndDropTarget,
                              public juce::DragAndDropTarget,
                              public juce::TooltipClient,
                              private juce::ScrollBar::Listener
{
public:
    /// Every track the player mixes (ADR 0067): normals, groups, returns.


    ArrangementView();
    ~ArrangementView() override;

    void setProject (const model::Project* project,
                     double sampleRate,
                     std::int64_t lengthSamples);
    void setPlayhead (std::int64_t sample);

    /// While true, the view pages horizontally to keep the playhead in sight.
    void setFollowPlayback (bool follow) noexcept { following_ = follow; }
    void setActiveClip (int track, model::ClipId clip);

    /// Transport loop region (ADR 0045): a brace in the ruler's loop strip,
    /// coloured when enabled, grey when off; may reach past the last clip.
    void setLoopRegion (bool enabled, std::int64_t start, std::int64_t end);

    /// Time selection (ADR 0081): a range picked by dragging a clip body or
    /// an empty lane. Empty when start == end. Selecting a clip clears it. It
    /// covers only the tracks the drag crossed; editing it leaves the others.
    [[nodiscard]] std::vector<model::TrackId> timeSelectionTracks() const;

    [[nodiscard]] bool hasTimeSelection() const noexcept
    {
        return timeSelectionStart_ != timeSelectionEnd_;
    }

    [[nodiscard]] std::int64_t timeSelectionStart() const noexcept
    {
        return std::min (timeSelectionStart_, timeSelectionEnd_);
    }

    /// Moves the range to [start, end) on the same tracks (after CTRL+D).
    void setTimeSelection (std::int64_t start, std::int64_t end);

    [[nodiscard]] std::int64_t timeSelectionEnd() const noexcept
    {
        return std::max (timeSelectionStart_, timeSelectionEnd_);
    }

    /// The range changed (drag finished, cleared by a clip selection, or a
    /// click that selected nothing). The owner formats the status line.
    std::function<void()> onTimeSelectionChanged;

    /// Loop brace edited with the mouse. `commit` false while dragging (the
    /// owner may update playback live), true once on mouse-up.
    std::function<void (model::LoopRegion, bool commit)> onLoopEdited;

    /// Marker gestures in the ruler's marker row (ADR 0045).
    std::function<void (model::MarkerId, std::int64_t sample)> onMarkerMoved;
    std::function<void (model::MarkerId, const juce::String& name)> onMarkerRenamed;
    std::function<void (model::MarkerId)> onMarkerDeleted;
    std::function<void (std::int64_t sample)> onMarkerAdded;

    /// Opens the inline name editor over a marker.
    void beginMarkerRename (model::MarkerId);

    /// Called on the message thread with a grid-snapped sample position (CTRL+1 / CTRL+2 step).
    std::function<void (std::int64_t)> onSeek;

    /// Called when the marker flag in the ruler is clicked. The owner seeks to
    /// the marker's exact sample: markers are not bar-snapped.
    std::function<void (model::MarkerId)> onMarkerClicked;

    /// Called once on mouse-up for a completed move or trim. `track` is the
    /// index of the track the clip should end up on (a vertical drag changes
    /// it). The owner must apply this through a command; the view has already
    /// cleared its preview.
    std::function<void (model::ClipId, int track, model::Placement)> onClipEdited;

    /// The same gesture with CTRL held: the owner places a copy of the clip
    /// at `placement` on `track` and leaves the clip where it was.
    std::function<void (model::ClipId, int track, model::Placement)> onClipCopied;

    /// Double-clicked empty lane space. The owner decides the content and
    /// length and applies AddClip; the view only reports the track index and
    /// the bar-snapped start.
    std::function<void (int track, std::int64_t barStart)> onClipCreate;

    /// Files dropped from Explorer onto a lane (or its label). `barStart` is
    /// the bar under the drop point; `onLabel` is true for the track header.
    /// Only .mid/.midi/.vst3/.wav/.aiff/.flac paths are offered.
    std::function<void (const juce::StringArray& files, int track,
                        std::int64_t barStart, bool onLabel)> onFilesDropped;

    /// Browser item dropped (ADR 0032): "instrument:<key>" or "file:<path>".
    std::function<void (const juce::String& description, int track,
                        std::int64_t barStart, bool onLabel)> onBrowserDrop;

    /// Items dropped on the empty space under the last track. That space is
    /// the way to add a track now that there is no "+" button: the owner
    /// creates one that plays the dropped instrument, or an audio track for
    /// the dropped files, and imports them into it.
    std::function<void (const juce::StringArray& items, std::int64_t barStart)> onNewTrackDrop;

    /// Audio clips (ADR 0031, 0098): one channel's peak overview of a pool
    /// entry (one value per `audioSamplesPerPeak` engine samples). `right`
    /// false asks for the left channel, true for the right; mono entries
    /// return null for the right channel. Unset or null: no waveform.
    std::function<const std::vector<float>* (model::AudioFileId, bool right)> audioPeaks;
    std::function<juce::String (model::AudioFileId)> audioName;
    int audioSamplesPerPeak = 256;

    /// Display name for a track's instrument key (plugin keys are long ids).
    /// Unset: the key itself.
    std::function<juce::String (const std::string&)> instrumentName;

    /// Device automation lanes (ADR 0057): a readable name for a lane's
    /// parameter, and the current (unautomated) value, normalised 0..1.
    std::function<juce::String (model::TrackId, const std::string& parameter)> automationLabel;
    std::function<double (model::TrackId, const std::string& parameter)> automationStatic;

    /// Clicked a track's name in the label column (either button). The owner
    /// shows the track menu (instrument, delete).
    std::function<void (int track)> onTrackMenu;

    /// Left click on a track header: that track becomes the selected one
    /// (Device view follows it). Right click opens onTrackMenu.
    std::function<void (int track)> onTrackSelected;

    /// Double click on a header (or beginTrackRename): the typed name.
    std::function<void (int track, const juce::String& name)> onTrackRenamed;

    /// Highlights a header as the selected track (-1 = none). A track
    /// outside the header multi-selection replaces it.
    void setSelectedTrack (int track);

    /// The master row as the selected channel (ADR 0123): Device view shows
    /// the master's chain. A click on the row (not its fader) asks for it.
    void setMasterSelected (bool selected);
    std::function<void()> onMasterSelected;

    /// Right-click on the MASTER header (ADR 0124): the owner shows the
    /// master's menu (its automation lanes). The master's lane is shown and
    /// edited with setAutomationShown (model::masterTrackId, ...).
    std::function<void()> onMasterMenu;

    /// Header selection (ADR 0067): CTRL+click adds or removes a track,
    /// SHIFT+click takes the rows in between. Project indices, top row
    /// first; holds the selected track whenever there is one.
    [[nodiscard]] std::vector<int> selectedTracks() const;

    /// The last click in the view was on a track header (DELETE may remove
    /// the selected tracks); a click in the timeline clears it.
    [[nodiscard]] bool headersHaveFocus() const noexcept { return headersFocused_; }

    /// Opens an inline name editor over track `track`'s header.
    void beginTrackRename (int track);

    /// The "+" button below the last track header. The owner adds a track.
    std::function<void()> onAddTrack;

    /// Solo (solo = true) or mute chip clicked on a track header; `on` is the
    /// requested state. The chip reflects the model again on the next setProject.
    std::function<void (int track, bool solo, bool on)> onTrackMuteSolo;

    /// Arm chip clicked (ADR 0050). Arm is UI state owned by MainComponent;
    /// the chips are redrawn from setArmedTracks().
    std::function<void (int track)> onTrackArm;
    /// Right-click on the arm chip: which device input this track records
    /// (ADR 0075). Left-click keeps arming.
    std::function<void (int track)> onTrackInputMenu;
    /// Several tracks can be armed at once (ADR 0075), so the view holds the
    /// set rather than one id and paints a chip per member.
    void setArmedTracks (const std::vector<model::TrackId>& ids);

    /// The OUT selector in a track header was clicked (ADR 0047). The owner
    /// shows the shared output menu (Master / groups / "New group...") and
    /// applies the route, so arrangement and mixer offer the same choices.
    std::function<void (int track)> onTrackOutputMenu;

    /// A send cell in a track header was dragged. `gain` is linear and
    /// `commit` is false while the mouse is down: the owner moves the engine's
    /// atomic send node live and writes the model on release, exactly like the
    /// mixer strips.
    std::function<void (int track, model::TrackId target, double gain, bool commit)> onTrackSend;

    /// A header drag landed (ADR 0069): the track should move to
    /// `targetIndex`, a position in Project::tracks(). The model clamps it
    /// into the track's own kind block, so a drag across kinds lands at the
    /// edge of its block instead of being refused. The view only reports; the
    /// owner applies MoveTrack and rebuilds the engines.
    std::function<void (model::TrackId, int targetIndex)> onMoveTrack;

    /// Double-clicked a clip: the owner opens its notes in the piano roll.
    std::function<void (model::ClipId)> onClipOpen;

    /// Double click on a track header: show its devices.
    std::function<void (int track)> onTrackOpen;

    /// Automation editing (ADR 0034): which parameter's envelope a track shows
    /// on its lane ("volume", "pan", or "" for none). While shown, clicks in
    /// that lane edit the envelope instead of clips.
    void setAutomationShown (model::TrackId, const std::string& parameter);
    [[nodiscard]] std::string automationShown (model::TrackId) const;

    /// One finished envelope gesture: the complete new point list (possibly
    /// empty) for that track and parameter. The owner applies a command.
    std::function<void (model::TrackId, const std::string& parameter,
                        std::vector<model::AutomationPoint>)> onAutomationEdited;

    /// A fade handle drag finished on an audio clip (ADR 0033). The owner
    /// applies it with model::SetClipMix.
    std::function<void (model::ClipId, model::ClipMix)> onClipMixEdited;

    /// Right-click on a clip: the owner shows the clip menu (gain, fades).
    std::function<void (model::ClipId)> onClipMenu;

    [[nodiscard]] model::ClipId selectedClip() const noexcept { return selectedClip_; }
    void selectClip (model::ClipId);

    /// The clicked / cleared selection changed. The owner refreshes the detail
    /// strip; the view itself only paints the outline.
    std::function<void()> onSelectionChanged;

    /// Re-applies the colours a palette swap cannot reach (the chip buttons
    /// and the scroll bar capture theirs at construction).
    void refreshThemeColours();

    /// CTRL+1 (direction < 0, finer) / CTRL+2 (coarser): the snap step used
    /// by move, trim and split marks, 1/64 note .. 1 bar. Returns its name.
    juce::String stepGrid (int direction);
    [[nodiscard]] juce::String gridName() const;

    /// Vertical zoom: every lane's height in pixels, 0 = fit the grid. Dragged
    /// on the seam between two track headers (ADR 0049).
    void setLaneHeight (int pixels);
    [[nodiscard]] int laneHeightSetting() const noexcept { return laneHeightOverride_; }
    std::function<void (int)> onLaneHeightChanged;

    /// Master fader (ADR 0069, 0097): live while dragging, commit on release.
    std::function<void (double db, bool commit)> onMasterGain;
    std::function<void (model::TrackId, double db, bool commit)> onTrackGain;
    /// Post-master peak per channel, 0..1, polled from the window timer
    /// (ADR 0097). Two functions instead of one so the master channel's
    /// header can show a real stereo pair; the transport bar keeps its single
    /// max meter.
    std::function<float()> masterLevelLeft;
    std::function<float()> masterLevelRight;
    /// Peak-hold per channel, same 0..1 scale and repaint cadence. It sits at
    /// or above the live level and slips down after the hold time.
    std::function<float()> masterHoldLeft;
    std::function<float()> masterHoldRight;

    /// Per-track post-fader level and peak-hold, 0..1, indexed like
    /// Project::tracks(). `right` selects the R bar; the header draws both.
    std::function<float (int, bool)> trackLevel;
    std::function<float (int, bool)> trackHold;


    /// The snap step in samples (CTRL+1 / CTRL+2 change it).
    [[nodiscard]] double gridStepSamples() const;

    /// Selects the row above (-1) or below (+1) the selected track.
    void selectNeighbourTrack (int direction);

    /// Keyboard zoom, around the playhead.
    void zoomAtPlayhead (bool in);

    /// These meters moved: repaints them alone. The window timer calls this
    /// at 30 Hz while playing, so it must not become a whole repaint.
    void repaintTrackMeters (const std::vector<int>& tracks);
    void repaintMasterMeter();

    void paint (juce::Graphics&) override;
    void resized() override;

    // juce::TooltipClient: the painted header chips explain themselves.
    juce::String getTooltip() override;

    // juce::FileDragAndDropTarget
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int x, int y) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    // juce::DragAndDropTarget (browser items)
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    enum class DragMode
    {
        move,
        trimLeft,
        trimRight,
        fadeIn,
        fadeOut
    };

    /// What a press on the time selection grabs (ADR 0081): a handle at one of
    /// its edges, or the tinted band between them, which moves the whole range.
    enum class RangeDrag
    {
        none,
        start,
        end,
        body
    };

    struct ClipHit
    {
        model::ClipId clip = 0;
        int track = -1;
        DragMode mode = DragMode::move;
    };

    struct DragState
    {
        bool copy = false;   // CTRL: the drop is a copy (onClipCopied)
        model::ClipId clip = 0;
        int track = -1;
        DragMode mode = DragMode::move;
        model::Placement original {};
        model::Placement preview {};
        model::ClipMix originalMix {};
        model::ClipMix previewMix {};
        int targetTrack = -1;
        int startX = 0;
        bool valid = true;
    };

    /// The whole rows region: track lanes plus the pinned master row, before
    /// the label column and the scroll bars are removed.
    [[nodiscard]] juce::Rectangle<int> tracksArea() const;
    [[nodiscard]] juce::Rectangle<int> gridArea() const;
    /// Pinned master channel row under the lanes (ADR 0097), full width. Its
    /// header is the left label column; its lane is the timeline part.
    [[nodiscard]] juce::Rectangle<int> masterArea() const;
    [[nodiscard]] int masterRowHeight() const;
    [[nodiscard]] juce::Rectangle<int> masterHeaderBounds() const;
    [[nodiscard]] juce::Rectangle<int> masterLaneBounds() const;
    [[nodiscard]] juce::Rectangle<int> masterFaderBounds() const;
    [[nodiscard]] double masterDbForX (int x) const;
    [[nodiscard]] int trackAtY (int y) const;
    [[nodiscard]] int laneHeightFor (int gridHeight, int trackCount) const;
    /// Index of the track whose top edge (in the header column) is under
    /// `point`, or -1: that seam sets the lane height.
    [[nodiscard]] int laneSeamAtY (juce::Point<int> point) const;
    [[nodiscard]] int xForSample (std::int64_t sample) const;
    [[nodiscard]] std::int64_t sampleAtX (int x) const;
    [[nodiscard]] juce::Rectangle<int> clipBounds (const model::Placement&, int track) const;
    [[nodiscard]] std::optional<ClipHit> clipAt (juce::Point<int>) const;
    [[nodiscard]] std::optional<model::MarkerId> markerAt (juce::Point<int>) const;
    [[nodiscard]] double samplesPerBar() const;
    [[nodiscard]] double samplesPerBeat() const;
    [[nodiscard]] std::int64_t snapToBeat (std::int64_t sample) const;
    [[nodiscard]] std::int64_t minimumClipLength() const;
    [[nodiscard]] bool placementIsFree (const model::Placement&, int track) const;

    /// Editable timeline: the arrangement plus empty bars to grow into.
    [[nodiscard]] std::int64_t canvasLength() const;
    [[nodiscard]] double visibleSamples() const;
    void ensureZoom();
    void setView (std::int64_t start, double samplesPerPixel);
    void zoomAround (int x, bool in);
    void repaintLane (int track);
    void repaintClip (model::ClipId);
    void updateScrollBar();
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;

    void seekFromX (int x);

    // Automation lane editing.
    struct AutomationDrag
    {
        bool active = false;
        bool changed = false;
        int track = -1;
        std::string parameter;
        std::vector<model::AutomationPoint> points;
        int index = -1;

        // Freehand drawing (ADR 0092): the lane before the stroke, the stroke
        // so far, the span it covers and the last pixel it drew. Every move
        // merges the whole stroke into `before`, so the lane outside the span
        // is never touched.
        bool brushing = false;
        std::vector<model::AutomationPoint> before;
        std::vector<model::AutomationPoint> stroke;
        std::int64_t brushStart = 0;
        std::int64_t brushEnd = 0;
        int brushLastX = 0;
        int brushLastY = 0;
    };

    /// The master's automation lane (ADR 0124) is row `masterRow` in the
    /// lane helpers below; every other row is a project track index.
    static constexpr int masterRow = -2;
    [[nodiscard]] model::TrackId rowTrackId (int track) const;
    void paintAutomationLane (juce::Graphics&, const juce::Rectangle<int>& lane, int track,
                              const juce::Rectangle<int>& damage) const;

    [[nodiscard]] juce::Rectangle<int> laneRect (int track) const;
    [[nodiscard]] const model::AutomationLane* laneFor (int track, const std::string& parameter) const;
    [[nodiscard]] float yForValue (const juce::Rectangle<int>& lane, const std::string& parameter, double value) const;
    [[nodiscard]] double valueForY (const juce::Rectangle<int>& lane, const std::string& parameter, int y) const;
    [[nodiscard]] int pointAt (const std::vector<model::AutomationPoint>&, const juce::Rectangle<int>& lane,
                               const std::string& parameter, juce::Point<int>) const;
    bool automationMouseDown (const juce::MouseEvent&);
    /// SHIFT+drag on a lane: start a freehand stroke with a point under the
    /// cursor. The stroke replaces the points it covers when the drag ends.
    void beginAutomationBrush (const juce::MouseEvent&, int track, const juce::Rectangle<int>& lane);
    void extendAutomationBrush (const juce::MouseEvent&, const juce::Rectangle<int>& lane);
    /// Like sampleAtX but without the grid snap: the brush draws at pixel
    /// resolution, not on beats.
    [[nodiscard]] std::int64_t freeSampleAtX (int x) const;
    void commitAutomation();
    [[nodiscard]] std::int64_t barAtXFloor (int x) const;
    void updateDropTarget (int x, int y);
    void beginDrag (const ClipHit&, int x, bool copy = false);
    void updateDrag (int x, int y);
    void finishDrag();

    /// True when `point` is inside the clip's painted title band: that is the
    /// clip's handle (select / move), the rest of the box is timeline.
    [[nodiscard]] bool onClipTitleBar (const ClipHit&, juce::Point<int>) const;
    void beginTimeSelection (int x, int y);
    void updateTimeSelection (int x, int y);

    /// Which part of the range `point` grabs; none outside it, and none on a
    /// clip's title band, where the clip's own handle wins.
    [[nodiscard]] RangeDrag rangeKindAt (juce::Point<int>) const;
    /// Starts a range drag if the press grabbed one. False means the press is
    /// not about the range and the caller starts a new selection instead.
    [[nodiscard]] bool beginRangeGesture (const juce::MouseEvent&);
    void updateRangeGesture (int x);
    /// Ends the gesture; a press that never moved drops the range, like any
    /// click on the timeline that selects nothing.
    void finishRangeGesture();
    /// Drops the range without reporting it. True when there was one: a clip
    /// selection is the other half of the same choice and reports itself, so
    /// the caller forwards the drop to onTimeSelectionChanged.
    [[nodiscard]] bool resetTimeSelection() noexcept;

    // Rows (ADR 0067): tracks in group-tree order, a folded group's tracks
    // hidden. Rebuilt from the model on setProject and on a fold click.
    void rebuildRows();
    void layoutRows();
    [[nodiscard]] int rowHeight() const;
    [[nodiscard]] int rowTop (int track) const;   // hiddenRow when not shown
    [[nodiscard]] int rowsBottom() const;
    [[nodiscard]] int maxScrollY() const;
    void setScrollY (int pixels);
    void revealTrack (int track);
    void toggleFold (int track);
    void clickHeader (int track, const juce::ModifierKeys&);
    [[nodiscard]] bool trackIsSelected (int track) const;
    void paintGroupSummary (juce::Graphics&, int group) const;

    struct WaveBand
    {
        model::ClipId clip = 0;
        juce::Rectangle<int> area;
        const model::Project* project = nullptr;
        const float* leftPeaks = nullptr;
        std::size_t leftPeakCount = 0;
        const float* rightPeaks = nullptr;
        std::size_t rightPeakCount = 0;
        std::uint64_t peaksHash = 0;
        double samplesPerPixel = 0.0;
        std::int64_t viewStart = 0;
        int gridX = 0;
        int samplesPerPeak = 0;
        juce::uint32 ink = 0;
        juce::uint32 body = 0;
        std::int64_t placementStart = 0;
        std::int64_t placementLength = 0;
        std::int64_t placementOffset = 0;
        juce::Image image;
    };

    [[nodiscard]] const juce::Image* findWaveBand (const WaveBand&) noexcept;
    void storeWaveBand (WaveBand);

    std::vector<WaveBand> waveBands_;

    const model::Project* project_ = nullptr;
    double sampleRate_ = 48000.0;
    std::int64_t lengthSamples_ = 0;
    std::int64_t playhead_ = 0;
    std::vector<model::ClipId> activeClips_;

    // Master fader drag: live gain while the mouse is down, one commit on
    // release (the same SetMasterGain path as the mixer fader).
    bool masterDrag_ = false;
    double masterDragDb_ = 0.0;
    model::ClipId selectedClip_ = 0;

    // Fade overlays are hover affordances: the clip body belongs to the
    // waveform until the pointer is over this clip (or its fade is dragged).
    model::ClipId hoverClip_ = 0;
    bool loopEnabled_ = false;
    std::int64_t loopStart_ = 0;
    std::int64_t loopEnd_ = 0;
    DragState drag_ {};
    bool scrubbing_ = false;

    // Time selection, anchored at the press and extended by the drag
    // (ADR 0081). The anchor stays put while dragging left of it, so start
    // may sit right of end; the accessors normalise it.
    bool selectingTime_ = false;
    std::int64_t timeSelectionStart_ = 0;
    std::int64_t timeSelectionEnd_ = 0;
    int selectionTrackAnchor_ = -1;   // track indices; the drag's first and current lane
    int selectionTrackCurrent_ = -1;
    int faderTrack_ = -1;             // the track whose header fader is being dragged
    double faderDb_ = 0.0;
    [[nodiscard]] double faderDbForX (const juce::Rectangle<int>& fader, int x) const noexcept;
    model::ClipId pressedClip_ = 0;   // a click on this body without a drag selects the clip

    // Range gesture (ADR 0081): the range as it was when the press grabbed it,
    // the sample under the mouse then, and what was grabbed.
    RangeDrag rangeDrag_ = RangeDrag::none;
    TimeRange rangeDragOrigin_ {};
    std::int64_t rangeDragGrab_ = 0;
    bool rangeDragMoved_ = false;

    std::int64_t viewStart_ = 0;        // sample at the left edge of the grid
    int gridIndex_ = 4;                 // into kGridSteps: 1/4 note (one beat)
    double samplesPerPixel_ = 0.0;      // 0 = fit on the next layout
    bool following_ = false;
    std::map<model::TrackId, std::string> automationShown_;
    AutomationDrag autoDrag_;
    int dropTrack_ = -1;               // file drag hover lane, -1 = none
    std::int64_t dropStart_ = 0;
    bool dropNewTrack_ = false;        // hovering the empty space under the lanes
    juce::ScrollBar scrollBar_ { false };

    // Activator / solo mirror the model (onTrackMuteSolo); arm is UI state
    // (onTrackArm, ADR 0050). All three are painted (ADR 0067).
    std::vector<model::TrackId> armedTracks_;

    std::vector<TrackRow> rows_;
    std::vector<int> rowOfTrack_;            // project index -> row, -1 = folded away
    std::vector<int> numberOfTrack_;         // project index -> number on the activator
    std::set<model::TrackId> folded_;        // view state, like the lane height
    std::vector<model::TrackId> selection_;  // header multi-selection
    model::TrackId selectionAnchor_ = 0;     // SHIFT+click extends from here
    int scrollY_ = 0;                        // pixels the rows are scrolled up
    juce::ScrollBar rowScrollBar_ { true };

    int selectedTrack_ = -1;
    bool masterSelected_ = false;
    bool headersFocused_ = false;
    int pressX_ = 0;              // where a press on a clip body started
    bool pressCopies_ = false;    // CTRL was held at that press
    std::unique_ptr<juce::TextEditor> renameEditor_;
    int renameTrack_ = -1;
    model::MarkerId renameMarker_ = 0;

    // Ruler gestures (ADR 0045).
    enum class RulerDrag { none, marker, loopNew, loopMove, loopStart, loopEnd };
    struct RulerGesture
    {
        RulerDrag mode = RulerDrag::none;
        model::MarkerId marker = 0;
        std::int64_t markerSample = 0;    // preview while dragging a marker
        std::int64_t anchor = 0;          // sample under the mouse at mouse-down
        model::LoopRegion origin;         // loop at mouse-down
        int startX = 0;
        bool moved = false;
    };
    RulerGesture ruler_;
    bool rulerMouseDown (const juce::MouseEvent&);
    void rulerMouseDrag (const juce::MouseEvent&);
    void rulerMouseUp();
    void showMarkerMenu (model::MarkerId, std::int64_t at);
    [[nodiscard]] std::int64_t rulerSampleAt (int x) const;   // grid-snapped, unclamped to clips
    [[nodiscard]] model::LoopRegion currentLoop() const noexcept
    {
        return { loopEnabled_, loopStart_, loopEnd_ };
    }
    void finishRename (bool commit);
    [[nodiscard]] juce::Rectangle<int> headerBounds (int track) const;
    [[nodiscard]] juce::Rectangle<int> trackMeterBounds (int track) const;
    [[nodiscard]] juce::Rectangle<int> masterMeterBounds() const;
    void repaintPlayheadAt (int x);

    /**
        The compact routing block a track header has room for (ADR 0047),
        Ableton-style: OUT under the name, then one send cell per return, two
        per row. Rows that do not fit stay empty, and the instrument line gives
        way to routing when the lane is short. Paint and hit testing both use
        this, so a control is never drawn where it cannot be clicked.
    */
    struct HeaderRouting
    {
        juce::Rectangle<int> title;       // the name bar
        juce::Rectangle<int> fold;        // groups: the fold triangle
        juce::Rectangle<int> activator;   // track number, lit = playing (mute off)
        juce::Rectangle<int> solo;
        juce::Rectangle<int> arm;         // normal tracks only
        juce::Rectangle<int> meter;       // stereo peak meter at the right edge
        juce::Rectangle<int> instrument;
        juce::Rectangle<int> fader;       // level, the row's own volume slider and dB text
        juce::Rectangle<int> output;
        std::array<juce::Rectangle<int>, 4> sends {};
        std::array<model::TrackId, 4> targets {};
        int sendCount = 0;
    };

    [[nodiscard]] HeaderRouting headerRouting (int track) const;

    /// True when (x, y) is the empty strip under the last lane: a drop there
    /// adds a track rather than landing on one.
    void newTrackDropZone (int x, int y, bool& inZone) const;

    struct SendDrag
    {
        int track = -1;
        model::TrackId target = 0;
        double gain = 0.0;
    };

    SendDrag sendDrag_;

    /// A vertical drag in a track header reorders the rows (ADR 0069). Nothing
    /// happens until the pointer has clearly left the click, so selecting a
    /// track, renaming it and the routing controls all keep working.
    struct HeaderDrag
    {
        int track = -1;
        int startY = 0;
        bool active = false;
        int target = 0;      // insertion index into Project::tracks()
        int lineY = 0;       // where the insertion line is drawn
    };

    [[nodiscard]] bool updateHeaderDrag (int y);
    HeaderDrag headerDrag_;

    int laneHeightOverride_ = 0;   // 0 = fit the grid
    bool laneHeightDrag_ = false;
    int laneHeightDragStartY_ = 0;
    int laneHeightDragStartHeight_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArrangementView)
};

} // namespace phree::m3
