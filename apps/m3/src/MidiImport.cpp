#include "MidiImport.h"

namespace phree::m3
{

std::optional<std::vector<model::Note>> readMidiNotes (const juce::File& file,
                                                       juce::String& error)
{
    error.clear();
    juce::FileInputStream stream (file);

    if (! stream.openedOk())
    {
        error = "cannot open " + file.getFileName();
        return std::nullopt;
    }

    juce::MidiFile midi;

    if (! midi.readFrom (stream, true))
    {
        error = file.getFileName() + " is not a MIDI file";
        return std::nullopt;
    }

    const int ticksPerQuarter = midi.getTimeFormat();

    if (ticksPerQuarter <= 0)
    {
        error = "SMPTE-timed MIDI files are not supported";
        return std::nullopt;
    }

    std::vector<model::Note> notes;

    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence track (*midi.getTrack (t));
        track.updateMatchedPairs();

        for (int i = 0; i < track.getNumEvents(); ++i)
        {
            const auto* event = track.getEventPointer (i);

            if (! event->message.isNoteOn())
                continue;

            const double start = event->message.getTimeStamp() / ticksPerQuarter;
            double length = 0.25;

            if (event->noteOffObject != nullptr)
                length = (event->noteOffObject->message.getTimeStamp()
                          - event->message.getTimeStamp()) / ticksPerQuarter;

            notes.push_back ({ start, length, event->message.getNoteNumber(),
                               event->message.getFloatVelocity() });
        }
    }

    return notes;
}

} // namespace phree::m3
