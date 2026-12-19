#include "EditNames.h"

#include <cctype>
#include <cstddef>
#include <string_view>
#include <utility>

namespace phree::m3
{

namespace
{
    constexpr std::pair<std::string_view, std::string_view> names[] = {
        // Clips
        { "AddClip", "add clip" },
        { "AddClips", "add clips" },
        { "NewClip", "new clip" },
        { "RemoveClip", "delete clip" },
        { "MoveClip", "move clip" },
        { "MoveClipToTrack", "move clip" },
        { "PlaceClip", "move clip" },
        { "SetPlacement", "move or trim clip" },
        { "SetLoop", "clip loop" },
        { "SetClipContent", "clip audio" },
        { "SetClipMix", "clip gain or fade" },
        { "SetClipWarp", "clip warp" },
        { "ReverseClip", "reverse clip" },
        { "CopyClip", "copy clip" },
        { "SplitClip", "split clip" },
        { "SliceClip", "slice clip" },
        { "JoinClips", "join clips" },
        { "SwitchClipTake", "switch take" },
        { "AddClipTake", "add take" },
        { "DeleteTime", "delete time" },
        { "SplitRange", "split selection" },
        { "SampleToMidi", "sample to MIDI" },

        // Notes and recording
        { "AddPattern", "add notes" },
        { "RemovePattern", "remove notes" },
        { "SetPattern", "edit notes" },
        { "RecordAudio", "record audio" },
        { "RecordMidi", "record MIDI" },
        { "ImportAudio", "import audio" },
        { "ImportMidi", "import MIDI" },
        { "AddAudioFile", "add audio file" },
        { "RemoveAudioFile", "remove audio file" },

        // Tracks
        { "AddTrack", "add track" },
        { "RemoveTrack", "delete track" },
        { "DeleteTrack", "delete track" },
        { "DeleteTracks", "delete tracks" },
        { "MoveTrack", "reorder track" },
        { "GroupTracks", "group tracks" },
        { "RouteToNewGroup", "route to new group" },
        { "SetTrackName", "rename track" },
        { "FreezeTrack", "freeze track" },
        { "UnfreezeTrack", "unfreeze track" },
        { "SetTrackFreeze", "freeze track" },
        { "SetTrackGain", "track volume" },
        { "SetTrackPan", "track pan" },
        { "SetTrackMute", "mute" },
        { "SetTrackSolo", "solo" },
        { "SetTrackOutput", "track output" },
        { "SetTrackSend", "send level" },
        { "SetTrackStrip", "channel strip" },
        { "SetMasterGain", "master volume" },

        // Instruments and devices
        { "SetInstrument", "change instrument" },
        { "SetTrackInstrument", "change instrument" },
        { "SetTrackPluginState", "plugin settings" },
        { "SetTrackInserts", "effects" },
        { "SetTrackArp", "arpeggiator" },
        { "SetTrackMidiFx", "MIDI effects" },
        { "LoadSynthPreset", "load preset" },
        { "LoadInstrumentPreset", "load preset" },

        // Automation
        { "AddAutomationLane", "add automation" },
        { "RemoveAutomationLane", "delete automation" },
        { "SetAutomationLane", "edit automation" },
        { "ClearAutomation", "clear automation" },
        { "SetTrackMidiCCBindings", "MIDI CC mapping" },
        { "MIDI CC", "MIDI CC recording" },

        // Project
        { "SetTempo", "tempo" },
        { "SetTimeSignature", "time signature" },
        { "SetSampleRate", "project sample rate" },
        { "AddMarker", "add marker" },
        { "SetMarker", "edit marker" },
        { "RemoveMarker", "delete marker" },
        { "SetLoopRegion", "loop region" },
        { "CaptureSnapshot", "capture snapshot" },
        { "UpdateSnapshot", "update snapshot" },
        { "DeleteSnapshot", "delete snapshot" },
        { "RecallSnapshot", "recall snapshot" },
    };
}

std::string editDisplayName (const std::string& commandName)
{
    for (const auto& [command, shown] : names)
        if (command == commandName)
            return std::string (shown);

    std::string words;

    for (std::size_t i = 0; i < commandName.size(); ++i)
    {
        const auto c = (unsigned char) commandName[i];

        if (i > 0 && std::isupper (c) != 0 && std::islower ((unsigned char) commandName[i - 1]) != 0)
            words += ' ';

        words += (char) std::tolower (c);
    }

    return words;
}

} // namespace phree::m3
