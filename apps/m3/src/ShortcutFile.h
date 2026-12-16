#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <utility>
#include <vector>

namespace phree::m3
{

/// "Your key = the built-in key it acts as" (ADR 0062).
using ShortcutMapping = std::pair<juce::KeyPress, juce::KeyPress>;
using ShortcutMappings = std::vector<ShortcutMapping>;

/// One built-in main-window key a person may move elsewhere: `keys` is the JUCE
/// key description the panel shows and the file stores, `action` what it does.
struct RemappableShortcut
{
    juce::String keys;
    juce::String action;
};

/// Every `your key = built-in key` line of shortcuts.txt that names two valid
/// keys, in file order. `#` starts a comment; blank or incomplete lines are
/// skipped. The target key keeps the character it types ("L", "+", "["), which
/// the window's letter shortcuts read; the key mapped away from keeps it empty
/// so it matches the press whatever character comes with it.
[[nodiscard]] ShortcutMappings parseShortcutFile (const juce::String& text);

/// New shortcuts.txt text: every comment and blank line of `existing` stays in
/// place, its mapping lines become one line per mapping (appended when the file
/// had none), written so parseShortcutFile() reads back the same mappings.
[[nodiscard]] juce::String writeShortcutFile (const juce::String& existing,
                                             const ShortcutMappings& mappings);

/// The built-in main-window keys MainComponent::keyPressed handles and a person
/// may move elsewhere, one key per entry. Shift+Tab and M are left out: the
/// window handles them before it reads the map, so a mapping could never reach
/// them.
[[nodiscard]] std::vector<RemappableShortcut> remappableShortcuts();

} // namespace phree::m3
