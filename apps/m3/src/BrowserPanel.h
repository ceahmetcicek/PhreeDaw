#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Translations.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace phree::m3
{

/**
    Ableton-style browser (ADR 0032): a tree of INSTRUMENTS (built-in), PLUGINS
    (scanned VST3 instruments), FACTORY SAMPLES (the shipped one-shots, ADR 0079)
    and PLACES (folders with audio and MIDI files).

    The panel never touches the model. Items are dragged with a text
    description that ArrangementView understands:
      - "instrument:<key>"  a track instrument key ("phlysynth", "vst3:...")
      - "effect:<key>"      an insert effect ("phly:comp", "vst3:...")
      - "file:<path>"       an audio or MIDI file
      - "synthpreset:<name>"                a PhlySynth factory preset
      - "effectpreset:<key>|<name>"         an effect factory preset
    PhlySynth and the stock effects open into their presets;
    categories and effects with presets toggle on a click, and every other row
    keeps its single-click behaviour. Every preset row names its preset, never
    an index.
    Double-click asks the owner to use the item on the selected track; a single
    click on an audio file asks for a preview. Folders are listed lazily when
    opened (folders first, then supported files, by name).

    Message thread only. Must live inside a juce::DragAndDropContainer.
*/
class BrowserPanel final : public juce::Component,
                           private juce::Timer
{
public:
    struct Instrument
    {
        juce::String name;
        std::string key;
    };

    BrowserPanel();
    ~BrowserPanel() override;

    /// Rebuilds the INSTRUMENTS and PLUGINS sections (keeps PLACES open).
    void setInstruments (const std::vector<Instrument>& builtIn,
                         const std::vector<Instrument>& plugins);

    /// AUDIO EFFECTS (PhreeDaw's own devices) and PLUGIN EFFECTS (scanned
    /// VST3 effects), Ableton's browser order. Same Instrument shape: name + key.
    void setEffects (const std::vector<Instrument>& devices,
                     const std::vector<Instrument>& pluginEffects);

    /// Folders shown under PLACES (built-in places plus the user's).
    void setPlaces (const juce::Array<juce::File>& places);
    [[nodiscard]] const juce::Array<juce::File>& places() const noexcept { return places_; }

    /// The shipped factory sample folders (one per genre), listed under
    /// FACTORY SAMPLES and searched along with the places. Empty when the pack
    /// is not installed: the section is then not shown at all.
    void setFactorySamples (const juce::Array<juce::File>& genreFolders);

    /// The user's own folder (ADR 0079), always listed under USER LIBRARY even
    /// when it is empty: the factory pack download is extracted into it. The
    /// rows are the same folder / file rows as everywhere else, so a preview,
    /// a drag and a double-click behave the same.
    void setUserLibrary (const juce::File& folder);

    /// Lower-case extensions with the dot (".wav", ".mid", ...).
    void setFileExtensions (const juce::StringArray& extensions);

    /// Hold the tree rebuild while several set*() calls land, then rebuild once.
    /// Startup sets six lists in a row; six whole-tree builds are one too many.
    void setSuspended (bool suspended);

    std::function<void (const std::string& key, const juce::String& name)> onInstrumentChosen;
    std::function<void (const std::string& key, const juce::String& name)> onEffectChosen;

    /// A preset row was double-clicked: the name a drag would carry (never an
    /// index, so a reordered catalogue cannot load the wrong sound). The owner
    /// loads the instrument/effect when it is not on the track yet.
    std::function<void (const juce::String& preset)> onSynthPresetChosen;
    std::function<void (const std::string& key, const juce::String& preset)> onEffectPresetChosen;

    std::function<void (const juce::File&)> onFileChosen;
    std::function<void (const juce::File&)> onPreview;
    std::function<void()> onScanPlugins;
    std::function<void()> onAddPlace;

    /// The "HIDE" control in the panel header. The owner collapses the panel
    /// and shows its own reveal button; the panel never hides itself.
    std::function<void()> onHide;

    void paint (juce::Graphics&) override;
    void resized() override;

    class Item;

    /// Every whitespace-separated word of `query` occurs in `name`
    /// (case-insensitive). An empty query matches nothing.
    [[nodiscard]] static bool matches (const juce::String& name, const juce::String& query);

private:
    class SearchJob;

    void rebuildRoot();
    bool suspended_ = false;
    bool rebuildPending_ = false;
    void timerCallback() override;
    void runSearch (const juce::String& query);
    void addSearchResults (int generation, const juce::Array<juce::File>& files, bool finished);
    /// USER LIBRARY -> Open folder: creates it when it is missing (the natural
    /// fix for a first launch that could not) and shows it in Explorer.
    void openUserLibrary();

    juce::Label title_;
    juce::TextButton hideButton_ { TRANS ("Hide") };
    juce::TextEditor search_;
    juce::TreeView tree_;
    std::unique_ptr<SearchJob> job_;
    int searchGeneration_ = 0;
    Item* fileResults_ = nullptr;      // "FILES" header while searching
    int fileResultCount_ = 0;
    bool searching_ = false;
    std::unique_ptr<juce::XmlElement> treeState_;   // normal tree, kept during a search
    std::shared_ptr<bool> alive_ = std::make_shared<bool> (true);
    std::unique_ptr<Item> root_;
    std::vector<Instrument> builtIn_, plugins_, devices_, pluginEffects_;
    juce::Array<juce::File> places_, factoryFolders_;
    juce::File userLibrary_;
    juce::StringArray extensions_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BrowserPanel)
};

} // namespace phree::m3
