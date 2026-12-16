#include "ShortcutsPanel.h"

#include "M3Theme.h"

#include <cstddef>
#include <utility>

namespace phree::m3
{

namespace
{
    constexpr int panelWidth = 1020;
    constexpr int panelHeight = 740;
    constexpr int columnCount = 3;
    constexpr int columnsHeight = 436;
    constexpr int pad = 18;
    constexpr int keyWidth = 112;
    constexpr int rowHeight = 21;
    constexpr int mappingRowHeight = 22;
    constexpr int removeWidth = 22;
    constexpr int footerHeight = 40;
    constexpr int headerHeight = 22;
    constexpr int messageHeight = 20;

    struct Shortcut
    {
        const char* keys;   // nullptr starts a section, `action` is its title
        juce::String action;
    };

    // In reading order: a section stays whole, and the columns fill top down.
    // Keep this in step with MainComponent::keyPressed and PianoRoll::keyPressed.
    std::vector<Shortcut> getColumn1()
    {
        return {
            { nullptr, TRANS ("Transport") },
            { "Space", TRANS ("Play / stop") },
            { "Home / End", TRANS ("Song start / end") },
            { "Left / Right", TRANS ("Playhead by one grid step") },
            { "Shift + arrows", TRANS ("Playhead by one bar") },
            { "Ctrl + Left / Right", TRANS ("Previous / next marker") },
            { "Shift + L", TRANS ("Loop on / off") },
            { "I / O", TRANS ("Loop start / end at playhead") },
            { "[ / ]", TRANS ("Loop edge at playhead") },
            { "Shift + P", TRANS ("Punch on / off") },
            { nullptr, TRANS ("View") },
            { "Tab", TRANS ("Arrangement / Mixer") },
            { "Shift + Tab", TRANS ("Device / Clip panel") },
            { "+ / -", TRANS ("Zoom in / out") },
            { "Ctrl + wheel", TRANS ("Zoom at the mouse") },
            { "Shift + wheel", TRANS ("Scroll in time") },
            { "M", TRANS ("On-screen keyboard") },
            { "Z / X", TRANS ("Its octave down / up") },
            { "F1", TRANS ("This page") },
            { "Esc", TRANS ("Close a panel") },
        };
    }

    std::vector<Shortcut> getColumn2()
    {
        return {
            { nullptr, TRANS ("Clips and time") },
            { "Ctrl + X / C / V", TRANS ("Cut / copy / paste") },
            { "Ctrl + D", TRANS ("Duplicate") },
            { "Delete", TRANS ("Delete selection") },
            { "Ctrl + E", TRANS ("Split at playhead") },
            { "Ctrl + J", TRANS ("Join with the next clip") },
            { "L", TRANS ("Clip loop on / off") },
            { "Ctrl + L", TRANS ("Loop the selection") },
            { "Ctrl + 1 / 2", TRANS ("Finer / coarser grid") },
            { "Shift + M", TRANS ("Remove the nearest marker") },
            { nullptr, TRANS ("Tracks") },
            { "Up / Down", TRANS ("Select the track above / below") },
            { "Ctrl + T", TRANS ("New audio track") },
            { "Ctrl + Shift + T", TRANS ("New MIDI track") },
            { "Ctrl + G", TRANS ("Group selected tracks") },
            { "Ctrl + Shift + G", TRANS ("Ungroup") },
            { "Ctrl + click", TRANS ("Add a track to the selection") },
        };
    }

    std::vector<Shortcut> getColumn3()
    {
        return {
            { nullptr, TRANS ("Piano roll") },
            { "Double-click", TRANS ("Write a note") },
            { "Right-click", TRANS ("Delete a note") },
            { "Ctrl + A", TRANS ("Select all notes") },
            { "Ctrl + X / C / V", TRANS ("Cut / copy / paste") },
            { "Ctrl + D", TRANS ("Duplicate") },
            { "Up / Down", TRANS ("Transpose a semitone") },
            { "Shift + Up / Down", TRANS ("Transpose an octave") },
            { "Ctrl + U", TRANS ("Quantize") },
            { "Delete", TRANS ("Delete notes") },
            { "Esc", TRANS ("Clear the selection, then close") },
            { nullptr, TRANS ("Project") },
            { "Ctrl + S", TRANS ("Save") },
            { "Ctrl + Z", TRANS ("Undo") },
            { "Ctrl + Shift + Z", TRANS ("Redo (also Ctrl + Y)") },
        };
    }

    void paintColumn (juce::Graphics& g, juce::Rectangle<int> area, const std::vector<Shortcut>& rows)
    {
        bool first = true;

        for (const auto& row : rows)
        {
            if (row.keys == nullptr)
            {
                if (! first)
                    area.removeFromTop (12);

                g.setColour (theme::accent);
                g.setFont (theme::font (11.0f, true));
                g.drawText (row.action, area.removeFromTop (rowHeight),
                            juce::Justification::centredLeft, false);
                first = false;
                continue;
            }

            auto line = area.removeFromTop (rowHeight);

            g.setColour (theme::text);
            g.setFont (theme::font (10.0f, true));
            g.drawText (row.keys, line.removeFromLeft (keyWidth), juce::Justification::centredLeft, true);

            g.setColour (theme::text.withAlpha (0.72f));
            g.setFont (theme::font (10.0f));
            g.drawText (row.action, line, juce::Justification::centredLeft, true);
        }
    }

    /// Windows can report Ctrl+letter as the ASCII control code 1..26, sometimes
    /// with the Ctrl flag missing. Recording that would store a key that never
    /// matches the letter press again, so it goes back to the letter.
    juce::KeyPress asRecordedKey (const juce::KeyPress& key)
    {
        const int code = key.getKeyCode();

        // 8 / 9 / 13 are Backspace, Tab and Return, not Ctrl+letter.
        if (code < 1 || code > 26 || code == 8 || code == 9 || code == 13)
            return key;

        return juce::KeyPress (code - 1 + 'A',
                               key.getModifiers().withFlags (juce::ModifierKeys::commandModifier),
                               0);
    }
}

/// One line of "your key = built-in key, action" with its remove button.
class ShortcutsPanel::MappingRow final : public juce::Component
{
public:
    MappingRow (juce::String yourKey, juce::String builtIn, juce::String action,
                std::function<void()> onRemove)
        : yourKey_ (std::move (yourKey)), builtIn_ (std::move (builtIn)),
          action_ (std::move (action))
    {
        remove_.setButtonText (juce::String::charToString (0x00d7));
        remove_.setWantsKeyboardFocus (false);
        remove_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
        remove_.setColour (juce::TextButton::textColourOffId, theme::text);
        remove_.setTooltip (TRANS ("Remove this key"));
        remove_.onClick = std::move (onRemove);
        addAndMakeVisible (remove_);
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().withTrimmedRight (removeWidth + 6).withTrimmedTop (1);

        g.setColour (theme::text);
        g.setFont (theme::font (10.0f, true));
        g.drawText (yourKey_, area.removeFromLeft (keyWidth), juce::Justification::centredLeft, true);

        g.setColour (theme::text.withAlpha (0.72f));
        g.setFont (theme::font (10.0f));
        g.drawText (builtIn_ + (action_.isEmpty() ? juce::String() : "   " + action_),
                    area, juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        remove_.setBounds (getLocalBounds().removeFromRight (removeWidth).reduced (0, 1));
    }

private:
    juce::String yourKey_, builtIn_, action_;
    juce::TextButton remove_;
};

ShortcutsPanel::ShortcutsPanel()
{
    setSize (panelWidth, panelHeight);
    setWantsKeyboardFocus (true);

    openFileButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    openFileButton_.setColour (juce::TextButton::textColourOffId, theme::text);
    openFileButton_.setWantsKeyboardFocus (false);
    openFileButton_.setTooltip (TRANS ("Opens shortcuts.txt: write a key and the key it should act as"));
    openFileButton_.onClick = [this]
    {
        if (onChangeKeys)
            onChangeKeys();
    };
    addAndMakeVisible (openFileButton_);

    addButton_.setColour (juce::TextButton::buttonColourId, theme::controlFill);
    addButton_.setColour (juce::TextButton::textColourOffId, theme::text);
    addButton_.setWantsKeyboardFocus (false);
    addButton_.setTooltip (TRANS ("Pick an action, then press the key that should run it"));
    addButton_.onClick = [this] { startAdding(); };
    addAndMakeVisible (addButton_);

    message_.setFont (theme::font (9.5f));
    message_.setColour (juce::Label::textColourId, theme::textMuted);
    message_.setJustificationType (juce::Justification::centredLeft);
    message_.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (message_);

    rowsView_.setScrollBarsShown (true, false);
    rowsView_.setWantsKeyboardFocus (false);
    rowsView_.setViewedComponent (&rowsContent_, false);
    addAndMakeVisible (rowsView_);
}

ShortcutsPanel::~ShortcutsPanel() = default;

void ShortcutsPanel::refresh()
{
    mappings_ = loadMappings != nullptr ? loadMappings() : ShortcutMappings();
    waitingForKey_ = false;
    pendingTarget_ = juce::KeyPress();
    pendingAction_.clear();
    message_.setText ({}, juce::dontSendNotification);
    rebuildRows();
}

void ShortcutsPanel::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);

    const int columnWidth = columnsArea_.getWidth() / columnCount;
    auto columns = columnsArea_;

    paintColumn (g, columns.removeFromLeft (columnWidth).withTrimmedRight (14), getColumn1());
    paintColumn (g, columns.removeFromLeft (columnWidth).withTrimmedRight (14), getColumn2());
    paintColumn (g, columns, getColumn3());

    // A seam where the fixed list ends and the keys you own begin.
    g.setColour (theme::panelBorder);
    g.fillRect (columnsArea_.getX(), columnsArea_.getBottom() + 5, columnsArea_.getWidth(), 1);

    g.setColour (theme::accent);
    g.setFont (theme::font (11.0f, true));
    g.drawText (TRANS ("Your keys"), headerArea_, juce::Justification::centredLeft, false);

    if (waitingForKey_)
    {
        g.setColour (theme::accent.withAlpha (0.12f));
        g.fillRect (rowsView_.getBounds());
    }
    else if (rows_.empty())
    {
        g.setColour (theme::text.withAlpha (0.55f));
        g.setFont (theme::font (10.0f));
        g.drawText (TRANS ("No keys of your own yet: \"Add key\" puts one on a built-in action."),
                    rowsView_.getBounds(), juce::Justification::topLeft, true);
    }
}

void ShortcutsPanel::resized()
{
    auto area = getLocalBounds().reduced (pad);

    auto footer = area.removeFromBottom (footerHeight);
    openFileButton_.setBounds (footer.removeFromRight (130).removeFromBottom (26));

    columnsArea_ = area.removeFromTop (columnsHeight);
    area.removeFromTop (12);

    auto header = area.removeFromTop (headerHeight);
    addButton_.setBounds (header.removeFromRight (92).withTrimmedTop (1));
    headerArea_ = header.withTrimmedTop (0);

    area.removeFromTop (4);

    message_.setBounds (area.removeFromBottom (messageHeight));
    rowsView_.setBounds (area);

    layoutRows();
}

void ShortcutsPanel::layoutRows()
{
    const int width = juce::jmax (60, rowsView_.getMaximumVisibleWidth());
    const int height = juce::jmax (mappingRowHeight, (int) rows_.size() * mappingRowHeight);

    rowsContent_.setSize (width, height);

    for (std::size_t i = 0; i < rows_.size(); ++i)
        rows_[i]->setBounds (0, (int) i * mappingRowHeight, width, mappingRowHeight);
}

void ShortcutsPanel::rebuildRows()
{
    rows_.clear();

    for (std::size_t i = 0; i < mappings_.size(); ++i)
    {
        const auto& mapping = mappings_[i];

        rows_.push_back (std::make_unique<MappingRow> (
            mapping.first.getTextDescription(),
            mapping.second.getTextDescription(),
            actionFor (mapping.second),
            [this, i] { removeMapping (i); }));

        rowsContent_.addAndMakeVisible (*rows_.back());
    }

    layoutRows();
    repaint();
}

juce::String ShortcutsPanel::actionFor (const juce::KeyPress& builtIn) const
{
    for (const auto& entry : remappableShortcuts())
        if (juce::KeyPress::createFromDescription (entry.keys) == builtIn)
            return entry.action;

    return {};
}

void ShortcutsPanel::removeMapping (std::size_t index)
{
    if (index >= mappings_.size())
        return;

    auto next = mappings_;
    const auto removed = next[index].first.getTextDescription();
    next.erase (next.begin() + (std::ptrdiff_t) index);
    commit (next, TRANS ("{key} removed.").replace ("{key}", removed));
}

void ShortcutsPanel::commit (const ShortcutMappings& next, const juce::String& message)
{
    mappings_ = next;
    message_.setText (message, juce::dontSendNotification);

    if (onMappingsChanged)
        onMappingsChanged (mappings_);

    rebuildRows();
}

void ShortcutsPanel::startAdding()
{
    const auto shortcuts = remappableShortcuts();
    juce::PopupMenu menu;

    menu.addSectionHeader (TRANS ("Put a key on..."));

    for (std::size_t i = 0; i < shortcuts.size(); ++i)
        menu.addItem ((int) i + 1, shortcuts[i].action + "   (" + shortcuts[i].keys + ")");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addButton_),
                        [this, shortcuts] (int result)
                        {
                            if (result <= 0 || (std::size_t) (result - 1) >= shortcuts.size())
                                return;

                            const auto& entry = shortcuts[(std::size_t) (result - 1)];

                            waitingForKey_ = true;
                            pendingTarget_ = juce::KeyPress::createFromDescription (entry.keys);
                            pendingAction_ = entry.action;

                            message_.setText (TRANS ("Press the key for \"{action}\", or Esc to cancel.")
                                                  .replace ("{action}", entry.action),
                                              juce::dontSendNotification);
                            grabKeyboardFocus();
                            repaint();
                        });
}

void ShortcutsPanel::finishAdding (const juce::KeyPress& pressed)
{
    const auto key = asRecordedKey (pressed);
    const auto name = key.getTextDescription();

    for (const auto& mapping : mappings_)
        if (mapping.first == key)
        {
            message_.setText (TRANS ("{key} is already one of your keys: press another, or Esc.")
                                  .replace ("{key}", name),
                              juce::dontSendNotification);
            return;
        }

    // A key that already runs something built in would just hide that shortcut.
    for (const auto& entry : remappableShortcuts())
        if (juce::KeyPress::createFromDescription (entry.keys) == key)
        {
            message_.setText (TRANS ("{key} is the built-in key for \"{action}\": press another, or Esc.")
                                  .replace ("{key}", name)
                                  .replace ("{action}", entry.action),
                              juce::dontSendNotification);
            return;
        }

    auto next = mappings_;
    next.push_back ({ key, pendingTarget_ });

    const auto added = name + " = " + pendingTarget_.getTextDescription()
                     + "   (" + pendingAction_ + ")";

    waitingForKey_ = false;
    pendingAction_.clear();
    commit (next, TRANS ("{added} added.").replace ("{added}", added));
}

bool ShortcutsPanel::keyPressed (const juce::KeyPress& key)
{
    if (! waitingForKey_)
        return false;

    if (key == juce::KeyPress::escapeKey)
    {
        waitingForKey_ = false;
        pendingAction_.clear();
        message_.setText (TRANS ("Nothing added."), juce::dontSendNotification);
        repaint();
        return true;
    }

    finishAdding (key);
    return true;
}

} // namespace phree::m3
