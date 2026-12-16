#pragma once

// A representative arrangement for tests that paint ArrangementView without a
// window: audio clips with stereo peaks, looping pattern clips, a group, two
// returns, markers, a transport loop and one automation lane.

#include "ArrangementView.h"

#include <phree/model/Commands.h>
#include <phree/model/Pattern.h>
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace phree::m3::test
{

struct ArrangementScene
{
    static constexpr double sampleRate = 48000.0;
    static constexpr std::int64_t barSamples = 96000;   // 120 BPM, 4/4
    static constexpr int barsPerClip = 8;
    static constexpr int samplesPerPeak = 256;

    model::Project project;
    std::int64_t lengthSamples = 0;
    std::map<model::AudioFileId, std::vector<float>> peaksLeft;
    std::map<model::AudioFileId, std::vector<float>> peaksRight;
    std::vector<float> levels;
    std::vector<float> holds;
    float masterLevel = 0.0f;
    float masterHold = 0.0f;
    model::TrackId automatedTrack = 0;

    explicit ArrangementScene (int normalTracks, bool withClips = true)
    {
        model::UndoStack undo;

        undo.execute (std::make_unique<model::SetTimeSignature> (model::TimeSignature { 4, 4 }), project);
        undo.execute (std::make_unique<model::SetTempo> (120.0), project);
        undo.execute (std::make_unique<model::SetSampleRate> (sampleRate), project);

        const auto groupId = (model::TrackId) (normalTracks + 1);
        const auto returnA = (model::TrackId) (normalTracks + 2);
        const auto returnB = (model::TrackId) (normalTracks + 3);

        for (int index = 0; index < normalTracks; ++index)
        {
            const auto id = (model::TrackId) (index + 1);
            const bool audio = index % 2 == 1;

            model::Track track;
            track.id = id;
            track.name = (audio ? "Audio " : "Synth ") + std::to_string (index + 1);
            track.kind = model::TrackKind::normal;
            track.audioTrack = audio;
            track.output = index < 4 ? groupId : 0;
            track.sends.push_back ({ returnA, 0.25 });
            track.sends.push_back ({ returnB, 0.1 });

            if (index == 0)
            {
                model::AutomationLane lane;
                lane.id = 500;
                lane.parameter = "volume";
                lane.points = { { 0, -12.0, model::AutomationInterpolation::Linear },
                                { barSamples * 8, 0.0, model::AutomationInterpolation::Linear },
                                { barSamples * 16, -6.0, model::AutomationInterpolation::Linear } };
                track.automationLanes.push_back (std::move (lane));
                automatedTrack = id;
            }

            undo.execute (std::make_unique<model::AddTrack> (std::move (track)), project);
        }

        for (const auto& [id, name, kind] : { std::tuple { groupId, "Group", model::TrackKind::group },
                                              std::tuple { returnA, "Reverb", model::TrackKind::returnTrack },
                                              std::tuple { returnB, "Delay", model::TrackKind::returnTrack } })
        {
            model::Track track;
            track.id = id;
            track.name = name;
            track.kind = kind;
            undo.execute (std::make_unique<model::AddTrack> (std::move (track)), project);
        }

        // Four clips a track, end to end with a bar's gap, so a clip boundary
        // and an empty stretch both pass under the playhead.
        model::ClipId nextClip = 1000;

        for (int index = 0; withClips && index < normalTracks; ++index)
        {
            const auto id = (model::TrackId) (index + 1);
            const bool audio = index % 2 == 1;

            model::ContentRef content;

            if (audio)
            {
                const auto fileId = (model::AudioFileId) (2000 + index);
                const auto length = barSamples * barsPerClip;
                undo.execute (std::make_unique<model::AddAudioFile> (
                    model::AudioFile { fileId, "audio_" + std::to_string (index) + ".wav",
                                       length, sampleRate, 2 }), project);
                makePeaks (fileId, length, index);
                content = { model::ContentKind::Audio, fileId };
            }
            else
            {
                model::Pattern pattern;
                pattern.id = (model::PatternId) (3000 + index);
                pattern.lengthBeats = 16.0;

                for (int note = 0; note < 32; ++note)
                    pattern.notes.push_back ({ (double) note * 0.5, 0.45,
                                               48 + (note * 7 + index * 3) % 24, 0.8f });

                undo.execute (std::make_unique<model::AddPattern> (pattern), project);
                content = { model::ContentKind::Pattern, pattern.id };
            }

            for (int part = 0; part < 4; ++part)
            {
                model::Clip clip;
                clip.id = nextClip++;
                clip.content = content;
                clip.placement = { barSamples * (barsPerClip + 1) * part, barSamples * barsPerClip, 0 };
                undo.execute (std::make_unique<model::AddClip> (id, clip), project);
                lengthSamples = std::max (lengthSamples, clip.placement.start + clip.placement.length);
            }
        }

        undo.execute (std::make_unique<model::AddMarker> (model::Marker { 1, barSamples * 2, "Verse" }), project);
        undo.execute (std::make_unique<model::AddMarker> (model::Marker { 2, barSamples * 10, "Chorus" }), project);

        const auto tracks = project.tracks().size();
        levels.assign (tracks, 0.0f);
        holds.assign (tracks, 0.0f);
    }

    /// Wires the callbacks the window normally provides.
    void attach (ArrangementView& view)
    {
        view.audioSamplesPerPeak = samplesPerPeak;
        view.audioPeaks = [this] (model::AudioFileId id, bool right) -> const std::vector<float>*
        {
            const auto& all = right ? peaksRight : peaksLeft;
            const auto found = all.find (id);
            return found != all.end() ? &found->second : nullptr;
        };
        view.audioName = [] (model::AudioFileId id) { return "audio " + juce::String ((int) id); };
        view.instrumentName = [] (const std::string& key) { return juce::String (key); };
        view.trackLevel = [this] (int track, bool right)
        {
            return levels[(std::size_t) track] * (right ? 0.8f : 1.0f);
        };
        view.trackHold = [this] (int track, bool right)
        {
            return holds[(std::size_t) track] * (right ? 0.8f : 1.0f);
        };
        view.masterLevelLeft = [this] { return masterLevel; };
        view.masterLevelRight = [this] { return masterLevel * 0.9f; };
        view.masterHoldLeft = [this] { return masterHold; };
        view.masterHoldRight = [this] { return masterHold * 0.9f; };

        view.setProject (&project, sampleRate, lengthSamples);
        view.setLoopRegion (true, barSamples * 4, barSamples * 12);
        view.setAutomationShown (automatedTrack, "volume");
    }

    /// One 30 Hz window tick's worth of meter movement. Deterministic: every
    /// run paints exactly the same frames.
    void moveMeters (int frame)
    {
        for (std::size_t track = 0; track < levels.size(); ++track)
        {
            levels[track] = 0.45f + 0.4f * std::sin ((float) frame * 0.31f + (float) track);
            holds[track] = std::max (levels[track], holds[track] - 0.01f);
        }

        masterLevel = 0.6f + 0.3f * std::sin ((float) frame * 0.23f);
        masterHold = std::max (masterLevel, masterHold - 0.01f);
    }

private:
    void makePeaks (model::AudioFileId id, std::int64_t length, int seed)
    {
        const auto count = (std::size_t) (length / samplesPerPeak);
        auto& left = peaksLeft[id];
        auto& right = peaksRight[id];
        left.resize (count);
        right.resize (count);

        for (std::size_t i = 0; i < count; ++i)
        {
            const auto t = (float) i;
            const auto beat = std::fmod (t, 94.0f) / 94.0f;     // a transient every beat
            const auto envelope = 0.15f + 0.8f * (1.0f - beat) * (1.0f - beat);
            left[i] = envelope * (0.7f + 0.3f * std::sin (t * 0.13f + (float) seed));
            right[i] = envelope * (0.6f + 0.3f * std::cos (t * 0.09f + (float) seed));
        }
    }
};

/// Records what a component asked to repaint instead of reaching a peer, so a
/// test sees the same damage a window would.
class RepaintRecorder final : public juce::CachedComponentImage
{
public:
    struct Damage
    {
        bool all = false;
        juce::RectangleList<int> areas;
    };

    explicit RepaintRecorder (Damage& damage) : damage_ (damage) {}

    void paint (juce::Graphics&) override {}
    bool invalidateAll() override { damage_.all = true; return false; }
    bool invalidate (const juce::Rectangle<int>& area) override { damage_.areas.add (area); return false; }
    void releaseResources() override {}

private:
    Damage& damage_;
};

} // namespace phree::m3::test
