#pragma once

#include <phree/model/Pattern.h>

#include "StepGridComponent.h"
#include "GenerateEdit.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace phree::m3
{

/**
    Note editor for one pattern (ADR 0024), shown under the arrangement when a
    clip is double-clicked.

    This is a view over a *copy* of a model::Pattern. Each finished gesture
    (mouse-up, delete key, length change) hands the edited copy to
    onPatternEdited; the owner applies it through model::SetPattern, rebuilds
    the engines and calls setPattern() again with the model's version. The
    editor never writes to the project.

    Gestures:
      - click empty grid: add a note (snapped down to the grid, last used
        length); keep dragging to place it,
      - drag a note body: move in time and pitch (snapped),
      - drag a note's right edge: change its length,
      - right-click a note, or select notes and press DELETE: remove them,
      - SHIFT+click: add/remove a note from the selection; SHIFT+drag on
        empty grid: box select; CTRL+A: select all; dragging a selected note
        moves / resizes the whole selection,
      - CTRL+C / CTRL+X / CTRL+V: note clipboard (paste at the playhead, else
        after the copied block); CTRL+D: duplicate the selection right after
        itself (ADR 0039). The pattern grows by whole bars to fit,
      - velocity lane (bottom): drag a stem up/down; with a selection every
        selected note moves by the same amount (ADR 0040),
      - Q button: quantize the selection (all notes if none) to the grid at
        100 / 75 / 50 / 25 %; CTRL+U repeats the last strength,
      - STEPS: piano roll'un altında 4x16 adım ızgarasını açar/kapatır
        (ADR 0089). Izgara açıkken sol tık nota ekler/siler, sağ tık hızı
        döndürür; her tıklama tek SetPattern'dir,
      - TOOLS: transpose, humanize, chords, arpeggio, legato, join and split
        at the grid on the selection (all notes if none); UP / DOWN move the
        selection a semitone, with SHIFT an octave (ADR 0061, 0093);
        Generate... opens the MIDI generators (ADR 0087),
      - mouse wheel: scroll pitch,
      - header: grid size, pattern length in bars, close.
*/
class PianoRoll final : public juce::Component
{
public:
    PianoRoll();
    ~PianoRoll() override;

    /// Shows `pattern`. `sharedBy` is how many clips use it (edits affect all
    /// of them, so the header says so). Keeps scroll and grid when the same
    /// pattern is shown again after an edit.
    void setPattern (const model::Pattern& pattern, const juce::String& title,
                     juce::Colour colour, int sharedBy, double beatsPerBar);

    /// A drum rack plays notes 36-51: steps name its pads, the view opens there.
    void setDrumMode (bool drums);

    void clearPattern();

    [[nodiscard]] bool hasNoteSelection() const noexcept { return ! selection_.empty(); }

    /// MIDI tools for the selection; the owner places them beside the roll.
    [[nodiscard]] juce::Component& tools() noexcept { return tools_; }

    void setTempo (double bpm) noexcept { bpm_ = bpm > 0.0 ? bpm : 120.0; }

    /// Whether this clip's notes repeat across it.
    void setLoopOn (bool on);
    std::function<void()> onLoopToggled;
    [[nodiscard]] bool hasPattern() const noexcept { return hasPattern_; }
    [[nodiscard]] model::PatternId patternId() const noexcept
    {
        return hasPattern_ ? pattern_.id : 0;
    }

    /// Playhead inside the pattern cycle in beats, or nullopt to hide it.
    void setPlayheadBeat (std::optional<double> beat);

    std::function<void (model::Pattern)> onPatternEdited;
    std::function<void()> onClose;
    /// TOOLS -> Generate...; the owner shows the generator panel (ADR 0087).
    std::function<void()> onGenerate;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    bool drumMode_ = false;
    enum class DragMode
    {
        none,
        move,
        resize,
        marquee,
        velocity,
        zoom          // a drag in the ruler: down zooms in, sideways scrolls
    };

    [[nodiscard]] juce::Rectangle<int> gridArea() const;
    [[nodiscard]] juce::Rectangle<int> rulerArea() const;

    // Horizontal view: the beats shown, from viewStart_ (0 = the whole
    // pattern). Zoom keeps the beat under `anchorX` where it is.
    [[nodiscard]] double shownBeats() const noexcept;
    void zoomBeats (double factor, int anchorX);
    void scrollBeats (double beats);
    void setRowHeight (int height);
    double viewStart_ = 0.0, viewBeats_ = 0.0;
    float wheelRows_ = 0.0f;                 // fractional rows the wheel has moved
    juce::Point<int> zoomFrom_;
    double zoomFromBeats_ = 0.0, zoomFromStart_ = 0.0;
    [[nodiscard]] juce::Rectangle<int> keyboardArea() const;
    [[nodiscard]] juce::Rectangle<int> velocityArea() const;
    [[nodiscard]] float velocityAtY (int y) const;
    void quantize();
    void paintVelocityLane (juce::Graphics&);
    [[nodiscard]] int visibleRows() const;
    [[nodiscard]] double beatAtX (int x) const;
    [[nodiscard]] float xForBeat (double beat) const;
    [[nodiscard]] int pitchAtY (int y) const;
    [[nodiscard]] float yForPitch (int pitch) const;
    [[nodiscard]] juce::Rectangle<float> noteBounds (const model::Note&) const;
    [[nodiscard]] bool nearRightEdge (const model::Note&, int x) const;

    void scrollTo (int topPitch);
    void centreOnNotes();
    void commit();
    /// Adım ızgarasını gösterir/gizler; pattern yoksa her zaman gizlidir.
    void setStepGridVisible (bool visible);
    [[nodiscard]] bool isSelected (std::size_t index) const noexcept;
    void deleteSelection();
    void copySelection (bool cut);
    void pasteNotes (std::optional<double> at = std::nullopt);
    void duplicateSelection();
    static std::vector<model::Note>& clipboard();
    void changeLength (int barDelta);
    void refreshHeader();

    model::Pattern pattern_;
    bool hasPattern_ = false;
    juce::String title_;
    juce::Colour colour_;
    int sharedBy_ = 1;
    double beatsPerBar_ = 4.0;

    double grid_ = 0.25;          // beats; 1/16 note
    double lastLength_ = 0.25;    // length of the next new note
    int topPitch_ = 84;           // pitch of the top visible row
    std::vector<std::size_t> selection_;   // indices into pattern_.notes
    std::size_t anchor_ = 0;               // the note under the mouse in a drag
    std::vector<std::pair<std::size_t, model::Note>> groupOrigin_;
    juce::Line<int> marquee_;
    double clipboardSpan_ = 0.0;
    double pasteBeat_ = 0.0;
    bool needsCentre_ = false;

    DragMode drag_ = DragMode::none;
    model::Note dragOrigin_ {};
    double dragStartBeat_ = 0.0;
    int dragStartPitch_ = 0;
    bool changed_ = false;

    std::optional<double> playhead_;

    juce::Label header_;
    juce::ComboBox gridBox_;
    juce::TextButton lengthDown_ { "-" };
    juce::TextButton quantizeButton_ { "Q" };
    juce::TextButton stepsButton_ { TRANS ("STEPS") };
    StepGridComponent stepGrid_;
    bool stepGridVisible_ = false;
    unsigned humanizeSeed_ = 1;
    int scaleRoot_ = 0;                              // Key menüsü; yalnız UI (ADR 0090)
    MelodyScale scale_ = MelodyScale::major;         // Scale Snap; yalnız UI
    /// A plain component that lays its buttons out through the roll.
    struct ToolsPanel final : juce::Component
    {
        std::function<void()> onLayout;
        void resized() override { if (onLayout) onLayout(); }
    };

    void buildTools();
    void layoutTools();
    juce::TextButton& addTool (const juce::String& text, const juce::String& tooltip,
                               std::function<void()> onClick);

    ToolsPanel tools_;
    std::vector<std::unique_ptr<juce::TextButton>> toolButtons_;
    juce::Label humanizeTimeLabel_, humanizeVelocityLabel_;
    juce::Slider humanizeTime_, humanizeVelocity_;
    juce::TextButton* humanizeApply_ = nullptr;
    double bpm_ = 120.0;
    juce::TextButton loopButton_ { TRANS ("LOOP") };
    std::vector<std::size_t> marqueeBase_;   // SHIFT keeps what was selected before the box

    // The beats the last box covered, grid-snapped, and the notes it picked:
    // CTRL+D copies those notes one box width later (Ableton's range
    // duplicate), as long as the selection is still the one the box made.
    double boxStart_ = 0.0, boxEnd_ = 0.0;
    std::vector<std::size_t> boxSelection_;
    /// Applies a MIDI tool (ADR 0061) as one edit; `keepSelection` false
    /// when the tool replaces notes (arpeggio).
    void applyTool (model::Pattern edited, bool keepSelection);
    std::vector<std::pair<std::size_t, float>> velocityOrigin_;
    float velocityStart_ = 0.0f;
    double quantizeStrength_ = 1.0;   // last strength chosen on the Q button
    juce::TextButton lengthUp_ { "+" };
    juce::TextButton closeButton_ { TRANS ("CLOSE") };

    static constexpr int headerHeight = 30;
    static constexpr int keyboardWidth = 46;
    static constexpr int rulerHeight = 14;   // bar numbers; drag it to zoom (Ableton)
    static constexpr int minRowHeight = 6, maxRowHeight = 28;
    int rowHeight = 12;                       // ALT + wheel zooms the rows
    static constexpr int velocityHeight = 56;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRoll)
};

} // namespace phree::m3
