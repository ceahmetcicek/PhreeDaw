#pragma once

#include <phree/model/Project.h>

#include "DeviceCard.h"
#include "DrumPadGrid.h"
#include "M3Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <vector>

namespace phree::m3
{

/**
    The bottom detail strip: the selected track's device chain and the selected
    clip, one tab each (the Ableton habit of putting the two things you look at
    while editing under the timeline).

    It is a view, not a model. MainComponent formats the strings from the
    project and passes them in with `setState`; every button reports back
    through a callback and the owner applies a command. The panel never writes
    to the project and never keeps a clip of its own (AGENTS.md rule 5).
*/
class DetailPanel final : public juce::Component,
                          public juce::DragAndDropTarget,
                          public juce::FileDragAndDropTarget
{
public:
    enum class Tab { device, clip };

    /// One insert in the chain, already resolved to a display name.
    struct InsertRow
    {
        juce::String name;
        juce::String tooltip;  // extra detail, e.g. the CONVOLVE IR path
        model::InsertId id = 0;
        bool bypass = false;
        bool plugin = false;   // a plugin insert can open its editor
        std::string key;       // identity for rebuilding the cards

        /// Built-in (Phly) device: its parameters and current values
        /// (ADR 0043). Null for a plugin effect.
        const phly::core::ModuleType* phlyType = nullptr;
        std::vector<float> values;
    };

    /// One note of the clip preview, already mapped into 0..1 of the preview
    /// box. The panel does no model arithmetic (see the class comment); the
    /// owner maps beats and pitches, so the two cannot disagree.
    struct PreviewNote
    {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    /// One entry of the track's live MIDI effect chain, already resolved to a
    /// card description. The rows are in signal order and the arpeggiator is
    /// one of them (`arp`), so a card and its slot are the same index.
    struct MidiFxRow
    {
        const phly::core::ModuleType* type = nullptr;
        std::vector<float> values;
        bool bypass = false;
        bool arp = false;   // the arpeggiator's row: its knobs come from State::midiEffect*
        std::string key;    // kind and bypass: identity for rebuilding
    };

    /// Everything the panel needs for one repaint. Plain strings: the panel
    /// does no model arithmetic, so it cannot disagree with the project.
    struct State
    {
        Tab tab = Tab::device;

        juce::String trackName;
        juce::String instrumentName;
        bool instrumentPlugin = false;

        /// The track is frozen (ADR 0125): its devices are shown but read-only.
        bool frozen = false;
        std::vector<InsertRow> inserts;

        /// The track's sampler (ADR 0055): shown as the first card when set.
        const phly::core::ModuleType* samplerType = nullptr;
        juce::String samplerName;
        std::vector<float> samplerValues, samplerPeaks;
        /// The track's MIDI effect (ADR 0106): first card, ahead of the instrument.
        const phly::core::ModuleType* midiEffectType = nullptr;
        std::vector<float> midiEffectValues;
        bool midiEffectBypass = false;

        std::vector<MidiFxRow> midiFx;

        /// Drum rack pads (ADR 0105): one name per pad, empty name = no sample.
        std::vector<juce::String> drumPads;
        int drumSelected = 0;
        std::vector<juce::String> effectNames;   // devices first, then VST3 effects
        int deviceCount = 0;                     // how many of effectNames are built-in

        bool clipValid = false;
        juce::String clipName, clipKind, clipTrack, clipRange, clipLoop, clipExtra;
        bool clipMidi = false;
        bool clipLoopEnabled = false;

        /// Take comping (ADR 0077): one chip per take, the active take first
        /// (row 0 is the clip itself, so the list is never empty and it is the
        /// one marked as playing). The row appears only when there is
        /// something to switch to, i.e. more than one take.
        /// Chips are labelled by content, not by position: a switch swaps a
        /// take into the clip, so "T2" would name a different performance
        /// after every click. `takeHints` carries each chip's tooltip; the
        /// owner formats all three, because the panel does no model arithmetic.
        std::vector<juce::String> takeNames, takeHints;
        juce::String takeSummary;

        // Content preview: notes for a pattern/MIDI clip, peaks for audio.
        // Both are normalised to the preview box, so resizing needs no model.
        bool previewAvailable = false;
        bool previewAudio = false;
        std::vector<PreviewNote> previewNotes;
        std::vector<float> previewPeaks;
        juce::Colour previewColour = juce::Colour (0xff8a8f98);
        float previewLoopStart = -1.0f;   // 0..1, < 0 when the loop is off
        float previewLoopEnd = -1.0f;

        /// The clip editor (piano roll) shows this clip: the clip tab gives
        /// it the space right of a narrow property column (ADR 0042).
        bool editorShown = false;

        /// The sample editor shows this audio clip (ADR 0046): same layout as
        /// the piano roll, different editor.
        bool audioEditorShown = false;
    };

    DetailPanel();
    ~DetailPanel() override;

    void setState (State state);

    /// Pushes one insert's live values into its card without rebuilding the
    /// panel. Called on every mouse move of a drag, so the curve follows the
    /// knob before the model text is written at the end of the gesture.
    void setInsertValues (int index, const std::vector<float>& values);

    /// The note editor that lives in the clip tab, like Ableton's Clip View.
    /// Owned by the caller; the panel only parents, shows and lays it out.
    void setClipEditor (juce::Component* editor);
    void setClipTools (juce::Component*);

    /// The audio sample editor for the same slot (ADR 0046). A clip is either
    /// a pattern (piano roll) or audio (sample editor), never both.
    void setAudioEditor (juce::Component* editor);
    [[nodiscard]] Tab currentTab() const noexcept { return state_.tab; }
    void setTab (Tab tab);
    [[nodiscard]] Tab tab() const noexcept { return state_.tab; }

    /// Re-applies the colours the child buttons captured at construction.
    void refreshThemeColours();

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    /// A sample file dropped at `position` (panel coordinates): the pad / zone
    /// under it, else the next free zone or the sampler.
    void dropSampleFile (const juce::File& file, juce::Point<int> position);

    // juce::DragAndDropTarget (browser files). The whole strip is the target,
    // so a sample can be dropped on the device cards or on the clip tab.
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

    // juce::FileDragAndDropTarget: files from Explorer, handled like a browser
    // file (a pad / zone under the mouse, else the sampler).
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    /// True for the extensions the audio import paths accept as one-shots.
    [[nodiscard]] static bool isSampleFile (const juce::File&);

    std::function<void()> onOpenInstrument;
    std::function<void (int)> onAddEffect;        // index into State::effectNames
    std::function<void (int)> onOpenInsertEditor;
    std::function<void (model::InsertId)> onLoadInsertIr, onClearInsertIr;
    std::function<void (int)> onToggleBypass;
    std::function<void (int)> onMoveInsertUp;
    std::function<void (int)> onMoveInsertDown;
    std::function<void (int)> onRemoveInsert;
    /// A device knob moved (gestureEnd false while dragging, true at the end).
    std::function<void (int insert, int param, float value, bool gestureEnd)> onInsertParam;
    /// Right-click on an insert card's knob (ADR 0124): show its lane.
    std::function<void (int insert, int param)> onInsertAutomate;
    /// A stock effect's Preset button was clicked (index into State::inserts).
    std::function<void (int insert)> onInsertPresetMenu;
    /// The < > arrows on the Sampler card (-1 / +1).
    std::function<void (int direction)> onInstrumentBankStep;
    std::function<void (int insert)> onInsertRandom;

    /// A device card is selected (clicked): DELETE goes to it.
    [[nodiscard]] bool hasDeviceSelection() const noexcept { return selectedCard_ != nullptr; }
    /// Removes the selected device through its own remove button (one undo
    /// step); a device that cannot be removed (the instrument) stays.
    void deleteSelectedDevice();
    void clearDeviceSelection();
    std::function<void (int param, float value, bool gestureEnd)> onSamplerParam;

    /// PhlySynth card title buttons (ADR 0070).
    std::function<void()> onInstrumentPresets, onInstrumentRandom;

    /// The Sampler card's Preset chip was clicked: its factory bank
    /// (InstrumentPresets.h).
    std::function<void()> onInstrumentPresetMenu;
    std::function<void (int direction)> onInstrumentPresetStep;

private:
    void showAddEffectMenu (juce::Component& target);
    void initRest();

public:

    std::function<void()> onOpenClip;
    std::function<void()> onToggleClipLoop;
    std::function<void()> onDuplicateClip;
    std::function<void()> onDeleteClip;

    /// A take chip was clicked: `row` indexes State::takeNames (0 = the clip's
    /// own, already active take). The owner applies SwitchClipTake.
    std::function<void (int row)> onSelectTake;

    /// An audio file was dropped on the strip (ADR 0080): the owner loads it
    /// into the selected track's sampler, so the track can be written with
    /// MIDI. Only the extensions the import paths accept are taken; a .mid or
    /// a .vst3 dropped here is not a sample and stays unhandled.
    std::function<void (const juce::File&)> onSampleDropped;
    std::function<void (int param, float value, bool gestureEnd)> onMidiEffectParam;
    std::function<void()> onMidiEffectBypass, onMidiEffectRemove;

    /// A device in the MIDI effect chain (slot indexes the devices, so the
    /// arpeggiator's row never shifts a device's index).
    std::function<void (int slot, int param, float value, bool gestureEnd)> onMidiFxParam;
    std::function<void (int slot)> onMidiFxBypass, onMidiFxRemove;

    /// A chain card was moved: `chainPosition` indexes State::midiFx (the
    /// arpeggiator's row included) and `delta` is -1 / +1.
    std::function<void (int chainPosition, int delta)> onMidiFxMove;

    /// A chain card's Preset chip was clicked: `slot` indexes the devices (the
    /// arpeggiator has no bank and no chip).
    std::function<void (int slot)> onMidiFxPresetMenu;

    /// The step sequencer's Random chip: the owner draws a new pattern as one
    /// undo step.
    std::function<void (int slot)> onMidiFxRandom;

    /// The sequencer card's < > arrows (-1 / +1): step its factory presets.
    std::function<void (int slot, int direction)> onMidiFxPresetStep;

    /// An instrument or effect from the browser was dropped on the strip.
    std::function<void (const juce::String& description)> onBrowserItemDropped;

    std::function<void (int pad, const juce::File&)> onDrumPadDropped;
    std::function<void (int pad)> onDrumPadClicked;
    std::function<void (int pad)> onDrumPadCleared;
    /// An empty pad / zone was clicked, or "Choose sample..." picked: the
    /// owner asks for a file and places it there.
    std::function<void (int pad)> onDrumPadChoose;
    std::function<void()> onDrumKitMenu;

    /// DEVICE / CLIP switched (the owner resizes: Clip View is taller).
    std::function<void()> onTabChanged;

    /// Collapses the strip; the header then offers a DETAIL reveal button.
    std::function<void()> onHide;

private:
    void layoutTabs (juce::Rectangle<int>);
    void layoutDevice (juce::Rectangle<int>);
    void layoutClip (juce::Rectangle<int>);
    void layoutTakes (juce::Rectangle<int>);
    void rebuildTakeButtons();
    void updateVisibility();
    void paintClipPreview (juce::Graphics&);

    State state_;
    juce::Component* editor_ = nullptr;
    juce::Component* clipTools_ = nullptr;   // under the clip's properties, with the piano roll
    juce::Component* audioEditor_ = nullptr;

    /// A sample is being dragged over the strip: paintOverChildren outlines
    /// the whole panel and names what would land where.
    bool dropActive_ = false;
    bool synthArpPage_ = false;   // PhlySynth card page, kept across rebuilds
    juce::String dropFileName_;

    juce::TextButton deviceTab_ { TRANS ("Device") };
    juce::TextButton clipTab_ { TRANS ("Clip") };
    juce::TextButton hideButton_ { TRANS ("Hide") };

    /// Filled in layoutClip: the content preview sits under the clip buttons.
    juce::Rectangle<int> previewArea_;

    /// Painted in the tab strip: what the device tab is showing.
    juce::Label trackLabel_;

    juce::Label instrumentTitle_, instrumentName_, insertsTitle_;
    juce::TextButton editInstrument_ { TRANS ("Edit") };
    juce::TextButton addEffect_ { TRANS ("Add effect") };

    /// Device chain, left to right in a horizontal scroller (Ableton style).
    void rebuildCards();
    juce::Viewport deviceView_;
    juce::Component deviceStrip_;
    std::vector<std::unique_ptr<DeviceCard>> cards_;
    /// Owned by midiFxCards_, which holds the chain in signal order (the
    /// arpeggiator included); this is just the row that needs the arp values.
    DeviceCard* midiEffectCard_ = nullptr;
    std::vector<std::unique_ptr<DeviceCard>> midiFxCards_;
    std::unique_ptr<DeviceCard> samplerCard_;
    DeviceCard* selectedCard_ = nullptr;   // one of the cards above, or none
    void selectCard (DeviceCard* card);
    DrumPadGrid drumGrid_;
    juce::String cardsSignature_;

    juce::Label clipName_, clipKind_, clipTrack_, clipRange_, clipLoop_, clipExtra_;
    juce::Label emptyHint_;

    /// TAKES row (ADR 0077): chips laid out across the strip under the clip
    /// properties. Rebuilt only when the take list changes shape, so a click
    /// does not destroy the button under the mouse.
    juce::Label takesTitle_;
    std::vector<std::unique_ptr<juce::TextButton>> takeButtons_;
    juce::String takesSignature_;
    juce::TextButton openClip_ { TRANS ("Open") };
    juce::TextButton loopClip_ { TRANS ("Loop") };
    juce::TextButton duplicateClip_ { TRANS ("Duplicate") };
    juce::TextButton deleteClip_ { TRANS ("Delete") };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DetailPanel)
};

} // namespace phree::m3
