#include "ShortcutFile.h"

namespace phree::m3
{

namespace
{
    /// JUCE's createFromDescription() throws the typed character away. The
    /// window reads it for the letter keys ("L", "Shift + P", "+", "[", "]"),
    /// so a target key from the file would parse and then never fire. Put it
    /// back for keys whose description is a single printable character; named
    /// keys (Home, End, Insert) share the same code range and keep theirs empty.
    juce::KeyPress withTypedCharacter (const juce::KeyPress& key)
    {
        const int code = key.getKeyCode();

        if (! key.isValid() || key.getTextCharacter() != 0 || code < 33 || code > 175)
            return key;

        const auto last = key.getTextDescription().getLastCharacter();

        if (juce::CharacterFunctions::toUpperCase (last) != (juce::juce_wchar) code)
            return key;

        return juce::KeyPress (code, key.getModifiers(),
                               juce::CharacterFunctions::toLowerCase (last));
    }

    juce::String mappingLine (const ShortcutMapping& mapping)
    {
        return mapping.first.getTextDescription() + " = " + mapping.second.getTextDescription();
    }

    RemappableShortcut remappable (const juce::KeyPress& key, const juce::String& action)
    {
        return { key.getTextDescription(), juce::String (action) };
    }
}

ShortcutMappings parseShortcutFile (const juce::String& text)
{
    ShortcutMappings mappings;

    for (const auto& raw : juce::StringArray::fromLines (text))
    {
        const auto line = raw.upToFirstOccurrenceOf ("#", false, false).trim();
        const int eq = line.indexOfChar ('=');

        if (eq <= 0)
            continue;

        const auto from = juce::KeyPress::createFromDescription (line.substring (0, eq).trim());
        const auto to = withTypedCharacter (
            juce::KeyPress::createFromDescription (line.substring (eq + 1).trim()));

        if (from.isValid() && to.isValid())
            mappings.push_back ({ from, to });
    }

    return mappings;
}

juce::String writeShortcutFile (const juce::String& existing, const ShortcutMappings& mappings)
{
    juce::StringArray lines;
    bool wrote = false;

    for (const auto& raw : juce::StringArray::fromLines (existing))
    {
        const auto trimmed = raw.trim();

        if (trimmed.isEmpty() || trimmed.startsWithChar ('#'))
        {
            lines.add (raw);
            continue;
        }

        // The first old mapping line becomes the whole list; a second one would
        // otherwise leave a key behind that the user just removed.
        if (! wrote)
        {
            for (const auto& mapping : mappings)
                lines.add (mappingLine (mapping));

            wrote = true;
        }
    }

    if (! wrote)
    {
        // Appending to a file that ends in a newline would otherwise leave a
        // blank line between the comments and the keys.
        while (! lines.isEmpty() && lines[lines.size() - 1].trim().isEmpty())
            lines.remove (lines.size() - 1);

        for (const auto& mapping : mappings)
            lines.add (mappingLine (mapping));
    }

    while (! lines.isEmpty() && lines[lines.size() - 1].trim().isEmpty())
        lines.remove (lines.size() - 1);

    return lines.isEmpty() ? juce::String() : lines.joinIntoString ("\n") + "\n";
}

std::vector<RemappableShortcut> remappableShortcuts()
{
    const auto none = juce::ModifierKeys();
    const auto shift = juce::ModifierKeys::shiftModifier;
    const auto ctrl = juce::ModifierKeys::commandModifier;
    const auto ctrlShift = juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier;

    return {
        // Transport and view (MainComponent::keyPressed, after the map).
        remappable (juce::KeyPress (juce::KeyPress::spaceKey), TRANS ("Play / stop")),
        remappable (juce::KeyPress (juce::KeyPress::tabKey), TRANS ("Arrangement / Mixer")),
        remappable (juce::KeyPress (juce::KeyPress::F1Key), TRANS ("This page")),
        remappable (juce::KeyPress (juce::KeyPress::escapeKey), TRANS ("Close a panel")),
        remappable (juce::KeyPress (juce::KeyPress::homeKey), TRANS ("Song start")),
        remappable (juce::KeyPress (juce::KeyPress::endKey), TRANS ("Song end")),
        remappable (juce::KeyPress (juce::KeyPress::leftKey), TRANS ("Playhead back one grid step")),
        remappable (juce::KeyPress (juce::KeyPress::rightKey), TRANS ("Playhead forward one grid step")),
        remappable (juce::KeyPress (juce::KeyPress::upKey), TRANS ("Select the track above")),
        remappable (juce::KeyPress (juce::KeyPress::downKey), TRANS ("Select the track below")),
        remappable (juce::KeyPress ('+', none, 0), TRANS ("Zoom in")),
        remappable (juce::KeyPress ('-', none, 0), TRANS ("Zoom out")),

        // Clips and time.
        remappable (juce::KeyPress ('c', ctrl, 0), TRANS ("Copy clip")),
        remappable (juce::KeyPress ('x', ctrl, 0), TRANS ("Cut clip")),
        remappable (juce::KeyPress ('v', ctrl, 0), TRANS ("Paste clip")),
        remappable (juce::KeyPress ('d', ctrl, 0), TRANS ("Duplicate clip")),
        remappable (juce::KeyPress ('e', ctrl, 0), TRANS ("Split at playhead")),
        remappable (juce::KeyPress ('j', ctrl, 0), TRANS ("Join with the next clip")),
        remappable (juce::KeyPress ('l', ctrl, 0), TRANS ("Loop the selection")),
        remappable (juce::KeyPress ('1', ctrl, 0), TRANS ("Finer grid")),
        remappable (juce::KeyPress ('2', ctrl, 0), TRANS ("Coarser grid")),
        remappable (juce::KeyPress (juce::KeyPress::deleteKey), TRANS ("Delete selection")),
        remappable (juce::KeyPress (juce::KeyPress::backspaceKey), TRANS ("Delete selection")),
        remappable (juce::KeyPress ('l', none, 0), TRANS ("Clip loop on / off")),
        remappable (juce::KeyPress ('l', shift, 0), TRANS ("Loop on / off")),
        remappable (juce::KeyPress ('p', shift, 0), TRANS ("Punch on / off")),
        remappable (juce::KeyPress ('m', shift, 0), TRANS ("Remove the nearest marker")),
        remappable (juce::KeyPress ('i', none, 0), TRANS ("Loop start at playhead")),
        remappable (juce::KeyPress ('o', none, 0), TRANS ("Loop end at playhead")),
        remappable (juce::KeyPress ('[', none, 0), TRANS ("Loop start edge at playhead")),
        remappable (juce::KeyPress (']', none, 0), TRANS ("Loop end edge at playhead")),
        remappable (juce::KeyPress (juce::KeyPress::leftKey, ctrl, 0), TRANS ("Previous marker")),
        remappable (juce::KeyPress (juce::KeyPress::rightKey, ctrl, 0), TRANS ("Next marker")),

        // Tracks.
        remappable (juce::KeyPress ('t', ctrl, 0), TRANS ("New audio track")),
        remappable (juce::KeyPress ('t', ctrlShift, 0), TRANS ("New MIDI track")),
        remappable (juce::KeyPress ('g', ctrl, 0), TRANS ("Group selected tracks")),
        remappable (juce::KeyPress ('g', ctrlShift, 0), TRANS ("Ungroup")),

        // Project.
        remappable (juce::KeyPress ('s', ctrl, 0), TRANS ("Save")),
        remappable (juce::KeyPress ('z', ctrl, 0), TRANS ("Undo")),
        remappable (juce::KeyPress ('z', ctrlShift, 0), TRANS ("Redo")),
        remappable (juce::KeyPress ('y', ctrl, 0), TRANS ("Redo")),
    };
}

} // namespace phree::m3
