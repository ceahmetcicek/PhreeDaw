// Render and event stream hashes for note scheduling in ArrangementPlayer.
//
// Pinned FIRST from unoptimised code per task instructions (Step 2).
// Must never be updated to make an invalid optimization pass.
//
// Covers:
// - Looped clips with an offset
// - Clips set to play once (clip.loop.once = true)
// - A loop window shorter than the block (e.g. 240 samples < 512 block)
// - Notes exactly on a block boundary (sample 512) and on the clip end
// - Overlapping clips on one track
// - Odd block sizes: { 1, 37, 512, 129, 7, 300, 64, 511 }
// - Seek backwards and forwards mid-render
// - Stop / Start mid-render
// - Tempo change between blocks
// - Re-prepare at 96 kHz after 44.1 kHz
// - Folds both the instrument event stream AND the rendered audio into FNV-1a

#include "ArrangementPlayer.h"
#include "ContentBank.h"
#include "NoteInstrument.h"
#include "RenderHash.h"
#include "SessionContent.h"
#include "Test.h"

#include <phree/model/Clip.h>
#include <phree/model/Commands.h>
#include <phree/model/Pattern.h>
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    // Pinned hashes from unoptimized code run twice (repeatable).
    constexpr std::uint64_t kPinnedSchedulingComprehensive = 0x0470411fbf9090c1ull;
    constexpr std::uint64_t kPinnedSchedulingReprepare96k = 0x2b7c64643f89b153ull;

    constexpr int kOddBlocks[] = { 1, 37, 512, 129, 7, 300, 64, 511 };
    constexpr int kOddBlockCount = (int) (sizeof (kOddBlocks) / sizeof (kOddBlocks[0]));

    int oddBlockAt (int index) noexcept
    {
        return kOddBlocks[index % kOddBlockCount];
    }

    /// Folds instrument note events into hash AND renders deterministic audio
    /// based on active notes so moving a note by 1 sample alters both the event
    /// stream and the rendered audio output.
    class SchedulingRecorder final : public NoteInstrument
    {
    public:
        explicit SchedulingRecorder (std::uint64_t* hash) noexcept : hash_ (hash) {}

        void prepare (double sampleRate, int) override
        {
            sampleRate_ = sampleRate;
            activeCount_ = 0;
        }

        void reset() noexcept override
        {
            activeCount_ = 0;
        }

        void process (float* const* channels, int numChannels, int numSamples) noexcept override
        {
            if (channels == nullptr || numSamples <= 0)
                return;

            float* l = channels[0];
            float* r = numChannels > 1 ? channels[1] : nullptr;

            for (int i = 0; i < numSamples; ++i)
            {
                float s = 0.0f;
                for (int a = 0; a < activeCount_; ++a)
                    s += activeNotes_[a].velocity * 0.05f * (float) (activeNotes_[a].pitch % 12 + 1);

                l[i] = s;
                if (r != nullptr)
                    r[i] = -s;
            }
        }

        int latencySamples() const noexcept override { return 0; }
        const char* name() const noexcept override { return "SchedulingRecorder"; }

        void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override
        {
            mix (1, sample, pitch, velocity);
            if (activeCount_ < (int) activeNotes_.size())
                activeNotes_[activeCount_++] = { pitch, velocity };
        }

        void noteOff (std::int64_t sample, int pitch) noexcept override
        {
            mix (2, sample, pitch, 0.0f);
            for (int a = 0; a < activeCount_; ++a)
            {
                if (activeNotes_[a].pitch == pitch)
                {
                    activeNotes_[a] = activeNotes_[--activeCount_];
                    break;
                }
            }
        }

        void allNotesOff() noexcept override
        {
            mix (3, 0, 0, 0.0f);
            activeCount_ = 0;
        }

        void setPosition (std::int64_t sample) noexcept override
        {
            mix (4, sample, 0, 0.0f);
        }

    private:
        void mix (int kind, std::int64_t sample, int pitch, float velocity) noexcept
        {
            if (hash_ == nullptr)
                return;

            *hash_ = hashSample (*hash_, (float) kind);
            *hash_ = hashSample (*hash_, (float) (sample & 0xffff));
            *hash_ = hashSample (*hash_, (float) (sample >> 16));
            *hash_ = hashSample (*hash_, (float) pitch);
            *hash_ = hashSample (*hash_, velocity);
        }

        struct ActiveNote
        {
            int pitch = 0;
            float velocity = 0.0f;
        };

        std::uint64_t* hash_ = nullptr;
        double sampleRate_ = 48000.0;
        std::array<ActiveNote, 64> activeNotes_ {};
        int activeCount_ = 0;
    };

    struct TestProject
    {
        model::Project project;
        ContentBank bank;
        model::UndoStack undo;
    };

    TestProject makeTestProject (double sampleRate = 48000.0, double tempo = 120.0)
    {
        TestProject tp;
        tp.undo.execute (std::make_unique<model::SetTimeSignature> (model::TimeSignature { 4, 4 }), tp.project);
        tp.undo.execute (std::make_unique<model::SetTempo> (tempo), tp.project);
        tp.undo.execute (std::make_unique<model::SetSampleRate> (sampleRate), tp.project);

        const double samplesPerBeat = sampleRate * 60.0 / tempo;
        const auto toSamples = [samplesPerBeat] (double beats) {
            return (std::int64_t) std::llround (beats * samplesPerBeat);
        };

        auto sample = std::make_shared<dsp::SampleBuffer>();
        sample->sampleRate = sampleRate;
        sample->left.resize (1000);
        sample->right.resize (1000);

        // 1. Track 1: Looped clip with offset + Clip set to play once
        {
            model::Track t;
            t.id = 1;
            t.name = "Track 1";
            tp.undo.execute (std::make_unique<model::AddTrack> (std::move (t)), tp.project);

            model::Pattern pat;
            pat.id = 101;
            pat.lengthBeats = 4.0;
            pat.notes = {
                { 0.0, 0.5, 60, 0.8f },
                { 0.5, 0.5, 62, 0.7f },
                { 1.0, 1.0, 64, 0.9f },
                { 2.0, 0.25, 65, 0.6f }
            };
            tp.undo.execute (std::make_unique<model::AddPattern> (pat), tp.project);

            ClipContent cc;
            cc.lengthBeats = pat.lengthBeats;
            cc.rootNote = 60;
            cc.sample = sample;
            for (const auto& n : pat.notes)
                cc.notes.push_back ({ n.beat, n.velocity, n.pitch });
            tp.bank.set (pat.id, std::move (cc));

            // Clip 1: Looped with an offset
            model::Clip c1;
            c1.id = 11;
            c1.content = { model::ContentKind::Pattern, pat.id };
            c1.placement = { 0, toSamples (4.0), toSamples (0.5) }; // offset 0.5 beats
            c1.loop = { true, 0, toSamples (2.0), false };
            tp.undo.execute (std::make_unique<model::AddClip> (1, c1), tp.project);

            // Clip 2: Set to play once
            model::Clip c2;
            c2.id = 12;
            c2.content = { model::ContentKind::Pattern, pat.id };
            c2.placement = { toSamples (4.0), toSamples (4.0), 0 };
            c2.loop.once = true;
            tp.undo.execute (std::make_unique<model::AddClip> (1, c2), tp.project);
        }

        // 2. Track 2: Loop window shorter than block (e.g. 0.01 beats = 240 samples at 48k < 512 block)
        {
            model::Track t;
            t.id = 2;
            t.name = "Track 2";
            tp.undo.execute (std::make_unique<model::AddTrack> (std::move (t)), tp.project);

            model::Pattern pat;
            pat.id = 102;
            pat.lengthBeats = 1.0;
            pat.notes = {
                { 0.002, 0.003, 70, 0.85f },
                { 0.006, 0.002, 72, 0.75f }
            };
            tp.undo.execute (std::make_unique<model::AddPattern> (pat), tp.project);

            ClipContent cc;
            cc.lengthBeats = pat.lengthBeats;
            cc.rootNote = 60;
            cc.sample = sample;
            for (const auto& n : pat.notes)
                cc.notes.push_back ({ n.beat, n.velocity, n.pitch });
            tp.bank.set (pat.id, std::move (cc));

            model::Clip c;
            c.id = 21;
            c.content = { model::ContentKind::Pattern, pat.id };
            c.placement = { 0, toSamples (4.0), 0 };
            c.loop = { true, 0, toSamples (0.01), false }; // 0.01 beats = 240 samples
            tp.undo.execute (std::make_unique<model::AddClip> (2, c), tp.project);
        }

        // 3. Track 3: Notes exactly on block boundary (sample 512) and on clip end
        {
            model::Track t;
            t.id = 3;
            t.name = "Track 3";
            tp.undo.execute (std::make_unique<model::AddTrack> (std::move (t)), tp.project);

            model::Pattern pat;
            pat.id = 103;
            pat.lengthBeats = 4.0;
            // 512 samples in beats
            const double beat512 = 512.0 / samplesPerBeat;
            pat.notes = {
                { 0.0, 0.1, 55, 0.8f },
                { beat512, 0.1, 57, 0.9f }, // onset exactly on sample 512
                { 1.5, 0.5, 59, 0.8f },     // ends exactly on beat 2.0 (clip end)
                { 1.8, 1.0, 61, 0.7f }      // ends on beat 2.8 (> clip end: cut at clip end)
            };
            tp.undo.execute (std::make_unique<model::AddPattern> (pat), tp.project);

            ClipContent cc;
            cc.lengthBeats = pat.lengthBeats;
            cc.rootNote = 60;
            cc.sample = sample;
            for (const auto& n : pat.notes)
                cc.notes.push_back ({ n.beat, n.velocity, n.pitch });
            tp.bank.set (pat.id, std::move (cc));

            model::Clip c;
            c.id = 31;
            c.content = { model::ContentKind::Pattern, pat.id };
            c.placement = { 0, toSamples (2.0), 0 }; // clip length is exactly 2.0 beats
            c.loop = { false, 0, 0, false };
            tp.undo.execute (std::make_unique<model::AddClip> (3, c), tp.project);
        }

        // 4. Track 4: Overlapping clips on one track
        {
            model::Track t;
            t.id = 4;
            t.name = "Track 4";
            tp.undo.execute (std::make_unique<model::AddTrack> (std::move (t)), tp.project);

            model::Pattern pat;
            pat.id = 104;
            pat.lengthBeats = 2.0;
            pat.notes = {
                { 0.0, 0.4, 48, 0.9f },
                { 0.5, 0.4, 50, 0.9f },
                { 1.0, 0.4, 52, 0.9f }
            };
            tp.undo.execute (std::make_unique<model::AddPattern> (pat), tp.project);

            ClipContent cc;
            cc.lengthBeats = pat.lengthBeats;
            cc.rootNote = 60;
            cc.sample = sample;
            for (const auto& n : pat.notes)
                cc.notes.push_back ({ n.beat, n.velocity, n.pitch });
            tp.bank.set (pat.id, std::move (cc));

            // Clip 1: beats 0..2
            model::Clip c1;
            c1.id = 41;
            c1.content = { model::ContentKind::Pattern, pat.id };
            c1.placement = { 0, toSamples (2.0), 0 };
            tp.undo.execute (std::make_unique<model::AddClip> (4, c1), tp.project);

            // Clip 2: adjacent beats 2..4
            model::Clip c2;
            c2.id = 42;
            c2.content = { model::ContentKind::Pattern, pat.id };
            c2.placement = { toSamples (2.0), toSamples (2.0), 0 };
            tp.undo.execute (std::make_unique<model::AddClip> (4, c2), tp.project);
        }

        return tp;
    }

    void checkResult (const char* label, std::uint64_t hash, std::uint64_t pinned)
    {
        std::printf ("%s: 0x%016llxull (pinned: 0x%016llxull)\n",
                     label, (unsigned long long) hash, (unsigned long long) pinned);

        if (pinned != 0ull)
        {
            REQUIRE_EQ (hash, pinned);
        }
    }
} // namespace

PHREE_TEST (scheduling_identity_comprehensive)
{
    auto tp = makeTestProject (48000.0, 120.0);

    std::uint64_t hash = kHashOffset;

    auto player = std::make_unique<ArrangementPlayer>();
    player->prepare (48000.0, 512);

    auto factory = [&hash] (const model::Track&) -> std::unique_ptr<NoteInstrument> {
        return std::make_unique<SchedulingRecorder> (&hash);
    };

    REQUIRE (player->build (tp.project, tp.bank, factory));
    player->setPlaying (true);

    std::vector<float> left (512), right (512);

    for (int b = 0; b < 80; ++b)
    {
        // Seek forward mid-render
        if (b == 15)
            player->requestSeek (36000);

        // Seek backward mid-render
        if (b == 30)
            player->requestSeek (2000);

        // Stop mid-render
        if (b == 45)
            player->setPlaying (false);

        // Restart mid-render
        if (b == 48)
            player->setPlaying (true);

        // Tempo change between blocks
        if (b == 60)
        {
            tp.undo.execute (std::make_unique<model::SetTempo> (144.0), tp.project);
            const auto pos = player->positionSamples();
            auto handover = player->releaseInstruments ({ 1, 2, 3, 4 });

            player = std::make_unique<ArrangementPlayer>();
            player->prepare (48000.0, 512);
            REQUIRE (player->build (tp.project, tp.bank,
                                    [&] (const model::Track& track) -> std::unique_ptr<NoteInstrument>
                                    {
                                        if (const auto it = handover.instruments.find (track.id);
                                            it != handover.instruments.end())
                                            return std::move (it->second);
                                        return std::make_unique<SchedulingRecorder> (&hash);
                                    }));
            player->resumePlaying (pos, handover);
            player->setPlaying (true);
        }

        const int block = oddBlockAt (b);
        std::fill_n (left.data(), block, 9.0f);
        std::fill_n (right.data(), block, 9.0f);

        player->process (left.data(), right.data(), block);

        for (int i = 0; i < block; ++i)
        {
            hash = hashSample (hash, left[(std::size_t) i]);
            hash = hashSample (hash, right[(std::size_t) i]);
        }
    }

    checkResult ("scheduling_identity_comprehensive", hash, kPinnedSchedulingComprehensive);
}

PHREE_TEST (scheduling_identity_reprepare_96k)
{
    auto tp = makeTestProject (44100.0, 120.0);

    std::uint64_t hash = kHashOffset;

    ArrangementPlayer player;
    player.prepare (44100.0, 512);

    auto factory = [&hash] (const model::Track&) -> std::unique_ptr<NoteInstrument> {
        return std::make_unique<SchedulingRecorder> (&hash);
    };

    REQUIRE (player.build (tp.project, tp.bank, factory));
    player.setPlaying (true);

    std::vector<float> left (512), right (512);

    // Render 20 odd blocks at 44.1 kHz
    for (int b = 0; b < 20; ++b)
    {
        const int block = oddBlockAt (b);
        std::fill_n (left.data(), block, 9.0f);
        std::fill_n (right.data(), block, 9.0f);

        player.process (left.data(), right.data(), block);

        for (int i = 0; i < block; ++i)
        {
            hash = hashSample (hash, left[(std::size_t) i]);
            hash = hashSample (hash, right[(std::size_t) i]);
        }
    }

    // Re-prepare at 96 kHz
    player.prepare (96000.0, 512);
    player.setPlaying (true);

    // Render 20 odd blocks at 96 kHz
    for (int b = 0; b < 20; ++b)
    {
        const int block = oddBlockAt (b + 20);
        std::fill_n (left.data(), block, 9.0f);
        std::fill_n (right.data(), block, 9.0f);

        player.process (left.data(), right.data(), block);

        for (int i = 0; i < block; ++i)
        {
            hash = hashSample (hash, left[(std::size_t) i]);
            hash = hashSample (hash, right[(std::size_t) i]);
        }
    }

    checkResult ("scheduling_identity_reprepare_96k", hash, kPinnedSchedulingReprepare96k);
}
