#pragma once

#include "ShortcutFile.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <vector>

namespace phree::m3
{

/**
    Every keyboard shortcut on one page (F1), and the place the keys are changed.
    Before this the only way to remap was to write a line in shortcuts.txt and
    open it in another program.

    The file is still the storage (ADR 0062): the panel builds the new list and
    hands it to the window, which writes it and reloads, so a change works at
    once. Before this the list was read-only.
*/
class ShortcutsPanel final : public juce::Component
{
public:
    ShortcutsPanel();
    ~ShortcutsPanel() override;

    /// "Open file...": the remap file (shortcuts.txt) keeps doing that job.
    std::function<void()> onChangeKeys;

    /// The mappings the window has loaded; read by refresh().
    std::function<ShortcutMappings()> loadMappings;

    /// A list the panel built. The window writes it through writeShortcutFile
    /// and reloads its map, so the key works without a restart.
    std::function<void (const ShortcutMappings&)> onMappingsChanged;

    /// Reads the mappings again: the file may have been edited by hand since
    /// the panel was last open.
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class MappingRow;

    void rebuildRows();
    void layoutRows();
    void removeMapping (std::size_t index);
    void commit (const ShortcutMappings& next, const juce::String& message);
    /// Picks the action first: the key comes next, from the keyboard.
    void startAdding();
    void finishAdding (const juce::KeyPress& key);
    [[nodiscard]] juce::String actionFor (const juce::KeyPress& builtIn) const;

    juce::TextButton openFileButton_ { TRANS ("Open file...") };
    juce::TextButton addButton_ { TRANS ("Add key") };
    juce::Viewport rowsView_;
    juce::Component rowsContent_;   // declared after the viewport that holds it
    juce::Label message_;
    std::vector<std::unique_ptr<MappingRow>> rows_;
    ShortcutMappings mappings_;

    /// While a key is being recorded: the built-in key it will act as.
    bool waitingForKey_ = false;
    juce::KeyPress pendingTarget_;
    juce::String pendingAction_;

    // paint() and resized() share this layout.
    juce::Rectangle<int> columnsArea_;
    juce::Rectangle<int> headerArea_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShortcutsPanel)
};

} // namespace phree::m3
