// Timing benchmark for the engine, graph, mixer, arrangement player,
// audio clip playback and warp, and model operations.
//
// NOT registered with ctest. Run manually in Release mode:
//   build-eng\apps\m3\Release\phree_bench_engine.exe

#include "LargeProject.h"
#include "NoteSchedule.h"
#include "AudioClipNode.h"
#include "DrumRack.h"
#include "MultiSample.h"
#include "SampleInstrument.h"
#include "Warp.h"

#include <phree/model/Commands.h>
#include <phree/model/Persistence.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

using namespace phree;
using namespace phree::m3;
using namespace phree::m3::test;

namespace
{
    using Clock = std::chrono::steady_clock;

    constexpr double kSampleRate = 48000.0;
    constexpr int kBlock = 512;
    constexpr double kBudgetNs = 1.0e9 * (double) kBlock / kSampleRate; // ~10,666,667 ns

    constexpr int kRuns = 3;
    constexpr int kWarmupBlocks = 16;
    constexpr double kMeasureSeconds = 0.30;

    double secondsFor (const std::function<void()>& fn, int count)
    {
        const auto start = Clock::now();
        for (int i = 0; i < count; ++i)
            fn();
        return std::chrono::duration<double> (Clock::now() - start).count();
    }

    struct BenchmarkResult
    {
        std::string name;
        double medianNs = 0.0;
        double minNs = 0.0;
        double maxNs = 0.0;
    };

    BenchmarkResult measureBlock (const std::string& name,
                                 const std::function<void()>& blockFn,
                                 const std::function<void()>& resetFn = {})
    {
        std::vector<double> runs;
        runs.reserve (kRuns);

        for (int r = 0; r < kRuns; ++r)
        {
            if (resetFn)
                resetFn();

            for (int w = 0; w < kWarmupBlocks; ++w)
                blockFn();

            const double probe = secondsFor (blockFn, 8) / 8.0;
            const int count = (int) std::clamp (kMeasureSeconds / std::max (probe, 1.0e-9), 32.0, 50000.0);

            const double duration = secondsFor (blockFn, count);
            const double nsPerBlock = (duration / (double) count) * 1.0e9;
            runs.push_back (nsPerBlock);
        }

        std::sort (runs.begin(), runs.end());
        return { name, runs[1], runs[0], runs[2] };
    }

    BenchmarkResult measureOp (const std::string& name,
                               const std::function<void()>& opFn,
                               int iterations = 100)
    {
        std::vector<double> runs;
        runs.reserve (kRuns);

        for (int r = 0; r < kRuns; ++r)
        {
            // Warmup
            for (int w = 0; w < 5; ++w)
                opFn();

            const auto start = Clock::now();
            for (int i = 0; i < iterations; ++i)
                opFn();
            const double duration = std::chrono::duration<double> (Clock::now() - start).count();
            const double nsPerOp = (duration / (double) iterations) * 1.0e9;
            runs.push_back (nsPerOp);
        }

        std::sort (runs.begin(), runs.end());
        return { name, runs[1], runs[0], runs[2] };
    }
} // namespace

int main (int argc, char** argv)
{
    // --play-seconds N: only the 64-track player, for N seconds, nothing
    // printed. For a sampling profiler, so model and setup work stay out of
    // the samples.
    double playSeconds = 0.0;

    for (int i = 1; i < argc; ++i)
        if (std::strcmp (argv[i], "--play-seconds") == 0 && i + 1 < argc)
            playSeconds = std::atof (argv[++i]);

    std::printf ("========================================================================\n");
    std::printf (" PHREEDAW ENGINE & MODEL BENCHMARK (64 Tracks, 48 kHz / 512 samples)\n");
    std::printf (" Budget: %.2f ms (%.0f ns)\n", kBudgetNs / 1.0e6, kBudgetNs);
    std::printf ("========================================================================\n\n");

    const auto ctx = makeLargeProject (kSampleRate);

    // 1. Full Arrangement Player Process Block
    ArrangementPlayer fullPlayer;
    fullPlayer.prepare (ctx.sampleRate, kBlock);
    if (! fullPlayer.build (ctx.project, ctx.bank, {}, &ctx.audio, ctx.inserts, &ctx.warps))
    {
        std::printf ("Error: Failed to build ArrangementPlayer\n");
        return 1;
    }
    fullPlayer.setPlaying (true);

    std::vector<float> leftOut ((std::size_t) kBlock);
    std::vector<float> rightOut ((std::size_t) kBlock);

    if (playSeconds > 0.0)
    {
        const auto end = Clock::now() + std::chrono::duration<double> (playSeconds);

        // Back to the start every 64 blocks, as the timed runs do, so the
        // transport never reaches the end and stops.
        while (Clock::now() < end)
        {
            fullPlayer.setPositionImmediately (0);

            for (int i = 0; i < 64; ++i)
                fullPlayer.process (leftOut.data(), rightOut.data(), kBlock);
        }

        return 0;
    }

    const auto resFull = measureBlock ("1. ArrangementPlayer::process (64 tracks)", [&] {
        fullPlayer.process (leftOut.data(), rightOut.data(), kBlock);
    }, [&] {
        fullPlayer.setPositionImmediately (0);
    });

    std::printf ("%-45s %10.0f ns (%6.2f %% budget)\n",
                 resFull.name.c_str(), resFull.medianNs, (resFull.medianNs / kBudgetNs) * 100.0);

    // 2. Measure Component Breakdown
    // A player with only Sampler MIDI tracks (tracks 1..24, 61..62)
    {
        auto ctxMidi = makeLargeProject (kSampleRate);
        model::UndoStack undo;
        // Remove audio clips
        for (const auto& t : ctxMidi.project.tracks())
        {
            if (t.audioTrack)
            {
                for (const auto cid : t.clipOrder)
                    undo.execute (std::make_unique<model::RemoveClip> (cid), ctxMidi.project);
            }
        }
        ArrangementPlayer midiPlayer;
        midiPlayer.prepare (ctxMidi.sampleRate, kBlock);
        midiPlayer.build (ctxMidi.project, ctxMidi.bank, {}, nullptr, ctxMidi.inserts, nullptr);
        midiPlayer.setPlaying (true);

        const auto resMidi = measureBlock ("   -- Sampler MIDI tracks & graph", [&] {
            midiPlayer.process (leftOut.data(), rightOut.data(), kBlock);
        }, [&] {
            midiPlayer.setPositionImmediately (0);
        });
        std::printf ("%-45s %10.0f ns\n", resMidi.name.c_str(), resMidi.medianNs);
    }

    // A player with only Audio tracks (tracks 25..48, 63..64)
    {
        auto ctxAudio = makeLargeProject (kSampleRate);
        model::UndoStack undo;
        // Remove midi clips
        for (const auto& t : ctxAudio.project.tracks())
        {
            if (! t.audioTrack)
            {
                for (const auto cid : t.clipOrder)
                    undo.execute (std::make_unique<model::RemoveClip> (cid), ctxAudio.project);
            }
        }
        ArrangementPlayer audioPlayer;
        audioPlayer.prepare (ctxAudio.sampleRate, kBlock);
        audioPlayer.build (ctxAudio.project, ctxAudio.bank, {}, &ctxAudio.audio, ctxAudio.inserts, &ctxAudio.warps);
        audioPlayer.setPlaying (true);

        const auto resAudio = measureBlock ("   -- Audio tracks (warp & plain)", [&] {
            audioPlayer.process (leftOut.data(), rightOut.data(), kBlock);
        }, [&] {
            audioPlayer.setPositionImmediately (0);
        });
        std::printf ("%-45s %10.0f ns\n", resAudio.name.c_str(), resAudio.medianNs);
    }

    // 3. Isolated sampler and audio clip nodes: the paths this file exists to
    //    keep honest after an optimisation, with the same 512-sample block and
    //    one thread.
    std::printf ("\nIsolated Sampler & Audio Clip Benchmarks:\n");

    auto benchSample = std::make_shared<dsp::SampleBuffer>();
    benchSample->sampleRate = kSampleRate;
    benchSample->left.resize ((std::size_t) (kSampleRate * 10.0));
    benchSample->right.resize (benchSample->left.size());

    for (std::size_t i = 0; i < benchSample->left.size(); ++i)
    {
        benchSample->left[i] = (float) (0.4 * std::sin (2.0 * 3.141592653589793 * 220.0 * (double) i / kSampleRate));
        benchSample->right[i] = (float) (0.4 * std::sin (2.0 * 3.141592653589793 * 330.0 * (double) i / kSampleRate));
    }

    float* benchChannels[] = { leftOut.data(), rightOut.data() };

    // A. SampleInstrumentNode, 16 voices, loop + filter (the polyphonic case).
    {
        SamplerControls controls;
        SamplerSettings s;
        s.loop = true;
        s.loopStart = 0.1f;
        s.loopEnd = 0.9f;
        s.sustain = 1.0f;
        s.filter = 1;
        s.cutoffHz = 5000.0f;
        s.resonance = 0.2f;
        controls.store (s);

        SampleInstrumentNode node (benchSample, controls);
        const auto reset = [&] {
            node.prepare (kSampleRate, kBlock);
            node.setPosition (0);

            for (int p = 48; p < 64; ++p)
                node.noteOn (0, p, 0.8f);
        };

        reset();
        const auto result = measureBlock ("3. SampleInstrument (16 voices)", [&] {
            node.process (benchChannels, 2, kBlock);
        }, reset);
        std::printf ("%-45s %10.0f ns (%6.2f %% budget)\n", result.name.c_str(),
                     result.medianNs, (result.medianNs / kBudgetNs) * 100.0);
    }

    // A2. SampleInstrumentNode with two voices: the usual polyphony.
    {
        SamplerControls controls;
        SamplerSettings s;
        s.loop = true;
        s.loopStart = 0.1f;
        s.loopEnd = 0.9f;
        s.sustain = 1.0f;
        s.filter = 1;
        s.cutoffHz = 5000.0f;
        s.resonance = 0.2f;
        controls.store (s);

        SampleInstrumentNode node (benchSample, controls);
        const auto reset = [&] {
            node.prepare (kSampleRate, kBlock);
            node.setPosition (0);
            node.noteOn (0, 57, 0.8f);
            node.noteOn (0, 64, 0.7f);
        };

        reset();
        const auto result = measureBlock ("3b. SampleInstrument (2 voices)", [&] {
            node.process (benchChannels, 2, kBlock);
        }, reset);
        std::printf ("%-45s %10.0f ns (%6.2f %% budget)\n", result.name.c_str(),
                     result.medianNs, (result.medianNs / kBudgetNs) * 100.0);
    }

    // B. SampleInstrumentNode with nothing sounding.
    {
        SamplerControls controls;
        SampleInstrumentNode node (benchSample, controls);
        node.prepare (kSampleRate, kBlock);
        node.setPosition (0);

        const auto result = measureBlock ("4. SampleInstrument (idle)", [&] {
            node.process (benchChannels, 2, kBlock);
        });
        std::printf ("%-45s %10.0f ns (%6.2f %% budget)\n", result.name.c_str(),
                     result.medianNs, (result.medianNs / kBudgetNs) * 100.0);
    }

    // C. MultiSampleNode, 16 voices.
    {
        MultiSampleControls controls;
        MultiSampleNode::Samples samples;

        for (auto& sample : samples)
            sample = benchSample;

        ZoneMap zones;

        for (int i = 0; i < multiZoneCount; ++i)
        {
            zones[(std::size_t) i].root = (float) (36 + i * 3);
            zones[(std::size_t) i].releaseMs = 5000.0f;
        }

        controls.store (zones);

        MultiSampleNode node (samples, controls);
        const auto reset = [&] {
            node.prepare (kSampleRate, kBlock);
            node.setPosition (0);

            for (int p = 36; p < 52; ++p)
                node.noteOn (0, p, 0.8f);
        };

        reset();
        const auto result = measureBlock ("5. MultiSample (16 voices)", [&] {
            node.process (benchChannels, 2, kBlock);
        }, reset);
        std::printf ("%-45s %10.0f ns (%6.2f %% budget)\n", result.name.c_str(),
                     result.medianNs, (result.medianNs / kBudgetNs) * 100.0);
    }

    // D. DrumRackNode, 8 voices.
    {
        DrumRackControls controls;
        DrumRackNode::Samples samples;

        for (int i = 0; i < 8; ++i)
            samples[(std::size_t) i] = benchSample;

        DrumKit kit;

        for (int i = 0; i < 8; ++i)
        {
            kit[(std::size_t) i].tune = (float) (i - 4);
            kit[(std::size_t) i].pan = (float) (i - 4) * 0.2f;
        }

        controls.store (kit);

        DrumRackNode node (samples, controls);
        const auto reset = [&] {
            node.prepare (kSampleRate, kBlock);
            node.setPosition (0);

            for (int i = 0; i < 8; ++i)
                node.noteOn (0, 36 + i, 0.9f);
        };

        reset();
        const auto result = measureBlock ("6. DrumRack (8 voices)", [&] {
            node.process (benchChannels, 2, kBlock);
        }, reset);
        std::printf ("%-45s %10.0f ns (%6.2f %% budget)\n", result.name.c_str(),
                     result.medianNs, (result.medianNs / kBudgetNs) * 100.0);
    }

    // E. AudioClipNode: four overlapping warped clips with loop slices.
    {
        auto warped = warpBuffer (*benchSample, 1.25, kSampleRate);
        std::vector<AudioClipNode::Segment> segments;

        for (int i = 0; i < 4; ++i)
        {
            AudioClipNode::Segment seg;
            seg.start = 0;
            seg.length = 40000;
            seg.offset = i * 1000;
            seg.audio = warped;
            seg.gain = 0.8f;
            seg.fadeIn = 64;
            seg.fadeOut = 64;
            seg.loopStart = 2000;
            seg.loopEnd = 30000;
            segments.push_back (seg);
        }

        AudioClipNode node (segments);
        node.prepare (kSampleRate, kBlock);
        node.setActive (true);

        std::int64_t clipPos = 0;
        const auto result = measureBlock ("7. AudioClipNode (4 looped clips)", [&] {
            node.setPosition (clipPos);
            node.process (benchChannels, 2, kBlock);
            clipPos += kBlock;

            if (clipPos >= 30000)
                clipPos = 0;
        }, [&] {
            clipPos = 0;
            node.setPosition (0);
        });
        std::printf ("%-45s %10.0f ns (%6.2f %% budget)\n", result.name.c_str(),
                     result.medianNs, (result.medianNs / kBudgetNs) * 100.0);
    }

    // 4. Message Thread Operations
    std::printf ("\nMessage Thread Model Operations:\n");

    // a) Knob move: parameter update on player vs undoable command on project
    {
        const auto resDirectKnob = measureOp ("2. Knob move (arrangement setTrackGainDb)", [&] {
            fullPlayer.setTrackGainDb (1, -3.5);
            fullPlayer.setTrackGainDb (1, 0.0);
        }, 1000);
        std::printf ("%-45s %10.0f ns\n", resDirectKnob.name.c_str(), resDirectKnob.medianNs);

        auto projectCopy = ctx.project;
        model::UndoStack undo;
        const auto resUndoKnob = measureOp ("3. Knob move (SetTrackGain command in model)", [&] {
            undo.execute (std::make_unique<model::SetTrackGain> (1, -3.5), projectCopy);
            undo.execute (std::make_unique<model::SetTrackGain> (1, 0.0), projectCopy);
        }, 500);
        std::printf ("%-45s %10.0f ns\n", resUndoKnob.name.c_str(), resUndoKnob.medianNs);
    }

    // b) Add track: model command + full graph rebuild
    {
        auto projectCopy = ctx.project;
        model::UndoStack undo;
        model::TrackId nextId = 100;
        const auto resAddTrackCmd = measureOp ("4. Add track (model AddTrack command)", [&] {
            model::Track t;
            t.id = ++nextId;
            t.name = "Added Track";
            t.kind = model::TrackKind::normal;
            undo.execute (std::make_unique<model::AddTrack> (std::move (t)), projectCopy);
            undo.undo (projectCopy);
        }, 200);
        std::printf ("%-45s %10.0f ns\n", resAddTrackCmd.name.c_str(), resAddTrackCmd.medianNs);

        const auto resGraphRebuild = measureOp ("5. Graph rebuild (64-track build)", [&] {
            ArrangementPlayer p;
            p.prepare (ctx.sampleRate, kBlock);
            p.build (ctx.project, ctx.bank, {}, &ctx.audio, ctx.inserts, &ctx.warps);
        }, 30);
        std::printf ("%-45s %10.0f ns (%.2f ms)\n",
                     resGraphRebuild.name.c_str(), resGraphRebuild.medianNs, resGraphRebuild.medianNs / 1.0e6);
    }

    // c) Project Save and Load
    {
        std::string jsonDoc;
        const auto resSave = measureOp ("6. Project Save (serialise to JSON)", [&] {
            jsonDoc = model::serialise (ctx.project);
        }, 50);
        std::printf ("%-45s %10.0f ns (%.2f ms, doc size: %zu bytes)\n",
                     resSave.name.c_str(), resSave.medianNs, resSave.medianNs / 1.0e6, jsonDoc.size());

        std::string err;
        const auto resLoad = measureOp ("7. Project Load (deserialise from JSON)", [&] {
            auto loaded = model::deserialise (jsonDoc, err);
            (void) loaded;
        }, 50);
        std::printf ("%-45s %10.0f ns (%.2f ms)\n",
                     resLoad.name.c_str(), resLoad.medianNs, resLoad.medianNs / 1.0e6);
    }

    // d) Note scheduling alone: instruments that play nothing, so the block's
    // cost is the player looking for what starts and ends inside it.
    {
        std::printf ("\nNote scheduling (16 tracks, instruments silent):\n");

        for (const int notes : { 4, 64, 512, 2048 })
        {
            const auto scene = makeScheduleProject (16, notes);
            const auto factory = [] (const model::Track&) -> std::unique_ptr<NoteInstrument>
            {
                return std::make_unique<ScheduleRecorder>();
            };

            ArrangementPlayer player;
            player.prepare (scene.sampleRate, kBlock);
            player.build (scene.project, scene.bank, factory);

            // A fast block would otherwise run off the end of the arrangement
            // and measure a stopped transport.
            player.setLoopRegion (true, 0, scene.lengthSamples);
            player.setPlaying (true);

            const auto result = measureBlock (std::to_string (notes) + " notes per pattern", [&] {
                player.process (leftOut.data(), rightOut.data(), kBlock);
            }, [&] {
                player.setPositionImmediately (0);
            });

            std::printf ("   %-42s %10.0f ns (%6.2f %% budget)\n", result.name.c_str(), result.medianNs,
                         (result.medianNs / kBudgetNs) * 100.0);
        }
    }

    std::printf ("\n========================================================================\n");
    return 0;
}
