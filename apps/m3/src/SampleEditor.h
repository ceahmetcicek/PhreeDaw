#pragma once

#include <phree/model/Clip.h>

#include "M3Theme.h"
#include "PitchCorrection.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <vector>

namespace phree::m3
{

/**
    Sample editor for an audio clip (ADR 0046), in the detail strip's CLIP tab
    where the piano roll sits for a pattern.

    It shows the clip's *rendered* content — the warped buffer when warp is on
    — and edits in content samples: drag selects a range, TRIM makes that range
    the clip's placement slice, LOOP makes it the loop region, WARP toggles the
    tempo warp, ORIGINAL BPM says at what tempo the file was recorded and
    STRETCH scales that ratio by hand (ADR 0094). MARK turns waveform clicks
    into source->content anchors; an anchor drags along the content axis and
    right click removes it.

    It is a view. Every edit goes out through a callback and MainComponent
    applies a command; nothing here writes to the project. The only state kept
    is the selection, the slice markers and the view window.

    Slicing (ADR 0084): SLICE mode turns waveform clicks into markers, DETECT
    asks MainComponent for the transients of the decoded buffer, and SPLIT
    sends the markers out to be applied as clip splits. TO MIDI sends the same
    markers out to become notes on a new track (ADR 0088); the audio clip is
    left untouched. The markers are view state and never reach the project
    file.

    DENOISE and DECLICK are offline repairs (ADR 0099): a selected noise-only
    range becomes the denoise print, and declick rebuilds short spikes in the
    selection or the whole clip. PITCH (ADR 0102) measures the selection (or
    the whole clip) frame by frame and snaps each steady note to the nearest
    semitone. All three leave the editor with a new file behind the same clip
    id, through MainComponent's one undo step.
*/
class SampleEditor final : public juce::Component
{
public:
    struct State
    {
        model::ClipId clipId = 0;
        bool valid = false;
        juce::String name;
        std::int64_t contentLength = 0;   // rendered samples; 0 = not decoded
        std::vector<float> peaks;         // left/mono channel
        std::vector<float> rightPeaks;    // empty for a mono source
        std::int64_t offset = 0;          // placement slice, content samples
        std::int64_t length = 0;
        std::int64_t loopStart = 0;
        std::int64_t loopEnd = 0;
        bool loopEnabled = false;
        model::ClipWarp warp;
        double projectTempo = 120.0;
        double sampleRate = 48000.0;
        juce::Colour colour = juce::Colour (0xff8a8f98);
    };

    SampleEditor();

    void setState (State state);
    void refreshThemeColours();

    /// Content samples selected by the last drag; start == end means none.
    [[nodiscard]] std::int64_t selectionStart() const noexcept { return selectionStart_; }
    [[nodiscard]] std::int64_t selectionEnd() const noexcept { return selectionEnd_; }

    /// Slice markers, in content samples (ADR 0084). View state only: they
    /// belong to the clip the editor last showed, live inside its placement,
    /// and are dropped when the clip changes or its rendered content length
    /// does (warp).
    [[nodiscard]] const std::vector<std::int64_t>& sliceMarkers() const noexcept
    {
        return markers_;
    }
    void setSliceMarkers (std::vector<std::int64_t> markers);
    void clearSliceMarkers() { setSliceMarkers ({}); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /// The selection became the clip's placement slice.
    std::function<void (std::int64_t from, std::int64_t to)> onTrim;
    /// The selection became the clip's loop region (and turned the loop on).
    std::function<void (std::int64_t from, std::int64_t to)> onLoop;
    /// The WARP button or the original-BPM box changed the setting.
    std::function<void (model::ClipWarp)> onWarp;
    /// DETECT was pressed: return the onsets to show as markers. MainComponent
    /// owns the decoded buffer, so the editor cannot detect by itself.
    std::function<std::vector<std::int64_t> (float sensitivity)> onDetect;
    /// ANCHORS was pressed: turn the detected onsets into grid-snapped warp
    /// anchors (ADR 0095). MainComponent owns the tempo, the grid and the
    /// render, so the editor only forwards the sensitivity.
    std::function<void (float sensitivity)> onWarpAnchors;
    /// SLICE was pressed with the markers to split the clip at.
    std::function<void (const std::vector<std::int64_t>& markers)> onSlice;
    /// TO MIDI was pressed: the markers become notes on a new MIDI track
    /// (ADR 0088). The audio clip itself is not changed.
    std::function<void (const std::vector<std::int64_t>& markers)> onToMidi;
    /// DENOISE was pressed: `from .. to` is the selected noise-only range that
    /// becomes the noise print (ADR 0099).
    std::function<void (std::int64_t from, std::int64_t to)> onDenoise;
    /// DECLICK was pressed: repair the selection, or the whole clip when the
    /// selection is empty (ADR 0099).
    std::function<void (std::int64_t from, std::int64_t to)> onDeclick;
    /// PITCH was pressed: snap the selection, or the whole clip when the
    /// selection is empty, to the chosen scale (ADR 0102). `strength` is 0..1.
    std::function<void (std::int64_t from, std::int64_t to, PitchScale, int root, float strength)> onPitch;

private:
    void refreshControls();
    void updateRatioLabel();
    void commitBpm();
    void commitStretch();
    void commitWarpMarkers();
    [[nodiscard]] double baseRatio() const noexcept;
    [[nodiscard]] int warpMarkerAt (float x) const;
    void clampView();
    void toggleMarkerAt (std::int64_t sample);
    [[nodiscard]] std::int64_t selectionFrom() const noexcept
    {
        return std::min (selectionStart_, selectionEnd_);
    }
    [[nodiscard]] std::int64_t selectionTo() const noexcept
    {
        return std::max (selectionStart_, selectionEnd_);
    }
    [[nodiscard]] std::int64_t sampleAt (float x) const;
    [[nodiscard]] float xOf (std::int64_t sample) const;

    State state_;
    /// The warp as last received from the project, so an anchor drag only
    /// commits when it actually changed something.
    model::ClipWarp committedWarp_;
    std::int64_t selectionStart_ = 0;
    std::int64_t selectionEnd_ = 0;
    std::vector<std::int64_t> markers_;

    // Visible content window: [viewStart_, viewStart_ + viewLength_).
    std::int64_t viewStart_ = 0;
    std::int64_t viewLength_ = 1;

    bool sliceMode_ = false;
    bool draggingSelection_ = false;
    bool bpmDragging_ = false;
    bool stretchDragging_ = false;

    // Warp anchors (ADR 0094): MARK turns waveform clicks into source->content
    // pins; dragging a marker moves its content side, right click removes it.
    bool markMode_ = false;
    bool draggingWarpMarker_ = false;
    int draggedWarpMarker_ = -1;

    juce::TextButton trim_ { TRANS ("Trim") };
    juce::TextButton loop_ { TRANS ("Loop") };
    juce::TextButton warp_ { TRANS ("Warp") };
    juce::TextButton mark_ { TRANS ("Mark") };
    juce::Label bpmLabel_;
    juce::Slider bpm_;
    juce::Label stretchLabel_;
    juce::Slider stretch_;
    juce::Label ratioLabel_;

    juce::TextButton sliceModeButton_ { TRANS ("Slice") };
    juce::TextButton detect_ { TRANS ("Detect") };
    juce::TextButton anchors_ { TRANS ("Anchors") };
    juce::TextButton slice_ { TRANS ("Split") };
    juce::TextButton toMidi_ { TRANS ("To MIDI") };
    juce::TextButton denoise_ { TRANS ("Denoise") };
    juce::TextButton declick_ { TRANS ("Declick") };
    juce::TextButton pitch_ { TRANS ("Pitch") };
    juce::Label strengthLabel_;
    juce::Slider strength_;
    juce::Label cleanLabel_;
    juce::Label sensitivityLabel_;
    juce::Slider sensitivity_;
    juce::Label markerLabel_;

    juce::Rectangle<int> waveformArea_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleEditor)
};

} // namespace phree::m3
