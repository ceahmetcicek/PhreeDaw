// A take with no clip to land in, and a transport that runs until Stop: what makes
// a new, empty project something you can press Play and Rec on.

#include "ArrangementPlayer.h"
#include "ContentBank.h"
#include "MidiTake.h"
#include "NoteInstrument.h"
#include "SessionContent.h"
#include "Test.h"

#include <phree/model/Commands.h>
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    constexpr double kSampleRate = 48000.0;
    constexpr double kSamplesPerBeat = 24000.0;   // 120 BPM
    constexpr std::int64_t kBar = 96000;

    struct Scene
    {
        model::Project project;
        model::UndoStack undo;

        Scene()
        {
            undo.execute (std::make_unique<model::SetTempo> (120.0), project);
            undo.execute (std::make_unique<model::SetSampleRate> (kSampleRate), project);

            model::Track midi;
            midi.id = 1;
            midi.name = "MIDI";
            undo.execute (std::make_unique<model::AddTrack> (std::move (midi)), project);

            model::Track audio;
            audio.id = 2;
            audio.name = "Audio";
            audio.audioTrack = true;
            undo.execute (std::make_unique<model::AddTrack> (std::move (audio)), project);
        }

        void addEmptyClip (model::ClipId id, model::PatternId pattern, std::int64_t start, std::int64_t length)
        {
            model::Pattern content;
            content.id = pattern;
            content.lengthBeats = (double) length / kSamplesPerBeat;
            undo.execute (std::make_unique<model::AddPattern> (content), project);

            model::Clip clip;
            clip.id = id;
            clip.content = { model::ContentKind::Pattern, pattern };
            clip.placement = { start, length, 0 };
            undo.execute (std::make_unique<model::AddClip> (1, clip), project);
        }
    };

    /// The one bank entry a clip of `length` samples on pattern 500 needs.
    ContentBank bankForClip (std::int64_t length)
    {
        ContentBank bank;
        ClipContent content;
        content.lengthBeats = (double) length / kSamplesPerBeat;
        content.sample = std::make_shared<dsp::SampleBuffer>();
        bank.set (500, std::move (content));
        return bank;
    }
}

PHREE_TEST (a_take_becomes_a_clip_of_whole_bars)
{
    Scene scene;

    // Starts on bar 3 (beat 8); the last note ends 5.5 beats in, so two bars.
    MidiTake take;
    take.startOpenEnded (8.0);
    take.noteOn (60, 8.5, 0.8f);
    take.noteOff (60, 9.0);
    take.noteOn (64, 13.0, 0.5f);
    take.noteOff (64, 13.5);

    auto made = makeRecordedClip (scene.project, 0, 2 * kBar, kSamplesPerBeat, take);
    REQUIRE (made.command != nullptr);
    scene.undo.execute (std::move (made.command), scene.project);

    const auto* clip = scene.project.findClip (made.clip);
    REQUIRE (clip != nullptr);
    REQUIRE_EQ (clip->placement.start, 2 * kBar);
    REQUIRE_EQ (clip->placement.length, 2 * kBar);

    const auto* pattern = clipPattern (scene.project, *clip);
    REQUIRE (pattern != nullptr);
    REQUIRE_EQ (pattern->notes.size(), (std::size_t) 2);
    REQUIRE (std::abs (pattern->lengthBeats - 8.0) < 1.0e-9);
    REQUIRE (std::abs (pattern->notes[0].beat - 0.5) < 1.0e-9);
    REQUIRE (std::abs (pattern->notes[1].beat - 5.0) < 1.0e-9);
}

PHREE_TEST (a_short_take_is_still_one_bar)
{
    Scene scene;

    MidiTake take;
    take.startOpenEnded (0.0);
    take.noteOn (60, 0.0, 1.0f);
    take.noteOff (60, 0.25);

    auto made = makeRecordedClip (scene.project, 0, 0, kSamplesPerBeat, take);
    REQUIRE (made.command != nullptr);
    scene.undo.execute (std::move (made.command), scene.project);

    REQUIRE_EQ (scene.project.findClip (made.clip)->placement.length, kBar);
}

PHREE_TEST (a_recorded_clip_is_one_undo_step)
{
    Scene scene;
    const auto patternsBefore = scene.project.patterns().size();
    const auto depthBefore = scene.undo.depth();

    MidiTake take;
    take.startOpenEnded (0.0);
    take.noteOn (60, 0.5, 1.0f);
    take.noteOff (60, 1.0);

    auto made = makeRecordedClip (scene.project, 0, 0, kSamplesPerBeat, take);
    scene.undo.execute (std::move (made.command), scene.project);

    REQUIRE_EQ (scene.undo.depth(), depthBefore + 1);
    REQUIRE (scene.project.findClip (made.clip) != nullptr);

    scene.undo.undo (scene.project);

    REQUIRE (scene.project.findClip (made.clip) == nullptr);
    REQUIRE_EQ (scene.project.patterns().size(), patternsBefore);
}

PHREE_TEST (a_recorded_clip_clears_what_it_lands_on)
{
    Scene scene;
    scene.addEmptyClip (50, 500, 0, 4 * kBar);

    // Over bars 2-3 of a four-bar clip: the old clip is split around the take.
    MidiTake take;
    take.startOpenEnded (4.0);
    take.noteOn (60, 4.5, 1.0f);
    take.noteOff (60, 11.0);

    auto made = makeRecordedClip (scene.project, 0, kBar, kSamplesPerBeat, take);
    REQUIRE (made.command != nullptr);
    scene.undo.execute (std::move (made.command), scene.project);

    const auto* clip = scene.project.findClip (made.clip);
    REQUIRE (clip != nullptr);
    REQUIRE_EQ (clip->placement.start, kBar);
    REQUIRE_EQ (clip->placement.length, 2 * kBar);
    REQUIRE_EQ (scene.project.findClip (50)->placement.length, kBar);
    REQUIRE_EQ (scene.project.tracks()[0].clipOrder.size(), (std::size_t) 3);
}

PHREE_TEST (no_clip_from_an_empty_take_or_on_an_audio_track)
{
    Scene scene;
    MidiTake take;
    take.startOpenEnded (0.0);

    REQUIRE (makeRecordedClip (scene.project, 0, 0, kSamplesPerBeat, take).command == nullptr);

    take.noteOn (60, 0.0, 1.0f);
    take.noteOff (60, 1.0);

    REQUIRE (makeRecordedClip (scene.project, 1, 0, kSamplesPerBeat, take).command == nullptr);
    REQUIRE (makeRecordedClip (scene.project, 5, 0, kSamplesPerBeat, take).command == nullptr);
}

PHREE_TEST (an_open_ended_take_never_wraps)
{
    MidiTake take;
    take.startOpenEnded (10.0);

    // Before the origin (the loop came back further than the take began) stays
    // at the start of the clip instead of folding to the far end of the cycle.
    take.noteOn (60, 8.0, 1.0f);
    take.noteOff (60, 8.5);
    REQUIRE (take.lastEndBeat() < 1.0);

    // A key held over a loop wrap: released "before" it was pressed. A plain
    // cycle runs such a note to its end, which here would be thousands of beats.
    take.noteOn (62, 20.0, 1.0f);
    take.noteOff (62, 12.0);
    REQUIRE (take.lastEndBeat() < 11.0);
}

PHREE_TEST (an_empty_arrangement_runs_until_stopped)
{
    Scene scene;
    ContentBank bank;
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (scene.project, bank));
    player.setStopAtEnd (false);
    player.setPlaying (true);

    std::vector<float> left (512), right (512);

    for (int block = 0; block < 20; ++block)
        player.process (left.data(), right.data(), 512);

    REQUIRE (player.isPlaying());
    REQUIRE_EQ (player.positionSamples(), (std::int64_t) 20 * 512);

    player.setPlaying (false);
    player.process (left.data(), right.data(), 512);
    REQUIRE (! player.isPlaying());
}

PHREE_TEST (the_transport_runs_past_the_last_clip_until_stopped)
{
    Scene scene;
    scene.addEmptyClip (50, 500, 0, 1024);
    const auto bank = bankForClip (1024);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (scene.project, bank));
    player.setStopAtEnd (false);
    player.setPlaying (true);

    std::vector<float> left (512), right (512);

    for (int block = 0; block < 8; ++block)
        player.process (left.data(), right.data(), 512);

    REQUIRE (player.isPlaying());
    REQUIRE_EQ (player.positionSamples(), (std::int64_t) 8 * 512);
}

PHREE_TEST (the_transport_starts_where_it_is_when_that_is_the_last_clip_end)
{
    Scene scene;
    scene.addEmptyClip (50, 500, 0, 1024);
    const auto bank = bankForClip (1024);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (scene.project, bank));
    player.setStopAtEnd (false);
    player.setPositionImmediately (1024);
    player.setPlaying (true);

    std::vector<float> left (512), right (512);
    player.process (left.data(), right.data(), 512);

    REQUIRE_EQ (player.positionSamples(), (std::int64_t) 1024 + 512);
}

namespace
{
    class CountingInstrument final : public NoteInstrument
    {
    public:
        CountingInstrument (int& ons, int& resets) : ons_ (ons), resets_ (resets) {}
        void prepare (double, int) override {}
        void reset() noexcept override {}
        void process (float* const* c, int n, int s) noexcept override { for (int i = 0; i < n; ++i) std::fill_n (c[i], s, 0.0f); }
        int latencySamples() const noexcept override { return 0; }
        const char* name() const noexcept override { return "Counting"; }
        void noteOn (std::int64_t, int, float) noexcept override { ++ons_; }
        void noteOff (std::int64_t, int) noexcept override {}
        void allNotesOff() noexcept override { ++resets_; }
        void setPosition (std::int64_t) noexcept override {}

    private:
        int& ons_;
        int& resets_;
    };
}

// Editing notes while playing: no rebuild, no gap, the position carries on.
PHREE_TEST (new_notes_reach_a_running_player_without_a_rebuild)
{
    Scene scene;
    scene.addEmptyClip (50, 500, 0, 4 * kBar);

    ContentBank bank = bankForClip (4 * kBar);
    int ons = 0, resets = 0;

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (scene.project, bank, [&] (const model::Track& track) -> std::unique_ptr<NoteInstrument>
    {
        if (track.audioTrack)
            return nullptr;

        return std::make_unique<CountingInstrument> (ons, resets);
    }));
    player.setStopAtEnd (false);
    player.setPlaying (true);

    std::vector<float> left (512), right (512);

    for (int block = 0; block < 10; ++block)
        player.process (left.data(), right.data(), 512);

    REQUIRE_EQ (ons, 0);
    const auto position = player.positionSamples();
    const int resetsBefore = resets;

    // A note a little ahead of the playhead.
    ContentBank edited;
    ClipContent content;
    content.lengthBeats = 16.0;
    content.sample = bank.find (500)->sample;
    content.notes.push_back ({ (double) (position + 4096) / kSamplesPerBeat, 1.0f, 60 });
    edited.set (500, std::move (content));

    REQUIRE (player.updateClips (scene.project, edited));

    for (int block = 0; block < 20; ++block)
        player.process (left.data(), right.data(), 512);

    REQUIRE_EQ (ons, 1);
    REQUIRE_EQ (player.positionSamples(), position + 20 * 512);
    REQUIRE_EQ (resets, resetsBefore + 1);   // the changed track's notes closed once

    // The next table frees the last one; the same notes close nothing.
    REQUIRE (player.updateClips (scene.project, edited));
    player.process (left.data(), right.data(), 512);
    REQUIRE_EQ (resets, resetsBefore + 1);
}

PHREE_TEST (a_changed_sampler_file_still_asks_for_a_rebuild)
{
    Scene scene;
    scene.addEmptyClip (50, 500, 0, kBar);

    const auto bank = bankForClip (kBar);
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (scene.project, bank));

    REQUIRE (! player.updateClips (scene.project, bankForClip (kBar)));   // another buffer
}

PHREE_TEST (audio_clip_edits_reach_a_running_player_without_a_rebuild)
{
    Scene scene;
    model::UndoStack& undo = scene.undo;

    undo.execute (std::make_unique<model::AddAudioFile> (model::AudioFile { 7, "a.wav", 48000, kSampleRate, 2 }), scene.project);

    model::Clip clip;
    clip.id = 70;
    clip.content = { model::ContentKind::Audio, 7 };
    clip.placement = { 0, 48000, 0 };
    undo.execute (std::make_unique<model::AddClip> (2, clip), scene.project);

    auto buffer = std::make_shared<dsp::SampleBuffer>();
    buffer->sampleRate = kSampleRate;
    buffer->left.assign (48000, 0.5f);
    buffer->right.assign (48000, 0.5f);

    ArrangementPlayer::AudioBank audio;
    audio[7] = buffer;

    ContentBank bank;
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (scene.project, bank, {}, &audio));
    player.setStopAtEnd (false);
    player.setPlaying (true);

    std::vector<float> left (512), right (512);
    player.process (left.data(), right.data(), 512);
    player.process (left.data(), right.data(), 512);
    REQUIRE (left[100] > 0.4f);

    const auto position = player.positionSamples();

    // Moved far ahead: the sound stops at once, the transport does not.
    undo.execute (std::make_unique<model::SetPlacement> (70, model::Placement { 10 * kBar, 48000, 0 }), scene.project);
    REQUIRE (player.updateClips (scene.project, bank, &audio));
    player.process (left.data(), right.data(), 512);

    REQUIRE_EQ (player.positionSamples(), position + 512);
    REQUIRE (std::abs (left[100]) < 1.0e-6f);
    REQUIRE (player.lengthSamples() == 10 * kBar + 48000);
}

PHREE_TEST (first_audio_on_a_track_still_asks_for_a_rebuild)
{
    Scene scene;
    ContentBank bank;
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (scene.project, bank));

    scene.undo.execute (std::make_unique<model::AddAudioFile> (model::AudioFile { 7, "a.wav", 48000, kSampleRate, 2 }), scene.project);

    model::Clip clip;
    clip.id = 70;
    clip.content = { model::ContentKind::Audio, 7 };
    clip.placement = { 0, 48000, 0 };
    scene.undo.execute (std::make_unique<model::AddClip> (2, clip), scene.project);

    auto buffer = std::make_shared<dsp::SampleBuffer>();
    buffer->sampleRate = kSampleRate;
    buffer->left.assign (48000, 0.5f);
    buffer->right.assign (48000, 0.5f);
    ArrangementPlayer::AudioBank audio;
    audio[7] = buffer;

    REQUIRE (! player.updateClips (scene.project, bank, &audio));
}
