#include "BrowserPanel.h"

#include "EffectPresets.h"
#include "InstrumentPresets.h"
#include "M3Theme.h"
#include "MidiFx.h"
#include "SynthInstrument.h"
#include "SynthPresets.h"

#include <algorithm>
#include <map>

namespace phree::m3
{

namespace
{
    constexpr int maxEntriesPerFolder = 2000;
    constexpr int maxSearchResults = 300;
    constexpr int maxSearchVisits = 50000;

    /// The group a synth preset is listed under: its category, and the menu's
    /// name for the uncategorised ones.
    juce::String synthCategoryOf (int index)
    {
        if (index < 0 || index >= (int) synthPresets().size())
            return {};

        const auto& category = synthPresets()[(std::size_t) index].category;
        return category.isEmpty() ? juce::String (TRANS ("Classics")) : category;
    }
}

bool BrowserPanel::matches (const juce::String& name, const juce::String& query)
{
    const auto words = juce::StringArray::fromTokens (query, true);

    if (words.isEmpty())
        return false;

    for (const auto& word : words)
        if (word.isNotEmpty() && ! name.containsIgnoreCase (word))
            return false;

    return true;
}

/// Walks the places recursively off the message thread and posts matching
/// files back in batches. A newer search bumps the generation and the old
/// job's results are ignored; destroying the job stops its thread.
class BrowserPanel::SearchJob final : public juce::Thread
{
public:
    SearchJob (juce::Array<juce::File> places, juce::String query, juce::StringArray extensions,
               std::function<void (juce::Array<juce::File>, bool)> post)
        : Thread ("PhreeDaw browser search"), places_ (std::move (places)),
          query_ (std::move (query)), extensions_ (std::move (extensions)), post_ (std::move (post))
    {
    }

    ~SearchJob() override { stopThread (2000); }

    void run() override
    {
        juce::Array<juce::File> batch;
        int found = 0, visited = 0;

        for (const auto& place : places_)
        {
            for (const auto& entry : juce::RangedDirectoryIterator (place, true, "*",
                                                                    juce::File::findFiles
                                                                        | juce::File::ignoreHiddenFiles))
            {
                if (threadShouldExit() || found >= maxSearchResults || ++visited > maxSearchVisits)
                    break;

                const auto& file = entry.getFile();

                if (! extensions_.contains (file.getFileExtension().toLowerCase())
                    || ! BrowserPanel::matches (file.getFileName(), query_))
                    continue;

                batch.add (file);
                ++found;

                if (batch.size() >= 25)
                {
                    post_ (batch, false);
                    batch.clear();
                }
            }
        }

        if (! threadShouldExit())
            post_ (batch, true);
    }

private:
    juce::Array<juce::File> places_;
    juce::String query_;
    juce::StringArray extensions_;
    std::function<void (juce::Array<juce::File>, bool)> post_;
};

/// One row of the browser tree.
class BrowserPanel::Item final : public juce::TreeViewItem
{
public:
    enum class Kind
    {
        root,
        header,
        instrument,
        effect,
        folder,
        file,
        action,
        category,
        preset
    };

    Item (BrowserPanel& owner, Kind kind, juce::String label)
        : owner_ (owner), kind_ (kind), label_ (std::move (label))
    {
    }

    static std::unique_ptr<Item> instrument (BrowserPanel& owner, const Instrument& i)
    {
        auto item = std::make_unique<Item> (owner, Kind::instrument, i.name);
        item->key_ = i.key;

        // PhlySynth is one row with a catalogue behind it (ADR 0070): the row
        // opens into the preset categories and then the presets, under the same
        // names and in the same order as the preset menu. Built from the
        // catalogue, so a new preset shows up here without touching this file.
        if (i.key == synthInstrumentKey)
        {
            std::vector<juce::String> categories;
            std::map<juce::String, std::vector<int>> members;

            for (const auto index : synthPresetMenuOrder())
            {
                if (index < 0 || index >= (int) synthPresets().size())
                    continue;

                const auto category = synthCategoryOf (index);

                if (members.find (category) == members.end())
                    categories.push_back (category);

                members[category].push_back (index);
            }

            for (const auto& category : categories)
            {
                auto group = std::make_unique<Item> (owner, Kind::category, category);
                group->key_ = ("synthcat:" + category).toStdString();

                for (const auto index : members[category])
                {
                    const auto& preset = synthPresets()[(std::size_t) index];
                    auto row = std::make_unique<Item> (owner, Kind::preset, preset.name);
                    row->preset_ = preset.name;
                    row->category_ = category;
                    row->key_ = ("synthpreset:" + category + "/" + preset.name).toStdString();
                    group->addSubItem (row.release());
                }

                item->addSubItem (group.release());
            }
        }

        return item;
    }

    static std::unique_ptr<Item> effect (BrowserPanel& owner, const Instrument& i)
    {
        auto item = std::make_unique<Item> (owner, Kind::effect, i.name);
        item->key_ = i.key;

        // PhreeDaw's own effects carry factory presets; a VST3 effect brings
        // its own programs and gets no children.
        const auto key = juce::String (i.key);

        if (key.startsWith ("phly:"))
            for (const auto& preset : effectPresets (key.substring (5).toStdString()))
            {
                auto row = std::make_unique<Item> (owner, Kind::preset, preset.name);
                row->preset_ = preset.name;
                row->effectKey_ = i.key;
                row->key_ = "effectpreset:" + i.key + "/" + preset.name.toStdString();
                item->addSubItem (row.release());
            }

        // The live MIDI effects open into their presets the same way (MidiFx.h),
        // and the row carries the name, never an index, so a reordered bank
        // cannot load the wrong sound. The arpeggiator has no bank, so it stays
        // a leaf.
        if (key.startsWith ("midifx:"))
            if (const auto kind = midiFxKindFromId (key.substring (7).toStdString()))
                for (const auto& preset : midiFxPresets (*kind))
                {
                    const auto presetName = juce::String (preset.name);
                    auto row = std::make_unique<Item> (owner, Kind::preset, presetName);
                    row->preset_ = presetName;
                    row->effectKey_ = i.key;
                    row->key_ = "midifxpreset:" + i.key + "/" + preset.name;
                    item->addSubItem (row.release());
                }

        return item;
    }

    static std::unique_ptr<Item> folder (BrowserPanel& owner, const juce::File& f, juce::String label = {})
    {
        auto item = std::make_unique<Item> (owner, Kind::folder,
                                            label.isNotEmpty() ? label : f.getFileName());
        item->file_ = f;
        return item;
    }

    static std::unique_ptr<Item> file (BrowserPanel& owner, const juce::File& f)
    {
        auto item = std::make_unique<Item> (owner, Kind::file, f.getFileName());
        item->file_ = f;
        return item;
    }

    std::function<void()> action;

    bool mightContainSubItems() override
    {
        if (kind_ == Kind::root || kind_ == Kind::header || kind_ == Kind::folder
            || kind_ == Kind::category)
            return true;

        // An instrument or effect only shows an arrow when it has presets.
        return (kind_ == Kind::instrument || kind_ == Kind::effect)
               && getNumSubItems() > 0;
    }

    bool canBeSelected() const override { return kind_ != Kind::header && kind_ != Kind::root; }
    int getItemHeight() const override { return kind_ == Kind::header ? 24 : 21; }
    juce::String getUniqueName() const override { return label_ + file_.getFullPathName() + juce::String (key_); }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (kind_ != Kind::folder || ! isNowOpen || listed_)
            return;

        listed_ = true;
        clearSubItems();

        // Folders first, then supported files; hidden entries are skipped.
        auto entries = file_.findChildFiles (juce::File::findFilesAndDirectories
                                                 | juce::File::ignoreHiddenFiles,
                                             false);
        entries.sort();
        int shown = 0;

        for (int pass = 0; pass < 2; ++pass)
        {
            for (const auto& entry : entries)
            {
                if (shown >= maxEntriesPerFolder)
                    break;

                const bool isDir = entry.isDirectory();

                if (pass == 0 && isDir)
                {
                    addSubItem (folder (owner_, entry).release());
                    ++shown;
                }
                else if (pass == 1 && ! isDir
                         && owner_.extensions_.contains (entry.getFileExtension().toLowerCase()))
                {
                    addSubItem (file (owner_, entry).release());
                    ++shown;
                }
            }
        }

        if (getNumSubItems() == 0)
        {
            auto* empty = new Item (owner_, Kind::action, TRANS ("(empty)"));
            addSubItem (empty);
        }
    }

    juce::var getDragSourceDescription() override
    {
        if (kind_ == Kind::preset)
            return presetDescription();

        if (kind_ == Kind::instrument)
            return "instrument:" + juce::String (key_);

        if (kind_ == Kind::effect)
            return "effect:" + juce::String (key_);

        if (kind_ == Kind::file)
            return "file:" + file_.getFullPathName();

        return {};
    }

    void itemClicked (const juce::MouseEvent&) override
    {
        // A preset row does nothing on a single click: it loads on a double
        // click or a drag, like every other thing in the browser.
        if (kind_ == Kind::preset)
            return;

        if ((kind_ == Kind::header || kind_ == Kind::folder || kind_ == Kind::category
             || kind_ == Kind::instrument || kind_ == Kind::effect)
            && getNumSubItems() > 0)
            setOpen (! isOpen());
        else if (kind_ == Kind::file && owner_.onPreview && ! isMidi())
            owner_.onPreview (file_);
        else if (kind_ == Kind::action && action)
            action();
    }

    void itemDoubleClicked (const juce::MouseEvent&) override
    {
        if (kind_ == Kind::preset)
        {
            if (effectKey_.empty() && owner_.onSynthPresetChosen)
                owner_.onSynthPresetChosen (preset_);
            else if (! effectKey_.empty() && owner_.onEffectPresetChosen)
                owner_.onEffectPresetChosen (effectKey_, preset_);

            return;
        }

        if (kind_ == Kind::instrument && owner_.onInstrumentChosen)
            owner_.onInstrumentChosen (key_, label_);
        else if (kind_ == Kind::effect && owner_.onEffectChosen)
            owner_.onEffectChosen (key_, label_);
        else if (kind_ == Kind::file && owner_.onFileChosen)
            owner_.onFileChosen (file_);
    }

    void paintItem (juce::Graphics& g, int width, int height) override
    {
        if (isSelected())
        {
            g.setColour (theme::accent.withAlpha (0.18f));
            g.fillRoundedRectangle (0.0f, 1.0f, (float) width - 2.0f, (float) height - 2.0f, 2.0f);
        }

        // Section headers are labels, not rows: no glyph, no hover, just a
        // quiet line of type above the list it introduces.
        if (kind_ == Kind::header)
        {
            g.setColour (theme::textMuted);
            g.setFont (theme::font (9.5f, true));
            g.drawText (label_, 2, 0, width - 6, height, juce::Justification::bottomLeft, false);
            return;
        }

        // A category is a quieter label one level in: it groups the presets
        // under it without a glyph of its own.
        if (kind_ == Kind::category)
        {
            g.setColour (theme::textMuted);
            g.setFont (theme::font (10.0f, true));
            g.drawText (label_, 12, 0, width - 16, height, juce::Justification::centredLeft, true);
            return;
        }

        const auto centreY = (float) height * 0.5f;
        int x = 2;

        switch (kind_)
        {
            case Kind::instrument:
                // A filled dot for a sound, a square for an effect: two shapes
                // that read at a glance without a font glyph.
                g.setColour (theme::accent);
                g.fillEllipse (5.0f, centreY - 2.5f, 5.0f, 5.0f);
                x += 12;
                break;

            case Kind::effect:
                g.setColour (theme::trackColour (5).withSaturation (0.55f));
                g.fillRoundedRectangle (5.0f, centreY - 2.5f, 5.0f, 5.0f, 1.0f);
                x += 12;
                break;

            case Kind::file:
            {
                // Three bars, like the waveform of the file it opens.
                g.setColour (isMidi() ? theme::trackColour (1) : theme::trackColour (2));
                const float bars[] = { 4.0f, 8.0f, 6.0f };

                for (int i = 0; i < 3; ++i)
                    g.fillRoundedRectangle (3.0f + (float) i * 3.0f, centreY - bars[i] * 0.5f,
                                            2.0f, bars[i], 1.0f);

                x += 12;
                break;
            }

            case Kind::preset:
                g.setColour (theme::textMuted.withAlpha (0.8f));
                g.fillEllipse (18.0f, centreY - 1.5f, 3.0f, 3.0f);
                x = 26;
                break;

            case Kind::category:
            case Kind::folder:
            case Kind::action:
            case Kind::root:
                break;
        }

        g.setColour (kind_ == Kind::action ? theme::textMuted : theme::text);
        g.setFont (theme::font (11.5f));
        g.drawText (label_, x, 0, width - x - 4, height, juce::Justification::centredLeft, true);
    }

private:
    [[nodiscard]] bool isMidi() const
    {
        const auto ext = file_.getFileExtension().toLowerCase();
        return ext == ".mid" || ext == ".midi";
    }

    /// What a preset row drops: the name the owner resolves, never an index.
    [[nodiscard]] juce::String presetDescription() const
    {
        return effectKey_.empty() ? "synthpreset:" + preset_
                                  : "effectpreset:" + juce::String (effectKey_) + "|" + preset_;
    }

    BrowserPanel& owner_;
    Kind kind_;
    juce::String label_;
    std::string key_;
    juce::File file_;
    bool listed_ = false;
    juce::String preset_;      // preset row: the name it loads
    juce::String category_;    // preset row: the group it sits in
    std::string effectKey_;    // preset row: empty for a synth preset
};

BrowserPanel::BrowserPanel()
{
    title_.setText (TRANS ("Browser"), juce::dontSendNotification);
    title_.setFont (theme::font (12.0f, true));
    title_.setColour (juce::Label::textColourId, theme::text);
    addAndMakeVisible (title_);

    hideButton_.getProperties().set ("phreeFlat", true);
    hideButton_.setColour (juce::TextButton::textColourOffId, theme::text.withAlpha (0.85f));
    hideButton_.setTooltip (TRANS ("Hide the browser"));
    hideButton_.setWantsKeyboardFocus (false);
    hideButton_.onClick = [this] { if (onHide) onHide(); };
    addAndMakeVisible (hideButton_);

    search_.setTextToShowWhenEmpty (TRANS ("Search sounds and files"), theme::textMuted);
    search_.setFont (theme::font (11.5f));
    search_.setColour (juce::TextEditor::backgroundColourId, theme::controlFill);
    search_.setColour (juce::TextEditor::textColourId, theme::text);
    search_.setColour (juce::TextEditor::outlineColourId, theme::panelBorder);
    search_.setColour (juce::TextEditor::focusedOutlineColourId, theme::accent);
    search_.setEscapeAndReturnKeysConsumed (false);
    search_.onTextChange = [this] { startTimer (250); };   // debounce typing
    search_.onEscapeKey = [this] { search_.clear(); runSearch ({}); };
    addAndMakeVisible (search_);

    tree_.setRootItemVisible (false);
    tree_.setDefaultOpenness (false);
    tree_.setIndentSize (10);
    tree_.setColour (juce::TreeView::backgroundColourId, juce::Colours::transparentBlack);
    tree_.setColour (juce::TreeView::linesColourId, theme::panelBorder);
    tree_.setColour (juce::TreeView::selectedItemBackgroundColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (tree_);

    extensions_ = { ".wav", ".aif", ".aiff", ".flac", ".ogg", ".mp3", ".mid", ".midi" };
    rebuildRoot();
}

BrowserPanel::~BrowserPanel()
{
    stopTimer();
    job_.reset();
    tree_.setRootItem (nullptr);
}

void BrowserPanel::timerCallback()
{
    stopTimer();
    runSearch (search_.getText().trim());
}

void BrowserPanel::runSearch (const juce::String& query)
{
    ++searchGeneration_;
    job_.reset();   // stops the previous walk
    fileResults_ = nullptr;
    fileResultCount_ = 0;

    if (query.isEmpty())
    {
        searching_ = false;
        rebuildRoot();
        return;
    }

    // Remember the normal tree's open folders before the results replace it.
    if (! searching_)
        treeState_ = tree_.getOpennessState (true);

    searching_ = true;
    tree_.setRootItem (nullptr);
    root_ = std::make_unique<Item> (*this, Item::Kind::root, "root");

    auto instruments = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("Instruments"));

    for (const auto* list : { &builtIn_, &plugins_ })
        for (const auto& i : *list)
            if (matches (i.name, query))
                instruments->addSubItem (Item::instrument (*this, i).release());

    auto effects = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("Effects"));

    for (const auto* list : { &devices_, &pluginEffects_ })
        for (const auto& i : *list)
            if (matches (i.name, query))
                effects->addSubItem (Item::effect (*this, i).release());

    auto files = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("Files"));
    files->addSubItem (new Item (*this, Item::Kind::action, TRANS ("searching...")));
    fileResults_ = files.get();

    const bool anyInstrument = instruments->getNumSubItems() > 0;

    if (anyInstrument)
        root_->addSubItem (instruments.release());

    if (effects->getNumSubItems() > 0)
        root_->addSubItem (effects.release());

    root_->addSubItem (files.release());
    tree_.setRootItem (root_.get());

    for (int i = 0; i < root_->getNumSubItems(); ++i)
        root_->getSubItem (i)->setOpen (true);

    const int generation = searchGeneration_;
    std::weak_ptr<bool> alive = alive_;

    auto searchPlaces = places_;
    searchPlaces.addArray (factoryFolders_);

    // The user's own folder is searchable too: the pack lives in it.
    if (userLibrary_.isDirectory())
        searchPlaces.addIfNotAlreadyThere (userLibrary_);

    job_ = std::make_unique<SearchJob> (std::move (searchPlaces), query, extensions_,
        [this, generation, alive] (juce::Array<juce::File> found, bool finished)
        {
            juce::MessageManager::callAsync ([this, generation, alive, found, finished]
            {
                if (! alive.expired())
                    addSearchResults (generation, found, finished);
            });
        });
    job_->startThread();
}

void BrowserPanel::addSearchResults (int generation, const juce::Array<juce::File>& files,
                                     bool finished)
{
    if (generation != searchGeneration_ || fileResults_ == nullptr)
        return;   // a newer search replaced this one

    // Drop the "searching..." placeholder before the first real result.
    if (fileResultCount_ == 0 && fileResults_->getNumSubItems() > 0)
        fileResults_->clearSubItems();

    for (const auto& file : files)
    {
        fileResults_->addSubItem (Item::file (*this, file).release());
        ++fileResultCount_;
    }

    if (finished)
    {
        if (fileResultCount_ == 0)
            fileResults_->addSubItem (new Item (*this, Item::Kind::action, TRANS ("no matching files")));
        else if (fileResultCount_ >= maxSearchResults)
            fileResults_->addSubItem (new Item (*this, Item::Kind::action,
                                                TRANS ("first {count} shown")
                                                    .replace ("{count}", juce::String (maxSearchResults))));
    }

    fileResults_->setOpen (true);
    tree_.repaint();
}

void BrowserPanel::setInstruments (const std::vector<Instrument>& builtIn,
                                   const std::vector<Instrument>& plugins)
{
    builtIn_ = builtIn;
    plugins_ = plugins;
    rebuildRoot();
}

void BrowserPanel::setEffects (const std::vector<Instrument>& devices,
                               const std::vector<Instrument>& pluginEffects)
{
    devices_ = devices;
    pluginEffects_ = pluginEffects;
    rebuildRoot();
}

void BrowserPanel::setPlaces (const juce::Array<juce::File>& places)
{
    places_ = places;
    rebuildRoot();
}

void BrowserPanel::setFactorySamples (const juce::Array<juce::File>& genreFolders)
{
    factoryFolders_ = genreFolders;
    rebuildRoot();
}

void BrowserPanel::setUserLibrary (const juce::File& folder)
{
    userLibrary_ = folder;
    rebuildRoot();
}

void BrowserPanel::openUserLibrary()
{
    (void) userLibrary_.createDirectory();
    (void) userLibrary_.startAsProcess();   // Explorer, like any folder
}

void BrowserPanel::setFileExtensions (const juce::StringArray& extensions)
{
    extensions_ = extensions;

    for (const auto& midi : { ".mid", ".midi" })
        extensions_.addIfNotAlreadyThere (midi);

    rebuildRoot();
}

void BrowserPanel::setSuspended (bool suspended)
{
    suspended_ = suspended;

    if (! suspended_ && rebuildPending_)
    {
        rebuildPending_ = false;
        rebuildRoot();
    }
}

void BrowserPanel::rebuildRoot()
{
    // A batch of set*() calls rebuilds the tree once, at the end.
    if (suspended_)
    {
        rebuildPending_ = true;
        return;
    }

    // While a search is shown, keep it; the normal tree comes back on clear.
    if (search_.getText().trim().isNotEmpty())
    {
        runSearch (search_.getText().trim());
        return;
    }

    // Keep which sections/folders were open across a rebuild (or across the
    // search that just ended).
    auto state = treeState_ != nullptr ? std::move (treeState_) : tree_.getOpennessState (true);
    tree_.setRootItem (nullptr);

    root_ = std::make_unique<Item> (*this, Item::Kind::root, "root");

    auto instruments = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("Instruments"));
    for (const auto& i : builtIn_)
        instruments->addSubItem (Item::instrument (*this, i).release());

    auto midiEffects = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("MIDI effects"));
    midiEffects->addSubItem (Item::effect (*this, { TRANS ("Chord"), "midifx:chord" }).release());
    midiEffects->addSubItem (Item::effect (*this, { TRANS ("Pitch"), "midifx:pitch" }).release());
    midiEffects->addSubItem (Item::effect (*this, { TRANS ("Scale"), "midifx:scale" }).release());
    midiEffects->addSubItem (Item::effect (*this, { TRANS ("Velocity"), "midifx:velocity" }).release());
    midiEffects->addSubItem (Item::effect (*this, { TRANS ("Note Length"), "midifx:length" }).release());
    midiEffects->addSubItem (Item::effect (*this, { TRANS ("Random"), "midifx:random" }).release());
    midiEffects->addSubItem (Item::effect (*this, { TRANS ("Note Echo"), "midifx:echo" }).release());
    midiEffects->addSubItem (Item::effect (*this, { TRANS ("Step Sequencer"), "midifx:seq" }).release());
    midiEffects->addSubItem (Item::effect (*this, { TRANS ("Arpeggiator"), "midifx:arp" }).release());

    auto audioEffects = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("Audio effects"));
    for (const auto& i : devices_)
        audioEffects->addSubItem (Item::effect (*this, i).release());

    auto plugins = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("Plugins"));
    for (const auto& i : plugins_)
        plugins->addSubItem (Item::instrument (*this, i).release());

    auto pluginEffects = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("Plugin effects"));
    for (const auto& i : pluginEffects_)
        pluginEffects->addSubItem (Item::effect (*this, i).release());

    auto scan = std::make_unique<Item> (*this, Item::Kind::action,
                                        plugins_.empty() ? TRANS ("Scan VST3 folders...")
                                                             : TRANS ("Rescan VST3 folders..."));
    scan->action = [this] { if (onScanPlugins) onScanPlugins(); };
    plugins->addSubItem (scan.release());

    auto factory = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("Factory samples"));
    for (const auto& folder : factoryFolders_)
        if (folder.isDirectory())
            factory->addSubItem (Item::folder (*this, folder, folder.getFileName()).release());

    // USER LIBRARY: always shown, even empty, because the factory pack download
    // goes into it and the app creates it on launch. One row per folder and
    // supported file, so an extracted pack shows up with its folders; the two
    // action rows cover a folder filled while the app runs and Explorer.
    auto library = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("User Library"));

    if (userLibrary_.isDirectory())
    {
        auto entries = userLibrary_.findChildFiles (juce::File::findFilesAndDirectories
                                                        | juce::File::ignoreHiddenFiles,
                                                    false);
        entries.sort();

        for (const auto& entry : entries)
            if (entry.isDirectory())
                library->addSubItem (Item::folder (*this, entry, entry.getFileName()).release());

        for (const auto& entry : entries)
            if (! entry.isDirectory()
                && extensions_.contains (entry.getFileExtension().toLowerCase()))
                library->addSubItem (Item::file (*this, entry).release());
    }
    else
    {
        auto missing = new Item (*this, Item::Kind::action, TRANS ("(not created yet)"));
        library->addSubItem (missing);
    }

    auto openLibrary = std::make_unique<Item> (*this, Item::Kind::action, TRANS ("Open folder"));
    openLibrary->action = [this] { openUserLibrary(); };
    library->addSubItem (openLibrary.release());

    auto refreshLibrary = std::make_unique<Item> (*this, Item::Kind::action, TRANS ("Refresh"));
    refreshLibrary->action = [this] { rebuildRoot(); };
    library->addSubItem (refreshLibrary.release());

    auto places = std::make_unique<Item> (*this, Item::Kind::header, TRANS ("Places"));
    for (const auto& folder : places_)
        if (folder.isDirectory())
            places->addSubItem (Item::folder (*this, folder, folder.getFileName()).release());

    auto add = std::make_unique<Item> (*this, Item::Kind::action, TRANS ("Add folder..."));
    add->action = [this] { if (onAddPlace) onAddPlace(); };
    places->addSubItem (add.release());

    root_->addSubItem (instruments.release());
    root_->addSubItem (midiEffects.release());
    root_->addSubItem (audioEffects.release());
    root_->addSubItem (plugins.release());
    root_->addSubItem (pluginEffects.release());
    root_->addSubItem (library.release());

    if (factory->getNumSubItems() > 0)
        root_->addSubItem (factory.release());

    root_->addSubItem (places.release());
    tree_.setRootItem (root_.get());

    if (state != nullptr)
        tree_.restoreOpennessState (*state, true);
    else
        for (int i = 0; i < root_->getNumSubItems(); ++i)
            root_->getSubItem (i)->setOpen (i < 3 || i >= 5);   // long plugin lists start closed
}

void BrowserPanel::paint (juce::Graphics& g)
{
    // Same flat panel as the rest of the window: a fill and a hairline, no
    // floating card with its own radius.
    g.setColour (theme::panel);
    g.fillRect (getLocalBounds());
    g.setColour (theme::panelBorder);
    g.drawRect (getLocalBounds(), 1);
}

void BrowserPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    auto titleRow = area.removeFromTop (24);
    hideButton_.setBounds (titleRow.removeFromRight (42));
    titleRow.removeFromRight (4);
    title_.setBounds (titleRow);
    area.removeFromTop (4);
    search_.setBounds (area.removeFromTop (26));
    area.removeFromTop (6);
    tree_.setBounds (area);
}

} // namespace phree::m3
