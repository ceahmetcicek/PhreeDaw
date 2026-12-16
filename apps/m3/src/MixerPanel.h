#pragma once

#include <phree/model/Project.h>

#include "M3Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace phree::m3
{

/**
    The mixer (ADR 0047): one strip per track - normal tracks, then groups,
    then returns - and the master on the right.

    A view, not a model: `setState` hands it plain values, every gesture calls
    a callback, and the owner applies a model command. While a fader, pan or
    send is being dragged the panel reports `commit == false`, so the owner can
    move the engine's atomic gain nodes without rebuilding; the release reports
    `commit == true` and the owner writes the model.

    Strip geometry is computed once per index and shared by paint and hit
    testing, so a control can never be painted somewhere it cannot be clicked.

    More strips than fit scroll sideways under a master that stays pinned on
    the right (ADR 0067): the wheel or a horizontal swipe moves them.
*/
class MixerPanel final : public juce::Component
{
public:
    struct SendRow
    {
        model::TrackId target = 0;
        juce::String name;
        double gain = 0.0;      // linear; 0 = no send
    };

    struct Strip
    {
        model::TrackId id = 0;
        juce::String name;
        bool group = false;
        bool returnTrack = false;
        bool mute = false;
        bool solo = false;
        bool audible = true;
        bool volumeAutomated = false;
        bool panAutomated = false;
        bool eqOn = false;      // fixed channel strip (ADR 0082)
        bool compOn = false;
        double gainDb = 0.0;
        double pan = 0.0;
        model::TrackId output = 0;
        juce::String outputName;   // "Master" or the group's name
        std::vector<SendRow> sends;
        juce::Colour colour;
    };

    struct State
    {
        std::vector<Strip> strips;   // normal, then groups, then returns
        float masterLevel = 0.0f;
        double masterGainDb = 0.0;   // the master fader (ADR 0069)
        juce::String masterName { "Master" };
    };

    MixerPanel();

    void setState (State state);
    void setSelectedTrack (model::TrackId);
    void setMasterLevel (float level);

    /// A track's post-fader peak and peak-hold, 0..1 (the header meters' values).
    void setStripMeter (model::TrackId, float left, float right, float holdLeft, float holdRight);
    void setAddEnabled (bool track, bool group, bool ret);

    /// Strip width the user dragged in (0 = the width that fits the panel).
    /// Clamped to what still leaves the master on screen.
    void setStripWidth (int pixels);
    [[nodiscard]] int preferredStripWidth() const noexcept { return widthOverride_; }

    std::function<void (model::TrackId)> onSelect;
    std::function<void (model::TrackId)> onMenu;
    std::function<void (model::TrackId, double db, bool commit)> onGain;
    std::function<void (model::TrackId, double pan, bool commit)> onPan;
    std::function<void (model::TrackId, model::TrackId target, double gain, bool commit)> onSend;
    /// The master fader was dragged (ADR 0069). `commit` is false while the
    /// mouse is down, so the owner can move the engine's master gain live and
    /// write the model on release.
    std::function<void (double db, bool commit)> onMasterGain;
    /// A strip was dragged sideways (ADR 0069): the track should end up at
    /// `targetIndex`, a position in Project::tracks() (strip order is track
    /// order). The owner applies MoveTrack and rebuilds the engines.
    std::function<void (model::TrackId, int targetIndex)> onMoveTrack;
    std::function<void (model::TrackId, bool)> onMute;
    std::function<void (model::TrackId, bool)> onSolo;
    /// A strip device pill was clicked (ADR 0082): turn EQ or dynamics on/off.
    std::function<void (model::TrackId, model::StripSlot, bool)> onStripToggle;
    /// A strip device pill was right-clicked: open its device editor.
    std::function<void (model::TrackId, model::StripSlot)> onStripEdit;
    /// The OUT selector was clicked. The owner shows the shared output menu
    /// (groups, "New group...") and applies the chosen route.
    std::function<void (model::TrackId)> onOutputMenu;
    std::function<void (model::TrackId, const juce::String&)> onRename;
    std::function<void()> onAddTrack;
    std::function<void()> onAddGroup;
    std::function<void()> onAddReturn;
    /// A strip-width drag finished; `pixels` is the value to remember.
    std::function<void (int)> onStripWidthChanged;

    /// Opens the inline name editor over a strip (menu item / double-click).
    void beginTrackRename (model::TrackId);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class Part { none, body, name, output, eq, dyn, send, pan, fader, mute, solo, master, masterFader, divider };

    struct Hit
    {
        Part part = Part::none;
        int strip = -1;
        int send = -1;
    };

    struct Geometry
    {
        juce::Rectangle<int> strip, name, output, eq, dyn, pan, fader, meter, db, mute, solo;
        std::vector<juce::Rectangle<int>> sends;
        juce::Rectangle<int> master, masterMeter, masterFader;
    };

    [[nodiscard]] int stripWidth() const;
    [[nodiscard]] Geometry geometryFor (int index) const;
    [[nodiscard]] Geometry masterGeometry() const;
    [[nodiscard]] Hit hitTest (juce::Point<int>) const;
    [[nodiscard]] int indexOf (model::TrackId) const;
    [[nodiscard]] int stripsRight() const;    // strips are clipped here (master's left)
    [[nodiscard]] int maxScrollX() const;
    void setScrollX (int pixels);

    void drawStrip (juce::Graphics&, int index, const Geometry&) const;
    void drawStripMeter (juce::Graphics&, int index, const Geometry&) const;
    void drawMaster (juce::Graphics&, const Geometry&) const;
    void drawMasterMeter (juce::Graphics&, const Geometry&) const;

    [[nodiscard]] static double dbForY (juce::Rectangle<int> fader, int y);
    [[nodiscard]] static int yForDb (juce::Rectangle<int> fader, double db);
    [[nodiscard]] static double panForX (const Geometry&, int x);
    [[nodiscard]] static juce::String gainLabel (double db);

    void finishRename (bool commit);

    /// A sideways drag on a strip's name reorders the strips (ADR 0069).
    /// Nothing happens until the pointer clearly leaves the press, so
    /// selecting a track and renaming it still work.
    struct StripDrag
    {
        model::TrackId id = 0;
        int index = -1;
        int startX = 0;
        bool active = false;
        int insertion = 0;   // gap index: 0 = before the first strip
    };

    [[nodiscard]] bool updateStripDrag (float x);
    StripDrag stripDrag_;

    // The master fader's value while it is being dragged: the model is only
    // written on release, so the handle would snap back without this.
    double masterDragDb_ = 0.0;
    bool masterDragging_ = false;

    State state_;

    struct StripMeter
    {
        float left = 0.0f;
        float right = 0.0f;
        float holdLeft = 0.0f;
        float holdRight = 0.0f;
    };

    std::vector<StripMeter> stripMeters_;   // indexed like state_.strips
    model::TrackId selected_ = 0;
    Hit drag_;
    double dragDb_ = 0.0;
    double dragPan_ = 0.0;
    double dragSend_ = 0.0;

    // Strip-width drag: every strip shares one width, so the gap after any
    // strip resizes them all.
    int widthOverride_ = 0;
    int scrollX_ = 0;   // pixels the strips are scrolled left
    int widthDragStart_ = 0;
    int widthDragStartX_ = 0;

    std::unique_ptr<juce::TextEditor> renameEditor_;
    model::TrackId renameTarget_ = 0;

    juce::TextButton addTrack_ { TRANS ("+ Track") };
    juce::TextButton addGroup_ { TRANS ("+ Group") };
    juce::TextButton addReturn_ { TRANS ("+ Return") };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerPanel)
};

} // namespace phree::m3
