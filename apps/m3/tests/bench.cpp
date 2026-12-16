// Timing benchmark for the audio path. NOT a ctest: timing tests are flaky, so
// this is a tool you run by hand (AGENTS.md §Testing: the automated suite stays
// deterministic).
//
//   cmake --build build-app --config Release --target phree_bench
//   build-app/apps/m3/Release/phree_bench.exe            (all items)
//   build-app/apps/m3/Release/phree_bench.exe --only Sampler
//
// What it measures: the cost of one 512-sample block at 48 kHz, against the
// 10.67 ms real-time budget. Instruments hold their voices for the whole run so
// the number is the steady-state cost, not the note-on spike. Effects run on a
// fresh block of the same stereo noise, refreshed every block, through the
// heaviest factory preset of the type (chosen by measuring every preset first).
// The golden project is rendered end to end.
//
// The harness overhead per block is one std::function call plus a 4 KB memcpy
// for the effect input; both are well under a microsecond and are included in
// the numbers rather than subtracted.

#include "ArrangementPlayer.h"
#include "ContentBank.h"
#include "EffectPresets.h"
#include "PhlyDevices.h"
#include "RenderHash.h"
#include "SampleInstrument.h"
#include "SessionContent.h"
#include "SynthInstrument.h"
#include "SynthPresets.h"

#include <PhlyModule.h>

#include <phree/dsp/GainNode.h>
#include <phree/graph/AudioGraph.h>

#include <phree/model/Persistence.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    using Clock = std::chrono::steady_clock;

    constexpr double kSampleRate = 48000.0;
    constexpr int kBlock = 512;
    constexpr double kBudgetNs = 1.0e9 * (double) kBlock / kSampleRate;   // 10,666,666 ns

    constexpr int kRuns = 3;              // median of three, per the brief
    constexpr int kWarmupBlocks = 8;
    constexpr double kMeasureSeconds = 0.20;
    constexpr int kMinBlocks = 32;
    constexpr int kMaxBlocks = 8000;

    double secondsFor (const std::function<void()>& block, int count)
    {
        const auto start = Clock::now();

        for (int i = 0; i < count; ++i)
            block();

        return std::chrono::duration<double> (Clock::now() - start).count();
    }

    /// One measured item: `block` does one 512-sample block of work. `restart`
    /// (optional) puts the case back at its starting position before each run.
    struct Case
    {
        std::string name;
        std::function<void()> block;
        std::function<void()> restart;
    };

    double medianNsPerBlock (const Case& item)
    {
        std::vector<double> runs;
        runs.reserve (kRuns);

        for (int run = 0; run < kRuns; ++run)
        {
            if (item.restart)
                item.restart();

            for (int i = 0; i < kWarmupBlocks; ++i)
                item.block();

            const double probe = secondsFor (item.block, kWarmupBlocks) / (double) kWarmupBlocks;
            const int blocks = (int) std::clamp (kMeasureSeconds / std::max (probe, 1.0e-9),
                                                (double) kMinBlocks, (double) kMaxBlocks);
            runs.push_back (secondsFor (item.block, blocks) / (double) blocks * 1.0e9);
        }

        std::sort (runs.begin(), runs.end());
        return runs[runs.size() / 2];
    }

    struct Row
    {
        std::string name;
        double ns = 0.0;
    };

    // ---------------------------------------------------------------- fixtures

    std::vector<float> makeNoise (int seed, float amplitude)
    {
        std::vector<float> data ((std::size_t) kBlock, 0.0f);
        std::uint32_t state = (std::uint32_t) seed;

        for (auto& value : data)
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            value = amplitude * ((float) (state >> 8) / (float) (1 << 23) - 0.5f) * 2.0f;
        }

        return data;
    }

    /// Ten seconds of a stereo tone: long enough that 16 sampler voices never
    /// run out of source during a run.
    std::shared_ptr<dsp::SampleBuffer> makeLongSample()
    {
        auto buffer = std::make_shared<dsp::SampleBuffer>();
        buffer->sampleRate = kSampleRate;
        buffer->left.resize ((std::size_t) (kSampleRate * 10.0));
        buffer->right.resize (buffer->left.size());

        for (std::size_t i = 0; i < buffer->left.size(); ++i)
        {
            const auto phase = 2.0 * 3.14159265358979323846 * 220.0 * (double) i / kSampleRate;
            buffer->left[i] = 0.4f * (float) std::sin (phase);
            buffer->right[i] = 0.4f * (float) std::sin (phase * 1.5);
        }

        return buffer;
    }

    std::vector<int> chord (int count)
    {
        // Low and mid notes on different pitches, so every voice carries its own
        // oscillator and envelope state.
        static const int pitches[] = { 36, 41, 43, 48, 50, 53, 55, 57,
                                       60, 62, 64, 65, 67, 69, 72, 76 };

        std::vector<int> notes;

        for (int i = 0; i < count && i < (int) (sizeof (pitches) / sizeof (pitches[0])); ++i)
            notes.push_back (pitches[i]);

        return notes;
    }

    /// Folds the current block into a global sink: the run cannot be optimised
    /// away and the print has a sanity number.
    std::uint64_t g_sink = kHashOffset;

    void fold (const float* left, const float* right)
    {
        g_sink = hashStereo (left, right, kBlock);
    }

    struct StereoScratch
    {
        std::vector<float> left = std::vector<float> ((std::size_t) kBlock, 0.0f);
        std::vector<float> right = std::vector<float> ((std::size_t) kBlock, 0.0f);
    };

    // ------------------------------------------------------------------ cases

    /// PhlySynth on a heavy two-filter patch. The engine is 8 notes; `unison`
    /// is what takes it past 8 oscillator layers.
    Case makeSynthCase (const char* name, int notes, int unison, const char* preset = "Dual Filter Pad")
    {
        const auto& presets = synthPresets();
        int index = 0;

        for (int i = 0; i < (int) presets.size(); ++i)
            if (presets[(std::size_t) i].name == preset)
                index = i;

        auto controls = std::make_shared<SynthControls>();
        controls->store (decodeSynth (synthPresetState (index)));

        if (const int param = synthParamType().indexOf ("unisonCount"); param >= 0)
            controls->set (param, (float) unison);

        auto node = std::make_shared<SynthInstrumentNode> (*controls);
        node->prepare (kSampleRate, kBlock);
        node->setPosition (0);

        auto scratch = std::make_shared<StereoScratch>();

        for (const int pitch : chord (notes))
            node->noteOn (0, pitch, 0.9f);

        Case item;
        item.name = name;
        item.block = [node, scratch, controls]()
        {
            float* channels[2] = { scratch->left.data(), scratch->right.data() };
            node->process (channels, 2, kBlock);
            fold (scratch->left.data(), scratch->right.data());
        };
        return item;
    }

    Case makeSampleCase()
    {
        auto controls = std::make_shared<SamplerControls>();
        SamplerSettings settings;
        settings.sustain = 1.0f;
        settings.attackMs = 1.0f;
        settings.gate = true;
        settings.loop = true;     // the 16 voices must sound for the whole run
        settings.loopStart = 0.0f;
        settings.loopEnd = 1.0f;
        controls->store (settings);

        auto node = std::make_shared<SampleInstrumentNode> (makeLongSample(), *controls);
        node->prepare (kSampleRate, kBlock);
        node->setPosition (0);

        auto scratch = std::make_shared<StereoScratch>();

        for (const int pitch : chord (16))
            node->noteOn (0, pitch, 0.9f);

        Case item;
        item.name = "Sampler 16 voices";
        item.block = [node, scratch, controls]()
        {
            float* channels[2] = { scratch->left.data(), scratch->right.data() };
            node->process (channels, 2, kBlock);
            fold (scratch->left.data(), scratch->right.data());
        };
        return item;
    }

    /// One effect type through its heaviest factory preset, by measurement.
    /// An instrument on a track that has gone quiet: one note played and
    /// released, then 30 s of nothing, so every voice and tail has ended.
    /// What an idle instrument track pays per block.
    Case makeIdleInstrumentCase (const std::string& name, std::shared_ptr<NoteInstrument> node,
                                 std::shared_ptr<void> keepAlive)
    {
        node->prepare (kSampleRate, kBlock);
        node->setPosition (0);
        node->noteOn (0, 60, 0.9f);
        node->noteOff (10 * kBlock, 60);

        auto scratch = std::make_shared<StereoScratch>();
        const auto block = [node, scratch, keepAlive]()
        {
            std::fill (scratch->left.begin(), scratch->left.end(), 0.0f);
            std::fill (scratch->right.begin(), scratch->right.end(), 0.0f);
            float* channels[2] = { scratch->left.data(), scratch->right.data() };
            node->process (channels, 2, kBlock);
            fold (scratch->left.data(), scratch->right.data());
        };

        for (int i = 0; i < (int) (30.0 * kSampleRate / kBlock); ++i)
            block();

        Case item;
        item.name = name;
        item.block = block;
        return item;
    }

    std::vector<Case> makeIdleInstrumentCases()
    {
        std::vector<Case> cases;

        const auto synth = [&] (const char* preset)
        {
            int index = 0;
            for (int i = 0; i < (int) synthPresets().size(); ++i)
                if (synthPresets()[(std::size_t) i].name == preset)
                    index = i;

            auto controls = std::make_shared<SynthControls>();
            controls->store (decodeSynth (synthPresetState (index)));
            cases.push_back (makeIdleInstrumentCase (std::string ("Idle PhlySynth (") + preset + ")",
                                                     std::make_shared<SynthInstrumentNode> (*controls), controls));
        };

        synth ("Init");
        synth ("Dual Filter Pad");

        {
            auto controls = std::make_shared<SamplerControls>();
            controls->store (SamplerSettings {});
            cases.push_back (makeIdleInstrumentCase ("Idle Sampler",
                                                     std::make_shared<SampleInstrumentNode> (makeLongSample(), *controls),
                                                     controls));
        }

        return cases;
    }

    /// A track's source for the mixer case: noise for `soundingBlocks`
    /// blocks (forever if negative), silence after.
    class NoiseSource final : public engine::AudioNode
    {
    public:
        NoiseSource (int seed, int soundingBlocks)
            : left_ (makeNoise (seed, 0.3f)), right_ (makeNoise (seed + 7, 0.3f)), blocks_ (soundingBlocks) {}

        void prepare (double, int) override {}
        void reset() noexcept override {}
        const char* name() const noexcept override { return "NoiseSource"; }

        void process (float* const* channels, int, int numSamples) noexcept override
        {
            if (blocks_ == 0)
                return;   // the graph cleared the buffer: silence

            if (blocks_ > 0)
                --blocks_;

            std::memcpy (channels[0], left_.data(), (std::size_t) numSamples * sizeof (float));
            std::memcpy (channels[1], right_.data(), (std::size_t) numSamples * sizeof (float));
        }

    private:
        std::vector<float> left_, right_;
        int blocks_;
    };

    /// `tracks` tracks, each through a typical chain of stock effects at
    /// their defaults into the master. `sounding` of them play all the time;
    /// the rest play for a second and then fall silent, and the case is timed
    /// after 40 s, once their tails are over. What a session with many
    /// tracks, most of them quiet at any moment, costs per block.
    Case makeMixerCase (const std::string& name, int tracks, int sounding,
                        std::vector<const char*> chain = { "eq3", "comp", "chorus", "delay", "reverb" })
    {

        struct Mixer
        {
            PhlyRack rack;
            graph::AudioGraph graph;
            std::vector<float> left = std::vector<float> ((std::size_t) kBlock);
            std::vector<float> right = std::vector<float> ((std::size_t) kBlock);
        };

        auto mixer = std::make_shared<Mixer>();
        auto& graph = mixer->graph;

        auto master = std::make_unique<dsp::GainNode>();
        master->setGain (1.0f);
        master->setPan (0.0f);
        const auto masterId = graph.addNode (std::move (master));
        graph.setMasterNode (masterId);

        model::InsertId insertId = 1;
        const int oneSecond = (int) (kSampleRate / kBlock);

        for (int t = 0; t < tracks; ++t)
        {
            auto previous = graph.addNode (std::make_unique<NoiseSource> (0x100 + t, t < sounding ? -1 : oneSecond));

            for (const auto* type : chain)
            {
                auto* module = mixer->rack.moduleFor ({ insertId++, phlyKey (type), false, "" });
                const auto id = graph.addNode (std::make_unique<PhlyModuleNode> (*module));
                graph.connect (previous, id);
                previous = id;
            }

            graph.connect (previous, masterId);
        }

        graph.prepare (kSampleRate, kBlock);
        graph.reset();

        const auto block = [mixer]()
        {
            mixer->graph.process (mixer->left.data(), mixer->right.data(), kBlock);
            fold (mixer->left.data(), mixer->right.data());
        };

        for (int i = 0; i < 40 * oneSecond; ++i)
            block();

        Case item;
        item.name = name;
        item.block = block;
        return item;
    }

    /// A stock effect at its defaults on a track that has gone quiet: the
    /// input is silence and has been for 30 s, so any tail has died. What one
    /// such effect costs every block is what an idle track pays for it.
    Case makeIdleEffectCase (const std::string& typeId)
    {
        auto left = std::make_shared<std::vector<float>> ((std::size_t) kBlock, 0.0f);
        auto right = std::make_shared<std::vector<float>> ((std::size_t) kBlock, 0.0f);
        auto rack = std::make_shared<PhlyRack>();
        auto* module = rack->moduleFor ({ (model::InsertId) 1, phlyKey (typeId), false, "" });

        Case item;
        item.name = "Idle " + typeId + " (silence in)";

        if (module == nullptr)
        {
            item.block = []() {};
            return item;
        }

        auto node = std::make_shared<PhlyModuleNode> (*module);
        node->prepare (kSampleRate, kBlock);
        node->reset();

        const auto block = [node, left, right, rack]()
        {
            std::fill (left->begin(), left->end(), 0.0f);
            std::fill (right->begin(), right->end(), 0.0f);
            float* channels[2] = { left->data(), right->data() };
            node->process (channels, 2, kBlock);
            fold (left->data(), right->data());
        };

        for (int i = 0; i < (int) (30.0 * kSampleRate / kBlock); ++i)
            block();

        item.block = block;
        return item;
    }

    Case makeEffectCase (const std::string& typeId)
    {
        const auto& presets = effectPresets (typeId);

        auto noiseL = std::make_shared<std::vector<float>> (makeNoise (0x1234, 0.5f));
        auto noiseR = std::make_shared<std::vector<float>> (makeNoise (0x5678, 0.5f));
        auto left = std::make_shared<std::vector<float>> (*noiseL);
        auto right = std::make_shared<std::vector<float>> (*noiseR);

        auto rack = std::make_shared<PhlyRack>();
        auto* module = rack->moduleFor ({ (model::InsertId) 1, phlyKey (typeId), false, "" });

        if (module == nullptr)
        {
            Case item;
            item.name = "Effect " + typeId + " (no module)";
            item.block = []() {};
            return item;
        }

        auto node = std::make_shared<PhlyModuleNode> (*module);

        const auto runWith = [&] (const std::string& state, int blocks)
        {
            applyPhlyState (*module, state);
            module->reset();
            node->prepare (kSampleRate, kBlock);

            const auto block = [&]()
            {
                std::memcpy (left->data(), noiseL->data(), (std::size_t) kBlock * sizeof (float));
                std::memcpy (right->data(), noiseR->data(), (std::size_t) kBlock * sizeof (float));
                float* channels[2] = { left->data(), right->data() };
                node->process (channels, 2, kBlock);
            };

            for (int i = 0; i < 4; ++i)
                block();

            return secondsFor (block, blocks) / (double) blocks * 1.0e9;
        };

        // Presets of one type often sit within a few percent of each other, so
        // one short probe picks a different "heaviest" from run to run. Run
        // three interleaved passes over the whole type and take the per-preset
        // median: the passes share the same clock state, so drift affects every
        // preset equally instead of the ones measured last.
        constexpr int kProbes = 3;
        std::vector<double> probes (presets.size() * kProbes, 0.0);

        for (int round = 0; round < kProbes; ++round)
            for (std::size_t i = 0; i < presets.size(); ++i)
                probes[i * kProbes + (std::size_t) round] = runWith (presets[i].state, 16);

        std::string bestState;
        std::string bestName = "defaults";
        double bestNs = -1.0;

        for (std::size_t i = 0; i < presets.size(); ++i)
        {
            auto* runs = probes.data() + i * kProbes;
            std::sort (runs, runs + kProbes);
            const double ns = runs[kProbes / 2];

            if (ns > bestNs)
            {
                bestNs = ns;
                bestState = presets[i].state;
                bestName = presets[i].name.toStdString();
            }
        }

        applyPhlyState (*module, bestState);
        module->reset();
        node->prepare (kSampleRate, kBlock);

        Case item;
        item.name = "Effect " + typeId + " (" + bestName + ")";
        item.block = [node, left, right, noiseL, noiseR, rack]()
        {
            std::memcpy (left->data(), noiseL->data(), (std::size_t) kBlock * sizeof (float));
            std::memcpy (right->data(), noiseR->data(), (std::size_t) kBlock * sizeof (float));
            float* channels[2] = { left->data(), right->data() };
            node->process (channels, 2, kBlock);
            fold (left->data(), right->data());
        };
        return item;
    }

    Case makeGoldenCase()
    {
        std::string error;
        const auto text = juce::File (PHREE_GOLDEN_PROJECT).loadFileAsString().toStdString();
        auto project = model::deserialise (text, error);

        if (! project.has_value())
        {
            std::printf ("golden project: %s\n", error.c_str());
            Case item;
            item.name = "Golden project render (failed to load)";
            item.block = []() {};
            return item;
        }

        InstrumentBank instruments (kSampleRate);
        m3::ContentBank bank;
        std::string why;

        if (! contentFromProject (*project, instruments, bank, why))
        {
            std::printf ("golden project: %s\n", why.c_str());
            Case item;
            item.name = "Golden project render (failed to build content)";
            item.block = []() {};
            return item;
        }

        auto player = std::make_shared<ArrangementPlayer>();
        player->prepare (kSampleRate, kBlock);

        if (! player->build (*project, bank))
        {
            Case item;
            item.name = "Golden project render (failed to build graph)";
            item.block = []() {};
            return item;
        }

        player->setPlaying (true);
        auto scratch = std::make_shared<StereoScratch>();

        // Loop the whole arrangement so every timed block is real work: without
        // it the run would spend most of its time rendering the silence after
        // the last clip.
        const auto length = player->lengthSamples();
        player->setLoopRegion (length > 0, 0, length);

        Case item;
        item.name = "Golden project render (whole song)";
        item.restart = [player]()
        {
            player->setPositionImmediately (0);
            player->setPlaying (true);
        };
        item.block = [player, scratch]()
        {
            player->process (scratch->left.data(), scratch->right.data(), kBlock);
            fold (scratch->left.data(), scratch->right.data());
        };
        return item;
    }

    // -------------------------------------------------------- UI start-up cost

    void printStartupCost()
    {
        struct Build
        {
            std::string name;
            double ms = 0.0;
        };

        std::vector<Build> builds;

        {
            const auto start = Clock::now();
            const auto count = synthPresets().size();
            builds.push_back ({ "synthPresets() bank",
                                std::chrono::duration<double> (Clock::now() - start).count() * 1.0e3 });
            std::printf ("  synthPresets(): %zu presets\n", count);
        }
        {
            const auto start = Clock::now();
            const auto count = effectPresets ("chorus").size();   // builds every bank
            builds.push_back ({ "effectPresets() bank (all types)",
                                std::chrono::duration<double> (Clock::now() - start).count() * 1.0e3 });
            std::printf ("  first effect bank: %zu presets\n", count);
        }
        {
            const auto start = Clock::now();
            std::size_t rows = 0;

            for (const auto& type : phlyDeviceTypes())
                rows += effectPresets (type.typeId.toStdString()).size();

            builds.push_back ({ "effectPresets() lookups, all types",
                                std::chrono::duration<double> (Clock::now() - start).count() * 1.0e3 });
            std::printf ("  effect preset rows: %zu\n", rows);
        }

        std::printf ("\nUI/start-up (first call, one run):\n");

        for (const auto& build : builds)
            std::printf ("  %-36s %8.2f ms\n", build.name.c_str(), build.ms);
    }

    const char* const kEffectTypes[] = {
        "chorus", "comp", "crush", "deesser", "delay", "drive", "eq3", "eq8",
        "filter", "flanger", "gate", "limiter", "multiband", "phaser", "pitch",
        "reverb", "tape", "transient", "width", "convolve"
    };

    // ------------------------------------------------------- preset hashes

    /// One render of `state` through `Node`, hashed bit for bit. `moves`
    /// changes parameters between blocks, so state a cache skips while a
    /// control is idle shows up once the control moves again.
    template <typename Node, typename Controls, typename Decode, typename Moves>
    std::uint64_t presetHash (const std::string& state, Decode decode, Moves moves, bool transport)
    {
        constexpr int blocks = 40;

        Controls controls;
        controls.store (decode (state));
        Node node (controls);
        node.prepare (kSampleRate, kBlock);
        node.setPosition (0);

        std::vector<float> left ((std::size_t) kBlock), right ((std::size_t) kBlock);
        float* channels[2] = { left.data(), right.data() };
        std::uint64_t hash = kHashOffset;

        for (int block = 0; block < blocks; ++block)
        {
            const auto at = (std::int64_t) block * kBlock;

            if (block == 0) node.noteOn (at + 17, 48, 0.85f);
            if (block == 3) node.noteOn (at + 300, 60, 0.6f);
            if (block == 5) node.noteOn (at, 67, 1.0f);
            if (block == 24) { node.noteOff (at + 5, 48); node.noteOff (at + 5, 60); node.noteOff (at + 5, 67); }

            moves (controls, block);

            if (transport)
                node.setTransport (kSampleRate * 60.0 / 128.0, true);

            node.process (channels, 2, kBlock);
            hash = hashBuffer (hashBuffer (hash, left.data(), kBlock), right.data(), kBlock);
        }

        return hash;
    }

    /// `--preset-hashes`: every PhlySynth factory preset, once as it is and
    /// once with its filter, drive, levels, LFO and mod matrix moving while
    /// notes sound. Diff the output of two builds; an optimization that keeps
    /// the sound prints the same lines. ("Random Walk Arp" differs on every
    /// run: its arp mode is random.)
    int printPresetHashes()
    {
        const auto& synthType = synthParamType();
        const auto param = [&synthType] (const char* id) { return synthType.indexOf (id); };

        const auto synthMoves = [&] (SynthControls& c, int block)
        {
            switch (block)
            {
                case 6:  c.set (param ("filterMode"), 1.5f); c.set (param ("filterBOn"), 1.0f); break;
                case 9:  c.set (param ("filterRouting"), 0.0f); c.set (param ("filterDrive"), 60.0f); break;
                case 12: c.set (param ("osc2Level"), 0.0f); c.set (param ("subLevel"), 50.0f);
                         c.set (param ("noiseLevel"), 10.0f); c.set (param ("filterBMode"), 3.0f); break;
                case 15: c.set (param ("osc2Level"), 80.0f); c.set (param ("filterBOn"), 0.0f);
                         c.set (param ("lfoToPitch"), 0.3f); c.set (param ("lfoToCutoff"), 1.0f); break;
                case 18: c.set (param ("filterMode"), 3.0f); c.set (param ("filterDrive"), 0.0f);
                         c.set (param ("mod1Source"), 2.0f); c.set (param ("mod1Destination"), 10.0f);
                         c.set (param ("mod1Amount"), 40.0f); c.set (param ("filterBOn"), 1.0f); break;
                case 21: c.set (param ("resonance"), 90.0f); c.set (param ("cutoff"), 400.0f);
                         c.set (param ("unisonCount"), 2.0f); break;
                default: break;
            }
        };

        const auto none = [] (auto&, int) {};
        const auto& synth = synthPresets();

        for (int i = 0; i < (int) synth.size(); ++i)
        {
            const auto state = synthPresetState (i);
            std::printf ("synth %-28s %016llx %016llx\n", synth[(std::size_t) i].name.toRawUTF8(),
                         (unsigned long long) presetHash<SynthInstrumentNode, SynthControls> (state, decodeSynth, none, false),
                         (unsigned long long) presetHash<SynthInstrumentNode, SynthControls> (state, decodeSynth, synthMoves, true));
        }

        return 0;
    }
} // namespace

int main (int argc, char** argv)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);   // a crash must not eat the log

    std::string only;

    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp (argv[i], "--only") == 0 && i + 1 < argc)
            only = argv[++i];
        else if (std::strcmp (argv[i], "--preset-hashes") == 0)
            return printPresetHashes();
    }

    const auto selected = [&only] (const std::string& name)
    {
        return only.empty() || name.find (only) != std::string::npos;
    };

    std::printf ("phree_bench: %d-sample blocks at %.0f Hz, budget %.3f ms/block\n\n",
                 kBlock, kSampleRate, kBudgetNs / 1.0e6);

    if (only.empty())
        printStartupCost();

    std::vector<Case> cases;

    // "--only PhlySynth" runs them all, "--only (Init)" one row (for a profiler).
    const auto synthCase = [&] (const char* name, int unison, const char* preset)
    {
        if (selected ("PhlySynth") || selected (name))
            cases.push_back (makeSynthCase (name, 8, unison, preset));
    };

    synthCase ("PhlySynth 8 notes x 1 layer (Dual Filter Pad)", 0, "Dual Filter Pad");
    synthCase ("PhlySynth 8 notes x 2 layers (Dual Filter Pad)", 1, "Dual Filter Pad");
    synthCase ("PhlySynth 8 notes x 3 layers (Dual Filter Pad)", 2, "Dual Filter Pad");
    synthCase ("PhlySynth 8 notes x 4 layers (Dual Filter Pad)", 3, "Dual Filter Pad");
    synthCase ("PhlySynth 8 notes x 1 layer (Init)", 0, "Init");

    if (selected ("Sampler"))
        cases.push_back (makeSampleCase());

    for (const auto* type : kEffectTypes)
    {
        const std::string name = std::string ("Effect ") + type;

        if (selected (name))
            cases.push_back (makeEffectCase (type));

        if (const std::string idle = std::string ("Idle ") + type; selected (idle))
            cases.push_back (makeIdleEffectCase (type));
    }

    if (selected ("Golden project"))
        cases.push_back (makeGoldenCase());

    if (selected ("Idle instrument") || selected ("Idle PhlySynth"))
        for (auto& item : makeIdleInstrumentCases())
            if (selected (item.name))
                cases.push_back (std::move (item));

    if (selected ("Mixer"))
    {
        cases.push_back (makeMixerCase ("Mixer 64 tracks x 5 effects, 4 playing", 64, 4));
        cases.push_back (makeMixerCase ("Mixer 128 tracks x 5 effects, 4 playing", 128, 4));
    }

    // What an idle node still costs: the graph's clear and sum per node, the
    // node's silence check and its parameter-version compare (ADR 0119).
    if (selected ("Overhead"))
    {
        cases.push_back (makeMixerCase ("Overhead 512 silent sources", 512, 0, {}));
        cases.push_back (makeMixerCase ("Overhead 512 x eq3 resting", 512, 0, { "eq3" }));
        cases.push_back (makeMixerCase ("Overhead 512 x eq3 x4 resting", 512, 0, { "eq3", "eq3", "eq3", "eq3" }));
        cases.push_back (makeMixerCase ("Overhead 512 x eq8 x4 resting", 512, 0, { "eq8", "eq8", "eq8", "eq8" }));
    }

    std::vector<Row> rows;

    for (const auto& item : cases)
        rows.push_back ({ item.name, medianNsPerBlock (item) });

    std::sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.ns > b.ns; });

    std::printf ("\n%-44s %12s %8s\n", "item", "ns/block", "budget");
    std::printf ("%-44s %12s %8s\n", "--------------------------------------------",
                 "------------", "--------");

    double total = 0.0;

    for (const auto& row : rows)
    {
        std::printf ("%-44s %12.0f %7.2f%%\n", row.name.c_str(), row.ns, 100.0 * row.ns / kBudgetNs);
        total += row.ns;
    }

    std::printf ("%-44s %12.0f %7.2f%%\n", "SUM", total, 100.0 * total / kBudgetNs);
    std::printf ("\nchecksum %016llx\n", (unsigned long long) g_sink);
    return 0;
}
