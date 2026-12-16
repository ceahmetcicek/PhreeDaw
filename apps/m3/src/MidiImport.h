#pragma once

#include <phree/model/Pattern.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <optional>
#include <vector>

namespace phree::m3
{

/**
    Reads the notes of a Standard MIDI File (type 0 or 1), all tracks and
    channels merged, as beats from the start of the file. Message thread.

    Ticks are converted with the file's ticks-per-quarter-note, so positions
    are musical and the file's own tempo map is ignored (the project tempo
    decides how fast it plays). SMPTE-timed files are rejected. A note-on
    without a matching note-off gets a sixteenth. Returns nullopt with `error`
    for unreadable files.
*/
[[nodiscard]] std::optional<std::vector<model::Note>> readMidiNotes (const juce::File&,
                                                                     juce::String& error);

} // namespace phree::m3
