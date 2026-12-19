// M3 headless tests: arrangement placement, editing, devices.

#include "ArrangementPlayer.h"
#include "MidiArp.h"
#include "MidiFx.h"
#include <phree/engine/ClickSource.h>
#include "ArrangementRender.h"
#include "SampleInstrument.h"
#include "Sidechain.h"
#include "Warp.h"
#include "LiveMidi.h"
#include "MidiTake.h"
#include "MidiCC.h"
#include "PatternEdit.h"
#include "GenerateEdit.h"
#include "RangeEdit.h"
#include "SliceEdit.h"
#include "RecordingInput.h"
#include "TakePlan.h"
#include "TrackFreeze.h"
#include "SandboxBridge.h"
#include "SessionSave.h"
#include "ProjectClose.h"
#include "SessionContent.h"
#include "AudioClipNode.h"
#include "AudioPool.h"

#include "Test.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include "ContentBank.h"
#include <phree/model/Commands.h>
#include <phree/model/Persistence.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace phree;
using namespace phree::m3;
using namespace phree::test;

#include "RenderHash.h"

/// See golden_project_renders_to_the_pinned_hash.
static constexpr std::uint64_t kGoldenHash = 0xb15e37645ee81929ull;

namespace
{
    constexpr double kSampleRate = 48000.0;
    constexpr double kTempo = 120.0;
    constexpr std::int64_t kSamplesPerBeat = 24'000;
    constexpr std::int64_t kBar = kSamplesPerBeat * 4;

    void addTrack (model::Project& project, model::UndoStack& undo,
                   model::TrackId id, const char* name)
    {
        model::Track track;
        track.id = id;
        track.name = name;
        undo.execute (std::make_unique<model::AddTrack> (std::move (track)), project);
    }

    void addPulseContent (m3::ContentBank& bank, std::uint64_t id,
                          double lengthBeats = 4.0)
    {
        m3::ClipContent content;
        content.lengthBeats = lengthBeats;
        content.rootNote = 60;
        content.sample = m3::makePulseBuffer (kSampleRate);
        content.notes = { { 0.0, 1.0f, 60 } };
        bank.set (id, std::move (content));
    }

    /// Two seconds of a flat tone. A clip is one bar long, so by the
    /// time Stop lands the voice is still deep inside the sample: a stop that
    /// clears the player's bookkeeping but never reaches the sampler leaves
    /// it audible for another 1.9 s.
    void addSustainedContent (m3::ContentBank& bank, std::uint64_t id)
    {
        m3::ClipContent content;
        content.lengthBeats = 4.0;
        content.rootNote = 60;

        auto buffer = std::make_shared<dsp::SampleBuffer>();
        buffer->sampleRate = kSampleRate;
        buffer->left.assign ((std::size_t) (kSampleRate * 2.0), 0.5f);
        buffer->right = buffer->left;
        content.sample = std::move (buffer);
        content.notes = { { 0.0, 1.0f, 60 } };
        bank.set (id, std::move (content));
    }

    /// Two pulses per four-beat cycle (beats 0 and 2), so a loop [1, 3) can be
    /// distinguished from the full cycle: it may only sound on beat 2.
    void addTwoNoteContent (m3::ContentBank& bank, std::uint64_t id)
    {
        m3::ClipContent content;
        content.lengthBeats = 4.0;
        content.rootNote = 60;
        content.sample = m3::makePulseBuffer (kSampleRate);
        content.notes = { { 0.0, 1.0f, 60 }, { 2.0, 1.0f, 60 } };
        bank.set (id, std::move (content));
    }

    void addTimedClip (model::Project& project, model::UndoStack& undo,
                       model::TrackId track, model::ClipId clipId,
                       std::uint64_t contentId,
                       std::int64_t start, std::int64_t length)
    {
        model::Clip clip;
        clip.id = clipId;
        clip.content.kind = model::ContentKind::Pattern;
        clip.content.id = contentId;
        clip.placement.start = start;
        clip.placement.length = length;

        undo.execute (std::make_unique<model::AddClip> (track, clip), project);
    }

    struct ArrangementFixture
    {
        ArrangementPlayer player;
        std::vector<float> left;
        std::vector<float> right;
        int block = 512;   // deliberately not aligned to the 96000 bar
        std::int64_t rendered = 0;

        ArrangementFixture()
        {
            player.prepare (kSampleRate, block);
            left.assign ((std::size_t) block, 0.0f);
            right.assign ((std::size_t) block, 0.0f);
        }

        void processOne (int samples = -1)
        {
            const int chunk = samples > 0 ? samples : block;
            player.process (left.data(), right.data(), chunk);
            rendered += chunk;
        }

        void renderFor (std::int64_t samples)
        {
            const auto target = rendered + samples;

            while (rendered < target)
                processOne ((int) std::min<std::int64_t> (block, target - rendered));
        }

        [[nodiscard]] std::int64_t firstNonZero (std::int64_t maxSamples)
        {
            const auto target = rendered + maxSamples;

            while (rendered < target)
            {
                player.process (left.data(), right.data(), block);

                for (int i = 0; i < block; ++i)
                    if (std::abs (left[(std::size_t) i]) > 1.0e-9f
                        || std::abs (right[(std::size_t) i]) > 1.0e-9f)
                    {
                        const auto found = rendered + i;
                        rendered += block;
                        return found;
                    }

                rendered += block;
            }

            return -1;
        }

        [[nodiscard]] bool hasNonZeroInRange (std::int64_t start, std::int64_t end)
        {
            if (rendered > start)
                return false;

            renderFor (start - rendered);

            while (rendered < end)
            {
                const int chunk = (int) std::min<std::int64_t> (block, end - rendered);
                player.process (left.data(), right.data(), chunk);

                for (int i = 0; i < chunk; ++i)
                    if (std::abs (left[(std::size_t) i]) > 1.0e-9f
                        || std::abs (right[(std::size_t) i]) > 1.0e-9f)
                        return true;

                rendered += chunk;
            }

            return false;
        }
    };

    void addBus (model::Project& project, model::UndoStack& undo, model::TrackId id,
                 model::TrackKind kind, const char* name)
    {
        model::Track track;
        track.id = id;
        track.kind = kind;
        track.name = name;
        undo.execute (std::make_unique<model::AddTrack> (std::move (track)), project);
    }

    /// Half a second of DC, so a routing change can be measured after the
    /// GainNode's 5 ms ramp instead of only on the first pulse sample.
    void addSteadyContent (m3::ContentBank& bank, std::uint64_t id,
                           float value = 0.5f, std::size_t frames = 24'000)
    {
        m3::ClipContent content;
        content.lengthBeats = 4.0;
        content.rootNote = 60;

        auto sample = std::make_shared<dsp::SampleBuffer>();
        sample->sampleRate = kSampleRate;
        sample->left.assign (frames, value);
        sample->right.assign (frames, value);

        content.sample = std::move (sample);
        content.notes = { { 0.0, 1.0f, 60 } };
        bank.set (id, std::move (content));
    }

    std::pair<float, float> arrangementPeaks (const model::Project& project,
                                              const m3::ContentBank& bank,
                                              int blocks = 4)
    {
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);

        if (! player.build (project, bank))
            return { -1.0f, -1.0f };

        player.setPlaying (true);

        std::vector<float> left ((std::size_t) 512, 0.0f);
        std::vector<float> right ((std::size_t) 512, 0.0f);
        float peakL = 0.0f, peakR = 0.0f;

        for (int b = 0; b < blocks; ++b)
        {
            player.process (left.data(), right.data(), 512);

            for (int i = 0; i < 512; ++i)
            {
                peakL = std::max (peakL, std::abs (left[(std::size_t) i]));
                peakR = std::max (peakR, std::abs (right[(std::size_t) i]));
            }
        }

        return { peakL, peakR };
    }

    float arrangementPeak (const model::Project& project, const m3::ContentBank& bank,
                           int blocks = 4)
    {
        const auto peaks = arrangementPeaks (project, bank, blocks);
        return std::max (peaks.first, peaks.second);
    }

}













PHREE_TEST (arrangement_plays_a_clip_at_its_placement)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addPulseContent (bank, 1);

    // Arrangement playback must find the clip from placement, which is the
    // point of the single model.
    addTimedClip (project, undo, 1, 1, 1, kBar, kBar);

    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank));
    REQUIRE_EQ (fixture.player.trackCount(), 1);
    REQUIRE_EQ (fixture.player.lengthSamples(), 2 * kBar);

    fixture.player.setPlaying (true);
    REQUIRE_EQ (fixture.firstNonZero (3 * kBar), kBar);
    REQUIRE_EQ (fixture.player.activeClipId (0), (model::ClipId) 1);
}

// ------------------------------------------------------------------ routing
// ADR 0047: groups are summing points, returns are send destinations, sends
// are post-fader. These tests drive the real graph, not the model helpers.

PHREE_TEST (routing_group_mute_silences_its_children)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addBus (project, undo, 2, model::TrackKind::group, "Drums");
    addSteadyContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);
    undo.execute (std::make_unique<model::SetTrackOutput> (1, 2), project);

    REQUIRE_EQ (project.findTrack (1)->output, (model::TrackId) 2);
    REQUIRE (arrangementPeak (project, bank) > 0.4f);

    // The child itself is not muted; the ancestor is. Its fader is built at 0,
    // so nothing reaches the group and nothing reaches the master.
    undo.execute (std::make_unique<model::SetTrackMute> (2, true), project);
    REQUIRE (! project.trackAudible (1));
    REQUIRE (arrangementPeak (project, bank) < 1.0e-6f);
}

PHREE_TEST (routing_solo_keeps_the_bus_open_for_a_soloed_child)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Left");
    addTrack (project, undo, 2, "Right");
    addBus (project, undo, 3, model::TrackKind::group, "Bus");
    addSteadyContent (bank, 1);
    addSteadyContent (bank, 2);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);
    addTimedClip (project, undo, 2, 2, 2, 0, kBar);

    undo.execute (std::make_unique<model::SetTrackPan> (1, -1.0), project);
    undo.execute (std::make_unique<model::SetTrackPan> (2, 1.0), project);
    undo.execute (std::make_unique<model::SetTrackOutput> (1, 3), project);
    undo.execute (std::make_unique<model::SetTrackOutput> (2, 3), project);

    // Solo the group: both children pass and both channels carry signal.
    undo.execute (std::make_unique<model::SetTrackSolo> (3, true), project);
    REQUIRE (project.trackAudible (1));
    REQUIRE (project.trackAudible (2));

    auto peaks = arrangementPeaks (project, bank);
    REQUIRE (peaks.first > 0.4f);
    REQUIRE (peaks.second > 0.4f);

    // Solo one child instead: the bus must stay open for it (an ancestor of a
    // soloed track counts as soloed), and the other child must go silent.
    undo.execute (std::make_unique<model::SetTrackSolo> (3, false), project);
    undo.execute (std::make_unique<model::SetTrackSolo> (1, true), project);
    REQUIRE (project.trackAudible (1));
    REQUIRE (! project.trackAudible (2));

    peaks = arrangementPeaks (project, bank);
    REQUIRE (peaks.first > 0.4f);
    REQUIRE (peaks.second < 1.0e-6f);
}

PHREE_TEST (routing_send_is_post_fader_and_moves_live)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Source");
    addBus (project, undo, 2, model::TrackKind::group, "Quiet");
    addBus (project, undo, 3, model::TrackKind::returnTrack, "Reverb");
    addSteadyContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    undo.execute (std::make_unique<model::SetTrackOutput> (1, 2), project);
    undo.execute (std::make_unique<model::SetTrackSend> (1, 3, 1.0), project);

    // The direct path is 60 dB down, so whatever is heard is the send only.
    // (Muting the group would silence the child's send too - a muted ancestor
    // silences the whole branch, ADR 0047.)
    undo.execute (std::make_unique<model::SetTrackGain> (2, model::minTrackGainDb),
                  project);

    // The direct path is 60 dB down, so whatever is heard is the send only.
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank));
    player.setPlaying (true);

    std::vector<float> left ((std::size_t) 512, 0.0f);
    std::vector<float> right ((std::size_t) 512, 0.0f);

    const auto renderPeak = [&] (int blocks)
    {
        float peak = 0.0f;

        for (int b = 0; b < blocks; ++b)
        {
            player.process (left.data(), right.data(), 512);

            for (int i = 0; i < 512; ++i)
                peak = std::max (peak, std::max (std::abs (left[(std::size_t) i]),
                                                 std::abs (right[(std::size_t) i])));
        }

        return peak;
    };

    REQUIRE (renderPeak (4) > 0.4f);   // 0.5 DC through a unity send

    // Post-fader: pulling the source fader down kills the send too.
    player.setTrackGainDb (1, model::minTrackGainDb);
    (void) renderPeak (2);             // 5 ms ramp
    REQUIRE (renderPeak (4) < 0.01f);

    // Live send level: the same atomic node the mixer drags.
    player.setTrackSendGain (1, 3, 0.0);
    (void) renderPeak (2);
    REQUIRE (renderPeak (4) < 1.0e-6f);
}


PHREE_TEST (routing_silence_is_live_and_restores_the_fader)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addSteadyContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);
    undo.execute (std::make_unique<model::SetTrackGain> (1, -6.0206), project);  // half

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank));
    player.setPlaying (true);

    std::vector<float> left ((std::size_t) 512, 0.0f);
    std::vector<float> right ((std::size_t) 512, 0.0f);

    const auto renderPeak = [&] (int blocks)
    {
        float peak = 0.0f;

        for (int b = 0; b < blocks; ++b)
        {
            player.process (left.data(), right.data(), 512);

            for (int i = 0; i < 512; ++i)
                peak = std::max (peak, std::max (std::abs (left[(std::size_t) i]),
                                                 std::abs (right[(std::size_t) i])));
        }

        return peak;
    };

    REQUIRE (std::abs (renderPeak (4) - 0.25f) < 0.01f);

    // Mute in the mixer: the fader goes to exactly 0 without a rebuild, so
    // the transport keeps running and post-fader sends die too.
    player.setTrackSilenced (1, true);
    (void) renderPeak (2);             // 5 ms ramp
    REQUIRE (renderPeak (4) < 1.0e-6f);

    // Unmute: the stored fader value comes back, not 0 dB.
    player.setTrackSilenced (1, false);
    (void) renderPeak (2);
    REQUIRE (std::abs (renderPeak (4) - 0.25f) < 0.01f);
}

PHREE_TEST (routing_silence_restores_an_automated_fader_to_neutral)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addSteadyContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    // Volume automation replaces the static fader (ADR 0034); the static
    // -12 dB must not leak back in when the track is unsilenced.
    undo.execute (std::make_unique<model::SetTrackGain> (1, -12.0), project);
    undo.execute (std::make_unique<model::AddAutomationLane> (
        1, model::AutomationLane { 1, "volume",
             { { 0, 0.0, model::AutomationInterpolation::Linear } } }), project);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank));
    player.setPlaying (true);

    std::vector<float> left ((std::size_t) 512, 0.0f);
    std::vector<float> right ((std::size_t) 512, 0.0f);

    const auto renderPeak = [&] (int blocks)
    {
        float peak = 0.0f;

        for (int b = 0; b < blocks; ++b)
        {
            player.process (left.data(), right.data(), 512);

            for (int i = 0; i < 512; ++i)
                peak = std::max (peak, std::max (std::abs (left[(std::size_t) i]),
                                                 std::abs (right[(std::size_t) i])));
        }

        return peak;
    };

    REQUIRE (std::abs (renderPeak (4) - 0.5f) < 0.01f);

    player.setTrackSilenced (1, true);
    (void) renderPeak (2);
    REQUIRE (renderPeak (4) < 1.0e-6f);

    player.setTrackSilenced (1, false);
    (void) renderPeak (2);
    REQUIRE (std::abs (renderPeak (4) - 0.5f) < 0.01f);
}

PHREE_TEST (arrangement_repeats_content_inside_a_longer_clip)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addPulseContent (bank, 1, 1.0);   // one-beat note cycle
    addTimedClip (project, undo, 1, 1, 1, kSamplesPerBeat, 2 * kSamplesPerBeat);

    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank));
    fixture.player.setPlaying (true);

    REQUIRE_EQ (fixture.firstNonZero (4 * kSamplesPerBeat), kSamplesPerBeat);
    REQUIRE_EQ (fixture.firstNonZero (4 * kSamplesPerBeat), 2 * kSamplesPerBeat);
}

PHREE_TEST (arrangement_seek_moves_the_playhead_while_stopped)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addPulseContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, 0, 2 * kBar);

    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank));

    fixture.player.requestSeek (kBar);
    fixture.processOne();

    REQUIRE_EQ (fixture.player.positionSamples(), kBar);
    REQUIRE (! fixture.player.isPlaying());
    REQUIRE_EQ (fixture.player.activeClipId (0), (model::ClipId) 1);

    // Processed samples are now absolute, not the old counter's 512.
    fixture.rendered = kBar;
    fixture.player.setPlaying (true);
    REQUIRE_EQ (fixture.firstNonZero (kBar / 2), kBar);
}

PHREE_TEST (arrangement_stops_at_the_end_of_the_last_clip)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addPulseContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank));
    fixture.player.setPlaying (true);

    REQUIRE_EQ (fixture.firstNonZero (10'000), 0);
    REQUIRE (! fixture.hasNonZeroInRange (kBar, 2 * kBar));
    REQUIRE (! fixture.player.isPlaying());
    REQUIRE_EQ (fixture.player.positionSamples(), kBar);
}

PHREE_TEST (demo_arrangement_spans_the_four_scenes)
{
    auto session = makeDemoProject (kSampleRate);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (session.project, session.bank));
    REQUIRE_EQ (player.trackCount(), numDemoTracks);

    const auto bar = (std::int64_t) std::llround (
        kSampleRate * 60.0 / 124.0 * 4.0);
    REQUIRE_EQ (player.lengthSamples(), 4 * bar);
    REQUIRE_EQ (player.activeClipId (0), (model::ClipId) 1);

    player.requestSeek (bar);
    std::vector<float> left (512, 0.0f), right (512, 0.0f);
    player.process (left.data(), right.data(), 512);

    REQUIRE_EQ (player.positionSamples(), bar);
    REQUIRE_EQ (player.activeClipId (0), (model::ClipId) 2);
}

PHREE_TEST (arrangement_rebuild_after_move_keeps_position_and_new_span)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addPulseContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, kBar, kBar);   // [bar, 2 bar)

    ArrangementPlayer first;
    first.prepare (kSampleRate, 512);
    REQUIRE (first.build (project, bank));
    REQUIRE_EQ (first.lengthSamples(), 2 * kBar);

    first.setPlaying (true);
    first.requestSeek (kBar + kSamplesPerBeat);

    std::vector<float> left (512, 0.0f), right (512, 0.0f);
    first.process (left.data(), right.data(), 512);

    const auto position = first.positionSamples();
    REQUIRE_EQ (position, kBar + kSamplesPerBeat + 512);

    // What MainComponent::applyArrangementEdit does: the model changes through
    // a command, then the owner rebuilds the player at the held position.
    undo.execute (std::make_unique<model::SetPlacement> (
                      (model::ClipId) 1, model::Placement { 2 * kBar, kBar }),
                  project);
    REQUIRE_EQ (project.findClip (1)->placement.start, 2 * kBar);

    ArrangementPlayer second;
    second.prepare (kSampleRate, 512);
    REQUIRE (second.build (project, bank));
    REQUIRE_EQ (second.lengthSamples(), 3 * kBar);

    second.setPositionImmediately (position);
    REQUIRE_EQ (second.positionSamples(), position);
    REQUIRE_EQ (second.activeClipId (0), (model::ClipId) 0); // gap now

    second.setPlaying (true);
    second.process (left.data(), right.data(), 512);
    REQUIRE_MSG (second.isPlaying(), "a rebuilt player must resume playing");

    // The moved clip must sound at its new start, not the old one.
    second.requestSeek (2 * kBar);
    second.process (left.data(), right.data(), 512);

    bool heard = false;

    for (int i = 0; i < 512; ++i)
        heard = heard || std::abs (left[(std::size_t) i]) > 1.0e-9f
                      || std::abs (right[(std::size_t) i]) > 1.0e-9f;

    REQUIRE_MSG (heard, "the clip must play at its new placement after rebuild");
    REQUIRE_EQ (second.activeClipId (0), (model::ClipId) 1);
}

PHREE_TEST (arrangement_rebuild_after_trim_shortens_the_arrangement)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addPulseContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, kBar, kBar);   // [bar, 2 bar)

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank));
    REQUIRE_EQ (player.lengthSamples(), 2 * kBar);

    // Trim the right edge to half a bar; the start is unchanged.
    undo.execute (std::make_unique<model::SetPlacement> (
                      (model::ClipId) 1, model::Placement { kBar, kBar / 2 }),
                  project);

    ArrangementPlayer rebuilt;
    rebuilt.prepare (kSampleRate, 512);
    REQUIRE (rebuilt.build (project, bank));
    REQUIRE_EQ (rebuilt.lengthSamples(), kBar + kBar / 2);

    std::vector<float> left (512, 0.0f), right (512, 0.0f);
    rebuilt.requestSeek (kBar);
    rebuilt.process (left.data(), right.data(), 512);
    REQUIRE_EQ (rebuilt.positionSamples(), kBar);
    REQUIRE_EQ (rebuilt.activeClipId (0), (model::ClipId) 1);
}

PHREE_TEST (arrangement_reads_the_edited_placement)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addPulseContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    // The edit a timeline drag commits: move the clip one bar right and
    // shorten it, both through the model command.
    undo.execute (std::make_unique<model::SetPlacement> (
                      (model::ClipId) 1, model::Placement { kBar, kBar / 2 }),
                  project);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 256);
    REQUIRE (player.build (project, bank));
    REQUIRE_EQ (player.lengthSamples(), kBar + kBar / 2);

    player.setPositionImmediately (kBar);
    REQUIRE_EQ (player.positionSamples(), kBar);
    REQUIRE_EQ (player.activeClipId (0), (model::ClipId) 1);

    player.setPlaying (true);
    std::vector<float> left (256, 0.0f), right (256, 0.0f);
    bool heard = false;

    for (int block = 0; block < 4 && ! heard; ++block)
    {
        player.process (left.data(), right.data(), 256);

        for (int i = 0; i < 256; ++i)
            heard = heard || std::abs (left[(std::size_t) i]) > 1.0e-9f;
    }

    REQUIRE_MSG (heard, "the moved clip must sound from its new placement");
}

PHREE_TEST (arrangement_rejects_mixed_samples_on_one_track)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addPulseContent (bank, 1);
    addPulseContent (bank, 2);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);
    addTimedClip (project, undo, 1, 2, 2, kBar, kBar);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 256);
    REQUIRE (! player.build (project, bank));
}



PHREE_TEST (arrangement_clip_loop_repeats_the_slice_inside_placement)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addTwoNoteContent (bank, 1);

    model::Clip clip;
    clip.id = 1;
    clip.content.id = 1;
    clip.placement = model::Placement { 0, 4 * kSamplesPerBeat };
    clip.loop = model::Loop { true, kSamplesPerBeat, 3 * kSamplesPerBeat };
    undo.execute (std::make_unique<model::AddClip> ((model::TrackId) 1, clip),
                  project);

    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank));
    fixture.player.setPlaying (true);

    // Slice beats 1..3: only beat 2 plays, so the first onset is one beat in.
    REQUIRE_EQ (fixture.firstNonZero (3 * kSamplesPerBeat), kSamplesPerBeat);
    // The two-beat slice repeats inside the four-beat placement.
    REQUIRE_EQ (fixture.firstNonZero (3 * kSamplesPerBeat), 3 * kSamplesPerBeat);
}




PHREE_TEST (marker_helpers_pick_ids_and_the_nearest_marker)
{
    auto session = makeDemoProject (kSampleRate);

    REQUIRE_EQ (nextMarkerId (session.project), model::MarkerId { 1 });
    REQUIRE (! nearestMarker (session.project, 0).has_value());

    model::UndoStack undo;
    undo.execute (std::make_unique<model::AddMarker> (
                      model::Marker { 1, 2 * kBar, "chorus" }), session.project);
    undo.execute (std::make_unique<model::AddMarker> (
                      model::Marker { 4, 3 * kBar, "outro" }), session.project);

    // The next id is the smallest unused one, gaps included.
    REQUIRE_EQ (nextMarkerId (session.project), model::MarkerId { 5 });

    // Nearest by distance; an exact tie keeps the earlier marker.
    REQUIRE_EQ (nearestMarker (session.project, 2 * kBar + 10)->id,
                model::MarkerId { 1 });
    REQUIRE_EQ (nearestMarker (session.project, 3 * kBar - 10)->id,
                model::MarkerId { 4 });
    REQUIRE_EQ (nearestMarker (session.project, 2 * kBar + kBar / 2)->id,
                model::MarkerId { 1 });

    // Markers are project data: they survive a save/load round-trip.
    std::string error;
    const auto reloaded = model::deserialise (model::serialise (session.project), error);
    REQUIRE_MSG (reloaded.has_value(), "project with markers loads: " << error);
    REQUIRE_EQ (reloaded->markers().size(), std::size_t { 2 });
    REQUIRE_EQ (reloaded->markers()[1].name, std::string ("outro"));
}



PHREE_TEST (arrangement_loop_wraps_at_the_out_point)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");
    addPulseContent (bank, 1);   // note on beat 0, one-bar cycle
    addTimedClip (project, undo, 1, 1, 1, 0, 4 * kBar);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank));
    REQUIRE_EQ (player.lengthSamples(), 4 * kBar);

    player.setLoopRegion (true, kBar, 2 * kBar);
    player.setPlaying (true);

    std::vector<float> left (512, 0.0f), right (512, 0.0f);
    const auto total = 2 * kBar + 1000;
    std::int64_t done = 0;
    bool heardAfterWrap = false;

    while (done < total)
    {
        const int chunk = (int) std::min<std::int64_t> (512, total - done);
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        player.process (left.data(), right.data(), chunk);

        if (done >= 2 * kBar)
            for (int i = 0; i < chunk; ++i)
                heardAfterWrap = heardAfterWrap
                              || std::abs (left[(std::size_t) i]) > 1.0e-9f;

        done += chunk;
    }

    // The out point wrapped back to the in point inside the callback, and the
    // remainder of the last block was rendered from there.
    REQUIRE_EQ (player.positionSamples(), kBar + 1000);
    REQUIRE_EQ (player.activeClipId (0), (model::ClipId) 1);
    REQUIRE_MSG (heardAfterWrap, "audio after the loop wrap must not be silent");
    REQUIRE (player.isPlaying());
}


PHREE_TEST (session_edits_survive_a_save_and_load)
{
    auto session = makeDemoProject (kSampleRate);
    model::UndoStack undo;

    const auto bar = (std::int64_t) std::llround (
        kSampleRate * 60.0 / 124.0 * 4.0);

    // Move clip 1 after the demo, delete clip 2, and add an arrangement clip.
    undo.execute (std::make_unique<model::SetPlacement> (
                      (model::ClipId) 1, model::Placement { 4 * bar, bar }),
                  session.project);
    undo.execute (std::make_unique<model::RemoveClip> ((model::ClipId) 2),
                  session.project);

    const auto extra = makeArrangementClip (session.project, (model::TrackId) 1,
                                            5 * bar, 1000,
                                            nextClipId (session.project));
    REQUIRE (extra.has_value());
    undo.execute (std::make_unique<model::AddClip> ((model::TrackId) 1, *extra),
                  session.project);

    std::string error;
    auto loaded = model::deserialise (model::serialise (session.project), error);
    REQUIRE_MSG (loaded.has_value(), "deserialise failed: " << error);

    REQUIRE_EQ (loaded->findClip (1)->placement.start, 4 * bar);
    REQUIRE_EQ (loaded->findClip (1)->placement.length, bar);
    REQUIRE (loaded->findClip (2) == nullptr);
    REQUIRE (loaded->findClip (extra->id) != nullptr);
    REQUIRE_EQ (loaded->clipCount(), session.project.clipCount());

    auto bank = makeSessionBank (kSampleRate);
    std::string why;
    REQUIRE_MSG (sessionProjectIsPlayable (*loaded, bank, why), why);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (*loaded, bank));
    REQUIRE_EQ (player.lengthSamples(), 5 * bar + 1000);
}

PHREE_TEST (session_validation_rejects_broken_projects)
{
    const auto bar = (std::int64_t) std::llround (
        kSampleRate * 60.0 / 124.0 * 4.0);

    auto bank = makeSessionBank (kSampleRate);
    std::string why;

    // Wrong track count.
    REQUIRE (! sessionProjectIsPlayable (model::Project {}, bank, why));
    REQUIRE (! why.empty());

    // Unknown content id.
    {
        auto session = makeDemoProject (kSampleRate);
        model::UndoStack undo;
        model::Clip bad;
        bad.id = 100;
        bad.content.id = 9999;
        bad.placement = model::Placement { 6 * bar, bar };
        undo.execute (std::make_unique<model::AddClip> ((model::TrackId) 1, bad),
                      session.project);

        REQUIRE (! sessionProjectIsPlayable (session.project, bank, why));
        REQUIRE (why.find ("9999") != std::string::npos);
    }

}

namespace
{
    bool near (double a, double b) { return std::abs (a - b) < 1.0e-6; }

}






PHREE_TEST (demo_project_carries_instruments_and_patterns)
{
    const auto session = makeDemoProject (kSampleRate);
    const auto& tracks = session.project.tracks();

    REQUIRE_EQ (tracks.size(), std::size_t { 4 });
    REQUIRE_EQ (tracks[0].instrument, std::string ("kick"));
    REQUIRE_EQ (tracks[3].instrument, std::string ("bass"));
    REQUIRE_EQ (session.project.patterns().size(), std::size_t { 16 });

    // Pattern 100 is the kick FOUR slot: four quarter notes on pitch 36.
    const auto* pattern = session.project.findPattern (100);
    REQUIRE (pattern != nullptr);
    REQUIRE_EQ (pattern->notes.size(), std::size_t { 4 });
    REQUIRE_EQ (pattern->notes[1].beat, 1.0);

    const auto* content = session.bank.find (100);
    REQUIRE (content != nullptr);
    REQUIRE_EQ (content->notes.size(), std::size_t { 4 });
    REQUIRE_EQ (content->rootNote, 36);
}

PHREE_TEST (content_from_project_resolves_instruments_and_rejects_conflicts)
{
    InstrumentBank instruments (kSampleRate);
    REQUIRE (instruments.find ("kick") != nullptr);
    REQUIRE (instruments.find ("nope") == nullptr);

    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "A");
    addTrack (project, undo, 2, "B");
    undo.execute (std::make_unique<model::SetTrackInstrument> (1, "kick"), project);

    model::Pattern pattern;
    pattern.id = 1;
    pattern.notes = { { 0.0, 0.25, 36, 1.0f } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);
    REQUIRE (bank.find (1)->sample.get() == instruments.find ("kick")->sample.get());

    // Track B has no instrument: the same pattern there would need a second
    // sample for one bank entry.
    addTimedClip (project, undo, 2, 2, 1, 0, kBar);
    REQUIRE (! contentFromProject (project, instruments, bank, why));

    REQUIRE (undo.undo (project));   // remove the clip on B again
    undo.execute (std::make_unique<model::SetTrackInstrument> (1, "nope"), project);
    REQUIRE (! contentFromProject (project, instruments, bank, why));

    // A clip whose pattern does not exist is reported, not silently dropped.
    undo.execute (std::make_unique<model::SetTrackInstrument> (1, "kick"), project);
    addTimedClip (project, undo, 1, 3, 77, kBar, kBar);
    REQUIRE (! contentFromProject (project, instruments, bank, why));
}

PHREE_TEST (legacy_demo_files_upgrade_to_patterns_and_instruments)
{
    // A pre-v6 M3 file: tracks without instruments, clips pointing at demo
    // content ids that are not model patterns.
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (124.0), project);

    for (int track = 0; track < numDemoTracks; ++track)
        addTrack (project, undo, (model::TrackId) track + 1, "T");

    addTimedClip (project, undo, 1, 1, 100, 0, kBar);      // kick FOUR
    addTimedClip (project, undo, 4, 2, 132, 0, kBar);      // bass BREAK

    REQUIRE (upgradeLegacyDemo (project));
    REQUIRE_EQ (project.tracks()[0].instrument, std::string ("kick"));
    REQUIRE_EQ (project.tracks()[3].instrument, std::string ("bass"));
    REQUIRE (project.findPattern (100) != nullptr);
    REQUIRE (project.findPattern (132) != nullptr);
    REQUIRE (*project.findPattern (132) == *makeDemoProject (kSampleRate).project.findPattern (132));

    InstrumentBank instruments (kSampleRate);
    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);

    REQUIRE (! upgradeLegacyDemo (project));   // idempotent
}

PHREE_TEST (removed_instruments_load_as_sampler_or_nothing)
{
    // Tracks saved with the instruments removed on 9 Nov 2026 still load:
    // the granular one plays its file in the Sampler, the rest play nothing.
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (124.0), project);

    const char* keys[] = { "pluck", "wavefm", "phlywave", "grain:Media/pad.wav", "phlysynth", "kick" };

    for (int i = 0; i < 6; ++i)
    {
        addTrack (project, undo, (model::TrackId) i + 1, "T");
        undo.execute (std::make_unique<model::SetTrackInstrument> ((model::TrackId) i + 1, keys[i]), project);
        undo.execute (std::make_unique<model::SetTrackPluginState> ((model::TrackId) i + 1, "old=1"), project);
    }

    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    REQUIRE_EQ (retireRemovedInstruments (project), 4);
    const auto& tracks = project.tracks();
    REQUIRE_EQ (tracks[0].instrument, std::string());
    REQUIRE_EQ (tracks[1].instrument, std::string());
    REQUIRE_EQ (tracks[2].instrument, std::string());
    REQUIRE_EQ (tracks[3].instrument, std::string ("sample:Media/pad.wav"));
    REQUIRE_EQ (tracks[3].pluginState, std::string());
    REQUIRE_EQ (tracks[4].instrument, std::string ("phlysynth"));
    REQUIRE_EQ (tracks[4].pluginState, std::string ("old=1"));   // kept instruments keep their state
    REQUIRE_EQ (tracks[5].instrument, std::string ("kick"));
    REQUIRE_EQ ((int) tracks[0].clipOrder.size(), 1);             // the clip stays

    REQUIRE_EQ (retireRemovedInstruments (project), 0);   // idempotent
}

PHREE_TEST (edited_pattern_plays_its_new_notes_in_the_arrangement)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Kick");
    undo.execute (std::make_unique<model::SetTrackInstrument> (1, "kick"), project);

    model::Pattern pattern;
    pattern.id = 1;
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    InstrumentBank instruments (kSampleRate);

    const auto firstSound = [&]
    {
        m3::ContentBank bank;
        std::string why;
        REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);

        ArrangementFixture fixture;
        REQUIRE (fixture.player.build (project, bank));
        fixture.player.setPlaying (true);
        return fixture.firstNonZero (kBar);
    };

    REQUIRE_EQ (firstSound(), (std::int64_t) -1);   // empty pattern: silence

    // One piano-roll gesture: a note on beat 3.
    pattern.notes = { { 3.0, 0.5, 36, 1.0f } };
    undo.execute (std::make_unique<model::SetPattern> (pattern), project);
    // The kick sine starts at phase 0, so its first non-zero frame is one
    // sample after the onset.
    const auto onset = firstSound();
    REQUIRE (onset >= 3 * kSamplesPerBeat && onset <= 3 * kSamplesPerBeat + 1);

    REQUIRE (undo.undo (project));
    REQUIRE_EQ (firstSound(), (std::int64_t) -1);
}

PHREE_TEST (pattern_edit_rules_snap_hit_clamp_and_resize)
{
    REQUIRE_EQ (snapBeatDown (1.37, 0.25), 1.25);
    REQUIRE_EQ (snapBeatDown (1.4999999999, 0.25), 1.5);   // pixel noise
    REQUIRE_EQ (snapBeatNearest (1.37, 0.25), 1.25);
    REQUIRE_EQ (snapBeatNearest (1.40, 0.25), 1.5);

    model::Pattern pattern;
    pattern.id = 1;
    pattern.notes = { { 0.0, 1.0, 60, 1.0f }, { 0.5, 0.25, 60, 1.0f },
                      { 2.0, 0.5, 62, 1.0f } };

    REQUIRE (noteAt (pattern, 0.6, 60) == std::optional<std::size_t> (1));  // later start wins
    REQUIRE (noteAt (pattern, 0.9, 60) == std::optional<std::size_t> (0));
    REQUIRE (! noteAt (pattern, 1.0, 60).has_value());                       // end is exclusive
    REQUIRE (! noteAt (pattern, 2.1, 60).has_value());                       // other pitch

    const auto clamped = clampNote ({ 5.0, 0.01, 200, 1.0f }, 4.0, 0.25);
    REQUIRE_EQ (clamped.beat, 3.75);
    REQUIRE_EQ (clamped.length, 0.25);
    REQUIRE_EQ (clamped.pitch, 127);
    REQUIRE (model::isValid (clamped) && clamped.beat < 4.0);

    const auto shorter = withLength (pattern, 2.0);
    REQUIRE_EQ (shorter.lengthBeats, 2.0);
    REQUIRE_EQ (shorter.notes.size(), std::size_t { 2 });   // note on beat 2 dropped
    REQUIRE (model::isValid (shorter));
    REQUIRE_EQ (withLength (pattern, -1.0).lengthBeats, 4.0);
}


PHREE_TEST (placing_a_clip_clears_what_it_lands_on)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Kick");

    // Three neighbours: A 0..2 bars, B 2..4, C 4..6.
    addTimedClip (project, undo, 1, 1, 1, 0, kBar * 2);
    addTimedClip (project, undo, 1, 2, 1, kBar * 2, kBar * 2);
    addTimedClip (project, undo, 1, 3, 1, kBar * 4, kBar * 2);

    const auto before = model::serialise (project);
    const auto depth = undo.depth();

    // A lands on 3..5: B keeps its head, C keeps its tail, nothing refuses.
    undo.execute (makePlacementReplacing (project, 1, 0, { kBar * 3, kBar * 2 }), project);

    REQUIRE_EQ (project.findClip (1)->placement.start, kBar * 3);
    REQUIRE_EQ (project.findClip (1)->placement.length, kBar * 2);
    REQUIRE_EQ (project.findClip (2)->placement.start, kBar * 2);
    REQUIRE_EQ (project.findClip (2)->placement.length, kBar);       // trimmed tail
    REQUIRE_EQ (project.findClip (3)->placement.start, kBar * 5);     // trimmed head
    REQUIRE_EQ (project.findClip (3)->placement.length, kBar);
    REQUIRE_EQ (project.findClip (3)->placement.offset, kBar);        // content stays put
    REQUIRE_EQ (project.clipsOn (1)->size(), std::size_t { 3 });

    // Straddling a neighbour splits it: D 6..10 becomes 6..7 plus a new 9..10.
    addTimedClip (project, undo, 1, 4, 1, kBar * 6, kBar * 4);
    const auto splitId = nextClipId (project);
    undo.execute (makePlacementReplacing (project, 1, 0, { kBar * 7, kBar * 2 }), project);

    REQUIRE_EQ (project.findClip (4)->placement.start, kBar * 6);
    REQUIRE_EQ (project.findClip (4)->placement.length, kBar);
    REQUIRE_EQ (project.findClip (splitId)->placement.start, kBar * 9);
    REQUIRE_EQ (project.findClip (splitId)->placement.length, kBar);
    REQUIRE_EQ (project.findClip (splitId)->placement.offset, kBar * 3);

    // The invariant still holds: the project reloads from its own bytes.
    {
        std::string why;
        const auto reloaded = model::deserialise (model::serialise (project), why);
        REQUIRE_MSG (reloaded.has_value(), why);
    }

    // One undo step per drop; undoing both restores the original bytes.
    while (undo.depth() > depth)
        REQUIRE (undo.undo (project));

    REQUIRE (model::serialise (project) == before);
}

PHREE_TEST (what_a_drop_cuts_is_reported_before_it_happens)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Kick");

    addTimedClip (project, undo, 1, 1, 1, 0, kBar * 2);          // the clip being dragged
    addTimedClip (project, undo, 1, 2, 1, kBar * 2, kBar * 2);  // keeps its head
    addTimedClip (project, undo, 1, 3, 1, kBar * 4, kBar * 2);  // keeps its tail

    // Dragging clip 1 to 3..5 takes an edge of both neighbours, and never
    // reports the clip that is moving.
    const auto cuts = clipsCutByPlacement (project, 1, 0, { kBar * 3, kBar * 2 });
    REQUIRE_EQ (cuts.size(), std::size_t { 2 });
    REQUIRE_EQ (cuts[0].clip, model::ClipId { 2 });
    REQUIRE_EQ (cuts[0].from, kBar * 3);
    REQUIRE_EQ (cuts[0].to, kBar * 4);
    REQUIRE (! cuts[0].removed);
    REQUIRE_EQ (cuts[1].clip, model::ClipId { 3 });
    REQUIRE_EQ (cuts[1].from, kBar * 4);
    REQUIRE_EQ (cuts[1].to, kBar * 5);
    REQUIRE (! cuts[1].removed);

    // A span that swallows a clip whole says so: the drop removes it.
    const auto swallowed = clipsCutByPlacement (project, 1, 0, { kBar * 2, kBar * 2 });
    REQUIRE_EQ (swallowed.size(), std::size_t { 1 });
    REQUIRE_EQ (swallowed[0].clip, model::ClipId { 2 });
    REQUIRE (swallowed[0].removed);

    // Free space, its own old span (a clip never cuts itself), a neighbour it
    // only touches, and an unknown lane all cut nothing.
    REQUIRE (clipsCutByPlacement (project, 1, 0, { kBar * 8, kBar }).empty());
    REQUIRE (clipsCutByPlacement (project, 1, 0, { 0, kBar * 2 }).empty());
    REQUIRE (clipsCutByPlacement (project, 1, 5, { 0, kBar }).empty());
}

PHREE_TEST (an_imported_clip_lands_the_way_a_dropped_one_does)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Kick");

    addTimedClip (project, undo, 1, 1, 1, 0, kBar * 2);          // 0..2
    addTimedClip (project, undo, 1, 2, 1, kBar * 2, kBar * 2);   // 2..4

    const auto before = model::serialise (project);
    const auto depth = undo.depth();

    // The span an imported file would take, 1..5. The strict check says no:
    // that is what used to turn a drop on an occupied lane into
    // "no room at that bar".
    REQUIRE (! project.canPlace (1, kBar, kBar * 4));

    // What importAudioAt / importFilesAt build: clear the span, then add the
    // clip, as one undo step. Nothing is exempt, the clip is new.
    model::Clip imported;
    imported.id = nextClipId (project);
    imported.content = { model::ContentKind::Pattern, 9 };
    imported.placement = { kBar, kBar * 4 };

    auto steps = spanClearingSteps (project, 0, 0, imported.placement);
    steps.push_back (std::make_unique<model::AddClip> (1, imported));

    undo.execute (std::make_unique<model::CommandGroup> ("ImportMidi", std::move (steps)),
                  project);

    REQUIRE (project.findClip (imported.id) != nullptr);
    REQUIRE_EQ (project.findClip (imported.id)->placement.start, kBar);
    REQUIRE_EQ (project.findClip (1)->placement.length, kBar);   // head kept
    REQUIRE (project.findClip (2) == nullptr);                   // swallowed whole
    REQUIRE_EQ (project.clipsOn (1)->size(), std::size_t { 2 });

    {
        std::string why;
        const auto reloaded = model::deserialise (model::serialise (project), why);
        REQUIRE_MSG (reloaded.has_value(), why);
    }

    // One step, so undo takes the whole import back.
    REQUIRE_EQ (undo.depth(), depth + 1);
    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);

    // Free space clears nothing, and neither does a lane that does not exist.
    REQUIRE (spanClearingSteps (project, 0, 0, { kBar * 8, kBar }).empty());
    REQUIRE (spanClearingSteps (project, 0, 3, { 0, kBar }).empty());
}

PHREE_TEST (placing_a_clip_on_another_track_clears_that_lane)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Kick");
    addTrack (project, undo, 2, "Snare");

    addTimedClip (project, undo, 1, 1, 1, kBar * 4, kBar);        // a spare clip on kick
    addTimedClip (project, undo, 2, 2, 1, 0, kBar * 2);          // snare 0..2

    const auto before = model::serialise (project);

    // Dropping the kick clip on top of the snare clip wins the span 1..2.
    undo.execute (makePlacementReplacing (project, 1, 1, { kBar, kBar }), project);

    REQUIRE (project.trackOf (1) == std::optional<model::TrackId> (2));
    REQUIRE_EQ (project.findClip (1)->placement.start, kBar);
    REQUIRE_EQ (project.findClip (2)->placement.start, 0);
    REQUIRE_EQ (project.findClip (2)->placement.length, kBar);   // head kept

    // The pattern is shared with nothing else, so it travels with the clip.
    REQUIRE_EQ (project.clipsOn (1)->size(), std::size_t { 0 });
    REQUIRE_EQ (project.clipsOn (2)->size(), std::size_t { 2 });

    {
        std::string why;
        const auto reloaded = model::deserialise (model::serialise (project), why);
        REQUIRE_MSG (reloaded.has_value(), why);
    }

    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);
}

PHREE_TEST (seek_past_the_end_lands_there_and_play_starts_from_it)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Kick");

    m3::ContentBank bank;
    addPulseContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);   // one bar of music

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank));

    std::vector<float> left (512), right (512);
    const auto render = [&player, &left, &right] (int blocks)
    {
        for (int i = 0; i < blocks; ++i)
        {
            std::fill (left.begin(), left.end(), 0.0f);
            std::fill (right.begin(), right.end(), 0.0f);
            player.process (left.data(), right.data(), 512);
        }
    };

    // Empty bars are part of the timeline: the playhead goes where it is put.
    const auto far = kBar * 5;
    player.requestSeek (far);
    render (1);
    REQUIRE_EQ (player.positionSamples(), far);

    // Play from there instead of rewinding: it keeps rolling (freewheel),
    // because nothing on the timeline is behind the playhead any more.
    player.setPlaying (true);
    render (4);
    REQUIRE (player.isPlaying());
    REQUIRE (player.positionSamples() > far);

    // Stop, seek back inside the music: the end of the arrangement applies
    // again and the transport stops there as it always did.
    player.setPlaying (false);
    render (1);
    player.requestSeek (0);
    render (1);
    REQUIRE_EQ (player.positionSamples(), 0);

    player.setPlaying (true);
    render (200);
    REQUIRE (! player.isPlaying());
    REQUIRE_EQ (player.positionSamples(), kBar);
}

PHREE_TEST (tracks_can_be_added_removed_and_reinstrumented)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;
    InstrumentBank instruments (kSampleRate);
    m3::ContentBank bank;
    std::string why;

    const auto original = model::serialise (project);

    // Add: named after the instrument, numbered when the name is taken.
    undo.execute (makeAddTrack (project, "bass"), project);
    REQUIRE_EQ (project.tracks().size(), std::size_t { 5 });
    REQUIRE_EQ (project.tracks()[4].name, std::string ("Bass 2"));
    REQUIRE_EQ (project.tracks()[4].instrument, std::string ("bass"));
    REQUIRE (project.tracks()[4].id == 5);

    // No track cap (ADR 0097): go well past the old 64-track limit.
    constexpr int manyTracks = 160;

    for (int i = 5; i < manyTracks; ++i)
        undo.execute (makeAddTrack (project, ""), project);

    REQUIRE_EQ ((int) project.tracks().size(), manyTracks);
    REQUIRE (makeAddTrack (project, "kick") != nullptr);
    REQUIRE_MSG (sessionProjectIsPlayable (project, session.bank, why), why);

    // Both engines accept the larger project.
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank));
    REQUIRE_EQ (player.trackCount(), manyTracks);

    while (undo.undo (project)) {}
    REQUIRE (model::serialise (project) == original);

    // Reinstrument: the hat track's slot pattern is shared with a clip on the
    // snare track (same instrument there is not required: the hat keeps the
    // original, the snare clip keeps sounding like a snare).
    model::Clip shared = *project.findClip (9);          // hat, scene 0, pattern 120
    REQUIRE_EQ (shared.content.id, (std::uint64_t) 120);
    const double barSamples = kSampleRate * 60.0 / 124.0 * 4.0;
    shared.id = 600;
    shared.placement = { (std::int64_t) std::llround (8 * barSamples),
                         (std::int64_t) std::llround (barSamples) };
    undo.execute (makeSetTrackInstrument (project, 1, "hat"), project);   // snare -> hat
    undo.execute (std::make_unique<model::AddClip> (2, shared), project);
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);

    undo.execute (makeSetTrackInstrument (project, 2, "kick"), project);  // hat -> kick
    REQUIRE_EQ (project.tracks()[2].instrument, std::string ("kick"));
    REQUIRE (project.findClip (9)->content.id != 120);                  // relinked to a copy
    REQUIRE_EQ (project.findClip (600)->content.id, (std::uint64_t) 120);
    REQUIRE (project.findPattern (project.findClip (9)->content.id)->notes
             == project.findPattern (120)->notes);
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);
    REQUIRE (makeSetTrackInstrument (project, 2, "kick") == nullptr);    // unchanged

    // Delete: the track, its clips and the patterns only it used go; one undo
    // brings everything back.
    const auto beforeDelete = model::serialise (project);
    const auto bassPatterns = project.patterns().size();
    undo.execute (makeRemoveTrack (project, 3), project);
    REQUIRE_EQ (project.tracks().size(), std::size_t { 3 });
    REQUIRE_EQ (project.patterns().size(), bassPatterns - 4);
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);
    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == beforeDelete);

    // The last track can never be deleted.
    while (project.tracks().size() > 1)
        undo.execute (makeRemoveTrack (project, 0), project);

    REQUIRE (makeRemoveTrack (project, 0) == nullptr);
}

PHREE_TEST (multiple_selected_tracks_delete_as_one_undo)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;
    const auto before = model::serialise (project);
    const auto patternsBefore = project.patterns().size();

    auto removeTwo = makeRemoveTracks (project, { 0, 1 });
    REQUIRE (removeTwo != nullptr);
    undo.execute (std::move (removeTwo), project);

    REQUIRE_EQ (project.tracks().size(), std::size_t { 2 });
    REQUIRE (project.patterns().size() < patternsBefore);
    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);

    // Selecting every normal track is refused: the timeline needs a lane.
    REQUIRE (makeRemoveTracks (project, { 0, 1, 2, 3 }) == nullptr);
    REQUIRE (makeRemoveTracks (project, {}) == nullptr);
    REQUIRE (makeRemoveTracks (project, { 99 }) == nullptr);

    // A selected group takes its whole subtree with it, children first.
    auto grouped = makeGroupTracks (project, { 0, 1 });
    REQUIRE (grouped != nullptr);
    undo.execute (std::move (grouped), project);

    int groupIndex = -1;

    for (int i = 0; i < (int) project.tracks().size(); ++i)
        if (project.tracks()[(std::size_t) i].kind == model::TrackKind::group)
            groupIndex = i;

    REQUIRE (groupIndex >= 0);

    auto removeGroup = makeRemoveTracks (project, { groupIndex });
    REQUIRE (removeGroup != nullptr);
    undo.execute (std::move (removeGroup), project);

    // The group and both children are gone; the other two tracks stayed.
    REQUIRE_EQ (project.tracks().size(), std::size_t { 2 });

    for (const auto& track : project.tracks())
        REQUIRE (track.kind == model::TrackKind::normal);

    REQUIRE (undo.undo (project));
    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);
}

namespace
{
    /// Records what the player asks an instrument to do; renders a click on
    /// every note-on so the graph output is observable too.
    struct RecordingInstrument final : NoteInstrument
    {
        struct Call
        {
            char kind;          // 'n' on, 'f' off, 'x' all off
            std::int64_t sample;
            int pitch;
        };

        std::vector<Call>* calls = nullptr;
        std::int64_t position = 0;
        std::vector<std::int64_t> pendingClicks;

        explicit RecordingInstrument (std::vector<Call>& log) : calls (&log)
        {
            pendingClicks.reserve (64);
        }

        void noteOn (std::int64_t sample, int pitch, float) noexcept override
        {
            calls->push_back ({ 'n', sample, pitch });
            pendingClicks.push_back (sample);
        }

        void noteOff (std::int64_t sample, int pitch) noexcept override
        {
            calls->push_back ({ 'f', sample, pitch });
        }

        void allNotesOff() noexcept override { calls->push_back ({ 'x', position, -1 }); }
        void setPosition (std::int64_t sample) noexcept override { position = sample; }
        void prepare (double, int) override {}
        void reset() noexcept override {}

        void process (float* const* channels, int numChannels, int numSamples) noexcept override
        {
            for (int c = 0; c < numChannels; ++c)
                std::fill (channels[c], channels[c] + numSamples, 0.0f);

            for (auto sample : pendingClicks)
                if (sample >= position && sample < position + numSamples)
                    for (int c = 0; c < numChannels; ++c)
                        channels[c][sample - position] = 1.0f;

            pendingClicks.clear();
            position += numSamples;
        }
    };
}

PHREE_TEST (instrument_tracks_get_sample_accurate_note_on_and_off)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Synth");
    undo.execute (std::make_unique<model::SetTrackInstrument> (1, "vst3:test"), project);

    // Beat 0: C4 for one beat; beat 1: C4 again (back-to-back, must
    // retrigger); beat 3: E4 for two beats, which the clip end cuts.
    model::Pattern pattern;
    pattern.id = 1;
    pattern.notes = { { 0.0, 1.0, 60, 1.0f }, { 1.0, 1.0, 60, 0.5f }, { 3.0, 2.0, 64, 1.0f } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    InstrumentBank instruments (kSampleRate);
    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);   // plugin key -> silence

    std::vector<RecordingInstrument::Call> calls;
    calls.reserve (256);
    int created = 0;

    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank, [&] (const model::Track& track)
    {
        ++created;
        REQUIRE_EQ (track.instrument, std::string ("vst3:test"));
        return std::unique_ptr<NoteInstrument> (new RecordingInstrument (calls));
    }));
    REQUIRE_EQ (created, 1);

    fixture.player.setPlaying (true);
    REQUIRE_EQ (fixture.firstNonZero (kBar), (std::int64_t) 0);   // graph runs the node
    fixture.renderFor (kBar - fixture.rendered);

    std::vector<RecordingInstrument::Call> notes;

    for (const auto& call : calls)
        if (call.kind != 'x')
            notes.push_back (call);

    REQUIRE_EQ (notes.size(), std::size_t { 5 });
    REQUIRE (notes[0].kind == 'n' && notes[0].sample == 0 && notes[0].pitch == 60);
    // Off before on at the shared sample.
    REQUIRE (notes[1].kind == 'f' && notes[1].sample == kSamplesPerBeat && notes[1].pitch == 60);
    REQUIRE (notes[2].kind == 'n' && notes[2].sample == kSamplesPerBeat);
    REQUIRE (notes[3].kind == 'f' && notes[3].sample == 2 * kSamplesPerBeat);
    REQUIRE (notes[4].kind == 'n' && notes[4].sample == 3 * kSamplesPerBeat && notes[4].pitch == 64);

    // The E4 off would be at beat 5, past the one-bar clip; the arrangement
    // ends at the clip end, so stopping silences it instead.
    fixture.processOne();
    REQUIRE (! fixture.player.isPlaying());
    REQUIRE (std::any_of (calls.begin(), calls.end(),
                          [] (const auto& c) { return c.kind == 'x'; }));
}

PHREE_TEST (pattern_clip_loop_off_plays_once)
{
    const auto notesPlayed = [] (bool once)
    {
        model::Project project;
        model::UndoStack undo;
        undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
        addTrack (project, undo, 1, "Synth");
        undo.execute (std::make_unique<model::SetTrackInstrument> (1, "vst3:test"), project);

        model::Pattern pattern;
        pattern.id = 1;
        pattern.notes = { { 0.0, 1.0, 60, 1.0f } };
        undo.execute (std::make_unique<model::AddPattern> (pattern), project);
        addTimedClip (project, undo, 1, 1, 1, 0, kBar * 3);   // three bars of a one-bar pattern

        model::Loop loop;
        loop.once = once;
        undo.execute (std::make_unique<model::SetLoop> (1, loop), project);

        InstrumentBank instruments (kSampleRate);
        m3::ContentBank bank;
        std::string why;
        REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);

        std::vector<RecordingInstrument::Call> calls;
        calls.reserve (256);

        ArrangementFixture fixture;
        REQUIRE (fixture.player.build (project, bank, [&] (const model::Track&)
        {
            return std::unique_ptr<NoteInstrument> (new RecordingInstrument (calls));
        }));

        fixture.player.setPlaying (true);
        fixture.renderFor (kBar * 3 - 16);

        int ons = 0;

        for (const auto& call : calls)
            if (call.kind == 'n')
                ++ons;

        return ons;
    };

    REQUIRE_EQ (notesPlayed (false), 3);
    REQUIRE_EQ (notesPlayed (true), 1);
}

PHREE_TEST (arrangement_clip_helper_copies_the_track_instrument)
{
    auto session = makeDemoProject (kSampleRate);

    const auto trackId = (model::TrackId) 1;
    const auto demoBar = (std::int64_t) std::llround (
        kSampleRate * 60.0 / 124.0 * 4.0);          // 92903
    const auto start = 4 * demoBar;                  // one bar after the demo
    const auto length = (std::int64_t) 1000;
    const auto id = nextClipId (session.project);

    REQUIRE_EQ (id, (model::ClipId) 17);             // 4 tracks x 4 scenes
    REQUIRE_EQ (nextClipId (model::Project {}), (model::ClipId) 1);

    const auto clip = makeArrangementClip (session.project, trackId,
                                           start, length, id);
    REQUIRE (clip.has_value());
    REQUIRE_EQ (clip->id, id);
    REQUIRE_EQ (clip->content.id, (std::uint64_t) 100); // track 1's first clip
    REQUIRE_EQ (clip->placement.start, start);
    REQUIRE_EQ (clip->placement.length, length);

    // Unknown and empty tracks, invalid placements and id 0 are rejected.
    REQUIRE (! makeArrangementClip (session.project, 99, start, length, id + 1)
                  .has_value());
    REQUIRE (! makeArrangementClip (session.project, trackId, -5, length, id + 1)
                  .has_value());
    REQUIRE (! makeArrangementClip (session.project, trackId, start, 0, id + 1)
                  .has_value());
    REQUIRE (! makeArrangementClip (session.project, trackId, start, length, 0)
                  .has_value());

    // A track with no clip has no instrument to copy.
    model::Project emptyProject;
    model::UndoStack emptyUndo;
    model::Track emptyTrack;
    emptyTrack.id = 7;
    emptyTrack.name = "Empty";
    emptyUndo.execute (std::make_unique<model::AddTrack> (std::move (emptyTrack)),
                       emptyProject);
    REQUIRE (! makeArrangementClip (emptyProject, 7, start, length, 1)
                  .has_value());

    model::UndoStack undo;
    undo.execute (std::make_unique<model::AddClip> (trackId, *clip),
                  session.project);
    REQUIRE (session.project.findClip (id) != nullptr);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (session.project, session.bank));

    ArrangementPlayer rebuilt;
    rebuilt.prepare (kSampleRate, 512);
    REQUIRE (rebuilt.build (session.project, session.bank));
    REQUIRE_EQ (player.lengthSamples(), start + length);
}

PHREE_TEST (move_clip_to_track_takes_the_new_instrument_and_keeps_patterns_playable)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;
    InstrumentBank instruments (kSampleRate);

    const double bar = kSampleRate * 60.0 / 124.0 * 4.0;
    const auto at = [&] (int bars) { return (std::int64_t) std::llround (bars * bar); };

    // Kick slot 1 (pattern 100) also used by an arrangement clip on the kick
    // track: the pattern is shared.
    model::Clip linked = *project.findClip (1);
    linked.id = 500;
    linked.placement = { at (6), at (1) };
    undo.execute (std::make_unique<model::AddClip> (1, linked), project);
    REQUIRE_EQ (project.patternUseCount (100), std::size_t { 2 });

    const auto before = model::serialise (project);

    // Move the linked clip to the bass track, past the end of the arrangement.
    undo.execute (makeMoveClipToTrack (project, 500, 3, { at (8), at (2) }), project);
    REQUIRE (project.trackOf (500) == std::optional<model::TrackId> (4));
    REQUIRE_EQ (project.findClip (500)->placement.start, at (8));
    REQUIRE_EQ (project.findClip (500)->placement.length, at (2));

    // It got its own copy of the notes; the kick slot keeps pattern 100.
    const auto copyId = project.findClip (500)->content.id;
    REQUIRE (copyId != 100);
    REQUIRE (project.findPattern (copyId)->notes == project.findPattern (100)->notes);
    REQUIRE_EQ (project.patternUseCount (100), std::size_t { 1 });

    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);
    REQUIRE (bank.find (copyId)->sample.get() == instruments.find ("bass")->sample.get());

    // A clip moves to another track at the requested span; the move is one
    // undoable command.
    undo.execute (makeMoveClipToTrack (project, 1, 1, { at (12), at (1) }), project);
    REQUIRE (project.trackOf (1) == std::optional<model::TrackId> (2));

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);
    REQUIRE (player.build (project, bank));

    // Overlap on the target track is rejected as a whole.
    const auto depth = undo.depth();
    undo.execute (makeMoveClipToTrack (project, 500, 0, { at (1), at (1) }), project);
    REQUIRE_EQ (undo.depth(), depth);
    REQUIRE (project.trackOf (500) == std::optional<model::TrackId> (4));

    REQUIRE (undo.undo (project));
    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);
}

PHREE_TEST (session_project_roundtrips_and_rebuilds_its_bank)
{
    auto session = makeDemoProject (kSampleRate);
    const auto json = model::serialise (session.project);

    std::string error;
    auto loaded = model::deserialise (json, error);

    REQUIRE_MSG (loaded.has_value(), "deserialise failed: " << error);
    REQUIRE (*loaded == session.project);

    // M3 saves only the model; the deterministic bank is rebuilt on load.
    auto bank = makeSessionBank (kSampleRate);
    std::string why;
    REQUIRE_MSG (sessionProjectIsPlayable (*loaded, bank, why), why);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (*loaded, bank));

    REQUIRE (player.lengthSamples() > 0);
}

PHREE_TEST (arrangement_player_plays_through_the_arpeggiator)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Synth");
    undo.execute (std::make_unique<model::SetTrackInstrument> (1, "vst3:test"), project);

    // One held two-note chord for the whole bar.
    model::Pattern pattern;
    pattern.id = 1;
    pattern.notes = { { 0.0, 4.0, 60, 1.0f }, { 0.0, 4.0, 64, 1.0f } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    InstrumentBank instruments (kSampleRate);
    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);

    std::vector<RecordingInstrument::Call> calls;
    calls.reserve (1024);

    ArpControls controls;
    ArpSettings settings;
    settings.enabled = true;
    settings.rateBeats = 0.25;
    controls.store (settings);

    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank, [&] (const model::Track&) -> std::unique_ptr<NoteInstrument>
    {
        return std::make_unique<ArpInstrument> (std::make_unique<RecordingInstrument> (calls),
                                                controls, kTempo);
    }));

    fixture.player.setPlaying (true);
    fixture.renderFor (kBar);

    std::vector<int> pitches;

    for (const auto& call : calls)
        if (call.kind == 'n')
            pitches.push_back (call.pitch);

    REQUIRE_EQ ((int) pitches.size(), 16);

    for (std::size_t i = 0; i < pitches.size(); ++i)
        REQUIRE_EQ (pitches[i], i % 2 == 0 ? 60 : 64);
}

// ---------------------------------------------------------------- sandbox

namespace
{
    /// Minimal bridge peer used by the tests: renders 0.5 for every active
    /// note (and silence otherwise), answers state requests, and can die on
    /// purpose to prove that only the host process goes away.
    int runFakeHost (const char* mappingName)
    {
        using namespace phree::m3::sandbox;

        const std::wstring name (mappingName, mappingName + std::strlen (mappingName));
        BridgeView view (name);

        if (! view.valid())
            return 2;

        auto* shared = view.get();

        if (loadAcquire (shared->magic) != kMagic)
            return 2;

        const auto crashAfter = loadRelaxed (shared->testCrashAfterBlocks);

        // ADR 0072: publish a two-parameter list before helperReady. "Gain"
        // starts at 0 so the existing note/audio tests keep their exact values;
        // a parameter event turns it into the rendered level.
        std::memset (shared->params, 0, sizeof (shared->params));
        std::memcpy (shared->params[0].name, "Gain", 4);
        shared->params[0].defaultValue = 0.0f;
        std::memcpy (shared->params[1].name, "Mix", 3);
        shared->params[1].defaultValue = 0.5f;
        storeRelaxed (shared->paramCount, 2u);

        storeRelaxed (shared->pluginLatency, 37u);
        storeRelaxed (shared->helperReady, 1u);

        std::uint64_t renderPos = 0;
        std::uint32_t generation = loadAcquire (shared->generation);
        std::uint32_t lastStateRequest = loadRelaxed (shared->stateRequest);
        std::uint64_t blocks = 0;
        int active = 0;
        float gain = 0.0f;
        std::vector<Event> due;
        due.reserve (128);
        std::vector<ParamEvent> paramDue;
        paramDue.reserve (128);

        storeRelaxed (shared->helperGeneration, generation);
        storeRelaxed (shared->outputHead, renderPos);

        for (;;)
        {
            if (loadRelaxed (shared->quit) != 0)
                return 0;

            const auto request = loadRelaxed (shared->stateRequest);

            if (request != lastStateRequest)
            {
                const char payload[] = "FAKE-STATE";
                std::memcpy (shared->state, payload, sizeof (payload) - 1);
                storeRelaxed (shared->stateSize, (std::uint32_t) (sizeof (payload) - 1));
                storeRelease (shared->stateDone, request);
                lastStateRequest = request;
            }

            const auto newGeneration = loadAcquire (shared->generation);
            const auto head = loadAcquire (shared->inputHead);

            if (newGeneration != generation || head < renderPos)
            {
                const auto start = newGeneration != generation
                                       ? loadAcquire (shared->generationStart)
                                       : head;

                generation = newGeneration;
                renderPos = start;
                active = 0;
                gain = 0.0f;
                storeRelaxed (shared->outputHead, renderPos);
                storeRelaxed (shared->helperGeneration, generation);
            }

            if (renderPos >= head)
            {
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
                continue;
            }

            const auto chunk = (int) std::min<std::uint64_t> (
                (std::uint64_t) kBlockSamples, head - renderPos);
            const auto end = renderPos + (std::uint64_t) chunk;

            auto read = loadAcquire (shared->eventRead);
            const auto write = loadAcquire (shared->eventWrite);
            due.clear();

            while (read != write)
            {
                const auto& event = shared->events[read & (kEventCapacity - 1)];

                if (event.generation != generation)
                {
                    storeRelease (shared->eventRead, ++read);
                    continue;
                }

                if (event.sample >= end)
                    break;

                due.push_back (event);
                storeRelease (shared->eventRead, ++read);
            }

            std::stable_sort (due.begin(), due.end(), [] (const Event& a, const Event& b)
            {
                return a.sample < b.sample;
            });

            auto paramRead = loadAcquire (shared->paramRead);
            const auto paramWrite = loadAcquire (shared->paramWrite);
            paramDue.clear();

            while (paramRead != paramWrite)
            {
                const auto& event = shared->paramEvents[paramRead
                                                        & (kParamEventCapacity - 1)];

                if (event.generation != generation)
                {
                    storeRelease (shared->paramRead, ++paramRead);
                    continue;
                }

                if (event.sample >= end)
                    break;

                paramDue.push_back (event);
                storeRelease (shared->paramRead, ++paramRead);
            }

            std::stable_sort (paramDue.begin(), paramDue.end(),
                              [] (const ParamEvent& a, const ParamEvent& b)
                              {
                                  return a.sample < b.sample;
                              });

            std::size_t next = 0;
            std::size_t paramNext = 0;

            for (int i = 0; i < chunk; ++i)
            {
                const auto position = renderPos + (std::uint64_t) i;

                while (next < due.size() && due[next].sample <= position)
                {
                    const auto kind = due[next++].kind;

                    if (kind == (std::uint8_t) EventKind::noteOn)
                        ++active;
                    else if (kind == (std::uint8_t) EventKind::noteOff)
                        active = std::max (0, active - 1);
                    else if (kind == (std::uint8_t) EventKind::allNotesOff)
                        active = 0;
                }

                while (paramNext < paramDue.size()
                       && paramDue[paramNext].sample <= position)
                {
                    if (paramDue[paramNext].index == 0)
                        gain = paramDue[paramNext].value;

                    ++paramNext;
                }

                const auto index = position & (std::uint64_t) (kRingSamples - 1);
                // The gain parameter scales both the note signal and the
                // effect input; at its default 0 the old exact values remain.
                const float value = active > 0 ? 0.5f + 0.5f * gain : 0.0f;
                const float inputGain = 0.5f + 0.5f * gain;
                shared->audio[0][index] = value + inputGain * shared->input[0][index];
                shared->audio[1][index] = value + inputGain * shared->input[1][index];
            }

            renderPos = end;
            storeRelease (shared->outputHead, renderPos);
            storeRelaxed (shared->helperGeneration, generation);
            storeRelaxed (shared->heartbeat, loadRelaxed (shared->heartbeat) + 1);

            if (crashAfter != 0 && ++blocks >= crashAfter)
                return 3;
        }
    }

    bool waitRendered (const phree::m3::sandbox::HostProcess& host, std::uint64_t need)
    {
        const auto deadline = std::chrono::steady_clock::now()
                            + std::chrono::milliseconds (3000);

        while (std::chrono::steady_clock::now() < deadline)
        {
            if (host.renderedSamples() >= need)
                return true;

            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }

        return false;
    }
} // namespace

PHREE_TEST (sandbox_bridge_moves_notes_and_audio_over_a_fixed_latency)
{
    using namespace phree::m3::sandbox;

    HostProcess host (currentExecutablePath(), "", "", 48000.0, 512);
    REQUIRE_MSG (host.isReady(), "fake host must load: " << host.error());
    REQUIRE (host.isAlive());
    REQUIRE_EQ (host.pluginLatencySamples(), 37);

    SandboxInstrumentNode node (host);
    node.prepare (48000.0, 512);
    REQUIRE_EQ (node.bridgeDelaySamples(), 1024);
    REQUIRE_EQ (node.latencySamples(), 1024 + 37);

    std::vector<float> left (512), right (512);
    float* channels[2] = { left.data(), right.data() };

    const auto render = [&] (std::uint64_t head)
    {
        node.process (channels, 2, 512);
        REQUIRE (waitRendered (host, head));
    };

    const auto allZero = [&]
    {
        return std::all_of (left.begin(), left.end(), [] (float value) { return value == 0.0f; });
    };

    node.noteOn (0, 60, 1.0f);
    render (512);
    REQUIRE (allZero());                 // reads before the host's first sample
    render (1024);
    REQUIRE (allZero());

    node.noteOff (1024, 60);
    render (1536);                       // reads timeline 0..511
    REQUIRE (left.front() == 0.5f && left.back() == 0.5f);
    render (2048);                       // reads 512..1023, still held
    REQUIRE (left.front() == 0.5f && left.back() == 0.5f);
    render (2560);                       // reads 1024..1535, off at 1024
    REQUIRE (left.front() == 0.0f && left.back() == 0.0f);

    REQUIRE_EQ (host.underruns(), 0u);
}

PHREE_TEST (sandbox_bridge_applies_parameters_at_their_sample)
{
    using namespace phree::m3::sandbox;

    HostProcess host (currentExecutablePath(), "", "", 48000.0, 512);
    REQUIRE_MSG (host.isReady(), "fake host must load: " << host.error());

    // The host publishes its parameter list before helperReady (ADR 0072).
    REQUIRE_EQ (host.parameters().size(), std::size_t { 2 });
    REQUIRE_EQ (host.parameters()[0].name, std::string ("Gain"));
    REQUIRE_EQ (host.parameters()[0].defaultValue, 0.0f);
    REQUIRE_EQ (host.parameters()[1].name, std::string ("Mix"));
    REQUIRE_EQ (host.parameters()[1].defaultValue, 0.5f);

    SandboxEffectNode node (host);
    node.prepare (48000.0, 512);

    std::vector<float> left (512), right (512);
    float* channels[2] = { left.data(), right.data() };

    const auto render = [&] (std::uint64_t head)
    {
        std::fill (left.begin(), left.end(), 1.0f);
        std::fill (right.begin(), right.end(), 1.0f);
        node.process (channels, 2, 512);
        REQUIRE (waitRendered (host, head));
    };

    render (512);                        // position 0..511, no read yet
    render (1024);                       // position 512..1023, no read yet
    render (1536);                       // reads stream 0..511
    REQUIRE_EQ (left.front(), 0.5f);     // default gain 0

    // Two writes to one index before process() collapse to the latest value;
    // the node stamps it at its clock (1536) on the next process() call.
    node.queueParameter (0, 0.25f);
    node.queueParameter (0, 1.0f);
    render (2048);                       // reads 512..1023, before the event
    REQUIRE_EQ (left.front(), 0.5f);
    REQUIRE_EQ (left.back(), 0.5f);

    render (2560);                       // reads 1024..1535, before the event
    REQUIRE_EQ (left.front(), 0.5f);
    REQUIRE_EQ (left.back(), 0.5f);

    render (3072);                       // reads 1536..2047, after the event
    REQUIRE_EQ (left.front(), 1.0f);
    REQUIRE_EQ (left.back(), 1.0f);

    REQUIRE_EQ (host.underruns(), 0u);
}

PHREE_TEST (sandbox_effect_parameter_uses_its_own_clock)
{
    using namespace phree::m3::sandbox;

    HostProcess host (currentExecutablePath(), "", "", 48000.0, 512);
    REQUIRE_MSG (host.isReady(), "fake host must load: " << host.error());

    SandboxEffectNode node (host);
    node.prepare (48000.0, 512);

    std::vector<float> left (512), right (512);
    float* channels[2] = { left.data(), right.data() };

    // Constant unity input: the fake host returns 0.5 + 0.5 * gain.
    const auto render = [&] (std::uint64_t head)
    {
        std::fill (left.begin(), left.end(), 1.0f);
        std::fill (right.begin(), right.end(), 1.0f);
        node.process (channels, 2, 512);
        REQUIRE (waitRendered (host, head));
    };

    render (512);                        // no read yet (bridge latency)
    render (1024);
    render (1536);                       // reads 0..511
    REQUIRE_EQ (left.front(), 0.5f);

    // Queued at stream sample 1536, not at the transport block start.
    node.queueParameter (0, 1.0f);
    render (2048);                       // reads 512..1023
    REQUIRE_EQ (left.front(), 0.5f);
    render (2560);                       // reads 1024..1535
    REQUIRE_EQ (left.front(), 0.5f);
    render (3072);                       // reads 1536..2047
    REQUIRE_EQ (left.front(), 1.0f);
    REQUIRE_EQ (left.back(), 1.0f);

    REQUIRE_EQ (host.underruns(), 0u);
}

PHREE_TEST (sandbox_instrument_parameters_land_on_the_playhead)
{
    using namespace phree::m3::sandbox;

    HostProcess host (currentExecutablePath(), "", "", 48000.0, 512);
    REQUIRE_MSG (host.isReady(), "fake host must load: " << host.error());

    // An instrument host publishes its parameter list the same way an effect
    // host does (ADR 0073).
    REQUIRE_EQ (host.parameters().size(), std::size_t { 2 });
    REQUIRE_EQ (host.parameters()[0].name, std::string ("Gain"));

    SandboxInstrumentNode node (host);
    node.prepare (48000.0, 512);

    std::vector<float> left (512), right (512);
    float* channels[2] = { left.data(), right.data() };

    // A held note makes the fake host produce 0.5 + 0.5 * gain, so the note
    // level itself reports the parameter value.
    node.noteOn (0, 60, 1.0f);

    const auto render = [&] (std::uint64_t head)
    {
        node.process (channels, 2, 512);
        REQUIRE (waitRendered (host, head));
    };

    render (512);
    render (1024);
    render (1536);                       // reads timeline 0..511
    REQUIRE_EQ (left.front(), 0.5f);     // Gain still at its default 0

    // Two writes to one index collapse to the latest value. The instrument
    // stamps it at the playhead, not at an effect's own stream clock.
    node.queueParameter (0, 0.25f);
    node.queueParameter (0, 1.0f);
    render (2048);                       // reads 512..1023, before the event
    REQUIRE_EQ (left.front(), 0.5f);
    render (2560);                       // reads 1024..1535, before the event
    REQUIRE_EQ (left.front(), 0.5f);
    render (3072);                       // reads 1536..2047, the event's block
    REQUIRE_EQ (left.front(), 1.0f);
    REQUIRE_EQ (left.back(), 1.0f);

    REQUIRE_EQ (host.underruns(), 0u);
}

PHREE_TEST (sandbox_bridge_skips_events_from_a_replaced_node)
{
    using namespace phree::m3::sandbox;

    HostProcess host (currentExecutablePath(), "", "", 48000.0, 512);
    REQUIRE_MSG (host.isReady(), "fake host must load: " << host.error());

    std::vector<float> left (512), right (512);
    float* channels[2] = { left.data(), right.data() };

    std::uint32_t oldGeneration = 0;

    {
        SandboxEffectNode oldNode (host);
        oldNode.prepare (48000.0, 512);
        oldNode.process (channels, 2, 512);
        REQUIRE (waitRendered (host, 512));
        oldGeneration = host.heldGeneration();

        // Queued for the old pass, far beyond the block the new node renders.
        // The host must not let it block the new pass behind it.
        host.pushParameter (0, 1.0f, 1536, oldGeneration);
    }

    // A rebuilt node takes a fresh generation and seeks back to 0 (ADR 0072).
    SandboxEffectNode newNode (host);
    newNode.prepare (48000.0, 512);
    newNode.queueParameter (0, 1.0f);

    const auto render = [&] (std::uint64_t head)
    {
        std::fill (left.begin(), left.end(), 1.0f);
        std::fill (right.begin(), right.end(), 1.0f);
        newNode.process (channels, 2, 512);
        REQUIRE (waitRendered (host, head));
    };

    render (512);
    render (1024);
    render (1536);                       // reads 0..511
    REQUIRE_EQ (left.front(), 1.0f);     // the new event at 0, not the stale one
    REQUIRE_EQ (left.back(), 1.0f);
    REQUIRE_EQ (host.underruns(), 0u);
}

PHREE_TEST (sandbox_bridge_round_trips_plugin_state)
{
    using namespace phree::m3::sandbox;

    HostProcess host (currentExecutablePath(), "", "", 48000.0, 512);
    REQUIRE_MSG (host.isReady(), "fake host must load: " << host.error());

    std::string state;
    REQUIRE_MSG (host.captureState (state, 2000), "state request timed out");
    REQUIRE_EQ (state, std::string ("FAKE-STATE"));
}

PHREE_TEST (sandbox_crash_isolates_the_daw_and_can_restart)
{
    using namespace phree::m3::sandbox;

    HostProcess host (currentExecutablePath(), "", "", 48000.0, 512, 20000, 2);
    REQUIRE_MSG (host.isReady(), "fake host must load: " << host.error());

    SandboxInstrumentNode node (host);
    node.prepare (48000.0, 512);

    std::vector<float> left (512, 1.0f), right (512, 1.0f);
    float* channels[2] = { left.data(), right.data() };

    node.noteOn (0, 60, 1.0f);

    for (int block = 0; block < 4; ++block)
    {
        node.process (channels, 2, 512);
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }

    for (int waited = 0; waited < 2000 && host.isAlive(); ++waited)
        std::this_thread::sleep_for (std::chrono::milliseconds (1));

    REQUIRE_MSG (! host.isAlive(), "the fake host was expected to crash");

    std::fill (left.begin(), left.end(), 1.0f);
    std::fill (right.begin(), right.end(), 1.0f);
    node.process (channels, 2, 512);
    REQUIRE (std::all_of (left.begin(), left.end(), [] (float value) { return value == 0.0f; }));

    std::string state;
    REQUIRE (! host.captureState (state, 100));

    HostProcess restarted (currentExecutablePath(), "", "", 48000.0, 512);
    REQUIRE_MSG (restarted.isReady(), "a crashed track must be restartable: "
                                          << restarted.error());
}

PHREE_TEST (imported_notes_become_a_whole_bar_pattern)
{
    // Unsorted, one bad beat, one zero length, one wild pitch/velocity.
    std::vector<model::Note> notes = {
        { 4.5, 1.0, 64, 0.9f }, { 0.0, 0.5, 60, 1.0f }, { -1.0, 1.0, 60, 1.0f },
        { 2.0, 0.0, 62, 0.5f }, { 1.0, 0.25, 300, 7.0f }
    };

    const auto pattern = patternFromNotes (notes, 4.0, 9);
    REQUIRE (model::isValid (pattern));
    REQUIRE_EQ (pattern.id, (model::PatternId) 9);
    REQUIRE_EQ (pattern.lengthBeats, 8.0);            // last note ends at 5.5 -> 2 bars
    REQUIRE_EQ (pattern.notes.size(), std::size_t { 4 });
    REQUIRE_EQ (pattern.notes.front().beat, 0.0);
    REQUIRE_EQ (pattern.notes[1].pitch, 127);
    REQUIRE_EQ (pattern.notes[1].velocity, 1.0f);
    REQUIRE_EQ (pattern.notes[2].length, 0.25);       // zero length -> sixteenth

    // Nothing usable still gives a valid one-bar pattern (3/4: 3 beats).
    const auto empty = patternFromNotes ({}, 3.0, 1);
    REQUIRE (model::isValid (empty));
    REQUIRE_EQ (empty.lengthBeats, 3.0);
}

PHREE_TEST (audio_clips_play_their_file_at_the_placement_with_offset)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Mixed");
    undo.execute (std::make_unique<model::SetTrackInstrument> (1, "kick"), project);

    // A ramp file: sample i has value (i + 1) / 100000, so the output tells
    // exactly which audio sample played where.
    auto ramp = std::make_shared<dsp::SampleBuffer>();
    ramp->sampleRate = kSampleRate;
    for (int i = 0; i < 20000; ++i)
        ramp->left.push_back ((float) (i + 1) / 100000.0f);
    ramp->right = ramp->left;

    undo.execute (std::make_unique<model::AddAudioFile> (
        model::AudioFile { 7, "C:/ramp.wav", 20000, kSampleRate, 1 }), project);

    model::Clip audioClip;
    audioClip.id = 1;
    audioClip.content = { model::ContentKind::Audio, 7 };
    audioClip.placement = { 1000, 5000, 300 };   // starts at 1000, reads from 300
    undo.execute (std::make_unique<model::AddClip> (1, audioClip), project);

    // A pattern clip on the same track, later on the timeline.
    model::Pattern pattern;
    pattern.id = 1;
    pattern.notes = { { 0.0, 0.25, 36, 1.0f } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);
    addTimedClip (project, undo, 1, 2, 1, kBar, kBar);

    InstrumentBank instruments (kSampleRate);
    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);
    REQUIRE_MSG (sessionProjectIsPlayable (project, bank, why), why);   // audio clips skip the bank

    ArrangementPlayer::AudioBank audio { { (model::AudioFileId) 7, ramp } };
    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank, {}, &audio));
    REQUIRE_EQ (fixture.player.lengthSamples(), 2 * kBar);

    std::vector<float> out;
    out.reserve (8000);
    fixture.player.setPlaying (true);

    while ((std::int64_t) out.size() < 7000)
    {
        fixture.processOne();
        out.insert (out.end(), fixture.left.begin(), fixture.left.end());
    }

    REQUIRE_EQ (out[999], 0.0f);                                   // before the clip
    REQUIRE (out[1000] > 0.0f && out[1000] < 301.0f / 100000.0f);   // fade-in, from offset 300
    // Past the fade: exact samples from offset 300.
    REQUIRE (std::abs (out[1100] - 401.0f / 100000.0f) < 1.0e-7f);
    REQUIRE (std::abs (out[5000] - 4301.0f / 100000.0f) < 1.0e-7f);
    REQUIRE_EQ (out[6000], 0.0f);                                  // after the clip

    // The pattern clip on the same track still plays its kick at the bar.
    fixture.renderFor (kBar - fixture.rendered);
    const auto onset = fixture.firstNonZero (kBar);
    REQUIRE (onset >= kBar && onset <= kBar + 1);

    // Without a decoded file the clip is silent, the build still succeeds.
    ArrangementFixture missing;
    REQUIRE (missing.player.build (project, bank, {}, nullptr));
    missing.player.setPlaying (true);
    REQUIRE (! missing.hasNonZeroInRange (0, 6000));
}

PHREE_TEST (audio_clip_gain_and_fades_shape_the_output)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Audio");

    auto ones = std::make_shared<dsp::SampleBuffer>();
    ones->sampleRate = kSampleRate;
    ones->left.assign (10000, 0.5f);
    ones->right = ones->left;
    undo.execute (std::make_unique<model::AddAudioFile> (
        model::AudioFile { 1, "C:/dc.wav", 10000, kSampleRate, 1 }), project);

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Audio, 1 };
    clip.placement = { 0, 8000, 0 };
    clip.mix = { -6.0206, 1000, 2000 };   // half gain, 1000 in, 2000 out
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    m3::ContentBank bank;
    ArrangementPlayer::AudioBank audio { { (model::AudioFileId) 1, ones } };
    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank, {}, &audio));
    fixture.player.setPlaying (true);

    std::vector<float> out;
    while (out.size() < 8000)
    {
        fixture.processOne();
        out.insert (out.end(), fixture.left.begin(), fixture.left.end());
    }

    REQUIRE (std::abs (out[4000] - 0.25f) < 1.0e-3f);          // 0.5 x half gain
    REQUIRE (std::abs (out[499] - 0.125f) < 2.0e-3f);          // halfway up the fade-in
    REQUIRE (out[100] < out[500] && out[500] < out[999]);
    REQUIRE (std::abs (out[6999] - 0.125f) < 2.0e-3f);         // halfway down the fade-out
    REQUIRE (out[7990] < 0.01f);
}

PHREE_TEST (audio_clip_loop_repeats_its_slice_inside_placement)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Audio");

    // A ramp file: content sample i reads (i + 1) / 100000, so the output
    // says which content sample played where.
    auto ramp = std::make_shared<dsp::SampleBuffer>();
    ramp->sampleRate = kSampleRate;

    for (int i = 0; i < 20000; ++i)
        ramp->left.push_back ((float) (i + 1) / 100000.0f);

    ramp->right = ramp->left;

    undo.execute (std::make_unique<model::AddAudioFile> (
        model::AudioFile { 7, "C:/ramp.wav", 20000, kSampleRate, 1 }), project);

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Audio, 7 };
    clip.placement = { 1000, 6000, 300 };        // starts at 1000, reads from 300
    clip.loop = model::Loop { true, 800, 1300 }; // the 500 samples to repeat
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    m3::ContentBank bank;
    ArrangementPlayer::AudioBank audio { { (model::AudioFileId) 7, ramp } };
    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank, {}, &audio));
    fixture.player.setPlaying (true);

    std::vector<float> out;
    out.reserve (8000);

    while ((std::int64_t) out.size() < 7600)
    {
        fixture.processOne();
        out.insert (out.end(), fixture.left.begin(), fixture.left.end());
    }

    REQUIRE_EQ (out[999], 0.0f);                                   // before the clip
    // Attack: from the offset, exactly as before loops existed.
    REQUIRE (std::abs (out[1100] - 401.0f / 100000.0f) < 1.0e-7f);

    // 1000 samples into the clip reaches the loop end (1300); the next sample
    // wraps to the slice start (800) instead of reading on to 1300.
    REQUIRE (std::abs (out[2000] - 801.0f / 100000.0f) < 1.0e-7f);
    REQUIRE (std::abs (out[2000] - 1301.0f / 100000.0f) > 1.0e-3f);

    // Phase 200 of the first cycle reads content 1000 ...
    REQUIRE (std::abs (out[2200] - 1001.0f / 100000.0f) < 1.0e-7f);
    // ... and one slice later the same phase reads the same content again.
    REQUIRE (std::abs (out[2700] - 1001.0f / 100000.0f) < 1.0e-7f);
    // The slice length (500) is phase 0 again: the cycle starts clean.
    REQUIRE (std::abs (out[2500] - 801.0f / 100000.0f) < 1.0e-7f);

    // The seam blends: the last samples mix the audio just past the loop end
    // into the slice start, so the wrap is not a jump.
    REQUIRE (out[2499] > 832.0f / 100000.0f);    // head alone (content 831)
    REQUIRE (out[2499] < 1332.0f / 100000.0f);   // tail alone (content 1331)
    REQUIRE_EQ (out[7000], 0.0f);                // after the placement
}

PHREE_TEST (audio_clip_loop_only_wraps_when_the_offset_reaches_the_loop_end)
{
    auto ramp = std::make_shared<dsp::SampleBuffer>();
    ramp->sampleRate = kSampleRate;

    for (int i = 0; i < 20000; ++i)
        ramp->left.push_back ((float) (i + 1) / 100000.0f);

    ramp->right = ramp->left;

    auto projectFor = [] (model::Placement placement, model::Loop loop)
    {
        model::Project project;
        model::UndoStack undo;
        undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
        addTrack (project, undo, 1, "Audio");
        undo.execute (std::make_unique<model::AddAudioFile> (
            model::AudioFile { 7, "C:/ramp.wav", 20000, kSampleRate, 1 }), project);

        model::Clip clip;
        clip.id = 1;
        clip.content = { model::ContentKind::Audio, 7 };
        clip.placement = placement;
        clip.loop = loop;
        undo.execute (std::make_unique<model::AddClip> (1, clip), project);
        return project;
    };

    // An offset past the loop end never reaches it: that clip plays through.
    auto project = projectFor ({ 0, 4000, 1400 }, model::Loop { true, 800, 1300 });
    ArrangementPlayer::AudioBank audio { { (model::AudioFileId) 7, ramp } };
    m3::ContentBank bank;
    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank, {}, &audio));
    fixture.player.setPlaying (true);

    std::vector<float> out;
    out.reserve (1600);

    while ((std::int64_t) out.size() < 1600)
    {
        fixture.processOne();
        out.insert (out.end(), fixture.left.begin(), fixture.left.end());
    }

    REQUIRE (std::abs (out[100] - 1501.0f / 100000.0f) < 1.0e-7f);
    REQUIRE (std::abs (out[1000] - 2401.0f / 100000.0f) < 1.0e-7f);

    // A slice shorter than two crossfades still loops, with a hard wrap.
    project = projectFor ({ 0, 1200, 0 }, model::Loop { true, 100, 120 });
    ArrangementFixture tiny;
    REQUIRE (tiny.player.build (project, bank, {}, &audio));
    tiny.player.setPlaying (true);

    std::vector<float> small;
    small.reserve (1200);

    while ((std::int64_t) small.size() < 1200)
    {
        tiny.processOne();
        small.insert (small.end(), tiny.left.begin(), tiny.left.end());
    }

    REQUIRE (std::abs (small[100] - 101.0f / 100000.0f) < 1.0e-7f);
    REQUIRE (std::abs (small[120] - 101.0f / 100000.0f) < 1.0e-7f);
    REQUIRE (std::abs (small[130] - 111.0f / 100000.0f) < 1.0e-7f);
    REQUIRE (std::abs (small[140] - 101.0f / 100000.0f) < 1.0e-7f);
}

PHREE_TEST (master_fader_scales_the_mix_and_moves_without_a_rebuild)
{
    auto session = makeDemoProject (kSampleRate);
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (session.project, session.bank));

    // Energy past the first block: a GainNode ramps a new target over 5 ms,
    // so the very first samples are still on the old gain by design.
    const auto energyFrom = [] (const std::vector<float>& samples, std::size_t from)
    {
        double sum = 0.0;

        for (std::size_t i = from; i < samples.size(); ++i)
            sum += std::abs ((double) samples[i]);

        return sum;
    };

    std::vector<float> loudLeft, loudRight;
    REQUIRE (renderOffline (player, 0, kBar, 512, loudLeft, loudRight));
    const auto loud = energyFrom (loudLeft, 512);
    REQUIRE (loud > 1.0);

    // Live: the fader target moves on the running graph, no rebuild (-6.02 dB
    // is exactly half).
    player.setMasterGainDb (-6.0206);
    std::vector<float> quietLeft, quietRight;
    REQUIRE (renderOffline (player, 0, kBar, 512, quietLeft, quietRight));
    REQUIRE_MSG (std::abs (energyFrom (quietLeft, 512) / loud - 0.5) < 0.01,
                 "ratio " << energyFrom (quietLeft, 512) / loud);
    player.setMasterGainDb (0.0);

    // Model: the same value through the command, and undo puts it back.
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetMasterGain> (-6.0206), session.project);
    REQUIRE (std::abs (session.project.masterGainDb() + 6.0206) < 1.0e-9);

    ArrangementPlayer rebuilt;
    rebuilt.prepare (kSampleRate, 512);
    REQUIRE (rebuilt.build (session.project, session.bank));

    std::vector<float> cmdLeft, cmdRight;
    REQUIRE (renderOffline (rebuilt, 0, kBar, 512, cmdLeft, cmdRight));
    REQUIRE_MSG (std::abs (energyFrom (cmdLeft, 512) / loud - 0.5) < 0.01,
                 "ratio " << energyFrom (cmdLeft, 512) / loud);

    REQUIRE (undo.undo (session.project));
    REQUIRE_EQ (session.project.masterGainDb(), 0.0);
}

PHREE_TEST (warp_key_is_only_for_warped_audio_at_a_different_tempo)
{
    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Audio, 7 };

    // Warp off, and a pattern clip: neither asks for a render.
    REQUIRE (! warpKeyFor (clip, kTempo).has_value());
    clip.warp = { true, 120.0 };
    REQUIRE (! warpKeyFor (clip, kTempo).has_value());   // ratio 1: exact already

    clip.warp = { true, 90.0 };
    REQUIRE (warpRatio (clip, kTempo) == 0.75);
    const auto key = warpKeyFor (clip, kTempo);
    REQUIRE (key.has_value());
    REQUIRE_EQ (key->file, model::AudioFileId { 7 });
    REQUIRE_EQ (key->milliBpm, std::int32_t { 90000 });
    REQUIRE_EQ (key->milliTempo, std::int32_t { 120000 });

    // The key includes the project tempo: the same clip at 60 BPM needs a
    // different render (ratio 1.5, not 0.75).
    REQUIRE (warpKeyFor (clip, 60.0) != key);

    clip.content.kind = model::ContentKind::Pattern;
    REQUIRE (! warpKeyFor (clip, kTempo).has_value());

    // Unusable ratios fall back to the plain buffer.
    clip.content.kind = model::ContentKind::Audio;
    clip.warp.originalBpm = 0.0;
    REQUIRE (! warpKeyFor (clip, kTempo).has_value());
    REQUIRE (warpRatio (clip, kTempo) == 1.0);
}

PHREE_TEST (warp_buffer_is_deterministic_and_keeps_the_length_and_pitch)
{
    // One second of a 220 Hz sine at 48 kHz.
    auto sine = std::make_shared<dsp::SampleBuffer>();
    sine->sampleRate = kSampleRate;

    for (int i = 0; i < 48000; ++i)
        sine->left.push_back ((float) (0.5 * std::sin (2.0 * 3.14159265358979 * 220.0 * i / kSampleRate)));
    sine->right = sine->left;

    auto countZeroCrossings = [] (const std::vector<float>& samples)
    {
        int crossings = 0;

        for (std::size_t i = 1; i < samples.size(); ++i)
            if ((samples[i - 1] < 0.0f && samples[i] >= 0.0f)
                || (samples[i - 1] >= 0.0f && samples[i] < 0.0f))
                ++crossings;

        return crossings;
    };

    const int inputCrossings = countZeroCrossings (sine->left);

    for (const double ratio : { 1.5, 0.5 })
    {
        const auto stretched = warpBuffer (*sine, ratio, kSampleRate);
        REQUIRE (stretched != nullptr);
        REQUIRE_EQ (stretched->numSamples(), (std::int64_t) std::llround (48000.0 * ratio));
        REQUIRE (stretched->sampleRate == kSampleRate);
        REQUIRE_EQ (stretched->right.size(), stretched->left.size());

        // A fixed seed means an offline render is reproducible: the golden
        // hash can never drift between runs.
        const auto again = warpBuffer (*sine, ratio, kSampleRate);
        REQUIRE (again != nullptr);
        REQUIRE_EQ (again->left.size(), stretched->left.size());
        REQUIRE (std::memcmp (again->left.data(), stretched->left.data(),
                              stretched->left.size() * sizeof (float)) == 0);
        REQUIRE (std::memcmp (again->right.data(), stretched->right.data(),
                              stretched->right.size() * sizeof (float)) == 0);

        // Pitch is preserved: the zero-crossing rate per second stays close
        // to the original. Measure the middle, away from the edges.
        const auto quarter = stretched->numSamples() / 4;
        const std::vector<float> middle (stretched->left.begin() + quarter,
                                         stretched->left.begin() + 3 * quarter);
        const double outputCrossings = (double) countZeroCrossings (middle);
        const double expected = (double) inputCrossings * (double) middle.size() / 48000.0;
        REQUIRE_MSG (std::abs (outputCrossings - expected) <= expected * 0.05,
                     "zero crossings " << outputCrossings << " vs " << expected);
    }

    // Too short for the stretcher's seek: no render, caller uses the file.
    auto tiny = std::make_shared<dsp::SampleBuffer>();
    tiny->left.assign (512, 0.25f);
    tiny->right = tiny->left;
    REQUIRE (warpBuffer (*tiny, 2.0, kSampleRate) == nullptr);

    // The editor refuses to enable warp below the same threshold, so the model
    // can never be rescaled for a buffer that has no render. At the threshold
    // a render exists; well below it there is none.
    const auto minSamples = minWarpInputSamples (2.0, kSampleRate);
    REQUIRE (minSamples > 512);

    auto fits = std::make_shared<dsp::SampleBuffer>();
    fits->left.assign ((std::size_t) minSamples, 0.25f);
    fits->right = fits->left;
    REQUIRE (warpBuffer (*fits, 2.0, kSampleRate) != nullptr);

    auto tooShort = std::make_shared<dsp::SampleBuffer>();
    tooShort->left.assign ((std::size_t) (minSamples - 5), 0.25f);
    tooShort->right = tooShort->left;
    REQUIRE (warpBuffer (*tooShort, 2.0, kSampleRate) == nullptr);
}

PHREE_TEST (arrangement_plays_the_warped_buffer_and_falls_back_to_the_file)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Audio");

    auto plain = std::make_shared<dsp::SampleBuffer>();
    plain->sampleRate = kSampleRate;
    plain->left.assign (10000, 0.25f);
    plain->right = plain->left;

    auto warped = std::make_shared<dsp::SampleBuffer>();
    warped->sampleRate = kSampleRate;
    warped->left.assign (5000, 0.75f);   // ratio 60/120 = 0.5
    warped->right = warped->left;

    undo.execute (std::make_unique<model::AddAudioFile> (
        model::AudioFile { 1, "C:/dc.wav", 10000, kSampleRate, 1 }), project);

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Audio, 1 };
    clip.placement = { 0, 4000, 0 };
    clip.warp = { true, 60.0 };
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    m3::ContentBank bank;
    ArrangementPlayer::AudioBank audio { { (model::AudioFileId) 1, plain } };
    WarpBank warps { { WarpKey { 1, 60000, 120000 }, WarpEntry { warped, {} } } };

    auto render = [] (ArrangementFixture& fixture, std::size_t count)
    {
        std::vector<float> out;
        out.reserve (count);

        while (out.size() < count)
        {
            fixture.processOne();
            out.insert (out.end(), fixture.left.begin(), fixture.left.end());
        }

        return out;
    };

    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank, {}, &audio, {}, &warps));
    fixture.player.setPlaying (true);
    REQUIRE (std::abs (render (fixture, 2000)[1000] - 0.75f) < 1.0e-3f);

    // No render (file missing, too short, warp off): the plain file plays.
    ArrangementFixture fallback;
    REQUIRE (fallback.player.build (project, bank, {}, &audio, {}, nullptr));
    fallback.player.setPlaying (true);
    REQUIRE (std::abs (render (fallback, 2000)[1000] - 0.25f) < 1.0e-3f);

    // Warp off ignores the bank entirely, even when a matching render exists.
    undo.execute (std::make_unique<model::SetClipWarp> (1, model::ClipWarp { false, 60.0 }), project);
    ArrangementFixture disabled;
    REQUIRE (disabled.player.build (project, bank, {}, &audio, {}, &warps));
    disabled.player.setPlaying (true);
    REQUIRE (std::abs (render (disabled, 2000)[1000] - 0.25f) < 1.0e-3f);
}

PHREE_TEST (tempo_change_scales_warped_audio_clips_and_leaves_plain_audio_alone)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Plain");
    addTrack (project, undo, 2, "Warped");
    undo.execute (std::make_unique<model::AddAudioFile> (
        model::AudioFile { 7, "C:/plain.wav", 200000, kSampleRate, 1 }), project);
    undo.execute (std::make_unique<model::AddAudioFile> (
        model::AudioFile { 8, "C:/warped.wav", 200000, kSampleRate, 1 }), project);

    model::Clip plain;
    plain.id = 1;
    plain.content = { model::ContentKind::Audio, 7 };
    plain.placement = { 1000, 48000, 100 };
    plain.loop = { true, 200, 40000 };
    plain.mix = { 0.0, 120, 240 };
    undo.execute (std::make_unique<model::AddClip> (1, plain), project);

    model::Clip warped;
    warped.id = 2;
    warped.content = { model::ContentKind::Audio, 8 };
    warped.placement = { 2000, 48000, 1000 };
    warped.loop = { true, 2000, 40000 };
    warped.mix = { 0.0, 120, 240 };
    warped.warp = { true, 60.0 };   // half the project tempo: content is 2x
    undo.execute (std::make_unique<model::AddClip> (2, warped), project);

    const auto before = serialise (project);
    undo.execute (makeTempoChange (project, 60.0), project);   // factor 2

    const auto* plainAfter = project.findClip (1);
    REQUIRE_EQ (plainAfter->placement.start, (std::int64_t) 2000);
    REQUIRE_EQ (plainAfter->placement.length, (std::int64_t) 48000);   // seconds
    REQUIRE_EQ (plainAfter->placement.offset, (std::int64_t) 100);
    REQUIRE_EQ (plainAfter->loop.start, (std::int64_t) 200);
    REQUIRE_EQ (plainAfter->mix.fadeIn, (std::int64_t) 120);

    const auto* warpedAfter = project.findClip (2);
    REQUIRE_EQ (warpedAfter->placement.start, (std::int64_t) 4000);
    REQUIRE_EQ (warpedAfter->placement.length, (std::int64_t) 96000);  // musical
    REQUIRE_EQ (warpedAfter->placement.offset, (std::int64_t) 2000);
    REQUIRE_EQ (warpedAfter->loop.start, (std::int64_t) 4000);
    REQUIRE_EQ (warpedAfter->loop.end, (std::int64_t) 80000);
    REQUIRE_EQ (warpedAfter->mix.fadeIn, (std::int64_t) 240);
    REQUIRE_EQ (warpedAfter->mix.fadeOut, (std::int64_t) 480);

    REQUIRE (undo.undo (project));
    REQUIRE (serialise (project) == before);
}

PHREE_TEST (warp_change_rescales_the_clip_slice_clamps_and_undoes)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Audio");
    addTrack (project, undo, 2, "Patterns");
    undo.execute (std::make_unique<model::AddAudioFile> (
        model::AudioFile { 7, "C:/loop.wav", 200000, kSampleRate, 1 }), project);

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Audio, 7 };
    clip.placement = { 0, 48000, 0 };
    clip.loop = { true, 0, 48000 };
    clip.mix = { 0.0, 100, 200 };
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    const auto neutral = serialise (project);

    // Not audio, invalid BPM, or no change: no command.
    model::Clip patternClip = clip;
    patternClip.id = 2;
    patternClip.content = { model::ContentKind::Pattern, 1 };
    undo.execute (std::make_unique<model::AddClip> (2, patternClip), project);
    REQUIRE (makeWarpChange (project, 2, model::ClipWarp { true, 90.0 }) == nullptr);
    REQUIRE (makeWarpChange (project, 1, model::ClipWarp { true, 5.0 }) == nullptr);
    REQUIRE (makeWarpChange (project, 1, clip.warp) == nullptr);

    // Half tempo: every content position halves, the musical span is kept.
    undo.execute (makeWarpChange (project, 1, model::ClipWarp { true, 60.0 }), project);
    {
        const auto* after = project.findClip (1);
        REQUIRE (after->warp == (model::ClipWarp { true, 60.0 }));
        REQUIRE_EQ (after->placement.length, (std::int64_t) 24000);
        REQUIRE_EQ (after->placement.offset, (std::int64_t) 0);
        REQUIRE_EQ (after->loop.end, (std::int64_t) 24000);
        REQUIRE_EQ (after->mix.fadeIn, (std::int64_t) 50);
        REQUIRE_EQ (after->mix.fadeOut, (std::int64_t) 100);
    }

    // Turning warp off restores the plain content positions.
    undo.execute (makeWarpChange (project, 1, model::ClipWarp { false, 60.0 }), project);
    {
        const auto* after = project.findClip (1);
        REQUIRE (! after->warp.enabled);
        REQUIRE_EQ (after->placement.length, (std::int64_t) 48000);
        REQUIRE_EQ (after->loop.end, (std::int64_t) 48000);
    }

    // Growing runs into the next clip: trim the tail to its start.
    model::Clip next = clip;
    next.id = 3;
    next.placement = { 60000, 12000, 0 };
    next.loop = { false, 0, 0 };
    next.mix = {};
    undo.execute (std::make_unique<model::AddClip> (1, next), project);
    undo.execute (makeWarpChange (project, 1, model::ClipWarp { true, 240.0 }), project);
    {
        const auto* after = project.findClip (1);
        REQUIRE (after->warp.enabled);
        REQUIRE_EQ (after->placement.start, (std::int64_t) 0);
        REQUIRE_EQ (after->placement.length, (std::int64_t) 60000);
    }

    // Two undos bring back the unwarped slice, and so on to the neutral file.
    REQUIRE (undo.undo (project));
    REQUIRE (undo.undo (project));
    REQUIRE (undo.undo (project));
    REQUIRE (undo.undo (project));
    REQUIRE (undo.undo (project));
    REQUIRE (serialise (project) == neutral);
}

PHREE_TEST (volume_and_pan_automation_shape_the_track_sample_accurately)
{
    using model::AutomationInterpolation;

    // Envelope evaluation: hold before/after, linear and step segments.
    const std::vector<model::AutomationPoint> env = {
        { 100, -20.0, AutomationInterpolation::Linear },
        { 200, 0.0, AutomationInterpolation::Step },
        { 300, -6.0, AutomationInterpolation::Linear } };
    REQUIRE_EQ (AutomationNode::valueAt (env, 0, 5.0), -20.0);
    REQUIRE_EQ (AutomationNode::valueAt (env, 150, 5.0), -10.0);
    REQUIRE_EQ (AutomationNode::valueAt (env, 250, 5.0), 0.0);    // step holds
    REQUIRE_EQ (AutomationNode::valueAt (env, 999, 5.0), -6.0);
    REQUIRE_EQ (AutomationNode::valueAt ({}, 1, 5.0), 5.0);

    // A DC audio clip through a track whose volume ramps -inf-ish to 0 dB and
    // whose pan jumps hard left at sample 4000.
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Auto");
    undo.execute (std::make_unique<model::SetTrackGain> (1, -12.0), project);   // fader ignored

    auto dc = std::make_shared<dsp::SampleBuffer>();
    dc->sampleRate = kSampleRate;
    dc->left.assign (10000, 0.5f);
    dc->right = dc->left;
    undo.execute (std::make_unique<model::AddAudioFile> (
        model::AudioFile { 1, "C:/dc.wav", 10000, kSampleRate, 1 }), project);
    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Audio, 1 };
    clip.placement = { 0, 8000, 0 };
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    undo.execute (std::make_unique<model::AddAutomationLane> (1, model::AutomationLane { 1, "volume",
        { { 0, -60.0, AutomationInterpolation::Linear }, { 2000, 0.0, AutomationInterpolation::Linear } } }),
        project);
    undo.execute (std::make_unique<model::AddAutomationLane> (1, model::AutomationLane { 2, "pan",
        { { 0, 0.0, AutomationInterpolation::Step }, { 4000, -1.0, AutomationInterpolation::Step } } }),
        project);

    m3::ContentBank bank;
    ArrangementPlayer::AudioBank audio { { (model::AudioFileId) 1, dc } };
    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank, {}, &audio));
    fixture.player.setPlaying (true);

    std::vector<float> left, right;
    while (left.size() < 6000)
    {
        fixture.processOne();
        left.insert (left.end(), fixture.left.begin(), fixture.left.end());
        right.insert (right.end(), fixture.right.begin(), fixture.right.end());
    }

    REQUIRE (left[100] < 0.01f);                            // near -60 dB
    REQUIRE (left[1000] > left[500] && left[1500] > left[1000]);
    REQUIRE (std::abs (left[3000] - 0.5f) < 1.0e-3f);       // 0 dB, centre, fader ignored
    REQUIRE (std::abs (right[3999] - 0.5f) < 1.0e-3f);
    REQUIRE (std::abs (left[4000] - 0.5f * 1.41421356f) < 1.0e-3f);   // hard left at 4000
    REQUIRE (std::abs (right[4000]) < 1.0e-6f);

    // Seeking re-positions the envelopes.
    fixture.player.setPositionImmediately (500);
    fixture.player.setPlaying (true);
    fixture.processOne();
    REQUIRE (fixture.left[0] > 0.0f && fixture.left[0] < 0.05f);
}

PHREE_TEST (tempo_change_keeps_clips_markers_and_automation_on_their_bars)
{
    auto session = makeDemoProject (kSampleRate);   // 124 BPM, 4 bars
    auto& project = session.project;
    model::UndoStack undo;
    const auto before = model::serialise (project);
    const double bar124 = kSampleRate * 60.0 / 124.0 * 4.0;

    undo.execute (std::make_unique<model::AddMarker> (model::Marker { 1, (std::int64_t) std::llround (2 * bar124), "B" }), project);
    undo.execute (std::make_unique<model::AddAutomationLane> (1, model::AutomationLane { 1, "volume",
        { { 0, -6.0, model::AutomationInterpolation::Linear },
          { (std::int64_t) std::llround (3 * bar124), 0.0, model::AutomationInterpolation::Linear } } }), project);
    const auto withExtras = model::serialise (project);

    for (const double bpm : { 62.0, 160.0 })   // slower (grow) and faster (shrink)
    {
        undo.execute (makeTempoChange (project, bpm), project);
        REQUIRE_EQ (project.tempo(), bpm);

        const double bar = kSampleRate * 60.0 / bpm * 4.0;
        const auto* clip = project.findClip (3);   // kick, scene 2: bar 3
        REQUIRE (std::abs ((double) clip->placement.start - 2 * bar) <= 2.0);
        REQUIRE (std::abs ((double) clip->placement.length - bar) <= 2.0);
        REQUIRE (std::abs ((double) project.markers().front().sample - 2 * bar) <= 2.0);
        REQUIRE (std::abs ((double) project.findTrack (1)->automationLanes[0].points[1].sample - 3 * bar) <= 2.0);

        // Still a playable project.
        m3::ContentBank bank;
        std::string why;
        REQUIRE_MSG (contentFromProject (project, InstrumentBank (kSampleRate), bank, why), why);
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (project, bank));

        REQUIRE (undo.undo (project));   // one undo step restores everything
        REQUIRE (model::serialise (project) == withExtras);
    }

    REQUIRE (makeTempoChange (project, project.tempo()) == nullptr);
    while (undo.undo (project)) {}
    REQUIRE (model::serialise (project) == before);
}

PHREE_TEST (range_edit_touches_only_the_chosen_tracks)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetSampleRate> (48000.0), project);

    for (const model::TrackId id : { (model::TrackId) 1, (model::TrackId) 2 })
    {
        model::Track track;
        track.id = id;
        track.name = "T";
        undo.execute (std::make_unique<model::AddTrack> (std::move (track)), project);
    }

    model::Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 4.0;
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);

    for (const model::TrackId id : { (model::TrackId) 1, (model::TrackId) 2 })
    {
        model::Clip clip;
        clip.id = id;
        clip.content = { model::ContentKind::Pattern, 1 };
        clip.placement = { 0, 4000, 0 };
        undo.execute (std::make_unique<model::AddClip> (id, std::move (clip)), project);
    }

    const std::vector<model::TrackId> onlySecond { 2 };
    auto steps = m3::rangeDeleteSteps (project, 1000, 2000, &onlySecond);
    REQUIRE (! steps.empty());
    undo.execute (std::make_unique<model::CommandGroup> ("DeleteTime", std::move (steps)), project);

    REQUIRE_EQ (project.findTrack (1)->clipOrder.size(), (std::size_t) 1);
    REQUIRE_EQ (project.findClip (1)->placement.length, (std::int64_t) 4000);
    REQUIRE_EQ (project.findTrack (2)->clipOrder.size(), (std::size_t) 2);
    REQUIRE_EQ (project.findClip (2)->placement.length, (std::int64_t) 1000);

    const std::vector<model::TrackId> onlyFirst { 1 };
    auto split = m3::rangeSplitSteps (project, 1000, 2000, &onlyFirst);
    undo.execute (std::make_unique<model::CommandGroup> ("SplitRange", std::move (split)), project);
    REQUIRE_EQ (project.findTrack (1)->clipOrder.size(), (std::size_t) 3);
    REQUIRE_EQ (project.findTrack (2)->clipOrder.size(), (std::size_t) 2);
}

// CTRL+D over a range copies what lies in it right after itself, clearing the
// destination; a clip crossing the range is copied in part with its content
// offset moved; one undo removes it all.
PHREE_TEST (range_duplicate_copies_the_range_after_itself)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetSampleRate> (48000.0), project);

    for (const model::TrackId id : { (model::TrackId) 1, (model::TrackId) 2 })
    {
        model::Track track;
        track.id = id;
        track.name = "T";
        undo.execute (std::make_unique<model::AddTrack> (std::move (track)), project);
    }

    model::Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 4.0;
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);

    // Track 1: a clip over [500, 1500) and one in the destination [3500, 5000).
    // Track 2: a clip in the range that must stay where it is (not chosen).
    const auto add = [&] (model::TrackId track, model::ClipId id, std::int64_t start, std::int64_t length)
    {
        model::Clip clip;
        clip.id = id;
        clip.content = { model::ContentKind::Pattern, 1 };
        clip.placement = { start, length, 0 };
        undo.execute (std::make_unique<model::AddClip> (track, std::move (clip)), project);
    };
    add (1, 1, 500, 1000);
    add (1, 2, 3500, 1500);
    add (2, 3, 1200, 500);

    const auto before = model::serialise (project);
    const std::vector<model::TrackId> chosen { 1 };
    auto steps = m3::rangeDuplicateSteps (project, 1000, 3000, chosen);
    REQUIRE (! steps.empty());
    undo.execute (std::make_unique<model::CommandGroup> ("DuplicateTime", std::move (steps)), project);

    // The part of clip 1 inside [1000, 3000) is [1000, 1500): its copy sits
    // at [3000, 3500) and starts 500 samples into the content.
    const model::Clip* copy = nullptr;

    for (const auto id : project.findTrack (1)->clipOrder)
        if (const auto* clip = project.findClip (id); clip != nullptr && clip->placement.start == 3000)
            copy = clip;

    REQUIRE (copy != nullptr);
    REQUIRE_EQ (copy->placement.length, (std::int64_t) 500);
    REQUIRE_EQ (copy->placement.offset, (std::int64_t) 500);
    REQUIRE (copy->content.id != 1);   // its own pattern

    // The destination [3000, 5000) was cleared: clip 2 is gone.
    REQUIRE (project.findClip (2) == nullptr);
    REQUIRE_EQ (project.findClip (1)->placement.length, (std::int64_t) 1000);
    REQUIRE_EQ (project.findTrack (2)->clipOrder.size(), (std::size_t) 1);

    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);

    // Nothing in the range: no steps.
    REQUIRE (m3::rangeDuplicateSteps (project, 6000, 7000, chosen).empty());
}

PHREE_TEST (empty_project_is_playable_and_round_trips)
{
    auto session = makeEmptyProject (kSampleRate, 120.0);

    REQUIRE_EQ (session.project.tracks().size(), (std::size_t) 2);
    REQUIRE (! session.project.tracks()[0].audioTrack);
    REQUIRE (session.project.tracks()[1].audioTrack);
    REQUIRE_EQ (session.project.clipCount(), (std::size_t) 0);
    REQUIRE_EQ (session.project.tempo(), 120.0);

    std::string why;
    REQUIRE_MSG (sessionProjectIsPlayable (session.project, session.bank, why), why);

    std::string error;
    auto loaded = model::deserialise (model::serialise (session.project), error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE (model::serialise (*loaded) == model::serialise (session.project));

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (session.project, session.bank));
}

PHREE_TEST (offline_render_matches_live_playback_and_is_deterministic)
{
    auto session = makeDemoProject (kSampleRate);

    const auto build = [&] (ArrangementPlayer& player)
    {
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (session.project, session.bank));
    };

    ArrangementPlayer live;
    build (live);
    const auto length = live.lengthSamples();
    REQUIRE (length > 0);

    // Reference: the same player driven like the audio callback.
    std::vector<float> refL ((std::size_t) length), refR ((std::size_t) length);
    live.setPlaying (true);

    for (std::int64_t done = 0; done < length; done += 512)
    {
        const int n = (int) std::min<std::int64_t> (512, length - done);
        live.process (refL.data() + done, refR.data() + done, n);
    }

    const std::int64_t tail = 4800;
    std::vector<float> aL, aR, bL, bR;

    ArrangementPlayer first;
    build (first);
    REQUIRE (renderOffline (first, 0, length + tail, 333, aL, aR));
    REQUIRE_EQ ((std::int64_t) aL.size(), length + tail);
    REQUIRE (std::equal (refL.begin(), refL.end(), aL.begin()));
    REQUIRE (std::equal (refR.begin(), refR.end(), aR.begin()));

    // Same project, different block size: bit-identical (null test).
    ArrangementPlayer second;
    build (second);
    REQUIRE (renderOffline (second, 0, length + tail, 512, bL, bR));
    REQUIRE (aL == bL);
    REQUIRE (aR == bR);

    // An aborting hook stops the render and reports failure.
    ArrangementPlayer third;
    build (third);
    int blocks = 0;
    REQUIRE (! renderOffline (third, 0, length, 512, bL, bR, [&] { return ++blocks < 3; }));
    REQUIRE_EQ (blocks, 3);
}

PHREE_TEST (sample_rate_change_keeps_every_position_in_seconds)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;

    REQUIRE_EQ (project.sampleRate(), kSampleRate);
    undo.execute (std::make_unique<model::AddMarker> (model::Marker { 1, 96000, "Two s" }), project);
    const auto before = model::serialise (project);
    const auto* clip = project.findClip (3);
    const auto start = clip->placement.start, length = clip->placement.length;

    undo.execute (makeSampleRateChange (project, 44100.0), project);
    REQUIRE_EQ (project.sampleRate(), 44100.0);
    REQUIRE_EQ (project.markers().front().sample, (std::int64_t) 88200);
    clip = project.findClip (3);
    REQUIRE (std::abs ((double) clip->placement.start - start * 44100.0 / kSampleRate) <= 1.0);
    REQUIRE (std::abs ((double) clip->placement.length - length * 44100.0 / kSampleRate) <= 1.0);

    // Still playable at the new rate.
    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, InstrumentBank (44100.0), bank, why), why);
    ArrangementPlayer player;
    player.prepare (44100.0, 512);
    REQUIRE (player.build (project, bank));

    REQUIRE (makeSampleRateChange (project, 44100.0) == nullptr);
    REQUIRE (makeSampleRateChange (project, 0.0) == nullptr);

    REQUIRE (undo.undo (project));   // one step back to 48 kHz exactly
    REQUIRE (model::serialise (project) == before);
}

PHREE_TEST (split_and_join_do_not_change_playback)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;

    const auto render = [&]
    {
        m3::ContentBank bank;
        std::string why;
        REQUIRE_MSG (contentFromProject (project, InstrumentBank (kSampleRate), bank, why), why);
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (project, bank));
        std::vector<float> left, right;
        REQUIRE (renderOffline (player, 0, player.lengthSamples() + 4800, 512, left, right));
        return left;
    };

    // Stretch a clip over two cycles so the right half really needs the
    // offset: without it, it would restart the pattern at the split.
    model::UndoStack undo;
    const auto* clip = project.findClip (2);   // kick, scene 1
    auto longer = clip->placement;
    longer.length *= 2;
    for (int i = 0; i < numDemoPatterns; ++i)   // clear the clips after it on the track
        if (const auto* c = project.findClip ((model::ClipId) (3 + i));
            c != nullptr && project.trackOf (c->id) == project.trackOf (2))
            undo.execute (std::make_unique<model::RemoveClip> (c->id), project);
    undo.execute (std::make_unique<model::SetPlacement> (2, longer), project);

    const auto before = model::serialise (project);
    const auto reference = render();

    const auto at = longer.start + longer.length * 3 / 7;   // not on a note
    const auto newId = nextClipId (project);
    REQUIRE (makeClipSplit (project, 2, longer.start, newId) == nullptr);   // edge: no-op
    undo.execute (makeClipSplit (project, 2, at, newId), project);

    const auto* left = project.findClip (2);
    const auto* right = project.findClip (newId);
    REQUIRE (left != nullptr && right != nullptr);
    REQUIRE_EQ (left->placement.length, at - longer.start);
    REQUIRE_EQ (right->placement.start, at);
    REQUIRE_EQ (right->placement.offset, at - longer.start);
    REQUIRE (render() == reference);

    // Persisted pattern offset survives a round-trip.
    std::string error;
    REQUIRE (model::deserialise (model::serialise (project), error).has_value());

    REQUIRE (makeClipJoin (project, newId) == nullptr);   // nothing continues it
    undo.execute (makeClipJoin (project, 2), project);
    REQUIRE (model::serialise (project) == before);

    REQUIRE (undo.undo (project));   // join
    REQUIRE (undo.undo (project));   // split
    REQUIRE (model::serialise (project) == before);
}

PHREE_TEST (note_block_duplicate_and_paste_grow_the_pattern)
{
    model::Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 4.0;
    pattern.notes = { { 1.0, 0.5, 60, 0.8f }, { 2.0, 0.75, 64, 0.5f }, { 3.5, 0.25, 67, 1.0f } };

    // Notes 0 and 1 run from beat 1 to 2.75: span 1.75 rounds up to 2 on a whole-beat grid.
    const auto block = noteBlock (pattern, { 0, 1 }, 1.0);
    REQUIRE_EQ (block.notes.size(), (std::size_t) 2);
    REQUIRE_EQ (block.startBeat, 1.0);
    REQUIRE_EQ (block.span, 2.0);
    REQUIRE_EQ (block.notes[0].beat, 0.0);
    REQUIRE_EQ (block.notes[1].beat, 1.0);

    // Ctrl+D: copy at 1 + 2 = 3; the second copy (at 4) needs a new bar.
    auto dup = insertNotes (pattern, block.notes, block.startBeat + block.span, 4.0, 64);
    REQUIRE_EQ (dup.pattern.lengthBeats, 8.0);
    REQUIRE_EQ (dup.inserted.size(), (std::size_t) 2);
    REQUIRE_EQ (dup.pattern.notes[dup.inserted[0]].beat, 3.0);
    REQUIRE_EQ (dup.pattern.notes[dup.inserted[1]].beat, 4.0);
    REQUIRE_EQ (dup.pattern.notes.size(), (std::size_t) 5);
    REQUIRE (model::isValid (dup.pattern));

    // Capped length: notes that cannot fit are dropped, nothing else changes.
    auto capped = insertNotes (pattern, block.notes, 3.5, 4.0, 1);
    REQUIRE_EQ (capped.pattern.lengthBeats, 4.0);
    REQUIRE_EQ (capped.inserted.size(), (std::size_t) 1);
    REQUIRE_EQ (capped.pattern.notes[capped.inserted[0]].length, 0.5);
    REQUIRE (model::isValid (capped.pattern));

    REQUIRE (noteBlock (pattern, {}, 0.25).notes.empty());
}

PHREE_TEST (clip_copies_are_independent_and_need_room)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;

    const auto source = *project.findClip (1);
    const auto track = *project.trackOf (1);
    const auto pattern = *project.findPattern (source.content.id);
    const auto end = [&]
    {
        std::int64_t e = 0;
        for (const auto id : project.findTrack (track)->clipOrder)
            e = std::max (e, project.findClip (id)->placement.start + project.findClip (id)->placement.length);
        return e;
    }();

    // Occupied place: rejected, nothing added.
    const auto before = model::serialise (project);
    undo.execute (makeClipCopy (source, &pattern, track, source.placement.start,
                                nextClipId (project), nextPatternId (project)), project);
    REQUIRE (model::serialise (project) == before);

    const auto newClip = nextClipId (project);
    const auto newPattern = nextPatternId (project);
    undo.execute (makeClipCopy (source, &pattern, track, end, newClip, newPattern), project);
    const auto* copy = project.findClip (newClip);
    REQUIRE (copy != nullptr);
    REQUIRE_EQ (copy->placement.start, end);
    REQUIRE_EQ (copy->content.id, (std::uint64_t) newPattern);
    REQUIRE (project.findPattern (newPattern)->notes == pattern.notes);

    // Editing the copy's pattern leaves the original alone.
    auto edited = *project.findPattern (newPattern);
    edited.notes.clear();
    undo.execute (std::make_unique<model::SetPattern> (edited), project);
    REQUIRE (project.findPattern (source.content.id)->notes == pattern.notes);

    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, InstrumentBank (kSampleRate), bank, why), why);

    while (undo.undo (project)) {}
    REQUIRE (model::serialise (project) == before);
}

// Duplicate puts the copy right after its source, and the span it lands on
// gives way in the same undo step (ADR 0051) instead of the copy being
// refused: a track whose clips sit back to back — every full arrangement —
// made Duplicate do nothing at all (found in the window, 28 Oct).
PHREE_TEST (a_duplicated_clip_lands_after_its_source_and_wins_the_span)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Vox");

    model::Pattern pattern;
    pattern.id = 10;
    pattern.lengthBeats = 4.0;
    pattern.notes = { { 0.0, 1.0f, 60 } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);

    model::Pattern next;
    next.id = 11;
    next.lengthBeats = 4.0;
    next.notes = { { 1.0, 1.0f, 62 } };
    undo.execute (std::make_unique<model::AddPattern> (next), project);

    model::Clip source;
    source.id = 1;
    source.content = { model::ContentKind::Pattern, pattern.id };
    source.placement = { 0, 2000, 0 };
    undo.execute (std::make_unique<model::AddClip> (1, source), project);

    // Back to back: the slot the copy wants is already taken.
    model::Clip neighbour;
    neighbour.id = 2;
    neighbour.content = { model::ContentKind::Pattern, next.id };
    neighbour.placement = { 2000, 1000, 0 };
    undo.execute (std::make_unique<model::AddClip> (1, neighbour), project);

    const auto before = model::serialise (project);

    // The app's duplicate commit order: one id counter for the split tails
    // and the copy, the clearing steps first, then the copy itself.
    const auto start = (std::int64_t) 2000;
    model::ClipId newClip = nextClipId (project);
    auto steps = spanClearingSteps (project, 0, 0, { start, source.placement.length, 0 }, newClip);
    auto copy = makeClipCopy (*project.findClip (1), project.findPattern (pattern.id), 1, start,
                              newClip, nextPatternId (project));

    REQUIRE (copy != nullptr);
    steps.push_back (std::move (copy));
    undo.execute (std::make_unique<model::CommandGroup> ("CopyClip", std::move (steps)), project);

    // The copy landed where it was dropped, and the clip that was there is gone.
    const auto* landed = project.findClip (newClip);
    REQUIRE (landed != nullptr);
    REQUIRE_EQ (landed->placement.start, start);
    REQUIRE_EQ (landed->placement.length, source.placement.length);
    REQUIRE (project.findClip (2) == nullptr);

    // One undo is the whole duplicate: the neighbour is back, the copy gone.
    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);
    REQUIRE (project.findClip (2) != nullptr);
    REQUIRE (project.findClip (newClip) == nullptr);
}

// A time selection is not a clip (ADR 0081): Delete clears the span on every
// track in one undo step — a clip inside it goes, a clip that sticks out is
// trimmed, and one that straddles both edges keeps its head and gets a new
// tail, the same surgery a drop does (ADR 0051).
PHREE_TEST (deleting_a_time_range_trims_splits_and_removes_in_one_undo)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Vox");
    addTrack (project, undo, 2, "Gtr");
    addTrack (project, undo, 3, "Keys");
    addTrack (project, undo, 4, "Pad");

    model::Pattern pattern;
    pattern.id = 10;
    pattern.lengthBeats = 4.0;
    pattern.notes = { { 0.0, 1.0f, 60 } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);

    const auto place = [&] (model::ClipId id, model::TrackId track,
                            std::int64_t start, std::int64_t length)
    {
        model::Clip clip;
        clip.id = id;
        clip.content = { model::ContentKind::Pattern, pattern.id };
        clip.placement = { start, length, 0 };
        undo.execute (std::make_unique<model::AddClip> (track, clip), project);
    };

    // Clips never overlap on a track, so each case lives on its own track.
    place (1, 1, 0, 4000);      // straddles both edges of [1000, 3000)
    place (2, 2, 1000, 1000);   // entirely inside the range
    place (3, 3, 500, 1000);    // sticks out of the range's start only
    place (4, 4, 4000, 1000);   // after the range

    const auto before = model::serialise (project);
    const auto depth = undo.depth();

    auto steps = m3::rangeDeleteSteps (project, 1000, 3000);
    REQUIRE (! steps.empty());
    undo.execute (std::make_unique<model::CommandGroup> ("DeleteTime", std::move (steps)),
                  project);

    // The whole range is one undo entry, not one per clip.
    REQUIRE_EQ (undo.depth(), depth + 1);

    // Head of the straddled clip keeps its id and stops where the range starts.
    const auto* head = project.findClip (1);
    REQUIRE (head != nullptr);
    REQUIRE_EQ (head->placement.start, 0);
    REQUIRE_EQ (head->placement.length, 1000);

    // Its tail is a new clip that continues the content after the range.
    const model::Clip* tail = nullptr;

    for (const auto id : project.findTrack (1)->clipOrder)
        if (const auto* clip = project.findClip (id);
            clip != nullptr && clip->placement.start == 3000)
            tail = clip;

    REQUIRE (tail != nullptr);
    REQUIRE_EQ (tail->placement.length, 1000);
    REQUIRE_EQ (tail->placement.offset, 3000);

    // What the range covered is gone; what it only bit into is trimmed; what
    // it missed is untouched.
    REQUIRE (project.findClip (2) == nullptr);
    REQUIRE (project.findClip (3) != nullptr);
    REQUIRE_EQ (project.findClip (3)->placement.start, 500);
    REQUIRE_EQ (project.findClip (3)->placement.length, 500);
    REQUIRE (project.findClip (4) != nullptr);
    REQUIRE_EQ (project.findClip (4)->placement.length, 1000);

    // One undo puts every clip back exactly as it was.
    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);
    REQUIRE (project.findClip (2) != nullptr);
    REQUIRE_EQ (project.findClip (1)->placement.length, 4000);
}

// Split over a selection cuts at both edges and leaves the audio in place: a
// clip that spans the range becomes three pieces that play as before.
PHREE_TEST (splitting_a_time_range_cuts_clips_at_both_edges)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Vox");
    addTrack (project, undo, 2, "Gtr");

    model::Pattern pattern;
    pattern.id = 10;
    pattern.lengthBeats = 4.0;
    pattern.notes = { { 0.0, 1.0f, 60 } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);

    const auto place = [&] (model::ClipId id, model::TrackId track,
                            std::int64_t start, std::int64_t length)
    {
        model::Clip clip;
        clip.id = id;
        clip.content = { model::ContentKind::Pattern, pattern.id };
        clip.placement = { start, length, 0 };
        undo.execute (std::make_unique<model::AddClip> (track, clip), project);
    };

    place (1, 1, 0, 4000);      // spans [1000, 3000): three pieces
    place (2, 1, 4000, 1000);   // untouched
    place (3, 2, 1500, 500);    // inside the range, no edge inside it

    const auto before = model::serialise (project);

    auto steps = m3::rangeSplitSteps (project, 1000, 3000);
    REQUIRE (! steps.empty());
    undo.execute (std::make_unique<model::CommandGroup> ("SplitRange", std::move (steps)),
                  project);

    const auto* head = project.findClip (1);
    REQUIRE (head != nullptr);
    REQUIRE_EQ (head->placement.start, 0);
    REQUIRE_EQ (head->placement.length, 1000);

    // The pieces meet the range edges and carry on the content where the
    // previous piece stopped.
    const model::Clip* middle = nullptr;
    const model::Clip* last = nullptr;

    for (const auto id : project.findTrack (1)->clipOrder)
    {
        const auto* clip = project.findClip (id);

        if (clip == nullptr)
            continue;

        if (clip->placement.start == 1000)
            middle = clip;
        else if (clip->placement.start == 3000)
            last = clip;
    }

    REQUIRE (middle != nullptr);
    REQUIRE_EQ (middle->placement.length, 2000);
    REQUIRE_EQ (middle->placement.offset, 1000);

    REQUIRE (last != nullptr);
    REQUIRE_EQ (last->placement.length, 1000);
    REQUIRE_EQ (last->placement.offset, 3000);

    // A split keeps every sample: the untouched clips are still whole.
    REQUIRE (project.findClip (2) != nullptr);
    REQUIRE_EQ (project.findClip (3)->placement.length, 500);

    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);
}

// A range that covers nothing must not open an undo entry: deleting empty time
// is not an edit, and a selection outside every clip splits nothing.
PHREE_TEST (a_range_with_nothing_under_it_has_nothing_to_do)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Vox");

    model::Pattern pattern;
    pattern.id = 10;
    pattern.lengthBeats = 4.0;
    pattern.notes = { { 0.0, 1.0f, 60 } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Pattern, pattern.id };
    clip.placement = { 0, 1000, 0 };
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    // Empty range.
    REQUIRE (m3::rangeDeleteSteps (project, 1000, 1000).empty());
    REQUIRE (m3::rangeSplitSteps (project, 1000, 1000).empty());

    // Range after every clip.
    REQUIRE (m3::rangeDeleteSteps (project, 5000, 6000).empty());
    REQUIRE (m3::rangeSplitSteps (project, 5000, 6000).empty());
}

// Dragging a selection (ADR 0081): the band between the edges moves the whole
// range, a handle moves one edge. Neither leaves the timeline and neither can
// empty the range, which is where a hand-written clamp usually goes wrong.
PHREE_TEST (a_dragged_time_range_keeps_its_length_and_its_edges)
{
    const m3::TimeRange range { 1000, 3000 };

    // Body drag: whatever was grabbed stays under the mouse.
    {
        const auto moved = m3::movedRange (range, 1500, 1600);
        REQUIRE_EQ (moved.start, 1100);
        REQUIRE_EQ (moved.end, 3100);
    }

    // Dragged past zero: it stops at zero and keeps its length.
    {
        const auto moved = m3::movedRange (range, 2500, 0);
        REQUIRE_EQ (moved.start, 0);
        REQUIRE_EQ (moved.end, 2000);
    }

    // Start handle: only the start moves, and it stops one sample short.
    {
        const auto moved = m3::resizedRange (range, true, 400);
        REQUIRE_EQ (moved.start, 400);
        REQUIRE_EQ (moved.end, 3000);
    }

    {
        const auto clamped = m3::resizedRange (range, true, 9000);
        REQUIRE_EQ (clamped.start, 2999);
        REQUIRE_EQ (clamped.end, 3000);
    }

    {
        const auto clamped = m3::resizedRange (range, true, -50);
        REQUIRE_EQ (clamped.start, 0);
        REQUIRE_EQ (clamped.end, 3000);
    }

    // End handle: the same on the other side.
    {
        const auto moved = m3::resizedRange (range, false, 5000);
        REQUIRE_EQ (moved.start, 1000);
        REQUIRE_EQ (moved.end, 5000);
    }

    {
        const auto clamped = m3::resizedRange (range, false, 0);
        REQUIRE_EQ (clamped.start, 1000);
        REQUIRE_EQ (clamped.end, 1001);
    }

    // An empty selection has nothing to grab.
    const m3::TimeRange empty;
    {
        const auto moved = m3::movedRange (empty, 100, 500);
        REQUIRE_EQ (moved.start, 0);
        REQUIRE_EQ (moved.end, 0);
    }

    {
        const auto resized = m3::resizedRange (empty, true, 500);
        REQUIRE_EQ (resized.start, 0);
        REQUIRE_EQ (resized.end, 0);
    }
}

PHREE_TEST (quantize_moves_starts_to_the_grid_and_keeps_order)
{
    model::Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 4.0;
    pattern.notes = { { 0.1, 0.5, 60, 0.8f }, { 1.6, 0.25, 62, 0.8f }, { 3.95, 0.05, 64, 0.8f } };

    // Selected only: note 1 snaps to 1.5, the others stay.
    auto one = quantizeNotes (pattern, { 1 }, 0.5, 1.0);
    REQUIRE_EQ (one.notes[0].beat, 0.1);
    REQUIRE (std::abs (one.notes[1].beat - 1.5) < 1.0e-12);
    REQUIRE_EQ (one.notes[2].beat, 3.95);

    // All, 50 %: halfway to the grid.
    auto half = quantizeNotes (pattern, {}, 0.5, 0.5);
    REQUIRE (std::abs (half.notes[0].beat - 0.05) < 1.0e-12);
    REQUIRE (std::abs (half.notes[1].beat - 1.55) < 1.0e-12);

    // A start that would snap onto the cycle end stays inside it.
    auto all = quantizeNotes (pattern, {}, 0.5, 1.0);
    REQUIRE (std::abs (all.notes[2].beat - 3.5) < 1.0e-12);
    REQUIRE_EQ (all.notes[0].length, 0.5);
    model::sortNotes (all.notes);
    REQUIRE (model::isValid (all));
}

PHREE_TEST (sandbox_effect_node_processes_input_over_a_fixed_latency)
{
    using namespace phree::m3::sandbox;

    HostProcess host (currentExecutablePath(), "", "", 48000.0, 512);
    REQUIRE_MSG (host.isReady(), "fake host must load: " << host.error());

    SandboxEffectNode node (host);
    node.prepare (48000.0, 512);
    REQUIRE_EQ (node.latencySamples(), 1024 + 37);

    std::vector<float> left (512), right (512);
    float* channels[2] = { left.data(), right.data() };

    // Block n carries the value n + 1; the fake host returns half of it,
    // two blocks later (the bridge delay).
    for (int block = 0; block < 6; ++block)
    {
        std::fill (left.begin(), left.end(), (float) (block + 1));
        std::fill (right.begin(), right.end(), -(float) (block + 1));
        node.process (channels, 2, 512);
        REQUIRE (waitRendered (host, (std::uint64_t) (block + 1) * 512));

        if (block < 2)
        {
            REQUIRE (left.front() == 0.0f && left.back() == 0.0f);
        }
        else
        {
            REQUIRE_EQ (left.front(), 0.5f * (float) (block - 1));
            REQUIRE_EQ (left.back(), 0.5f * (float) (block - 1));
            REQUIRE_EQ (right.front(), -0.5f * (float) (block - 1));
        }
    }

    REQUIRE_EQ (host.underruns(), 0u);
}

PHREE_TEST (sandbox_effect_node_is_silent_after_the_host_dies)
{
    using namespace phree::m3::sandbox;

    // The fake host exits after two rendered blocks, like a crashing effect.
    HostProcess host (currentExecutablePath(), "", "", 48000.0, 512, 20000, 2);
    REQUIRE_MSG (host.isReady(), "fake host must load: " << host.error());

    SandboxEffectNode node (host);
    node.prepare (48000.0, 512);

    std::vector<float> left (512, 1.0f), right (512, 1.0f);
    float* channels[2] = { left.data(), right.data() };

    for (int block = 0; block < 4; ++block)
    {
        node.process (channels, 2, 512);
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }

    for (int waited = 0; waited < 2000 && host.isAlive(); ++waited)
        std::this_thread::sleep_for (std::chrono::milliseconds (1));

    REQUIRE_MSG (! host.isAlive(), "the fake host was expected to crash");

    // A dead effect host must not take the audio thread down; the insert goes
    // silent for the blocks it cannot answer.
    std::fill (left.begin(), left.end(), 1.0f);
    std::fill (right.begin(), right.end(), 1.0f);
    node.process (channels, 2, 512);

    REQUIRE (std::all_of (left.begin(), left.end(), [] (float value) { return value == 0.0f; }));
    REQUIRE (std::all_of (right.begin(), right.end(), [] (float value) { return value == 0.0f; }));
}

namespace
{
    /// A latency-reporting test insert: scales by `gain`, delays by `delay`.
    class ScaleDelayNode final : public phree::engine::AudioNode
    {
    public:
        ScaleDelayNode (float gain, int delay) : gain_ (gain), delay_ (delay) {}

        void prepare (double, int) override
        {
            history_.assign (2, std::vector<float> ((std::size_t) delay_ + 1, 0.0f));
            write_ = 0;
        }

        void reset() noexcept override {}

        void process (float* const* channels, int, int numSamples) noexcept override
        {
            for (int i = 0; i < numSamples; ++i)
                for (int c = 0; c < 2; ++c)
                {
                    auto& line = history_[(std::size_t) c];
                    line[write_] = channels[c][i];
                    channels[c][i] = gain_ * line[(write_ + 1) % line.size()];
                    if (c == 1)
                        write_ = (write_ + 1) % line.size();
                }
        }

        int latencySamples() const noexcept override { return delay_; }

    private:
        float gain_;
        int delay_;
        std::vector<std::vector<float>> history_;
        std::size_t write_ = 0;
    };
}

PHREE_TEST (insert_chain_processes_in_order_and_bypass_is_bit_exact)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;

    const auto render = [&] (const ArrangementPlayer::InsertFactory& factory)
    {
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (project, session.bank, {}, nullptr, factory));
        std::vector<float> left, right;
        REQUIRE (renderOffline (player, 0, player.lengthSamples(), 512, left, right));
        return std::make_pair (std::move (left), player.latencySamples());
    };

    const auto makeNode = [] (const model::Track&, const model::Insert& insert)
        -> std::unique_ptr<phree::engine::AudioNode>
    {
        return std::make_unique<ScaleDelayNode> (insert.key == "test:half" ? 0.5f : 2.0f, 64);
    };

    const auto dry = render (makeNode).first;   // no inserts yet
    const auto kick = project.tracks().front().id;

    // Every insert bypassed: not in the path, output bit-identical (null test).
    undo.execute (std::make_unique<model::SetTrackInserts> (kick, std::vector<model::Insert> {
        { 1, "test:half", true, "" }, { 2, "test:double", true, "" } }), project);
    const auto bypassed = render (makeNode);
    REQUIRE (bypassed.first == dry);
    REQUIRE_EQ (bypassed.second, 0);

    // Half then double: unity again, and the graph compensates both delays.
    undo.execute (std::make_unique<model::SetTrackInserts> (kick, std::vector<model::Insert> {
        { 1, "test:half", false, "" }, { 2, "test:double", false, "" } }), project);
    const auto active = render (makeNode);
    REQUIRE_EQ (active.second, 128);
    REQUIRE_EQ (active.first.size(), dry.size());

    for (std::size_t i = 0; i < dry.size(); ++i)
        REQUIRE_MSG (std::abs (active.first[i] - dry[i]) < 1.0e-6f, "sample " << i);

    // Half only: the kick track is halved, the rest untouched.
    undo.execute (std::make_unique<model::SetTrackInserts> (kick, std::vector<model::Insert> {
        { 1, "test:half", false, "" } }), project);
    const auto half = render (makeNode);
    REQUIRE (half.first != dry);

    // A factory that cannot build the effect leaves the track dry.
    const auto dryAgain = render ([] (const model::Track&, const model::Insert&)
                                  -> std::unique_ptr<phree::engine::AudioNode> { return nullptr; });
    REQUIRE (dryAgain.first == dry);
}

// ADR 0123: the master's chain processes the whole mix before the master
// fader, in order, PDC included; bypassed or empty it is not in the path.
PHREE_TEST (master_insert_chain_processes_the_mix_and_bypass_is_bit_exact)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;

    const auto render = [&] (const ArrangementPlayer::InsertFactory& factory)
    {
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (project, session.bank, {}, nullptr, factory));
        std::vector<float> left, right;
        REQUIRE (renderOffline (player, 0, player.lengthSamples(), 512, left, right));
        return std::make_pair (std::move (left), player.latencySamples());
    };

    const auto makeNode = [] (const model::Track&, const model::Insert& insert)
        -> std::unique_ptr<phree::engine::AudioNode>
    {
        return std::make_unique<ScaleDelayNode> (insert.key == "test:half" ? 0.5f : 2.0f, 64);
    };

    const auto dry = render (makeNode);
    REQUIRE_EQ (dry.second, 0);

    // Bypassed: not in the path, bit-identical (null test).
    undo.execute (std::make_unique<model::SetTrackInserts> (model::masterTrackId, std::vector<model::Insert> {
        { 1, "test:half", true, "" } }), project);
    REQUIRE (render (makeNode).first == dry.first);

    // Half on the master: every sample of the mix halves, delayed by the
    // node's 64 samples, which the graph reports as its latency.
    undo.execute (std::make_unique<model::SetTrackInserts> (model::masterTrackId, std::vector<model::Insert> {
        { 1, "test:half", false, "" } }), project);
    const auto half = render (makeNode);
    REQUIRE_EQ (half.second, 64);
    REQUIRE_EQ (half.first.size(), dry.first.size());

    bool heard = false;

    for (std::size_t i = 0; i < dry.first.size(); ++i)
    {
        REQUIRE_MSG (std::abs (half.first[i] - 0.5f * dry.first[i]) < 1.0e-6f, "sample " << i);
        heard = heard || dry.first[i] != 0.0f;
    }

    REQUIRE (heard);

    // Half then double: unity again, both delays compensated.
    undo.execute (std::make_unique<model::SetTrackInserts> (model::masterTrackId, std::vector<model::Insert> {
        { 1, "test:half", false, "" }, { 2, "test:double", false, "" } }), project);
    const auto unity = render (makeNode);
    REQUIRE_EQ (unity.second, 128);

    for (std::size_t i = 0; i < dry.first.size(); ++i)
        REQUIRE_MSG (std::abs (unity.first[i] - dry.first[i]) < 1.0e-6f, "sample " << i);

    // Undone back to an empty master: the graph is the old one, bit for bit.
    REQUIRE (undo.undo (project));
    REQUIRE (undo.undo (project));
    REQUIRE (undo.undo (project));
    REQUIRE (project.masterTrack().inserts.empty());
    REQUIRE (render (makeNode).first == dry.first);
}

namespace
{
    /// A master device with one automatable parameter: its gain, written by
    /// a param lane (atomic, as a Phly module's setParam is).
    class LaneGainNode final : public phree::engine::AudioNode
    {
    public:
        void prepare (double, int) override {}
        void reset() noexcept override {}

        void process (float* const* channels, int numChannels, int numSamples) noexcept override
        {
            const float g = gain.load (std::memory_order_relaxed);

            for (int c = 0; c < numChannels; ++c)
                for (int i = 0; i < numSamples; ++i)
                    channels[c][i] *= g;
        }

        const char* name() const noexcept override { return "LaneGainNode"; }

        static void apply (void* context, int, float normalised) noexcept
        {
            static_cast<LaneGainNode*> (context)->gain.store (normalised, std::memory_order_relaxed);
        }

        std::atomic<float> gain { 1.0f };
    };
}

// ADR 0124: the master's volume lane follows its envelope sample by sample
// after the fader, which holds unity while the lane exists (so the master
// fader setting is ignored, like a track's). A master device parameter lane is
// applied on the same 64-sample steps as a track's (ADR 0057). Without lanes
// the render is the old one, bit for bit.
PHREE_TEST (master_volume_and_device_lanes_follow_their_envelopes)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;

    const auto render = [&] (LaneGainNode** device = nullptr)
    {
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        const ArrangementPlayer::InsertFactory factory = [device] (const model::Track&, const model::Insert&)
            -> std::unique_ptr<phree::engine::AudioNode>
        {
            auto node = std::make_unique<LaneGainNode>();

            if (device != nullptr)
                *device = node.get();

            return node;
        };

        REQUIRE (player.build (project, session.bank, {}, nullptr, factory));

        if (device != nullptr && *device != nullptr)
            for (const auto& lane : project.masterTrack().automationLanes)
                if (lane.parameter.rfind ("insert:", 0) == 0)
                    player.addParamLane (lane.points, &LaneGainNode::apply, *device, 0);

        std::vector<float> left, right;
        REQUIRE (renderOffline (player, 0, player.lengthSamples(), 512, left, right));
        return left;
    };

    const auto dry = render();
    REQUIRE (! dry.empty());

    // Volume: unity, a step to -12 dB at a sample that is not on any block or
    // 64-sample boundary, then a linear ramp to -60 dB. The fader is set to
    // -30 dB to prove the lane, not the fader, carries the level.
    const std::int64_t step = 30001, rampEnd = 60000;
    REQUIRE ((std::int64_t) dry.size() > rampEnd + 1000);

    undo.execute (std::make_unique<model::SetMasterGain> (-30.0), project);
    undo.execute (std::make_unique<model::AddAutomationLane> (model::masterTrackId, model::AutomationLane {
        1, "volume", { { 0, 0.0, model::AutomationInterpolation::Step },
                       { step, -12.0, model::AutomationInterpolation::Linear },
                       { rampEnd, -60.0, model::AutomationInterpolation::Linear } } }), project);
    REQUIRE_EQ (project.masterTrack().automationLanes.size(), (std::size_t) 1);

    const auto automated = render();
    REQUIRE_EQ (automated.size(), dry.size());

    const auto& points = project.masterTrack().automationLanes.front().points;
    bool heardBefore = false, heardAfter = false;

    for (std::size_t i = 0; i < dry.size(); ++i)
    {
        const double db = AutomationNode::valueAt (points, (std::int64_t) i, 0.0);
        const float expected = (float) (dry[i] * std::pow (10.0, db / 20.0));
        REQUIRE_MSG (std::abs (automated[i] - expected) <= 1.0e-6f + 1.0e-5f * std::abs (dry[i]),
                     "sample " << i << ": " << automated[i] << " vs " << expected);

        if ((std::int64_t) i < step)
            heardBefore = heardBefore || dry[i] != 0.0f;
        else
            heardAfter = heardAfter || dry[i] != 0.0f;
    }

    REQUIRE (heardBefore);
    REQUIRE (heardAfter);

    // The sample before the step is at unity exactly; the step sample is not.
    REQUIRE (automated[(std::size_t) step - 1] == dry[(std::size_t) step - 1]);

    // Without the lane the -30 dB fader is back in charge.
    REQUIRE (undo.undo (project));
    REQUIRE (project.masterTrack().automationLanes.empty());
    const auto faderOnly = render();

    // Device lane on a master insert: 1.0 until 4096, then 0.25. 4096 is on
    // a 64-sample step, so the change lands exactly there.
    undo.execute (std::make_unique<model::SetTrackInserts> (model::masterTrackId, std::vector<model::Insert> {
        { 1, "test:lane-gain", false, "" } }), project);
    undo.execute (std::make_unique<model::AddAutomationLane> (model::masterTrackId, model::AutomationLane {
        2, "insert:1:gain", { { 0, 1.0, model::AutomationInterpolation::Step },
                              { 4096, 0.25, model::AutomationInterpolation::Step } } }), project);
    REQUIRE_EQ (project.masterTrack().automationLanes.size(), (std::size_t) 1);

    LaneGainNode* device = nullptr;
    const auto driven = render (&device);
    REQUIRE (device != nullptr);
    REQUIRE_EQ (driven.size(), faderOnly.size());

    bool heardLow = false;

    for (std::size_t i = 0; i < driven.size(); ++i)
    {
        const float expected = i < 4096 ? faderOnly[i] : 0.25f * faderOnly[i];
        REQUIRE_MSG (std::abs (driven[i] - expected) <= 1.0e-6f, "sample " << i);
        heardLow = heardLow || (i >= 4096 && faderOnly[i] != 0.0f);
    }

    REQUIRE (heardLow);

    // Everything undone: the old graph, bit for bit.
    while (undo.undo (project)) {}
    REQUIRE (project.masterTrack().automationLanes.empty());
    REQUIRE (render() == dry);
}

// The null path through a full chain: eight inserts, every one bypassed, must
// render bit-identically to the same track with none, and the reported latency
// stays the instrument's own (nothing is in the path to delay it).
PHREE_TEST (bypassed_full_insert_chain_is_bit_exact_and_keeps_the_instrument_latency)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;

    const auto render = [&] (const ArrangementPlayer::InsertFactory& factory, int& latency)
    {
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (project, session.bank, {}, nullptr, factory));

        std::vector<float> left, right;
        REQUIRE (renderOffline (player, 0, player.lengthSamples(), 512, left, right));
        latency = player.latencySamples();
        return left;
    };

    const auto noInserts = [] (const model::Track&, const model::Insert&)
        -> std::unique_ptr<phree::engine::AudioNode> { return nullptr; };

    int dryLatency = 0;
    const auto dry = render (noInserts, dryLatency);
    REQUIRE (! dry.empty());
    REQUIRE_EQ (dryLatency, 0);

    std::vector<model::Insert> chain;

    for (int i = 0; i < 8; ++i)
        chain.push_back ({ (model::InsertId) (i + 1), "test:bypass", true, "" });

    undo.execute (std::make_unique<model::SetTrackInserts> (project.tracks().front().id,
                                                            std::move (chain)),
                  project);
    REQUIRE_EQ ((int) project.tracks().front().inserts.size(), 8);

    // A factory that would be obvious in the output if a bypassed insert ever
    // reached it: bypass means "not in the path", not "wet at 0 %".
    int bypassedLatency = 0;
    const auto bypassed = render ([] (const model::Track&, const model::Insert&)
        -> std::unique_ptr<phree::engine::AudioNode>
        {
            return std::make_unique<ScaleDelayNode> (100.0f, 96);
        }, bypassedLatency);

    REQUIRE (bypassed == dry);
    REQUIRE_EQ (bypassedLatency, dryLatency);
}

// Chord in front of a sampler, in front of the real sampler voice: the chord
// is audible, finite, and silent once the note has ended and its release has
// run (no stuck notes through the instrument).
PHREE_TEST (midi_fx_chord_through_the_sampler_is_audible_and_releases)
{
    auto sample = std::make_shared<dsp::SampleBuffer>();
    sample->sampleRate = kSampleRate;
    sample->left.resize ((std::size_t) kSampleRate);
    sample->right.resize ((std::size_t) kSampleRate);

    for (std::size_t i = 0; i < sample->left.size(); ++i)
    {
        const auto value = 0.4 * std::sin (2.0 * juce::MathConstants<double>::pi
                                           * 261.6255653 * (double) i / kSampleRate);
        sample->left[i] = (float) value;
        sample->right[i] = (float) value;
    }

    SamplerSettings settings;
    settings.root = 60;
    settings.gate = true;   // note length: the note-off releases the voice
    settings.attackMs = 1.0f;
    settings.decayMs = 10.0f;
    settings.sustain = 1.0f;
    settings.releaseMs = 20.0f;

    SamplerControls samplerControls;
    samplerControls.store (settings);

    MidiFxControls controls;
    controls.store (defaultMidiFxDevice (MidiFxKind::chord));

    auto node = makeMidiFx (MidiFxKind::chord,
                            std::make_unique<SampleInstrumentNode> (sample, samplerControls),
                            controls, kTempo);
    node->prepare (kSampleRate, 512);
    node->setPosition (0);

    constexpr int heldBlocks = 48, tailBlocks = 64;
    std::vector<float> left (512), right (512);
    float* channels[] { left.data(), right.data() };
    float heldPeak = 0.0f, tailPeak = 0.0f;
    bool finite = true;

    node->noteOn (0, 60, 1.0f);

    for (int b = 0; b < heldBlocks + tailBlocks; ++b)
    {
        if (b == heldBlocks)
            node->noteOff ((std::int64_t) b * 512, 60);

        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        node->process (channels, 2, 512);

        for (int i = 0; i < 512; ++i)
        {
            const auto value = left[(std::size_t) i];

            if (! std::isfinite (value) || ! std::isfinite (right[(std::size_t) i]))
                finite = false;

            if (b < heldBlocks)
                heldPeak = std::max (heldPeak, std::abs (value));

            if (b >= heldBlocks + tailBlocks - 4)
                tailPeak = std::max (tailPeak, std::abs (value));
        }
    }

    REQUIRE (finite);
    REQUIRE (heldPeak > 0.01f);
    REQUIRE_MSG (tailPeak < 1.0e-4f, "the chord is stuck: " << tailPeak);
}

PHREE_TEST (channel_strip_is_off_by_default_and_pdc_compensates)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;

    const auto render = [&] (const StripFactory& strips)
    {
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (project, session.bank, {}, nullptr, {}, nullptr, strips));
        std::vector<float> left, right;
        REQUIRE (renderOffline (player, 0, player.lengthSamples(), 512, left, right));
        return std::make_pair (std::move (left), player.latencySamples());
    };

    // Both devices default off: no node is built and the mix is bit-exact.
    const auto dry = render ({}).first;
    REQUIRE_EQ (render ({}).second, 0);

    const auto kick = project.tracks().front().id;
    model::ChannelStrip strip;
    strip.eq.on = true;
    strip.comp.on = true;
    undo.execute (std::make_unique<model::SetTrackStrip> (kick, strip), project);

    // EQ and dynamics in series: 96 samples of latency must be reported and
    // compensated, so the rendered mix equals the dry one.
    const auto makeNode = [] (const model::Track&, model::StripSlot)
        -> std::unique_ptr<phree::engine::AudioNode>
    {
        return std::make_unique<ScaleDelayNode> (1.0f, 48);
    };

    const auto stripped = render (makeNode);
    REQUIRE_EQ (stripped.second, 96);
    REQUIRE_EQ (stripped.first.size(), dry.size());

    for (std::size_t i = 0; i < dry.size(); ++i)
        REQUIRE_MSG (std::abs (stripped.first[i] - dry[i]) < 1.0e-6f, "sample " << i);

    // A null factory leaves the slot out: the track stays dry, not silent.
    const auto nullFactory = render ([] (const model::Track&, model::StripSlot)
                                     -> std::unique_ptr<phree::engine::AudioNode>
                                     { return nullptr; });
    REQUIRE (nullFactory.first == dry);
    REQUIRE_EQ (nullFactory.second, 0);
}


PHREE_TEST (project_save_writes_the_target_file)
{
    // Next to the test binary: a directory the build tree guarantees.
    const auto dir = juce::File::getCurrentWorkingDirectory()
                         .getNonexistentChildFile ("phree-save-target", "", false);
    REQUIRE_MSG (dir.createDirectory(), "cannot create " << dir.getFullPathName());

    const auto target = dir.getChildFile ("song.phd");
    const juce::String json = "{\"version\":12}";

    const auto outcome = saveProjectJson (target, json);

    REQUIRE (outcome.succeeded());
    REQUIRE (! outcome.recovery);
    REQUIRE_EQ (outcome.written.getFullPathName(), target.getFullPathName());
    REQUIRE_EQ (target.loadFileAsString(), json);

    dir.deleteRecursively();
}

PHREE_TEST (project_save_keeps_a_recovery_copy_when_the_target_is_unwritable)
{
    const auto dir = juce::File::getCurrentWorkingDirectory()
                         .getNonexistentChildFile ("phree-save-blocked", "", false);
    REQUIRE_MSG (dir.createDirectory(), "cannot create " << dir.getFullPathName());

    // The project path is occupied by a directory, so the file itself cannot
    // be written although its folder is fine: a locked or read-only project,
    // the case the sibling recovery copy exists for.
    const auto target = dir.getChildFile ("song.phd");
    REQUIRE (target.createDirectory());

    const juce::String json = "{\"version\":12}";
    const auto outcome = saveProjectJson (target, json);

    REQUIRE (outcome.succeeded());
    REQUIRE (outcome.recovery);
    REQUIRE (target.isDirectory());
    REQUIRE_EQ (outcome.written.loadFileAsString(), json);

    // Whatever the platform allows, it has to be a documented location.
    bool known = false;

    for (const auto& candidate : recoveryCandidates (target))
        if (candidate == outcome.written)
            known = true;

    REQUIRE_MSG (known, "recovery copy at " << outcome.written.getFullPathName());

    outcome.written.deleteFile();
    dir.deleteRecursively();
}

// Every launch picks a new UntitledN bundle and checks it can be written
// there. That check made the bundle folder, so each launch (headless modes
// too) left an empty Untitled folder behind. Asking must create nothing; the
// first real write makes the folder.
PHREE_TEST (write_check_does_not_create_the_untitled_bundle_folder)
{
    const auto projects = juce::File::getCurrentWorkingDirectory()
                              .getNonexistentChildFile ("phree-write-check", "", false);
    REQUIRE_MSG (projects.createDirectory(), "cannot create " << projects.getFullPathName());

    const auto bundle = projects.getChildFile ("Untitled7");
    const auto target = bundle.getChildFile ("Untitled7.phd");

    REQUIRE (canWriteInto (bundle));
    REQUIRE (! bundle.exists());

    // Nothing is left behind by the probe either.
    REQUIRE_EQ (projects.getNumberOfChildFiles (juce::File::findFilesAndDirectories), 0);

    // An existing folder is asked directly and keeps no probe.
    REQUIRE (canWriteInto (projects));
    REQUIRE_EQ (projects.getNumberOfChildFiles (juce::File::findFilesAndDirectories), 0);

    // The first save makes the bundle.
    const auto outcome = saveProjectJson (target, "{}");
    REQUIRE (outcome.succeeded());
    REQUIRE (! outcome.recovery);
    REQUIRE (bundle.isDirectory());
    REQUIRE (target.existsAsFile());

    projects.deleteRecursively();
}

// FILE > Open Last Project after a fresh start: the new untitled project's
// first autosave rewrites last-project.txt to itself, which used to disable
// the item. The project found at launch stays the target.
PHREE_TEST (open_last_project_keeps_the_launch_project_after_the_first_autosave)
{
    const auto dir = juce::File::getCurrentWorkingDirectory()
                         .getNonexistentChildFile ("phree-last-project", "", false);
    REQUIRE_MSG (dir.createDirectory(), "cannot create " << dir.getFullPathName());

    const auto previous = dir.getChildFile ("Song").getChildFile ("Song.phd");
    const auto untitled = dir.getChildFile ("Untitled3").getChildFile ("Untitled3.phd");
    REQUIRE (saveProjectJson (previous, "{}").succeeded());

    // Fresh start, nothing written yet: last-project.txt still names Song.
    REQUIRE (openLastProjectTarget (previous, previous, untitled) == previous);

    // After the first autosave it names the untitled project on screen.
    REQUIRE (saveProjectJson (untitled, "{}").succeeded());
    REQUIRE (openLastProjectTarget (previous, untitled, untitled) == previous);

    // Back in Song: nothing else to go back to.
    REQUIRE (openLastProjectTarget (previous, previous, previous) == juce::File());

    // The launch project is gone: fall back to what the file names now.
    const auto other = dir.getChildFile ("Other").getChildFile ("Other.phd");
    REQUIRE (saveProjectJson (other, "{}").succeeded());
    REQUIRE (previous.deleteFile());
    REQUIRE (openLastProjectTarget (previous, other, untitled) == other);
    REQUIRE (openLastProjectTarget (previous, untitled, untitled) == juce::File());

    // First launch ever: no file at launch, no target.
    REQUIRE (openLastProjectTarget ({}, {}, untitled) == juce::File());

    dir.deleteRecursively();
}

// A fresh untitled project nobody touched has nothing to save: no asterisk
// and no Save / Don't Save / Cancel prompt. The first edit makes it unsaved,
// and undoing that edit makes it untouched again.
PHREE_TEST (untouched_fresh_project_is_not_dirty_and_an_edit_makes_it_dirty)
{
    auto session = makeEmptyProject (kSampleRate, 120.0);

    SaveBaseline baseline;
    baseline.fresh = model::serialise (session.project);

    REQUIRE (! baseline.valid);
    REQUIRE (! hasUnsavedChanges (model::serialise (session.project), baseline));
    REQUIRE (isUntouchedFreshProject (model::serialise (session.project), baseline));

    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (133.0), session.project);
    REQUIRE (hasUnsavedChanges (model::serialise (session.project), baseline));
    REQUIRE (! isUntouchedFreshProject (model::serialise (session.project), baseline));

    REQUIRE (undo.undo (session.project));
    REQUIRE (! hasUnsavedChanges (model::serialise (session.project), baseline));

    // A baseline with no fresh project (never saved, not a fresh start) is
    // unsaved as before.
    REQUIRE (hasUnsavedChanges (model::serialise (session.project), SaveBaseline {}));
    REQUIRE (! isUntouchedFreshProject (model::serialise (session.project), SaveBaseline {}));

    // Once explicitly saved the project is never "fresh" again.
    SaveBaseline saved { model::serialise (session.project), true, baseline.fresh };
    REQUIRE (! isUntouchedFreshProject (model::serialise (session.project), saved));
}

PHREE_TEST (tracks_follow_their_instrument_name_until_renamed)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;

    REQUIRE (isAutomaticTrackName ("Kick", "Kick"));
    REQUIRE (isAutomaticTrackName ("kick 3", "Kick"));
    REQUIRE (isAutomaticTrackName ("Track 2", "Serum 2"));
    REQUIRE (! isAutomaticTrackName ("My Drums", "Kick"));
    REQUIRE (! isAutomaticTrackName ("Kick2", "Kick"));

    // Track 0 is "Kick" playing "kick": switching to Serum renames it.
    undo.execute (makeSetTrackInstrument (project, 0, "vst3:serum", "Serum 2", "Kick"), project);
    REQUIRE_EQ (project.tracks()[0].name, std::string ("Serum 2"));
    REQUIRE_EQ (project.tracks()[0].instrument, std::string ("vst3:serum"));

    // A typed name stays when the instrument changes again.
    undo.execute (std::make_unique<model::SetTrackName> (project.tracks()[0].id, "Lead"), project);
    undo.execute (makeSetTrackInstrument (project, 0, "bass", "Bass", "Serum 2"), project);
    REQUIRE_EQ (project.tracks()[0].name, std::string ("Lead"));

    // Names stay unique: track 3 is "Bass", so a second bass becomes "Bass 2".
    undo.execute (makeSetTrackInstrument (project, 1, "bass", "Bass", "Snare"), project);
    REQUIRE_EQ (project.tracks()[1].name, std::string ("Bass 2"));

    // A new plugin track is named after the plugin, not its key.
    undo.execute (makeAddTrack (project, "vst3:abc", "Serum 2"), project);
    REQUIRE_EQ (project.tracks().back().name, std::string ("Serum 2"));

    while (undo.undo (project)) {}
    REQUIRE_EQ (project.tracks()[0].name, std::string ("Kick"));
}

PHREE_TEST (transport_loop_may_reach_past_the_last_clip)
{
    auto session = makeDemoProject (kSampleRate);
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (session.project, session.bank));

    const auto length = player.lengthSamples();
    const auto bar = (std::int64_t) std::llround (kSampleRate * 60.0 / 124.0 * 4.0);
    std::vector<float> left (512), right (512);

    // Loop over the last bar and one empty bar after it: playback wraps
    // instead of stopping at the last clip.
    player.setLoopRegion (true, length - bar, length + bar);
    player.requestSeek (length - bar);
    player.setPlaying (true);

    for (int block = 0; block < (int) (3 * bar / 512) + 4; ++block)
    {
        player.process (left.data(), right.data(), 512);
        REQUIRE (player.isPlaying());
        REQUIRE (player.positionSamples() >= length - bar);
        REQUIRE (player.positionSamples() <= length + bar);
    }

    // A seek past the clips but inside the loop is honoured.
    player.requestSeek (length + bar / 2);
    player.process (left.data(), right.data(), 512);
    REQUIRE (player.positionSamples() > length);

    // Loop off: the transport stops at the last clip again.
    player.setLoopRegion (false, length - bar, length + bar);
    player.requestSeek (length - 1024);
    player.setPlaying (true);

    for (int block = 0; block < 8; ++block)
        player.process (left.data(), right.data(), 512);

    REQUIRE (! player.isPlaying());
    REQUIRE_EQ (player.positionSamples(), length);
}

PHREE_TEST (tempo_and_rate_changes_rescale_the_loop)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetLoopRegion> (model::LoopRegion { true, 96000, 192000 }), project);

    undo.execute (makeTempoChange (project, 62.0), project);   // half speed: positions double
    REQUIRE (std::abs ((double) project.loopRegion().start - 96000.0 * 2.0) <= 1.0);
    REQUIRE (std::abs ((double) project.loopRegion().end - 192000.0 * 2.0) <= 1.0);

    undo.execute (makeSampleRateChange (project, 96000.0), project);
    REQUIRE (std::abs ((double) project.loopRegion().start - 96000.0 * 4.0) <= 2.0);
    REQUIRE (project.loopRegion().enabled);

    REQUIRE (undo.undo (project));
    REQUIRE (undo.undo (project));
    REQUIRE (project.loopRegion() == (model::LoopRegion { true, 96000, 192000 }));
}

// ---------------------------------------------------------------------------
// Live keyboard and metronome (ADR 0050)
// ---------------------------------------------------------------------------

PHREE_TEST (live_queue_keeps_order_and_drops_when_full)
{
    LiveMidi live;

    REQUIRE (! live.isEnabled());
    REQUIRE (! live.hasPending());

    live.setEnabled (true);
    live.setTarget (7);
    REQUIRE (live.isEnabled());
    REQUIRE_EQ (live.target(), 7);

    live.push (true, 60, 0.5f);
    live.push (false, 60, 0.0f);

    LiveNote out[4];
    REQUIRE_EQ (live.drain (out, 4), 2);
    REQUIRE (out[0].on);
    REQUIRE_EQ (out[0].pitch, 60);
    REQUIRE (! out[1].on);
    REQUIRE (! live.hasPending());

    // Pitch is clamped instead of rejected: a keyboard sending 200 must not
    // smuggle an out-of-range note into the engine.
    live.push (true, 200, 2.0f);
    REQUIRE_EQ (live.drain (out, 4), 1);
    REQUIRE_EQ (out[0].pitch, 127);
    REQUIRE (out[0].velocity <= 1.0f);

    // A full ring drops the newest event rather than blocking the MIDI thread.
    for (int i = 0; i < LiveMidi::capacity + 64; ++i)
        live.push (true, 40, 1.0f);

    std::vector<LiveNote> drained ((std::size_t) LiveMidi::capacity + 64);
    REQUIRE_EQ (live.drain (drained.data(), (int) drained.size()),
                LiveMidi::capacity);
}

PHREE_TEST (take_queue_preserves_order_and_drops_when_full)
{
    TakeQueue queue;
    REQUIRE (! queue.hasPending());

    queue.push (true, 60, 0.8f, 1.25);
    queue.push (false, 200, 2.0f, 1.75);   // clamps instead of rejecting

    TakeEvent out[4] {};
    REQUIRE_EQ (queue.drain (out, 4), 2);
    REQUIRE (out[0].on);
    REQUIRE_EQ (out[0].pitch, 60);
    REQUIRE (std::abs (out[0].beat - 1.25) < 1e-12);
    REQUIRE (! out[1].on);
    REQUIRE_EQ (out[1].pitch, 127);
    REQUIRE (out[1].velocity <= 1.0f);
    REQUIRE (! queue.hasPending());

    // A full ring drops the newest event rather than stalling the callback.
    for (int i = 0; i < TakeQueue::capacity + 64; ++i)
        queue.push (true, 40, 1.0f, (double) i);

    std::vector<TakeEvent> drained ((std::size_t) TakeQueue::capacity + 64);
    REQUIRE_EQ (queue.drain (drained.data(), (int) drained.size()),
                TakeQueue::capacity);

    // What did fit keeps the order it was written in: beat == index.
    for (int i = 0; i < TakeQueue::capacity; ++i)
        REQUIRE (std::abs (drained[(std::size_t) i].beat - (double) i) < 1e-12);
}

PHREE_TEST (take_queue_feeds_the_take_like_the_midi_thread_does)
{
    // The path the window takes: queue on one side, take on the other, the
    // beat stamped at the keyboard and never re-read later.
    TakeQueue queue;
    MidiTake take;
    take.start (0.0, 4.0);

    queue.push (true, 64, 1.0f, 0.5);
    queue.push (false, 64, 0.0f, 1.0);

    TakeEvent events[8] {};
    const int count = queue.drain (events, 8);
    REQUIRE_EQ (count, 2);

    for (int i = 0; i < count; ++i)
        if (events[i].on)
            take.noteOn (events[i].pitch, events[i].beat, events[i].velocity);
        else
            take.noteOff (events[i].pitch, events[i].beat);

    model::Pattern pattern;
    pattern.id = 3;
    pattern.lengthBeats = 4.0;
    take.appendTo (pattern);

    REQUIRE_EQ (pattern.notes.size(), (std::size_t) 1);
    REQUIRE (std::abs (pattern.notes[0].beat - 0.5) < 1e-12);
    REQUIRE (std::abs (pattern.notes[0].length - 0.5) < 1e-12);
}

PHREE_TEST (midi_take_wraps_notes_into_the_clip_cycle)
{
    MidiTake take;
    take.start (0.0, 4.0);

    take.noteOn (60, 1.0, 0.8f);
    take.noteOff (60, 1.5);

    // Released after the cycle wrapped: the note runs to the cycle end.
    take.noteOn (62, 3.5, 0.5f);
    take.noteOff (62, 4.5);

    REQUIRE_EQ (take.noteCount(), 2);

    model::Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 4.0;
    take.appendTo (pattern);

    REQUIRE_EQ (pattern.notes.size(), (std::size_t) 2);
    REQUIRE (std::abs (pattern.notes[0].beat - 1.0) < 1e-9);
    REQUIRE (std::abs (pattern.notes[0].length - 0.5) < 1e-9);
    REQUIRE_EQ (pattern.notes[0].pitch, 60);

    // start 3.5, released a beat later across the loop point: a pattern holds
    // one cycle, so the note is cut at the cycle end (0.5 beats).
    REQUIRE (std::abs (pattern.notes[1].beat - 3.5) < 1e-9);
    REQUIRE (std::abs (pattern.notes[1].length - 0.5) < 1e-9);
    REQUIRE (model::isValid (pattern));
}

PHREE_TEST (midi_take_uses_the_clip_origin_and_closes_held_notes)
{
    MidiTake take;

    // An arrangement clip that starts at beat 2: a note at 3.0 is beat 1.0 of
    // its own cycle, not beat 3 of the timeline.
    take.start (2.0, 4.0);
    take.noteOn (64, 3.0, 1.0f);
    REQUIRE (take.noteCount() == 1);

    // The transport stops with the key still down.
    take.finishAll (3.25);

    model::Pattern pattern;
    pattern.id = 2;
    pattern.lengthBeats = 4.0;
    pattern.notes = { { 0.0, 0.5, 36, 0.9f } };   // an existing note stays
    take.appendTo (pattern);

    REQUIRE_EQ (pattern.notes.size(), (std::size_t) 2);
    REQUIRE_EQ (pattern.notes[0].pitch, 36);      // canonical order, beat 0 first
    REQUIRE (std::abs (pattern.notes[1].beat - 1.0) < 1e-9);
    REQUIRE (std::abs (pattern.notes[1].length - 0.25) < 1e-9);
}

PHREE_TEST (monitor_node_writes_only_the_block_it_was_given)
{
    MonitorNode node;
    node.prepare (kSampleRate, 512);

    std::vector<float> outLeft (512, 0.0f), outRight (512, 0.0f);
    float* channels[] = { outLeft.data(), outRight.data() };

    const auto silent = [&outLeft, &outRight]
    {
        for (std::size_t i = 0; i < outLeft.size(); ++i)
            if (outLeft[i] != 0.0f || outRight[i] != 0.0f)
                return false;

        return true;
    };

    // Nothing routed in: the node contributes nothing, even as a source.
    node.process (channels, 2, 512);
    REQUIRE_MSG (silent(), "a monitor node with no input must be silent");

    std::vector<float> inLeft (512, 0.25f), inRight (512, -0.5f);
    node.setInput (inLeft.data(), inRight.data(), 512);
    node.process (channels, 2, 512);

    for (std::size_t i = 0; i < outLeft.size(); ++i)
    {
        REQUIRE_MSG (std::abs (outLeft[i] - 0.25f) < 1.0e-7f, "left sample " << i);
        REQUIRE_MSG (std::abs (outRight[i] + 0.5f) < 1.0e-7f, "right sample " << i);
    }

    // The pointers die with the block: a block nobody fed is silence, not the
    // previous block replayed.
    std::fill (outLeft.begin(), outLeft.end(), 0.0f);
    std::fill (outRight.begin(), outRight.end(), 0.0f);
    node.process (channels, 2, 512);
    REQUIRE_MSG (silent(), "a block without setInput must not replay the last one");

    // Mono input feeds both sides.
    node.setInput (inLeft.data(), nullptr, 512);
    node.process (channels, 2, 512);

    for (std::size_t i = 0; i < outLeft.size(); ++i)
        REQUIRE_MSG (std::abs (outLeft[i] - 0.25f) < 1.0e-7f
                         && std::abs (outRight[i] - 0.25f) < 1.0e-7f,
                     "mono sample " << i);
}

PHREE_TEST (track_meter_publishes_block_peaks_and_take_resets_them)
{
    TrackMeterNode node;
    node.prepare (kSampleRate, 8);

    std::vector<float> left { 0.1f, -0.2f, 0.75f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    std::vector<float> right { 0.0f, 0.0f, 0.0f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f };
    float* channels[] = { left.data(), right.data() };

    node.process (channels, 2, 8);

    // Pass-through: the graph owns the buffers and the meter only reads them.
    REQUIRE (std::abs (left[2] - 0.75f) < 1.0e-7f);
    REQUIRE (std::abs (right[3] + 0.5f) < 1.0e-7f);

    // A later, quieter block must not lower a peak already waiting for the UI.
    std::fill (left.begin(), left.end(), 0.1f);
    std::fill (right.begin(), right.end(), 0.2f);
    node.process (channels, 2, 8);

    REQUIRE (std::abs (node.takePeakLeft() - 0.75f) < 1.0e-7f);
    REQUIRE (std::abs (node.takePeakRight() - 0.5f) < 1.0e-7f);

    // Taking is an exchange: the next block starts from zero.
    REQUIRE (node.takePeakLeft() == 0.0f);
    REQUIRE (node.takePeakRight() == 0.0f);

    // A mono block publishes the same peak on both sides, even if the caller
    // left a stale right buffer in the array.
    std::fill (left.begin(), left.end(), 0.3f);
    std::fill (right.begin(), right.end(), 0.9f);
    node.process (channels, 1, 8);

    REQUIRE (std::abs (node.takePeakLeft() - 0.3f) < 1.0e-7f);
    REQUIRE (std::abs (node.takePeakRight() - 0.3f) < 1.0e-7f);

    node.process (channels, 2, 8);
    node.reset();
    REQUIRE (node.takePeakLeft() == 0.0f);
    REQUIRE (node.takePeakRight() == 0.0f);
}

PHREE_TEST (armed_track_monitors_the_device_input_through_its_inserts_and_fader)
{
    // Half-gain insert: the monitor path is proven by the input coming out
    // halved, which only happens if it really goes through the track's chain.
    struct HalfNode final : engine::AudioNode
    {
        void prepare (double, int) override {}
        void reset() noexcept override {}
        void process (float* const* channels, int, int numSamples) noexcept override
        {
            for (int i = 0; i < numSamples; ++i)
            {
                channels[0][i] *= 0.5f;
                channels[1][i] *= 0.5f;
            }
        }
    };

    const auto makeInsert = [] (const model::Track&, const model::Insert&)
        -> std::unique_ptr<engine::AudioNode>
    {
        return std::make_unique<HalfNode>();
    };

    model::Project project;
    model::UndoStack undo;
    m3::ContentBank bank;

    addTrack (project, undo, 1, "Vox");
    undo.execute (std::make_unique<model::SetTrackInserts> (
                      (model::TrackId) 1, std::vector<model::Insert> { { 1, "test:half", false, "" } }),
                  project);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank, {}, nullptr, makeInsert));

    std::vector<float> left (512, 0.0f), right (512, 0.0f);
    const std::vector<float> input (512, 0.5f);

    const auto render = [&] (bool feed)
    {
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);

        if (feed)
            player.setMonitorInput (input.data(), input.data(), 512);

        player.process (left.data(), right.data(), 512);
    };

    const auto silent = [&left, &right]
    {
        for (std::size_t i = 0; i < left.size(); ++i)
            if (left[i] != 0.0f || right[i] != 0.0f)
                return false;

        return true;
    };

    // Nothing armed: the input is not routed anywhere, so nothing is heard.
    render (true);
    REQUIRE_MSG (silent(), "no monitor track means no monitoring");

    // Armed track, transport stopped: the input goes through the insert and
    // comes out halved on both sides, at unity fader.
    player.setMonitorTrack ((model::TrackId) 1);
    render (true);

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        REQUIRE_MSG (std::abs (left[i] - 0.25f) < 1.0e-6f, "left sample " << i);
        REQUIRE_MSG (std::abs (right[i] - 0.25f) < 1.0e-6f, "right sample " << i);
    }

    REQUIRE_MSG (! player.isPlaying(), "monitoring must not start the transport");
    REQUIRE_EQ (player.positionSamples(), (std::int64_t) 0);

    // A block the callback did not feed is silence: the input is consumed once.
    render (false);
    REQUIRE_MSG (silent(), "an unfed block must not replay the previous input");

    // Disarming stops the monitoring without touching the transport.
    player.setMonitorTrack (0);
    render (true);
    REQUIRE_MSG (silent(), "a cleared monitor track must be silent");

    // A muted track is silent too: the input follows the fader like any source.
    player.setMonitorTrack ((model::TrackId) 1);
    undo.execute (std::make_unique<model::SetTrackMute> ((model::TrackId) 1, true), project);

    ArrangementPlayer muted;
    muted.prepare (kSampleRate, 512);
    REQUIRE (muted.build (project, bank, {}, nullptr, makeInsert));
    muted.setMonitorTrack ((model::TrackId) 1);
    muted.setMonitorInput (input.data(), input.data(), 512);

    std::fill (left.begin(), left.end(), 0.0f);
    std::fill (right.begin(), right.end(), 0.0f);
    muted.process (left.data(), right.data(), 512);
    REQUIRE_MSG (silent(), "a muted armed track must not monitor");
}

PHREE_TEST (monitoring_sums_with_playback_and_is_never_played_alone)
{
    // Monitoring is a source inside the graph, not a separate mixer: while the
    // arrangement plays, the input adds to the music sample for sample.
    model::Project project;
    model::UndoStack undo;
    m3::ContentBank bank;

    addTrack (project, undo, 1, "Kick");
    addPulseContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    const std::vector<float> input (512, 0.125f);
    std::vector<float> dryLeft (512), dryRight (512), wetLeft (512), wetRight (512);

    ArrangementPlayer dry, wet;
    for (auto* player : { &dry, &wet })
    {
        player->prepare (kSampleRate, 512);
        REQUIRE (player->build (project, bank));
        player->setPlaying (true);
    }

    wet.setMonitorTrack ((model::TrackId) 1);

    // One block in: the clip starts at sample 0, and the monitor adds a flat
    // 0.125 before the fader, which is unity here.
    std::fill (dryLeft.begin(), dryLeft.end(), 0.0f);
    std::fill (dryRight.begin(), dryRight.end(), 0.0f);
    dry.setMonitorInput (nullptr, nullptr, 0);
    dry.process (dryLeft.data(), dryRight.data(), 512);

    std::fill (wetLeft.begin(), wetLeft.end(), 0.0f);
    std::fill (wetRight.begin(), wetRight.end(), 0.0f);
    wet.setMonitorInput (input.data(), input.data(), 512);
    wet.process (wetLeft.data(), wetRight.data(), 512);

    for (std::size_t i = 0; i < dryLeft.size(); ++i)
    {
        REQUIRE_MSG (std::abs ((wetLeft[i] - dryLeft[i]) - 0.125f) < 1.0e-6f,
                     "left sample " << i);
        REQUIRE_MSG (std::abs ((wetRight[i] - dryRight[i]) - 0.125f) < 1.0e-6f,
                     "right sample " << i);
    }
}

PHREE_TEST (arrangement_monitors_live_notes_while_stopped)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Kick");

    m3::ContentBank bank;
    addPulseContent (bank, 1);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank));

    LiveMidi live;
    live.setEnabled (true);
    live.setTarget (1);
    player.setLiveInput (&live);

    std::vector<float> left (512), right (512);
    const auto sound = [&left, &right]
    {
        for (std::size_t i = 0; i < left.size(); ++i)
            if (std::abs (left[i]) > 1.0e-6f || std::abs (right[i]) > 1.0e-6f)
                return true;

        return false;
    };

    const auto clear = [&left, &right]
    {
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
    };

    // Stopped with nothing queued: unchanged behaviour, silence.
    clear();
    player.process (left.data(), right.data(), 512);
    REQUIRE (! sound());

    // A key press is heard with the transport stopped, and it does not start
    // the transport: monitoring is not playback.
    live.push (true, 60, 1.0f);
    clear();
    player.process (left.data(), right.data(), 512);
    REQUIRE (sound());
    REQUIRE (! player.isPlaying());
    REQUIRE_EQ (player.positionSamples(), 0);

    // Release, then let the monitoring tail expire: back to silence.
    live.push (false, 60, 0.0f);

    for (int block = 0; block < 200; ++block)
    {
        clear();
        player.process (left.data(), right.data(), 512);
    }

    REQUIRE (! sound());
    REQUIRE (! player.isPlaying());
}

// Stop must silence what the transport started, even while monitoring keeps
// the graph running: note-offs only come from the playing path, so a voice
// that was on when Stop hit used to keep sounding with the playhead frozen
// (found in the window, 28 Oct - the bar stopped, the synth did not).
PHREE_TEST (stopping_the_transport_silences_a_voice_the_playing_path_left_on)
{
    struct HeldTone final : NoteInstrument
    {
        int held = 0;
        int allOffs = 0;

        void noteOn (std::int64_t, int, float) noexcept override { ++held; }
        void noteOff (std::int64_t, int) noexcept override { held = std::max (0, held - 1); }
        void allNotesOff() noexcept override { held = 0; ++allOffs; }
        void setPosition (std::int64_t) noexcept override {}
        void prepare (double, int) override {}
        void reset() noexcept override { held = 0; }

        void process (float* const* channels, int numChannels, int numSamples) noexcept override
        {
            if (held <= 0)
                return;

            for (int c = 0; c < numChannels; ++c)
                for (int i = 0; i < numSamples; ++i)
                    channels[c][i] += 0.5f;
        }
    };

    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Synth");
    undo.execute (std::make_unique<model::SetTrackInstrument> (1, "vst3:test"), project);

    // One long note from the first sample: its note-off lies far in the future,
    // so stopping right after the block that started it leaves the voice on
    // unless the stop clears it.
    model::Pattern pattern;
    pattern.id = 1;
    pattern.notes = { { 0.0, 4.0, 60, 1.0f } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    InstrumentBank instruments (kSampleRate);
    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);

    HeldTone* tone = nullptr;
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank, [&tone] (const model::Track&)
    {
        auto node = std::make_unique<HeldTone>();
        tone = node.get();
        return node;
    }));

    // Monitoring keeps the graph processing with the transport stopped; the
    // input itself is silence, so every sample heard is the instrument.
    player.setMonitorTrack ((model::TrackId) 1);
    const std::vector<float> quiet (512, 0.0f);
    std::vector<float> left (512), right (512);

    const auto render = [&]
    {
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        player.setMonitorInput (quiet.data(), quiet.data(), 512);
        player.process (left.data(), right.data(), 512);

        for (std::size_t i = 0; i < left.size(); ++i)
            if (std::abs (left[i]) > 1.0e-6f || std::abs (right[i]) > 1.0e-6f)
                return true;

        return false;
    };

    player.setPlaying (true);
    REQUIRE_MSG (render(), "the note at the clip start must play");
    REQUIRE (tone->held > 0);

    player.setPlaying (false);
    REQUIRE_MSG (! render(), "Stop must silence the voice the arrangement left on");
    REQUIRE_MSG (! render(), "and it must stay silent while monitoring runs");
    REQUIRE (tone->allOffs >= 1);
}

// Keyboard mode: a key held on one track, then another track selected. The
// key's note-off goes to the new track, so the first one used to keep its
// note - a PhlySynth seq on it stepped on whenever a key woke the graph
// (found in the window, 8 Nov 2026).
PHREE_TEST (moving_the_keyboard_to_another_track_lets_go_of_the_held_keys)
{
    struct HeldTone final : NoteInstrument
    {
        int held = 0;

        void noteOn (std::int64_t, int, float) noexcept override { ++held; }
        void noteOff (std::int64_t, int) noexcept override { held = std::max (0, held - 1); }
        void allNotesOff() noexcept override { held = 0; }
        void setPosition (std::int64_t) noexcept override {}
        void prepare (double, int) override {}
        void reset() noexcept override { held = 0; }
        void process (float* const*, int, int) noexcept override {}
    };

    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Seq");
    addTrack (project, undo, 2, "Lead");
    undo.execute (std::make_unique<model::SetTrackInstrument> (1, "vst3:test"), project);
    undo.execute (std::make_unique<model::SetTrackInstrument> (2, "vst3:test"), project);

    InstrumentBank instruments (kSampleRate);
    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);

    HeldTone* tones[3] = {};
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank, [&tones] (const model::Track& track)
    {
        auto node = std::make_unique<HeldTone>();
        tones[(std::size_t) track.id] = node.get();
        return node;
    }));
    REQUIRE (tones[1] != nullptr && tones[2] != nullptr);

    LiveMidi live;
    live.setEnabled (true);
    player.setLiveInput (&live);
    std::vector<float> left (512), right (512);

    live.setTarget (1);
    live.push (true, 60, 1.0f);
    player.process (left.data(), right.data(), 512);
    REQUIRE (tones[1]->held == 1);

    live.setTarget (2);
    live.push (false, 60, 0.0f);
    live.push (true, 64, 1.0f);
    player.process (left.data(), right.data(), 512);

    REQUIRE_MSG (tones[1]->held == 0, "track 1 still holds " << tones[1]->held);
    REQUIRE_MSG (tones[2]->held == 1, "track 2 holds " << tones[2]->held);
}

// A voice released by Stop has a tail. The graph used to stop rendering the
// moment the transport stopped, so the tail froze half way and came back the
// next time anything woke the graph - a key on another track sounded two
// synths (found in the window, 8 Nov 2026). It must ring out after Stop.
PHREE_TEST (stop_lets_released_voices_ring_out_instead_of_freezing)
{
    struct TailTone final : NoteInstrument
    {
        int held = 0;
        int tailLeft = 0;   // samples of release still to sound

        void noteOn (std::int64_t, int, float) noexcept override { ++held; }
        void noteOff (std::int64_t, int) noexcept override { held = std::max (0, held - 1); if (held == 0) tailLeft = 24000; }
        void allNotesOff() noexcept override { if (held > 0) tailLeft = 24000; held = 0; }
        void setPosition (std::int64_t) noexcept override {}
        void prepare (double, int) override {}
        void reset() noexcept override { held = 0; tailLeft = 0; }

        void process (float* const* channels, int numChannels, int numSamples) noexcept override
        {
            for (int i = 0; i < numSamples; ++i)
            {
                float v = 0.0f;

                if (held > 0)
                    v = 0.5f;
                else if (tailLeft > 0)
                    v = 0.5f * (float) tailLeft-- / 24000.0f;

                for (int c = 0; c < numChannels; ++c)
                    channels[c][i] += v;
            }
        }
    };

    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Synth");
    undo.execute (std::make_unique<model::SetTrackInstrument> (1, "vst3:test"), project);

    model::Pattern pattern;
    pattern.id = 1;
    pattern.notes = { { 0.0, 4.0, 60, 1.0f } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);
    addTimedClip (project, undo, 1, 1, 1, 0, kBar);

    InstrumentBank instruments (kSampleRate);
    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, instruments, bank, why), why);

    TailTone* tone = nullptr;
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank, [&tone] (const model::Track&)
    {
        auto node = std::make_unique<TailTone>();
        tone = node.get();
        return node;
    }));

    std::vector<float> left (512), right (512);
    const auto render = [&]
    {
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        player.process (left.data(), right.data(), 512);
        float peak = 0.0f;

        for (const auto v : left)
            peak = std::max (peak, std::abs (v));

        return peak;
    };

    player.setPlaying (true);
    REQUIRE (render() > 0.1f);

    // Stop: the tail is heard right after it, and fades on its own.
    player.setPlaying (false);
    REQUIRE_MSG (render() > 0.05f, "the release must be heard after Stop");

    for (int block = 0; block < 400; ++block)   // ~4 s stopped, nothing pressed
        (void) render();

    REQUIRE_MSG (tone->tailLeft == 0, "the release froze with " << tone->tailLeft << " samples left");
    REQUIRE_MSG (render() == 0.0f, "and the stopped graph is silent again");
}

// An audio clip is timeline content, not a voice: a stopped transport must
// leave it silent even though monitoring keeps the graph rendering. Found in
// the window, 28 Oct: opening a project whose first bars are audio clips
// played them with the transport stopped, and Stop left the remaining 5-10 s
// of the clips running to their end.
PHREE_TEST (a_stopped_transport_keeps_an_audio_clip_silent_while_monitoring_runs)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Audio");

    // A ramp: content sample i reads (i + 1) / 100000, so the output names the
    // sample that played. The test can then tell "parked at the stop point"
    // from "kept running while the transport was stopped".
    auto ramp = std::make_shared<dsp::SampleBuffer>();
    ramp->sampleRate = kSampleRate;

    for (int i = 0; i < (int) kBar; ++i)
        ramp->left.push_back ((float) (i + 1) / 100000.0f);

    ramp->right = ramp->left;

    undo.execute (std::make_unique<model::AddAudioFile> (
        model::AudioFile { 7, "C:/ramp.wav", kBar, kSampleRate, 1 }), project);

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Audio, 7 };
    clip.placement = { 0, kBar, 0 };
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    m3::ContentBank bank;
    ArrangementPlayer::AudioBank audio { { (model::AudioFileId) 7, ramp } };
    ArrangementFixture fixture;
    REQUIRE (fixture.player.build (project, bank, {}, &audio));

    // The window feeds the device input every callback while monitoring is on;
    // the input itself is silence, so every sample heard is the audio clip.
    const std::vector<float> quiet (512, 0.0f);
    fixture.player.setMonitorTrack ((model::TrackId) 1);

    const auto render = [&]
    {
        std::fill (fixture.left.begin(), fixture.left.end(), 0.0f);
        std::fill (fixture.right.begin(), fixture.right.end(), 0.0f);
        fixture.player.setMonitorInput (quiet.data(), quiet.data(), 512);
        fixture.processOne();

        for (std::size_t i = 0; i < fixture.left.size(); ++i)
            if (std::abs (fixture.left[i]) > 1.0e-9f
                || std::abs (fixture.right[i]) > 1.0e-9f)
                return true;

        return false;
    };

    // Opening the project: the transport is stopped, monitoring keeps the graph
    // rendering, and nothing may play.
    REQUIRE_MSG (! render(), "a stopped transport must not play an audio clip");
    REQUIRE_MSG (! render(), "and it must stay silent while monitoring runs");

    // Play: the clip starts at sample 0.
    fixture.player.setPlaying (true);
    REQUIRE_MSG (render(), "the clip must play once the transport runs");
    REQUIRE (std::abs (fixture.left[400] - 401.0f / 100000.0f) < 1.0e-7f);

    // Stop one block in: the rest of the file must not keep playing.
    fixture.player.setPlaying (false);
    REQUIRE_MSG (! render(), "Stop must cut the audio clip");
    REQUIRE_MSG (! render(), "and it must stay silent while monitoring runs");

    // Play again: the clip resumes at the stop point, not where the stopped
    // graph left it.
    fixture.player.setPlaying (true);
    REQUIRE (render());
    REQUIRE (std::abs (fixture.left[0] - 513.0f / 100000.0f) < 1.0e-7f);
}

PHREE_TEST (metronome_lands_on_the_transport_grid)
{
    // Mirrors MainComponent's callback: the click is rendered with the position
    // the player published for this block's start, on top of the mix. The
    // project holds one silent clip, so every sound heard is the click.
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (124.0), project);
    addTrack (project, undo, 1, "Silent");

    m3::ContentBank bank;
    m3::ClipContent empty;
    empty.lengthBeats = 4.0;
    empty.rootNote = 60;
    empty.sample = m3::makePulseBuffer (kSampleRate);
    bank.set (1, std::move (empty));

    const double spb = kSampleRate * 60.0 / 124.0;
    addTimedClip (project, undo, 1, 1, 1, 0, (std::int64_t) std::llround (spb * 4.0));

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, bank));
    player.setPlaying (true);

    engine::ClickSource click;
    click.prepare (kSampleRate);

    engine::Transport clock;
    clock.prepare (kSampleRate);
    clock.setTempo (project.tempo());

    constexpr int block = 512;
    constexpr int blocks = 80;
    std::vector<char> sound ((std::size_t) block * blocks, 0);
    std::vector<float> left (block), right (block);

    for (int b = 0; b < blocks; ++b)
    {
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);

        // Same order as the callback: read the block start, run the engine
        // (which overwrites the buffer), then mix the click on top.
        const auto start = player.positionSamples();
        player.process (left.data(), right.data(), block);

        clock.setPosition (start);
        clock.start();
        click.render (left.data(), right.data(), block, start, clock);

        for (int i = 0; i < block; ++i)
            if (std::abs (left[(std::size_t) i]) > 0.01f
                || std::abs (right[(std::size_t) i]) > 0.01f)
                sound[(std::size_t) (b * block + i)] = 1;
    }

    const auto anyIn = [&sound] (std::int64_t from, std::int64_t to)
    {
        from = std::max<std::int64_t> (0, from);
        to = std::min<std::int64_t> ((std::int64_t) sound.size(), to);

        for (auto s = from; s < to; ++s)
            if (sound[(std::size_t) s] != 0)
                return true;

        return false;
    };

    // Beat 0 clicks right away (the sine starts at 0, so allow two samples).
    REQUIRE (anyIn (0, 3));

    // The next beat lands a whole beat later, not on a block edge.
    const auto beatOne = (std::int64_t) std::llround (spb);
    REQUIRE_MSG (anyIn (beatOne - 2, beatOne + 2000),
                 "second click expected near " << beatOne);

    // Between the clicks there is nothing: the grid is not smeared.
    REQUIRE (! anyIn ((std::int64_t) (spb * 0.35), (std::int64_t) (spb * 0.75)));
}


PHREE_TEST (sample_instrument_plays_chromatically_from_c3)
{
    // A ramp sample: its pitch ratio is visible as the output slope.
    auto buffer = std::make_shared<dsp::SampleBuffer>();
    buffer->sampleRate = kSampleRate;
    buffer->left.resize (48000);

    for (std::size_t i = 0; i < 48000; ++i)
        buffer->left[i] = (float) i / 48000.0f;

    buffer->right = buffer->left;

    InstrumentBank bank (kSampleRate);
    const auto key = sampleInstrumentKey ("C:/x/ramp.wav");
    REQUIRE (isSampleInstrumentKey (key));
    REQUIRE_EQ (sampleInstrumentPath (key), std::string ("C:/x/ramp.wav"));
    bank.addSample (key, buffer);
    REQUIRE (bank.find (key) != nullptr);
    REQUIRE_EQ (bank.find (key)->rootNote, 60);

    model::Project project;
    model::UndoStack undo;
    model::Track track;
    track.id = 1;
    track.name = "Ramp";
    track.instrument = key;
    undo.execute (std::make_unique<model::AddTrack> (track), project);

    model::Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 4.0;
    pattern.notes = { { 0.0, 1.0, 60, 1.0f }, { 2.0, 1.0, 72, 1.0f } };
    undo.execute (std::make_unique<model::AddPattern> (pattern), project);

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Pattern, 1 };
    clip.placement = { 0, (std::int64_t) std::llround (kSampleRate * 60.0 / 120.0 * 4.0), 0 };
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    m3::ContentBank content;
    std::string why;
    REQUIRE_MSG (contentFromProject (project, bank, content, why), why);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, content));
    std::vector<float> left, right;
    REQUIRE (renderOffline (player, 0, clip.placement.length, 512, left, right));

    // C3 (60) plays at 1x, C4 (72) an octave up: twice the slope.
    const auto beat = (std::size_t) std::llround (kSampleRate * 0.5);
    const float slopeC3 = left[100] - left[99];
    const float slopeC4 = left[2 * beat + 100] - left[2 * beat + 99];
    REQUIRE (slopeC3 > 0.0f);
    REQUIRE_MSG (std::abs (slopeC4 / slopeC3 - 2.0f) < 0.05f, "ratio " << slopeC4 / slopeC3);
}

PHREE_TEST (sampler_device_window_envelope_and_gate)
{
    auto buffer = std::make_shared<dsp::SampleBuffer>();
    buffer->sampleRate = kSampleRate;
    buffer->left.assign (48000, 0.5f);
    buffer->right = buffer->left;

    // State text round-trips and clamps.
    SamplerSettings s;
    s.start = 0.5f; s.root = 48; s.gate = true; s.releaseMs = 10.0f;
    REQUIRE (decodeSampler (encodeSampler (s)) == s);
    const auto clamped = decodeSampler ("start=0.9\nend=0.2\n");
    REQUIRE (clamped.start < clamped.end);

    SamplerControls controls;
    controls.store (s);
    SampleInstrumentNode node (buffer, controls);
    node.prepare (kSampleRate, 512);

    std::vector<float> left (512), right (512);
    float* ch[2] = { left.data(), right.data() };

    // Gate: on at 100, off at 300, 10 ms (480 samples) release.
    node.noteOn (100, 48, 1.0f);
    node.noteOff (300, 48);
    node.process (ch, 2, 512);
    REQUIRE_EQ (left[50], 0.0f);
    REQUIRE (left[200] > 0.4f);
    REQUIRE (left[400] < left[200]);          // releasing
    node.process (ch, 2, 512);
    REQUIRE_EQ (left[300], 0.0f);             // 812 > 300 + 480: done

    // One-shot: the note-off is ignored, the voice keeps playing.
    s.gate = false;
    controls.store (s);
    node.noteOn (1100, 48, 1.0f);
    node.noteOff (1200, 48);
    node.process (ch, 2, 512);
    REQUIRE (left[400] > 0.4f);

    // Loop: a note held past the window keeps sounding; low-pass at 20 Hz
    // turns a full-scale constant... still passes DC, so use high-pass: silent.
    s.gate = false;
    s.loop = true;
    s.loopStart = 0.6f;
    s.loopEnd = 0.7f;
    controls.store (s);
    node.allNotesOff();
    node.noteOn (3000, 48, 1.0f);
    for (int b = 0; b < 120; ++b)   // ~1.3 s, longer than the file
        node.process (ch, 2, 512);
    REQUIRE (left[511] > 0.4f);       // still looping

    s.filter = 2;   // high-pass removes the constant (DC) signal
    s.cutoffHz = 200.0f;
    controls.store (s);
    for (int b = 0; b < 40; ++b)
        node.process (ch, 2, 512);
    REQUIRE (std::abs (left[511]) < 0.01f);

    s.loop = false;
    s.filter = 0;
    controls.store (s);

    // Start at 0.5 of a 1 s file at root pitch: silent after 0.5 s.
    node.allNotesOff();
    node.noteOn (2000, 48, 1.0f);
    for (int b = 0; b < 60; ++b)
        node.process (ch, 2, 512);
    REQUIRE_EQ (left[511], 0.0f);
}

PHREE_TEST (param_lanes_drive_their_target_every_64_samples)
{
    auto session = makeDemoProject (kSampleRate);
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (session.project, session.bank));

    struct Sink { std::vector<std::pair<int, float>> seen; } sink;
    const auto apply = [] (void* context, int param, float value) noexcept
    {
        static_cast<Sink*> (context)->seen.emplace_back (param, value);
    };

    player.addParamLane ({ { 0, 0.0, model::AutomationInterpolation::Linear },
                           { 512, 1.0, model::AutomationInterpolation::Linear } },
                         apply, &sink, 3);
    sink.seen.reserve (64);
    std::vector<float> left (512), right (512);
    player.setPlaying (true);
    player.process (left.data(), right.data(), 512);

    REQUIRE_EQ (sink.seen.size(), (std::size_t) (512 / ArrangementPlayer::paramStep));
    REQUIRE_EQ (sink.seen.front().first, 3);
    REQUIRE_EQ (sink.seen.front().second, 0.0f);
    REQUIRE (std::abs (sink.seen.back().second - 448.0f / 512.0f) < 1.0e-4f);
}

PHREE_TEST (sidechain_ducks_a_track_from_another)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;

    SidechainSettings settings;
    settings.thresholdDb = -40.0f;
    settings.ratio = 20.0f;
    settings.attackMs = 0.5f;
    SidechainControls controls;

    const auto bass = project.tracks()[3].id;
    undo.execute (std::make_unique<model::SetTrackInserts> (bass, std::vector<model::Insert> {
        { 1, sidechainKey, false, "" } }), project);

    const auto render = [&] (int source)
    {
        settings.source = source;
        controls.store (settings);
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (project, session.bank, {}, nullptr,
            [&] (const model::Track&, const model::Insert& insert) -> std::unique_ptr<engine::AudioNode>
            {
                if (insert.key != sidechainKey)
                    return nullptr;
                return std::make_unique<SidechainCompNode> (controls);
            }));
        std::vector<float> left, right;
        REQUIRE (renderOffline (player, 0, player.lengthSamples(), 512, left, right));
        double sum = 0.0;
        for (const auto v : left)
            sum += (double) v * v;
        return sum;
    };

    const auto dry = render (0);     // no source: pass-through
    const auto ducked = render (1);  // kick drives the bass compressor
    REQUIRE (dry > 0.0);
    REQUIRE_MSG (ducked < dry * 0.95, "dry " << dry << " ducked " << ducked);

    // Settings text round-trips.
    REQUIRE (decodeSidechain (encodeSidechain (settings)) == settings);
}

PHREE_TEST (soloed_stems_sum_back_to_the_mix)
{
    auto session = makeDemoProject (kSampleRate);

    const auto render = [&] (const model::Project& project)
    {
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (project, session.bank));
        std::vector<float> left, right;
        REQUIRE (renderOffline (player, 0, player.lengthSamples(), 512, left, right));
        return left;
    };

    const auto mix = render (session.project);
    std::vector<float> sum (mix.size(), 0.0f);

    for (const auto& track : session.project.tracks())
    {
        model::Project copy = session.project;
        model::UndoStack scratch;
        scratch.execute (std::make_unique<model::SetTrackSolo> (track.id, true), copy);
        const auto stem = render (copy);
        REQUIRE_EQ (stem.size(), mix.size());

        for (std::size_t i = 0; i < sum.size(); ++i)
            sum[i] += stem[i];
    }

    for (std::size_t i = 0; i < mix.size(); ++i)
        REQUIRE_MSG (std::abs (sum[i] - mix[i]) < 1.0e-5f, "sample " << i);
}

PHREE_TEST (midi_tools_transpose_humanize_chord_arp_legato)
{
    model::Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 4.0;
    pattern.notes = { { 0.0, 1.0, 60, 0.8f }, { 2.0, 0.5, 64, 0.8f } };

    const auto up = transposeNotes (pattern, { 1 }, 12);
    REQUIRE_EQ (up.notes[0].pitch, 60);
    REQUIRE_EQ (up.notes[1].pitch, 76);
    REQUIRE_EQ (transposeNotes (pattern, {}, 100).notes[0].pitch, 127);

    const auto human = humanizeNotes (pattern, {}, 0.05, 0.2f, 42);
    REQUIRE (human == humanizeNotes (pattern, {}, 0.05, 0.2f, 42));   // deterministic
    REQUIRE (human != pattern);
    REQUIRE (std::abs (human.notes[1].beat - 2.0) <= 0.05 + 1.0e-9);

    const auto triad = addChordNotes (pattern, { 0 }, { 4, 7 });
    REQUIRE_EQ (triad.notes.size(), (std::size_t) 4);
    REQUIRE_EQ (triad.notes[2].pitch, 64);
    REQUIRE_EQ (triad.notes[3].pitch, 67);

    // C-E-G at beat 0, one beat long, in sixteenths, up: C E G C.
    const auto arp = arpeggiateNotes (triad, { 0, 2, 3 }, 0.25, 0);
    std::vector<int> pitches;

    for (const auto& n : arp.notes)
        if (n.beat < 1.0)
            pitches.push_back (n.pitch);

    REQUIRE ((pitches == std::vector<int> { 60, 64, 67, 60 }));

    const auto legato = legatoNotes (pattern, {});
    REQUIRE_EQ (legato.notes[0].length, 2.0);
    REQUIRE_EQ (legato.notes[1].length, 2.0);
}

PHREE_TEST (midi_generator_melody_is_deterministic_and_in_scale)
{
    model::Pattern pattern;
    pattern.id = 7;
    pattern.lengthBeats = 4.0;

    GenerateSettings settings;
    settings.kind = GeneratorKind::melody;
    settings.rootPitchClass = 0;
    settings.scale = MelodyScale::major;
    settings.density = 0.5;
    settings.seed = 1234;

    const auto melody = generateNotes (pattern, settings);

    REQUIRE_EQ (melody.id, (model::PatternId) 7);
    REQUIRE_EQ (melody.lengthBeats, 4.0);
    REQUIRE (melody.notes.size() >= 2);
    REQUIRE (melody == generateNotes (pattern, settings));   // deterministic

    static const int major[] { 0, 2, 4, 5, 7, 9, 11 };

    for (const auto& note : melody.notes)
    {
        REQUIRE (note.beat >= 0.0 && note.beat < melody.lengthBeats);
        REQUIRE (note.velocity > 0.0f && note.velocity <= 1.0f);
        REQUIRE (std::find (std::begin (major), std::end (major), note.pitch % 12)
                 != std::end (major));
    }

    auto other = settings;
    other.seed = 99;
    REQUIRE (generateNotes (pattern, other).notes != melody.notes);
}

PHREE_TEST (midi_generator_rhythm_styles_have_their_onsets)
{
    model::Pattern pattern;
    pattern.lengthBeats = 4.0;

    GenerateSettings settings;
    settings.kind = GeneratorKind::rhythm;
    settings.seed = 3;

    const auto four = generateNotes (pattern, settings);
    REQUIRE_EQ (four.notes.size(), (std::size_t) 4);

    for (int i = 0; i < 4; ++i)
    {
        REQUIRE_EQ (four.notes[(std::size_t) i].beat, (double) i);
        REQUIRE_EQ (four.notes[(std::size_t) i].pitch, 60);
    }

    settings.rhythm = RhythmStyle::breakbeat;
    const auto breakbeat = generateNotes (pattern, settings);
    REQUIRE_EQ (breakbeat.notes.size(), (std::size_t) 6);
    REQUIRE_EQ (breakbeat.notes[1].beat, 0.75);

    settings.rhythm = RhythmStyle::halfTime;
    const auto half = generateNotes (pattern, settings);
    REQUIRE_EQ (half.notes.size(), (std::size_t) 4);
    REQUIRE_EQ (half.notes[1].beat, 1.5);
    REQUIRE_EQ (half.notes[3].beat, 3.5);
}

PHREE_TEST (midi_generator_chords_follow_the_progression)
{
    model::Pattern pattern;
    pattern.lengthBeats = 4.0;

    GenerateSettings settings;
    settings.kind = GeneratorKind::chords;
    settings.rootPitchClass = 0;
    settings.progression = ChordProgression::majorPop;

    const auto chords = generateNotes (pattern, settings);
    REQUIRE_EQ (chords.notes.size(), (std::size_t) 12);

    // I - V - vi - IV in C: C E G, G B D, A C E, F A C.
    const int expected[4][3] { { 60, 64, 67 }, { 67, 71, 74 },
                               { 69, 72, 76 }, { 65, 69, 72 } };

    for (int slot = 0; slot < 4; ++slot)
        for (int voice = 0; voice < 3; ++voice)
        {
            const auto& note = chords.notes[(std::size_t) (slot * 3 + voice)];
            REQUIRE_EQ (note.beat, (double) slot);
            REQUIRE_EQ (note.pitch, expected[slot][voice]);
        }

    // A minor: i is A C E.
    settings.rootPitchClass = 9;
    settings.progression = ChordProgression::minorPop;
    const auto minor = generateNotes (pattern, settings);
    REQUIRE_EQ (minor.notes[0].pitch, 69);
    REQUIRE_EQ (minor.notes[1].pitch, 72);
    REQUIRE_EQ (minor.notes[2].pitch, 76);

    // A cycle shorter than a beat gets one chord, not stacked notes.
    model::Pattern shortCycle;
    shortCycle.lengthBeats = 0.5;
    const auto one = generateNotes (shortCycle, settings);
    REQUIRE_EQ (one.notes.size(), (std::size_t) 3);
    REQUIRE_EQ (one.notes[0].beat, 0.0);
}

PHREE_TEST (tpdf_dither_is_small_bounded_and_deterministic)
{
    std::vector<float> a (4096, 0.25f), b (4096, 0.25f);
    applyTpdfDither (a, 16, 5);
    applyTpdfDither (b, 16, 5);
    REQUIRE (a == b);

    const float lsb = 1.0f / 32768.0f;
    double mean = 0.0;
    bool moved = false;

    for (const auto v : a)
    {
        REQUIRE (std::abs (v - 0.25f) <= lsb + 1.0e-6f);   // +-1 LSB peak
        mean += v - 0.25f;
        moved = moved || v != 0.25f;
    }

    REQUIRE (moved);
    REQUIRE (std::abs (mean / 4096.0) < lsb * 0.1);       // no DC offset

    std::vector<float> f (16, 0.5f);
    applyTpdfDither (f, 32, 1);                            // float: untouched
    REQUIRE (f == std::vector<float> (16, 0.5f));
}

PHREE_TEST (transpose_shifts_pitch_and_keeps_length)
{
    dsp::SampleBuffer sine;
    sine.sampleRate = kSampleRate;
    sine.left.resize (48000);

    for (std::size_t i = 0; i < sine.left.size(); ++i)
        sine.left[i] = 0.5f * (float) std::sin (2.0 * 3.14159265358979 * 440.0 * (double) i / kSampleRate);

    sine.right = sine.left;

    model::Clip clip;
    clip.content = { model::ContentKind::Audio, 3 };
    clip.warp.transpose = 12.0;
    REQUIRE (warpKeyFor (clip, 120.0).has_value());          // shift alone needs a render
    clip.warp.transpose = 0.0;
    REQUIRE (! warpKeyFor (clip, 120.0).has_value());

    const auto shifted = warpBuffer (sine, 1.0, kSampleRate, 12.0);
    REQUIRE (shifted != nullptr);
    REQUIRE_EQ (shifted->numSamples(), sine.numSamples());

    // Count rising zero crossings in the steady middle: ~880 per second.
    int crossings = 0;

    for (std::size_t i = 12000; i < 36000; ++i)
        if (shifted->left[i - 1] < 0.0f && shifted->left[i] >= 0.0f)
            ++crossings;

    const double hz = crossings / 0.5;
    REQUIRE_MSG (hz > 840.0 && hz < 920.0, "measured " << hz << " Hz");
}

PHREE_TEST (ctrl_g_groups_nest_and_rows_follow_the_tree)
{
    auto session = makeDemoProject (kSampleRate);   // Kick, Snare, Hat, Bass
    auto& project = session.project;
    model::UndoStack undo;
    const auto before = model::serialise (project);

    // Group Kick + Snare, then group that group with Hat: nested.
    undo.execute (makeGroupTracks (project, { 0, 1 }), project);
    const auto& t1 = project.tracks();
    REQUIRE_EQ (t1.size(), (std::size_t) 5);
    const auto drums = t1[4].id;
    REQUIRE (t1[4].kind == model::TrackKind::group);
    REQUIRE_EQ (t1[0].output, drums);
    REQUIRE_EQ (t1[1].output, drums);

    undo.execute (makeGroupTracks (project, { 4, 2 }), project);
    const auto& t2 = project.tracks();
    REQUIRE_EQ (t2.size(), (std::size_t) 6);
    const auto outer = t2[5].id;
    REQUIRE_EQ (t2[4].output, outer);   // the inner group nests
    REQUIRE_EQ (t2[2].output, outer);

    // Rows: Outer, Drums (1), Kick (2), Snare (2), Hat (1), Bass (0).
    auto rows = trackRows (project, {});
    std::vector<std::pair<int, int>> got;
    for (const auto& r : rows)
        got.emplace_back (r.track, r.depth);
    REQUIRE ((got == std::vector<std::pair<int, int>> { { 5, 0 }, { 4, 1 }, { 0, 2 }, { 1, 2 }, { 2, 1 }, { 3, 0 } }));
    REQUIRE (rows[0].hasChildren);

    // Folding the inner group hides Kick and Snare.
    rows = trackRows (project, { drums });
    REQUIRE_EQ (rows.size(), (std::size_t) 4);
    REQUIRE (rows[1].folded);

    // Selecting a group and its own child keeps the child under it (no cycle).
    REQUIRE (makeGroupTracks (project, { 0, 4 }) != nullptr);

    // Ungroup the inner group: Kick and Snare go to the outer group.
    undo.execute (makeUngroup (project, 4), project);
    REQUIRE_EQ (project.tracks()[0].output, outer);
    REQUIRE_EQ (project.tracks().size(), (std::size_t) 5);

    // Still a playable mix.
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (project, session.bank));

    while (undo.undo (project)) {}
    REQUIRE (model::serialise (project) == before);
}

PHREE_TEST (many_tracks_build_without_a_cap)
{
    auto session = makeDemoProject (kSampleRate);
    model::UndoStack undo;

    // Twice the old 64 normal-track limit, plus groups and returns.
    constexpr int manyTracks = 128;

    while ((int) session.project.normalTrackCount() < manyTracks)
        undo.execute (makeAddTrack (session.project, "kick"), session.project);

    for (int i = 0; i < 40; ++i)
        undo.execute (makeAddBus (session.project, model::TrackKind::group), session.project);

    for (int i = 0; i < 16; ++i)
        undo.execute (makeAddBus (session.project, model::TrackKind::returnTrack), session.project);

    REQUIRE_EQ ((int) session.project.normalTrackCount(), manyTracks);
    REQUIRE (makeAddTrack (session.project, "kick") != nullptr);
    REQUIRE (makeAddBus (session.project, model::TrackKind::group) != nullptr);

    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (session.project, InstrumentBank (kSampleRate), bank, why), why);
    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (session.project, bank));
    REQUIRE_EQ (player.trackCount(), manyTracks + 40 + 16);
}

// Loop recording and multi-channel takes (ADR 0075): the split math and the
// input pick are pure, so they are proven without a device.
PHREE_TEST (take_splits_once_without_loop)
{
    const auto segments = splitTakeIntoSegments (1000, 500 + 12, 12, 0);

    REQUIRE_EQ (segments.size(), (std::size_t) 1);
    REQUIRE_EQ (segments[0].start, (std::int64_t) 1000);
    REQUIRE_EQ (segments[0].length, (std::int64_t) 500);
    REQUIRE_EQ (segments[0].offset, (std::int64_t) 12);
}

PHREE_TEST (take_splits_one_clip_per_loop_turn)
{
    const std::int64_t loopLength = 500;
    const auto segments = splitTakeIntoSegments (8000, 4 * loopLength + 7, 7, loopLength);

    REQUIRE_EQ (segments.size(), (std::size_t) 4);

    for (int i = 0; i < 4; ++i)
    {
        REQUIRE_EQ (segments[(std::size_t) i].start, 8000 + i * loopLength);
        REQUIRE_EQ (segments[(std::size_t) i].length, loopLength);
        REQUIRE_EQ (segments[(std::size_t) i].offset, 7 + i * loopLength);
    }

    // A take that ends mid-loop keeps only what was recorded: the last turn is
    // short instead of claiming silence.
    const auto partial = splitTakeIntoSegments (0, 2 * loopLength + 120, 0, loopLength);
    REQUIRE_EQ (partial.size(), (std::size_t) 3);
    REQUIRE_EQ (partial[2].length, (std::int64_t) 120);
    REQUIRE_EQ (partial[2].start, 2 * loopLength);
}

// Punch in/out (ADR 0076): the window is cut out of the process blocks sample
// by sample, so neither edge is rounded to a block boundary.
PHREE_TEST (punch_cuts_blocks_at_the_window_edges)
{
    const std::int64_t gateStart = 1000;
    const std::int64_t gateEnd = 2000;

    // Before the in point: nothing is written and the take is not done.
    auto slice = sliceTakeBlock (900, 64, gateStart, gateEnd);
    REQUIRE_EQ (slice.count, 0);
    REQUIRE (! slice.finished);

    // Straddling the in point: only the block's tail.
    slice = sliceTakeBlock (980, 64, gateStart, gateEnd);
    REQUIRE_EQ (slice.offset, 20);
    REQUIRE_EQ (slice.count, 44);
    REQUIRE (! slice.finished);

    // Inside the window: the whole block.
    slice = sliceTakeBlock (1500, 64, gateStart, gateEnd);
    REQUIRE_EQ (slice.offset, 0);
    REQUIRE_EQ (slice.count, 64);
    REQUIRE (! slice.finished);

    // Straddling the out point: only the block's head, and the window is done.
    slice = sliceTakeBlock (1960, 64, gateStart, gateEnd);
    REQUIRE_EQ (slice.offset, 0);
    REQUIRE_EQ (slice.count, 40);
    REQUIRE (slice.finished);

    // Past the out point: nothing left to write.
    slice = sliceTakeBlock (2100, 64, gateStart, gateEnd);
    REQUIRE_EQ (slice.count, 0);
    REQUIRE (slice.finished);

    // An empty window (or a negative one) can never write.
    slice = sliceTakeBlock (0, 64, 500, 500);
    REQUIRE_EQ (slice.count, 0);
    REQUIRE (slice.finished);
}

// A count-in take (ADR 0078) is gated at its start only: before the record point
// nothing is written, and from then on every block goes in — the take ends when
// the player stops, not at an out point.
PHREE_TEST (count_in_gate_opens_at_the_record_point_and_never_closes)
{
    const std::int64_t gateStart = 1000;
    const std::int64_t openEnd = -1;

    auto slice = sliceTakeBlock (900, 64, gateStart, openEnd);
    REQUIRE_EQ (slice.count, 0);
    REQUIRE (! slice.finished);

    slice = sliceTakeBlock (980, 64, gateStart, openEnd);
    REQUIRE_EQ (slice.offset, 20);
    REQUIRE_EQ (slice.count, 44);
    REQUIRE (! slice.finished);

    // Long after the start: still writing, still not finished.
    slice = sliceTakeBlock (900'000, 64, gateStart, openEnd);
    REQUIRE_EQ (slice.offset, 0);
    REQUIRE_EQ (slice.count, 64);
    REQUIRE (! slice.finished);
}

// A punched take: blocks are gated in playhead time one latency late, the take
// is placed back on the region with no lead-in, and the commit is one undo.
PHREE_TEST (punch_take_lands_on_the_region_and_undoes_once)
{
    const std::int64_t latency = 100;
    const std::int64_t regionStart = 4000;
    const std::int64_t regionEnd = 6000;

    std::int64_t firstCapture = -1;
    std::int64_t frames = 0;
    const int block = 128;

    for (std::int64_t position = 3900; position < 6400; position += block)
    {
        const auto slice = sliceTakeBlock (position, block, regionStart + latency,
                                           regionEnd + latency);

        if (slice.count <= 0)
            continue;

        if (firstCapture < 0)
            firstCapture = position + slice.offset;

        frames += slice.count;
    }

    // Exactly the region, no more and no less, despite the block grid not
    // lining up with either edge.
    REQUIRE_EQ (firstCapture, regionStart + latency);
    REQUIRE_EQ (frames, regionEnd - regionStart);

    const auto segments = splitTakeIntoSegments (firstCapture - latency, frames, 0, 0);
    REQUIRE_EQ (segments.size(), (std::size_t) 1);
    REQUIRE_EQ (segments[0].start, regionStart);
    REQUIRE_EQ (segments[0].length, regionEnd - regionStart);
    REQUIRE_EQ (segments[0].offset, (std::int64_t) 0);

    // The commit path finishAudioRecording uses.
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Gtr");

    model::Clip existing;
    existing.id = 1;
    existing.content = { model::ContentKind::Pattern, 1 };
    existing.placement = { 3000, 2000, 0 };
    undo.execute (std::make_unique<model::AddClip> (1, existing), project);

    const auto before = model::serialise (project);

    model::AudioFile file;
    file.id = 1;
    file.path = "C:/takes/punch.wav";
    file.lengthSamples = frames;
    file.sampleRate = kSampleRate;
    file.channels = 2;

    std::vector<std::unique_ptr<model::Command>> steps;

    for (auto& step : spanClearingSteps (project, 0, 0,
                                         { segments.front().start, segments.front().length,
                                           segments.front().offset }))
        steps.push_back (std::move (step));

    steps.push_back (std::make_unique<model::AddAudioFile> (file));

    model::Clip clip;
    clip.id = nextClipId (project);
    clip.content = { model::ContentKind::Audio, file.id };
    clip.placement = { segments[0].start, segments[0].length, segments[0].offset };
    steps.push_back (std::make_unique<model::AddClip> (1, clip));

    undo.execute (std::make_unique<model::CommandGroup> ("RecordAudio", std::move (steps)), project);

    REQUIRE_EQ (project.findClip (clip.id)->placement.start, regionStart);
    REQUIRE_EQ (project.findClip (clip.id)->placement.length, regionEnd - regionStart);

    // The clip the punch covered gave way (ADR 0051) and the rest survives.
    REQUIRE_EQ (project.findClip (1)->placement.start, (std::int64_t) 3000);
    REQUIRE_EQ (project.findClip (1)->placement.length, (std::int64_t) 1000);

    // One step back is the whole punch: no clip, no file, old clip whole.
    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);
    REQUIRE (project.audioFiles().empty());
}

// A take that lands in the middle of a clip splits it. The split tail needs an
// id of its own, and the take needs a different one: separate nextClipId()
// calls handed both the same number and the AddClip was rejected, which is how
// the first punch attempt in the window failed (28 Oct).
PHREE_TEST (take_over_the_middle_of_a_clip_splits_it_and_lands)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Vox");

    model::Clip existing;
    existing.id = 1;
    existing.content = { model::ContentKind::Pattern, 1 };
    existing.placement = { 3000, 4000, 0 };   // [3000, 7000)
    undo.execute (std::make_unique<model::AddClip> (1, existing), project);

    const auto before = model::serialise (project);

    const model::Placement take { 4000, 2000, 0 };   // straddles the middle

    // The app's commit order: one counter, the clearing steps take from it,
    // and the clip that lands uses what is left.
    model::ClipId nextId = nextClipId (project);
    std::vector<std::unique_ptr<model::Command>> steps;

    for (auto& step : spanClearingSteps (project, 0, 0, take, nextId))
        steps.push_back (std::move (step));

    REQUIRE (nextId > 1);   // the split tail took a number

    model::AudioFile file;
    file.id = 1;
    file.path = "C:/takes/punch.wav";
    file.lengthSamples = take.length;
    file.sampleRate = kSampleRate;
    file.channels = 2;
    steps.push_back (std::make_unique<model::AddAudioFile> (file));

    model::Clip landed;
    landed.id = nextId++;
    landed.content = { model::ContentKind::Audio, file.id };
    landed.placement = take;
    steps.push_back (std::make_unique<model::AddClip> (1, landed));

    undo.execute (std::make_unique<model::CommandGroup> ("RecordAudio", std::move (steps)), project);

    // The take landed (this is what silently failed before the ids were shared).
    REQUIRE (project.findClip (landed.id) != nullptr);
    REQUIRE_EQ (project.findClip (landed.id)->placement.start, (std::int64_t) 4000);

    // Head stays on the original clip, tail became a clip of its own with its
    // content offset carried over.
    REQUIRE_EQ (project.findClip (1)->placement.start, (std::int64_t) 3000);
    REQUIRE_EQ (project.findClip (1)->placement.length, (std::int64_t) 1000);

    const model::Clip* tail = nullptr;

    for (const auto& id : project.tracks()[0].clipOrder)
        if (id != 1 && id != landed.id)
            tail = project.findClip (id);

    REQUIRE (tail != nullptr);
    REQUIRE_EQ (tail->placement.start, (std::int64_t) 6000);
    REQUIRE_EQ (tail->placement.length, (std::int64_t) 1000);
    REQUIRE_EQ (tail->placement.offset, (std::int64_t) 3000);

    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);
}

// The commit path finishAudioRecording uses: clear what the take covers, add
// the file, then one clip per segment — as a single "RecordAudio" command.
PHREE_TEST (loop_take_lands_one_clip_per_turn_and_undoes_once)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Vox");

    model::Clip existing;
    existing.id = 1;
    existing.content = { model::ContentKind::Pattern, 1 };
    existing.placement = { 0, 4000, 0 };
    undo.execute (std::make_unique<model::AddClip> (1, existing), project);

    const auto before = model::serialise (project);

    const std::int64_t latency = 100;
    const auto segments = splitTakeIntoSegments (0, 3 * 1000 + latency, latency, 1000);
    REQUIRE_EQ (segments.size(), (std::size_t) 3);

    model::AudioFile file;
    file.id = 1;
    file.path = "C:/takes/take.wav";
    file.lengthSamples = 3100;
    file.sampleRate = kSampleRate;
    file.channels = 2;

    std::vector<std::unique_ptr<model::Command>> steps;

    for (auto& step : spanClearingSteps (project, 0, 0,
                                         { segments.front().start,
                                           segments.back().start + segments.back().length
                                               - segments.front().start,
                                           segments.front().offset }))
        steps.push_back (std::move (step));

    steps.push_back (std::make_unique<model::AddAudioFile> (file));

    model::ClipId nextId = nextClipId (project);

    for (const auto& segment : segments)
    {
        model::Clip clip;
        clip.id = nextId++;
        clip.content = { model::ContentKind::Audio, file.id };
        clip.placement = { segment.start, segment.length, segment.offset };
        steps.push_back (std::make_unique<model::AddClip> (1, clip));
    }

    undo.execute (std::make_unique<model::CommandGroup> ("RecordAudio", std::move (steps)), project);

    // Three turns became three clips, each reading its own part of the file.
    int audioClips = 0;

    for (const auto& id : project.tracks()[0].clipOrder)
        if (const auto* clip = project.findClip (id); clip != nullptr
            && clip->content.kind == model::ContentKind::Audio)
        {
            REQUIRE_EQ (clip->placement.start, (std::int64_t) audioClips * 1000);
            REQUIRE_EQ (clip->placement.offset, latency + (std::int64_t) audioClips * 1000);
            ++audioClips;
        }

    REQUIRE_EQ (audioClips, 3);

    // What the take covered gave way (ADR 0051), and the rest of the old clip
    // is still there.
    REQUIRE_EQ (project.findClip (1)->placement.start, (std::int64_t) 3000);
    REQUIRE_EQ (project.findClip (1)->placement.length, (std::int64_t) 1000);

    // One step back is the whole pass: no clip, no audio file, old clip whole.
    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);
    REQUIRE (project.audioFiles().empty());
}

PHREE_TEST (take_short_or_negative_produces_nothing)
{
    REQUIRE (splitTakeIntoSegments (-1, 1000, 0, 100).empty());
    REQUIRE (splitTakeIntoSegments (0, 9, 12, 100).empty());
    REQUIRE (splitTakeIntoSegments (0, 0, 0, 100).empty());

    // Latency alone never leaves content behind, and no pass is emitted for it.
    REQUIRE_EQ (splitTakeIntoSegments (0, 12, 12, 100).size(), (std::size_t) 0);
}

PHREE_TEST (take_input_picks_the_device_channels)
{
    float in1[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    float in2[4] = { 5.0f, 6.0f, 7.0f, 8.0f };
    const float* both[] = { in1, in2 };
    const float* mono[] = { in1 };

    auto pick = pickTakeInput (both, 2, (int) TakeInput::stereo);
    REQUIRE (pick.left == in1 && pick.right == in2);

    pick = pickTakeInput (both, 2, (int) TakeInput::input1);
    REQUIRE (pick.left == in1 && pick.right == in1);

    pick = pickTakeInput (both, 2, (int) TakeInput::input2);
    REQUIRE (pick.left == in2 && pick.right == in2);

    // A mono device still records: input 2 falls back to the channel it has.
    pick = pickTakeInput (mono, 1, (int) TakeInput::input2);
    REQUIRE (pick.left == in1 && pick.right == in1);

    // No inputs at all is silence, never a bad pointer.
    pick = pickTakeInput (nullptr, 0, (int) TakeInput::stereo);
    REQUIRE (pick.left == nullptr && pick.right == nullptr);
}

// Take comping reaches the engine through the clip itself (ADR 0077): the
// arrangement plays whatever content the clip holds after a switch, so the
// audible result has to change with it.
PHREE_TEST (arrangement_plays_the_active_take)
{
    m3::ContentBank bank;
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);

    addTrack (project, undo, 1, "Vox");
    addSteadyContent (bank, 1);          // 0.5 DC
    addSteadyContent (bank, 2, 0.0f);    // the silent alternative

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Pattern, 1 };
    clip.placement = { 0, kBar, 0 };

    model::ClipTake quiet;
    quiet.content = { model::ContentKind::Pattern, 2 };
    quiet.placement = { 0, kBar, 0 };
    clip.takes = { quiet };

    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    REQUIRE (arrangementPeak (project, bank) > 0.4f);

    undo.execute (std::make_unique<model::SwitchClipTake> (1, 0), project);
    REQUIRE_MSG (arrangementPeak (project, bank) < 1.0e-6f,
                 "the silent take is what plays now");

    REQUIRE (undo.undo (project));
    REQUIRE (arrangementPeak (project, bank) > 0.4f);
}

// The gate closes on a block boundary, so a 1-bar punch came back 768 samples
// short: measuring the take by what arrived instead of by the marked region is
// why the first window attempt fell back to "clear + new clip" (28 Oct).
PHREE_TEST (punch_take_is_measured_by_the_marked_region_not_the_capture)
{
    const model::Placement captured { 0, 95232, 0 };   // 768 samples short
    const model::Placement region { 0, 96000, 0 };      // one bar at 120/48k

    REQUIRE (takeCompSpan (region, captured) == region);

    // Without a punch there is no authored range: the frames are the truth.
    REQUIRE (takeCompSpan ({}, captured) == captured);
    REQUIRE (takeCompSpan ({ 0, 0, 0 }, captured) == captured);

    // A punch from somewhere else in the timeline still names its own start.
    REQUIRE (takeCompSpan ({ 192000, 96000, 0 }, captured).start == (std::int64_t) 192000);
}

// A count-in plays the bars *before* the record point and gates the take to
// open on it, so the run-up is heard but never written (ADR 0078). At the top
// of the timeline there is no room, and what does not fit comes out of the
// record point rather than out of the count-in.
PHREE_TEST (count_in_plays_before_the_record_point_and_is_never_recorded)
{
    const std::int64_t bar = 96000;   // one bar at 120 BPM / 48 kHz

    // Room before the record point: playback starts a bar early, the gate opens
    // exactly on the playhead REC was pressed at.
    const auto roomy = planCountIn (bar * 4, bar);
    REQUIRE_EQ (roomy.seekSample, bar * 3);
    REQUIRE_EQ (roomy.gateSample, bar * 4);
    REQUIRE (! roomy.shortened);

    // No room at all: the count-in keeps its length, so the take starts one bar
    // later than the playhead instead of being counted in silently.
    const auto top = planCountIn (0, bar);
    REQUIRE_EQ (top.seekSample, (std::int64_t) 0);
    REQUIRE_EQ (top.gateSample, bar);
    REQUIRE (top.shortened);

    // Part of the room: the seek clamps at 0 and the rest comes out of the
    // record point, so the count-in is still a whole bar.
    const auto partial = planCountIn (bar / 2, bar);
    REQUIRE_EQ (partial.seekSample, (std::int64_t) 0);
    REQUIRE_EQ (partial.gateSample, bar);
    REQUIRE (partial.shortened);

    // No count-in: nothing moves, and there is no gate for the take to wait on.
    const auto none = planCountIn (bar * 2, 0);
    REQUIRE_EQ (none.seekSample, bar * 2);
    REQUIRE_EQ (none.gateSample, bar * 2);
    REQUIRE (! none.shortened);
}

// A take that covers a clip exactly becomes a take of that clip instead of
// cutting it away (ADR 0077): one clip, the new performance active, the old
// one in the TAKES row, and the whole recording one undo.
PHREE_TEST (recorded_take_matching_a_clip_becomes_its_take)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Vox");

    model::AudioFile first;
    first.id = 1;
    first.path = "C:/takes/first.wav";
    first.lengthSamples = 8000;
    first.sampleRate = kSampleRate;
    first.channels = 2;
    undo.execute (std::make_unique<model::AddAudioFile> (first), project);

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Audio, first.id };
    clip.placement = { 4000, 8000, 0 };
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    const model::Placement span = clip.placement;

    // Exactly the clip: this is the one a punch comps into.
    REQUIRE (clipForRecordedTake (project, 1, span) != nullptr);
    REQUIRE_EQ (clipForRecordedTake (project, 1, span)->id, model::ClipId { 1 });

    // Anything else keeps the old "what is recorded wins" behaviour: a partial
    // overlap, a different start and an unknown track all match nothing.
    REQUIRE (clipForRecordedTake (project, 1, { 4000, 4000, 0 }) == nullptr);
    REQUIRE (clipForRecordedTake (project, 1, { 6000, 8000, 0 }) == nullptr);
    REQUIRE (clipForRecordedTake (project, 2, span) == nullptr);

    const auto before = model::serialise (project);

    model::AudioFile second;
    second.id = 2;
    second.path = "C:/takes/second.wav";
    second.lengthSamples = span.length;
    second.sampleRate = kSampleRate;
    second.channels = 2;

    model::ClipTake take;
    take.content = { model::ContentKind::Audio, second.id };
    take.placement = { span.start, span.length, 0 };

    // The app's commit order: the pool entry, then the take, in one group.
    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::AddAudioFile> (second));
    steps.push_back (std::make_unique<model::AddClipTake> (1, take));
    undo.execute (std::make_unique<model::CommandGroup> ("RecordAudio", std::move (steps)), project);

    // One clip, playing the new file, with the first performance kept.
    REQUIRE_EQ (project.clipCount(), std::size_t { 1 });
    const auto* comped = project.findClip (1);
    REQUIRE (comped != nullptr);
    REQUIRE_EQ (comped->content.id, std::uint64_t { second.id });
    REQUIRE_EQ (comped->takes.size(), std::size_t { 1 });
    REQUIRE_EQ (comped->takes[0].content.id, std::uint64_t { first.id });
    REQUIRE_EQ (comped->placement.length, span.length);
    REQUIRE_EQ (comped->placement.offset, (std::int64_t) 0);   // a fresh file starts at 0

    // Both directions are one undo each: the switch, then the whole recording.
    undo.execute (std::make_unique<model::SwitchClipTake> (1, 0), project);
    REQUIRE_EQ (project.findClip (1)->content.id, std::uint64_t { first.id });

    REQUIRE (undo.undo (project));
    REQUIRE_EQ (project.findClip (1)->content.id, std::uint64_t { second.id });

    REQUIRE (undo.undo (project));
    REQUIRE_MSG (model::serialise (project) == before, "one undo removes the whole take");
    REQUIRE (project.findClip (1)->takes.empty());
    REQUIRE_EQ (project.audioFiles().size(), std::size_t { 1 });
}

// The factory pack is shipped content (ADR 0079): every WAV the browser can
// show must open through the same JUCE reader the app uses, at the format the
// pack promises (24-bit / 44.1 kHz).
PHREE_TEST (midi_cc_maps_controller_values_to_lane_units)
{
    REQUIRE_EQ (ccLaneValue ("volume", 0), model::minTrackGainDb);
    REQUIRE_EQ (ccLaneValue ("volume", 127), model::maxTrackGainDb);
    REQUIRE (std::abs (ccLaneValue ("volume", 64)
                       - (model::minTrackGainDb
                          + 64.0 / 127.0 * (model::maxTrackGainDb - model::minTrackGainDb))) < 1.0e-12);

    REQUIRE_EQ (ccLaneValue ("pan", 0), -1.0);
    REQUIRE_EQ (ccLaneValue ("pan", 127), 1.0);
    REQUIRE (std::abs (ccLaneValue ("pan", 64)) < 0.01);

    REQUIRE_EQ (ccLaneValue ("sampler:cutoff", 0), 0.0);
    REQUIRE_EQ (ccLaneValue ("sampler:cutoff", 127), 1.0);

    // Out-of-range controller values clamp instead of leaving the lane range.
    REQUIRE_EQ (ccLaneValue ("volume", -5), model::minTrackGainDb);
    REQUIRE_EQ (ccLaneValue ("volume", 999), model::maxTrackGainDb);
}

PHREE_TEST (midi_cc_queue_is_spsc_and_drops_when_full)
{
    CCQueue queue;
    REQUIRE (! queue.hasPending());

    queue.push (1, 10, 100);
    queue.push (2, 200, -5);   // value and sample clamp
    REQUIRE (queue.hasPending());

    CCEvent events[4] {};
    REQUIRE_EQ (queue.drain (events, 1), 1);
    REQUIRE_EQ (events[0].controller, 1);
    REQUIRE_EQ (events[0].value, 10);
    REQUIRE_EQ (events[0].sample, (std::int64_t) 100);

    REQUIRE_EQ (queue.drain (events, 4), 1);
    REQUIRE_EQ (events[0].controller, 2);
    REQUIRE_EQ (events[0].value, 127);
    REQUIRE_EQ (events[0].sample, (std::int64_t) 0);
    REQUIRE (! queue.hasPending());

    // A full ring drops the newest events; the callback never stalls.
    for (int i = 0; i < CCQueue::capacity + 10; ++i)
        queue.push (i % 128, i % 128, i);

    int total = 0;

    while (queue.hasPending())
        total += queue.drain (events, 4);

    REQUIRE_EQ (total, CCQueue::capacity);
}

PHREE_TEST (midi_cc_take_merges_the_span_and_is_one_undo)
{
    model::Project project;
    model::UndoStack undo;
    addTrack (project, undo, 1, "CC");
    undo.execute (std::make_unique<model::AddAutomationLane> (1, model::AutomationLane {
        1, "volume",
        { { 0, -20.0, model::AutomationInterpolation::Linear },
          { 1000, 0.0, model::AutomationInterpolation::Linear } } }), project);

    const auto findLane = [&project] (const std::string& parameter) -> const model::AutomationLane*
    {
        for (const auto& lane : project.tracks()[0].automationLanes)
            if (lane.parameter == parameter)
                return &lane;

        return nullptr;
    };

    CCTake take;
    take.record (1, "volume", 500, 32);
    take.record (1, "volume", 600, 96);
    take.record (1, "volume", 600, 100);   // same sample: the later value wins
    REQUIRE_EQ (take.pointCount(), std::size_t { 2 });
    REQUIRE (! take.overflow());

    auto lanes = take.merge (project);
    REQUIRE_EQ (lanes.size(), std::size_t { 1 });
    REQUIRE_EQ (lanes[0].points.size(), std::size_t { 4 });   // 0, 500, 600, 1000
    REQUIRE_EQ (lanes[0].points[0].value, -20.0);
    REQUIRE_EQ (lanes[0].points[1].sample, (std::int64_t) 500);
    REQUIRE_EQ (lanes[0].points[2].sample, (std::int64_t) 600);
    REQUIRE_EQ (lanes[0].points[2].value, ccLaneValue ("volume", 100));
    REQUIRE_EQ (lanes[0].points[3].value, 0.0);

    const auto depth = undo.depth();
    undo.execute (makeCCAutomationCommand (project, std::move (lanes)), project);
    REQUIRE_EQ (undo.depth(), depth + 1);

    const auto* lane = findLane ("volume");
    REQUIRE (lane != nullptr);
    REQUIRE_EQ (lane->id, (model::AutomationId) 1);   // the existing lane keeps its id
    REQUIRE_EQ (lane->points.size(), std::size_t { 4 });

    // A second pass over part of the lane replaces those points; the rest of
    // the envelope survives.
    take.clear();
    take.record (1, "volume", 550, 10);
    take.record (1, "volume", 650, 20);
    lanes = take.merge (project);
    undo.execute (makeCCAutomationCommand (project, std::move (lanes)), project);
    REQUIRE_EQ (undo.depth(), depth + 2);

    lane = findLane ("volume");
    REQUIRE (lane != nullptr);
    REQUIRE_EQ (lane->points.size(), std::size_t { 5 });   // 0, 500, 550, 650, 1000
    REQUIRE_EQ (lane->points[1].sample, (std::int64_t) 500);
    REQUIRE_EQ (lane->points[2].sample, (std::int64_t) 550);
    REQUIRE_EQ (lane->points[3].sample, (std::int64_t) 650);
    REQUIRE_EQ (lane->points[4].sample, (std::int64_t) 1000);

    // One undo per pass: the first pass comes back intact under the second.
    REQUIRE (undo.undo (project));
    lane = findLane ("volume");
    REQUIRE (lane != nullptr);
    REQUIRE_EQ (lane->points.size(), std::size_t { 4 });
    REQUIRE_EQ (lane->points[2].sample, (std::int64_t) 600);

    REQUIRE (undo.undo (project));
    lane = findLane ("volume");
    REQUIRE (lane != nullptr);
    REQUIRE_EQ (lane->points.size(), std::size_t { 2 });

    // A device lane with no existing envelope is added with the next free id,
    // and its points are normalised 0..1.
    take.clear();
    take.record (1, "sampler:cutoff", 100, 0);
    take.record (1, "sampler:cutoff", 200, 127);
    lanes = take.merge (project);
    REQUIRE_EQ (lanes.size(), std::size_t { 1 });
    REQUIRE_EQ (lanes[0].points[0].value, 0.0);
    REQUIRE_EQ (lanes[0].points[1].value, 1.0);

    undo.execute (makeCCAutomationCommand (project, std::move (lanes)), project);
    const auto* device = findLane ("sampler:cutoff");
    REQUIRE (device != nullptr);
    REQUIRE_EQ (device->id, (model::AutomationId) 2);
    REQUIRE_EQ (device->points.size(), std::size_t { 2 });
}

PHREE_TEST (transient_detector_finds_known_onsets)
{
    const auto numSamples = (std::int64_t) kSampleRate * 2;
    std::vector<float> mono ((std::size_t) numSamples, 0.0f);

    // Low deterministic noise everywhere, so "silence" is not digital zero and
    // the detector has to gate it out instead of marking every frame.
    std::uint32_t seed = 0x12345678u;

    for (auto& sample : mono)
    {
        seed = seed * 1664525u + 1013904223u;
        sample = 1.0e-4f * (((float) (seed >> 8) / (float) (1u << 24)) - 0.5f);
    }

    constexpr double pi = 3.14159265358979323846;
    const std::int64_t hits[] = { 14'400, 33'600, 52'800 };   // 0.3 / 0.7 / 1.1 s

    for (const auto hit : hits)
        for (std::int64_t i = 0; i < 480; ++i)   // 10 ms burst
            mono[(std::size_t) (hit + i)] += 0.8f * std::sin (
                2.0 * pi * 1000.0 * (double) i / kSampleRate);

    const auto onsets = detectTransients (mono.data(), numSamples, kSampleRate, 0.5f);

    REQUIRE_EQ (onsets.size(), (std::size_t) 3);

    for (std::size_t i = 0; i < onsets.size() && i < 3; ++i)
        REQUIRE_MSG (std::abs (onsets[i] - hits[i]) <= 96,
                     "onset " << i << " at " << onsets[i] << ", expected near " << hits[i]);

    // Higher sensitivity may find more (quiet) hits, never fewer.
    const auto more = detectTransients (mono.data(), numSamples, kSampleRate, 1.0f);
    REQUIRE (more.size() >= onsets.size());
}

PHREE_TEST (slice_plan_maps_content_markers_to_offsets)
{
    const auto plan = planSlices (1000, 300, 5000, { 3300, 1300 });

    REQUIRE_EQ (plan.size(), (std::size_t) 3);

    REQUIRE_EQ (plan[0].start, 1000);
    REQUIRE_EQ (plan[0].length, 1000);
    REQUIRE_EQ (plan[0].offset, 300);

    REQUIRE_EQ (plan[1].start, 2000);
    REQUIRE_EQ (plan[1].length, 2000);
    REQUIRE_EQ (plan[1].offset, 1300);

    REQUIRE_EQ (plan[2].start, 4000);
    REQUIRE_EQ (plan[2].length, 2000);
    REQUIRE_EQ (plan[2].offset, 3300);

    // The pieces cover the placement exactly: contiguous starts, lengths that
    // sum to the clip, and offsets that continue the content.
    std::int64_t timeline = plan.front().start;
    std::int64_t content = plan.front().offset;

    for (const auto& segment : plan)
    {
        REQUIRE_EQ (segment.start, timeline);
        REQUIRE_EQ (segment.offset, content);
        REQUIRE (segment.length > 0);

        timeline += segment.length;
        content += segment.length;
    }

    REQUIRE_EQ (timeline, 6000);
    REQUIRE_EQ (content, 5300);
}

PHREE_TEST (slice_plan_ignores_out_of_range_and_duplicate_markers)
{
    // The exact left edge, the exact right edge, both outside, and duplicates
    // of a real marker all collapse to the two real split points.
    const auto plan = planSlices (1000, 300, 5000,
                                  { 1300, 1300, 300, 5300, 100, 6000, 3300, 3300 });

    REQUIRE_EQ (plan.size(), (std::size_t) 3);
    REQUIRE_EQ (plan[0].start, 1000);
    REQUIRE_EQ (plan[1].start, 2000);
    REQUIRE_EQ (plan[2].start, 4000);

    REQUIRE (planSlices (1000, 300, 5000, {}).empty());
    REQUIRE (planSlices (1000, 300, 5000, { 300, 5300, 100, 6000 }).empty());
    REQUIRE (planSlices (1000, 300, 0, { 1300 }).empty());
}

PHREE_TEST (slice_is_one_undo_and_preserves_audio)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Audio");

    auto ramp = std::make_shared<dsp::SampleBuffer>();
    ramp->sampleRate = kSampleRate;

    for (int i = 0; i < 20000; ++i)
        ramp->left.push_back ((float) (i + 1) / 100000.0f);

    ramp->right = ramp->left;

    undo.execute (std::make_unique<model::AddAudioFile> (
        model::AudioFile { 7, "C:/ramp.wav", 20000, kSampleRate, 1 }), project);

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Audio, 7 };
    clip.placement = { 1000, 5000, 300 };
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    m3::ContentBank bank;
    ArrangementPlayer::AudioBank audio { { (model::AudioFileId) 7, ramp } };

    const auto render = [&bank, &audio] (const model::Project& source)
    {
        ArrangementFixture fixture;
        REQUIRE (fixture.player.build (source, bank, {}, &audio));
        fixture.player.setPlaying (true);

        std::vector<float> out;
        out.reserve (7000);

        while ((std::int64_t) out.size() < 7000)
        {
            fixture.processOne();
            out.insert (out.end(), fixture.left.begin(), fixture.left.end());
        }

        out.resize (7000);
        return out;
    };

    const auto original = render (project);

    const auto plan = planSlices (clip.placement.start, clip.placement.offset,
                                  clip.placement.length, { 1300, 3300 });
    REQUIRE_EQ (plan.size(), (std::size_t) 3);

    std::vector<std::int64_t> points;

    for (std::size_t i = 1; i < plan.size(); ++i)
        points.push_back (plan[i].start);

    const auto before = model::serialise (project);
    const auto depth = undo.depth();
    auto slice = makeClipSlice (project, 1, points, nextClipId (project));
    REQUIRE_MSG (slice != nullptr, "the plan must build a SliceClip command");
    undo.execute (std::move (slice), project);
    REQUIRE_EQ (undo.depth(), depth + 1);

    const auto* track = project.findTrack (1);
    REQUIRE (track != nullptr);
    REQUIRE_EQ (track->clipOrder.size(), (std::size_t) 3);

    // The pieces are the plan: same ids order, contiguous, content continued.
    for (std::size_t i = 0; i < plan.size(); ++i)
    {
        const auto* piece = project.findClip (track->clipOrder[i]);
        REQUIRE (piece != nullptr);
        REQUIRE_EQ (piece->placement.start, plan[i].start);
        REQUIRE_EQ (piece->placement.length, plan[i].length);
        REQUIRE_EQ (piece->placement.offset, plan[i].offset);
        REQUIRE (piece->content.kind == model::ContentKind::Audio);
        REQUIRE_EQ (piece->content.id, (std::uint64_t) 7);
    }

    const auto sliced = render (project);

    // AudioClipNode always applies its 32-sample anti-click fade at a segment
    // edge. Away from the two new seams the render is sample-identical: the
    // split moves no audio, it only cuts it.
    const auto nearSeam = [] (std::int64_t t)
    {
        for (const std::int64_t seam : { 2000, 4000 })
            if (t >= seam - AudioClipNode::fadeSamples && t < seam + AudioClipNode::fadeSamples)
                return true;

        return false;
    };

    for (std::int64_t t = 0; t < 7000; ++t)
    {
        if (nearSeam (t))
            continue;

        REQUIRE_MSG (sliced[(std::size_t) t] == original[(std::size_t) t],
                     "sample " << t << " changed: " << sliced[(std::size_t) t]
                               << " vs " << original[(std::size_t) t]);
    }

    // One undo puts the exact project back and removes both new pieces.
    REQUIRE (undo.undo (project));
    REQUIRE (model::serialise (project) == before);
    REQUIRE (project.findClip (2) == nullptr);
    REQUIRE (project.findClip (3) == nullptr);
    REQUIRE (project.findClip (1) != nullptr);
}

PHREE_TEST (slice_with_no_markers_is_a_no_op)
{
    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::SetTempo> (kTempo), project);
    addTrack (project, undo, 1, "Audio");

    model::Clip clip;
    clip.id = 1;
    clip.content = { model::ContentKind::Audio, 7 };
    clip.placement = { 1000, 5000, 300 };
    undo.execute (std::make_unique<model::AddClip> (1, clip), project);

    const auto before = model::serialise (project);
    const auto depth = undo.depth();

    REQUIRE (makeClipSlice (project, 1, {}, nextClipId (project)) == nullptr);
    REQUIRE (makeClipSlice (project, 1, { 1000 }, nextClipId (project)) == nullptr);
    REQUIRE (makeClipSlice (project, 1, { 6000 }, nextClipId (project)) == nullptr);

    REQUIRE (model::serialise (project) == before);
    REQUIRE_EQ (undo.depth(), depth);
    REQUIRE_EQ (project.findTrack (1)->clipOrder.size(), (std::size_t) 1);
}

PHREE_TEST (snapshot_recall_rebuilds_the_engine_and_keeps_render)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;

    // A mix that is not the default: fader, pan, EQ and the master fader.
    model::ChannelStrip strip;
    strip.eq.on = true;
    strip.eq.state = "lowGain=6\n";
    undo.execute (std::make_unique<model::SetTrackStrip> (1, strip), project);
    undo.execute (std::make_unique<model::SetTrackGain> (1, -6.0), project);
    undo.execute (std::make_unique<model::SetTrackPan> (1, 0.5), project);
    undo.execute (std::make_unique<model::SetMasterGain> (-3.0), project);
    undo.execute (std::make_unique<model::CaptureSnapshot> (1, "Mix A"), project);

    const auto render = [&session] (const model::Project& from)
    {
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (from, session.bank));

        std::pair<std::vector<float>, std::vector<float>> out;
        REQUIRE (renderOffline (player, 0, player.lengthSamples(), 512,
                                out.first, out.second));
        return out;
    };

    const auto reference = render (project);

    // Change the mix and confirm a freshly built engine hears the change.
    undo.execute (std::make_unique<model::SetTrackStrip> (1, model::ChannelStrip {}), project);
    undo.execute (std::make_unique<model::SetTrackGain> (1, 3.0), project);
    undo.execute (std::make_unique<model::SetTrackPan> (1, -0.75), project);
    undo.execute (std::make_unique<model::SetMasterGain> (2.0), project);

    const auto changed = render (project);
    REQUIRE (changed.first != reference.first || changed.second != reference.second);

    // Recall is one undo step and restores every captured field.
    const auto depth = undo.depth();
    undo.execute (std::make_unique<model::RecallSnapshot> (1), project);
    REQUIRE_EQ (undo.depth(), depth + 1);
    REQUIRE_EQ (undo.undoName(), std::string ("RecallSnapshot"));
    REQUIRE_EQ (project.findTrack (1)->gainDb, -6.0);
    REQUIRE_EQ (project.findTrack (1)->pan, 0.5);
    REQUIRE (project.findTrack (1)->strip.eq.on);
    REQUIRE_EQ (project.findTrack (1)->strip.eq.state, std::string ("lowGain=6\n"));
    REQUIRE_EQ (project.masterGainDb(), -3.0);

    // Rebuilding the graph on the recalled project renders the reference bit
    // for bit: recall leaves the engine with exactly the captured mix.
    const auto recalled = render (project);
    REQUIRE (recalled.first == reference.first);
    REQUIRE (recalled.second == reference.second);

    // One step in history: undo brings the changed mix back.
    REQUIRE (undo.undo (project));
    REQUIRE_EQ (project.findTrack (1)->gainDb, 3.0);
    REQUIRE_EQ (project.findTrack (1)->pan, -0.75);
    REQUIRE_EQ (project.masterGainDb(), 2.0);
}

PHREE_TEST (audio_pool_keeps_stereo_channels_apart)
{
    const auto dir = juce::File::getCurrentWorkingDirectory();
    const auto stereoFile = dir.getChildFile ("phree-stereo-peaks.wav");
    const auto monoFile = dir.getChildFile ("phree-mono-peaks.wav");
    stereoFile.deleteFile();
    monoFile.deleteFile();

    const auto write = [&] (const juce::File& file, int channels, float left, float right)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        REQUIRE (stream != nullptr);

        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriter::Options{}
                                                       .withSampleRate (kSampleRate)
                                                       .withNumChannels ((unsigned int) channels)
                                                       .withBitsPerSample (24));
        REQUIRE (writer != nullptr);

        juce::AudioBuffer<float> buffer (channels, 4096);
        buffer.clear();

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            buffer.setSample (0, i, left);

            if (channels > 1)
                buffer.setSample (1, i, right);
        }

        REQUIRE (writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()));
    };

    write (stereoFile, 2, 0.8f, 0.2f);
    write (monoFile, 1, 0.5f, 0.5f);

    AudioPool pool;
    juce::String error;

    auto stereo = pool.probe (stereoFile, error);
    REQUIRE (stereo.has_value());
    stereo->id = 1;

    auto mono = pool.probe (monoFile, error);
    REQUIRE (mono.has_value());
    mono->id = 2;

    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::AddAudioFile> (*stereo), project);
    undo.execute (std::make_unique<model::AddAudioFile> (*mono), project);
    REQUIRE_EQ (project.audioFiles().size(), (std::size_t) 2);
    REQUIRE (pool.sync (project, kSampleRate).isEmpty());

    const auto* stereoPeaks = pool.stereoPeaks (1);
    REQUIRE (stereoPeaks != nullptr);
    REQUIRE_EQ (stereoPeaks->left.size(), (std::size_t) 16);
    REQUIRE_EQ (stereoPeaks->right.size(), (std::size_t) 16);
    REQUIRE (std::abs (stereoPeaks->left[0] - 0.8f) < 0.01f);
    REQUIRE (std::abs (stereoPeaks->right[0] - 0.2f) < 0.01f);

    const auto* merged = pool.peaks (1);
    REQUIRE (merged != nullptr);
    REQUIRE (std::abs ((*merged)[0] - 0.8f) < 0.01f);

    const auto* monoPeaks = pool.stereoPeaks (2);
    REQUIRE (monoPeaks != nullptr);
    REQUIRE (monoPeaks->right.empty());
    REQUIRE (std::abs (monoPeaks->left[0] - 0.5f) < 0.01f);

    stereoFile.deleteFile();
    monoFile.deleteFile();
}

int main (int argc, char** argv)
{
    if (argc >= 3 && std::strcmp (argv[1], "--plugin-host") == 0)
        return runFakeHost (argv[2]);

    return runAll();
}

#ifndef PHREE_GOLDEN_PROJECT
    #error "PHREE_GOLDEN_PROJECT must point at tests/projects/golden.phd"
#endif

// AGENTS.md golden render: the project file through the engine that actually
// plays it, hashed bit by bit. A changed hash is a changed sound: explain it,
// then update the number on purpose.
PHREE_TEST (golden_project_renders_to_the_pinned_hash)
{
    std::string error;
    const auto text = juce::File (PHREE_GOLDEN_PROJECT).loadFileAsString().toStdString();
    auto project = model::deserialise (text, error);
    REQUIRE_MSG (project.has_value(), error);

    InstrumentBank instruments (kSampleRate);
    m3::ContentBank bank;
    std::string why;
    REQUIRE_MSG (contentFromProject (*project, instruments, bank, why), why);

    ArrangementPlayer player;
    player.prepare (kSampleRate, 512);
    REQUIRE (player.build (*project, bank));
    player.setPlaying (true);

    const auto length = player.lengthSamples();
    REQUIRE (length > 0);

    std::vector<float> left (512), right (512);
    auto hash = m3::kHashOffset;

    for (std::int64_t done = 0; done < length; done += 512)
    {
        const int block = (int) std::min<std::int64_t> (512, length - done);
        player.process (left.data(), right.data(), block);

        for (int i = 0; i < block; ++i)
        {
            hash = m3::hashSample (hash, left[(std::size_t) i]);
            hash = m3::hashSample (hash, right[(std::size_t) i]);
        }
    }

    const auto text16 = juce::String::toHexString ((juce::int64) hash);
    std::printf ("golden render: %lld samples, hash %s\n", (long long) length, text16.toRawUTF8());
    REQUIRE_EQ (hash, kGoldenHash);
}

// Track freeze (ADR 0125): the file a freeze renders, played in place of the
// track's chain, gives the same mix bit for bit, with PDC on both sides (a
// 300-sample insert on the frozen track, a 77-sample one on another), the
// fader and pan still live, and nothing of the chain built. A volume lane
// stays live too, but lands on the timeline: the live chain applies it
// ahead by the chain's own latency (the automation node sits after the
// inserts and reads the transport), so it is compared against that.
PHREE_TEST (frozen_track_plays_its_render_bit_identically_with_pdc)
{
    auto session = makeDemoProject (kSampleRate);
    auto& project = session.project;
    model::UndoStack undo;
    std::vector<std::string> refused;
    undo.onFrozenEdit = [&refused] (const std::string& name) { refused.push_back (name); };

    const auto frozenId = project.tracks()[0].id;
    const auto otherId = project.tracks()[1].id;

    undo.execute (std::make_unique<model::SetTrackInserts> (frozenId, std::vector<model::Insert> {
        { 101, "test:scale-delay", false, "" } }), project);
    undo.execute (std::make_unique<model::SetTrackInserts> (otherId, std::vector<model::Insert> {
        { 102, "test:scale-delay", false, "" } }), project);
    undo.execute (std::make_unique<model::SetTrackGain> (frozenId, -4.5), project);
    undo.execute (std::make_unique<model::SetTrackPan> (frozenId, 0.35), project);
    undo.execute (std::make_unique<model::SetMasterGain> (-2.0), project);

    int chainBuilds = 0;
    std::vector<model::TrackId> instrumentsAsked;

    const ArrangementPlayer::InsertFactory inserts = [&chainBuilds] (const model::Track&, const model::Insert& insert)
        -> std::unique_ptr<phree::engine::AudioNode>
    {
        if (insert.id == 101)
            ++chainBuilds;

        return std::make_unique<ScaleDelayNode> (insert.id == 101 ? 0.5f : 0.8f, insert.id == 101 ? 300 : 77);
    };

    const ArrangementPlayer::InstrumentFactory instruments = [&instrumentsAsked] (const model::Track& track)
        -> std::unique_ptr<NoteInstrument>
    {
        instrumentsAsked.push_back (track.id);
        return nullptr;   // the bank's sampler plays
    };

    const auto render = [&] (const model::Project& p, const ArrangementPlayer::AudioBank* bank, std::int64_t frames)
    {
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (p, session.bank, instruments, bank, inserts));
        std::vector<float> left, right;
        REQUIRE (renderOffline (player, 0, frames, 512, left, right));
        return std::make_pair (left, right);
    };

    std::int64_t frames = 0;
    {
        ArrangementPlayer probe;
        probe.prepare (kSampleRate, 512);
        REQUIRE (probe.build (project, session.bank, instruments, nullptr, inserts));
        frames = probe.lengthSamples() + (std::int64_t) kSampleRate;
    }

    const auto live = render (project, nullptr, frames);

    // The freeze render: the track alone, unity everywhere after its chain.
    REQUIRE (freezeRefusal (project, frozenId) == FreezeRefusal::none);
    const auto copy = makeFreezeRenderProject (project, frozenId);
    REQUIRE (copy.has_value());
    REQUIRE_EQ (copy->tracks().size(), (std::size_t) 1);
    REQUIRE_EQ (copy->findTrack (frozenId)->gainDb, 0.0);
    REQUIRE_EQ (copy->findTrack (frozenId)->pan, 0.0);
    REQUIRE (copy->findTrack (frozenId)->automationLanes.empty());
    REQUIRE_EQ (copy->masterGainDb(), 0.0);
    REQUIRE (copy->findTrack (frozenId)->inserts == project.findTrack (frozenId)->inserts);

    FreezeRender frozenAudio;
    {
        ArrangementPlayer player;
        player.prepare (kSampleRate, 512);
        REQUIRE (player.build (*copy, session.bank, instruments, nullptr, inserts));
        REQUIRE_EQ (player.latencySamples(), 300);
        REQUIRE (renderFreeze (player, kSampleRate, 512, frozenAudio));
    }

    REQUIRE (! frozenAudio.left.empty());
    REQUIRE_EQ (frozenAudio.left.size(), frozenAudio.right.size());
    REQUIRE (frozenAudio.left.front() != 0.0f || frozenAudio.right.front() != 0.0f);

    auto buffer = std::make_shared<dsp::SampleBuffer>();
    buffer->left = frozenAudio.left;
    buffer->right = frozenAudio.right;
    buffer->sampleRate = kSampleRate;
    ArrangementPlayer::AudioBank bank;
    bank[50] = buffer;

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::AddAudioFile> (model::AudioFile {
        50, "Demo Media/Freeze/keys freeze.wav", (std::int64_t) buffer->left.size(), kSampleRate, 2 }));
    steps.push_back (std::make_unique<model::SetTrackFreeze> (frozenId, model::TrackFreeze { 50, frozenAudio.start }));
    undo.execute (std::make_unique<model::CommandGroup> ("FreezeTrack", std::move (steps)), project);
    REQUIRE (project.findTrack (frozenId)->freeze.has_value());

    chainBuilds = 0;
    instrumentsAsked.clear();
    const auto frozen = render (project, &bank, frames);

    REQUIRE_EQ (chainBuilds, 0);
    REQUIRE (std::find (instrumentsAsked.begin(), instrumentsAsked.end(), frozenId) == instrumentsAsked.end());
    REQUIRE_EQ (frozen.first.size(), live.first.size());

    for (std::size_t i = 0; i < live.first.size(); ++i)
        REQUIRE_MSG (frozen.first[i] == live.first[i] && frozen.second[i] == live.second[i],
                     "sample " << i << ": " << frozen.first[i] << " vs " << live.first[i]);

    // Without its file in the bank the chain plays, as if never frozen.
    REQUIRE (render (project, nullptr, frames) == live);

    // A volume lane on the frozen track. Live, the automation node reads the
    // transport behind 300 samples of inserts, so it acts 300 samples early;
    // the frozen track has no latency before it and acts on time. Shifting
    // the live lane by that latency gives the frozen mix exactly.
    const model::AutomationLane lane { 900, "volume", { { 0, 0.0, model::AutomationInterpolation::Linear },
                                                        { 40000, -18.0, model::AutomationInterpolation::Linear } } };
    undo.execute (std::make_unique<model::AddAutomationLane> (frozenId, lane), project);
    REQUIRE_EQ (project.findTrack (frozenId)->automationLanes.size(), (std::size_t) 1);
    const auto frozenLane = render (project, &bank, frames);

    {
        auto unfrozen = project;
        model::UndoStack scratch;
        auto shifted = lane;

        for (auto& point : shifted.points)
            point.sample += 300;

        scratch.execute (std::make_unique<model::SetTrackFreeze> (frozenId, std::nullopt), unfrozen);
        scratch.execute (std::make_unique<model::SetAutomationLane> (frozenId, shifted), unfrozen);
        REQUIRE_EQ (scratch.depth(), (std::size_t) 2);
        REQUIRE (render (unfrozen, nullptr, frames) == frozenLane);
        REQUIRE (render (unfrozen, nullptr, frames) != live);
    }

    REQUIRE (undo.undo (project));
    REQUIRE (render (project, &bank, frames) == frozen);

    // Fader and volume lane stay live on the frozen track; the chain does not.
    undo.execute (std::make_unique<model::SetTrackGain> (frozenId, -9.0), project);
    REQUIRE (project.findTrack (frozenId)->gainDb == -9.0);
    {
        const auto count = refused.size();
        undo.execute (std::make_unique<model::SetTrackInserts> (frozenId, std::vector<model::Insert> {}), project);
        REQUIRE_EQ (refused.size(), count + 1);
        REQUIRE_EQ (project.findTrack (frozenId)->inserts.size(), (std::size_t) 1);
    }

    // A tempo change would move the notes under the file: refused.
    if (auto tempo = makeTempoChange (project, 100.0))
    {
        const auto count = refused.size();
        undo.execute (std::move (tempo), project);
        REQUIRE_EQ (refused.size(), count + 1);
        REQUIRE_EQ (refused.back(), std::string ("SetTempo"));
    }

    REQUIRE (undo.undo (project));   // the -9 dB fader
    REQUIRE (render (project, &bank, frames) == frozen);

    // Undo unfreezes (the chain is built again), redo freezes again.
    REQUIRE (undo.undo (project));
    REQUIRE (! project.findTrack (frozenId)->freeze.has_value());
    REQUIRE (render (project, &bank, frames) == live);
    REQUIRE (undo.redo (project));
    REQUIRE (render (project, &bank, frames) == frozen);

    // Refusals: buses, an already frozen track.
    REQUIRE (freezeRefusal (project, frozenId) == FreezeRefusal::alreadyFrozen);
    REQUIRE (freezeRefusal (project, model::masterTrackId) == FreezeRefusal::noTrack);
    REQUIRE (! makeFreezeRenderProject (project, frozenId).has_value());
}
