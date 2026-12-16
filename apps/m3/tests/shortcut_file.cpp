// shortcuts.txt: the file stays the storage, the F1 panel is the editor.

#include "ShortcutFile.h"
#include "Test.h"

#include <cstddef>
#include <string>

using namespace phree::m3;

namespace
{
    juce::KeyPress key (int code, int mods = 0)
    {
        return juce::KeyPress (code, juce::ModifierKeys (mods), 0);
    }
}

// The file the app writes on first run is all comments: nothing in it may turn
// into a mapping, or a fresh install would start with stray keys.
PHREE_TEST (a_shortcuts_file_of_comments_only_parses_to_no_mappings)
{
    const juce::String starter (
        "# PhreeDaw keyboard shortcuts (ADR 0062)\n"
        "# One mapping per line:   your key = built-in key\n"
        "# Keys use JUCE names, e.g. ctrl + D, shift + L, F5, spacebar, cursor left.\n"
        "# Example: make F5 play/stop and ctrl + B duplicate:\n"
        "#   F5 = spacebar\n"
        "#   ctrl + B = ctrl + D\n"
        "# Built-in keys: ctrl + S save, spacebar play/stop, ctrl + Z undo,\n"
        "# delete remove.\n");

    REQUIRE (parseShortcutFile (starter).empty());
    REQUIRE (parseShortcutFile ({}).empty());
}

PHREE_TEST (mapped_lines_parse_through_spaces_and_comments)
{
    const juce::String text (
        "# header\n"
        "\n"
        "   F5   =   spacebar\n"
        "ctrl + B = ctrl + D   # duplicate, moved onto B\n"
        "just noise\n"
        "= ctrl + Z\n"
        "ctrl + K =\n");

    const auto mappings = parseShortcutFile (text);

    REQUIRE_EQ (mappings.size(), (std::size_t) 2);
    REQUIRE_EQ (mappings[0].first.getTextDescription(), juce::String ("F5"));
    REQUIRE_EQ (mappings[0].second.getTextDescription(), juce::String ("spacebar"));
    REQUIRE_EQ (mappings[1].first.getTextDescription(), juce::String ("ctrl + B"));
    REQUIRE_EQ (mappings[1].second.getTextDescription(), juce::String ("ctrl + D"));

    // "ctrl + D" is what the key does: the window reads that character, so a
    // parsed target has to carry it or the remap would never fire.
    REQUIRE_EQ (mappings[1].second.getTextCharacter(), (juce::juce_wchar) 'd');
}

PHREE_TEST (writing_keeps_the_comments_and_round_trips_through_parse)
{
    const juce::String existing (
        "# top\n"
        "F9 = ctrl + D\n"
        "\n"
        "# between\n"
        "ctrl + B = ctrl + D\n"
        "# tail\n");

    const ShortcutMappings mappings {
        { key (juce::KeyPress::F5Key), key (juce::KeyPress::spaceKey) },
        { key ('l', juce::ModifierKeys::shiftModifier), key ('l') },
        { key ('b', juce::ModifierKeys::commandModifier), key ('d', juce::ModifierKeys::commandModifier) }
    };

    const auto written = writeShortcutFile (existing, mappings);

    // Every comment stays, the old keys are gone, one line per mapping.
    REQUIRE (written.contains ("# top"));
    REQUIRE (written.contains ("# between"));
    REQUIRE (written.contains ("# tail"));
    REQUIRE (! written.contains ("F9"));
    REQUIRE (written.contains ("shift + L"));

    const auto readBack = parseShortcutFile (written);
    REQUIRE_EQ (readBack.size(), mappings.size());

    for (std::size_t i = 0; i < readBack.size(); ++i)
    {
        REQUIRE (readBack[i].first == mappings[i].first);
        REQUIRE (readBack[i].second == mappings[i].second);
    }

    // Writing the same list again changes nothing: there is one line per key.
    REQUIRE_EQ (writeShortcutFile (written, mappings), written);

    // A file with comments only takes the mappings after its last line.
    REQUIRE (parseShortcutFile (writeShortcutFile ("# only\n", mappings)) == mappings);

    // An empty file is still a file: the mappings are all there is.
    REQUIRE (parseShortcutFile (writeShortcutFile ({}, mappings)) == mappings);
}

PHREE_TEST (removing_one_mapping_removes_only_its_line)
{
    const ShortcutMappings both {
        { key (juce::KeyPress::F5Key), key (juce::KeyPress::spaceKey) },
        { key ('d', juce::ModifierKeys::commandModifier),
          key ('g', juce::ModifierKeys::commandModifier) }
    };

    const auto written = writeShortcutFile ("# comment\n", both);
    const ShortcutMappings one { both[0] };
    const auto rewritten = writeShortcutFile (written, one);

    const auto readBack = parseShortcutFile (rewritten);

    REQUIRE_EQ (readBack.size(), (std::size_t) 1);
    REQUIRE (readBack[0] == one[0]);
    REQUIRE (rewritten.contains ("# comment"));
    REQUIRE (! rewritten.contains ("ctrl + G"));

    // One comment, one mapping: the removed key left no blank line behind.
    REQUIRE_EQ (juce::StringArray::fromLines (rewritten.trimEnd()).size(), 2);

    // Removing the last one empties the list but keeps the comment.
    const auto none = writeShortcutFile (rewritten, {});
    REQUIRE (parseShortcutFile (none).empty());
    REQUIRE (none.contains ("# comment"));
}

PHREE_TEST (every_remappable_shortcut_has_a_unique_key_that_parses)
{
    const auto shortcuts = remappableShortcuts();

    REQUIRE (shortcuts.size() > 20);

    juce::StringArray seen;

    for (const auto& entry : shortcuts)
    {
        const auto where = entry.action.toStdString() + " (" + entry.keys.toStdString() + ")";

        REQUIRE_MSG (! entry.action.isEmpty(), where);
        REQUIRE_MSG (! entry.keys.isEmpty(), where);
        REQUIRE_MSG (! seen.contains (entry.keys), "duplicate key: " + where);
        seen.add (entry.keys);

        const auto press = juce::KeyPress::createFromDescription (entry.keys);

        REQUIRE_MSG (press.isValid(), "does not parse: " + where);
        REQUIRE_MSG (press.getKeyCode() != 0, "no key code: " + where);
    }

    // The keys the file's own examples and the panel use, by name.
    REQUIRE (seen.contains ("spacebar"));
    REQUIRE (seen.contains ("tab"));
    REQUIRE (seen.contains ("ctrl + D"));
    REQUIRE (seen.contains ("F1"));
}
