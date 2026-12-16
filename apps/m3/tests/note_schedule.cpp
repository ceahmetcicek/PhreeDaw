// Pins exactly which notes the player schedules, on which sample and in which
// order. The hashes were taken from the code that scanned every event of every
// clip on every block, before note scheduling learned to search; they must never
// be updated to make a scheduling change pass.

#include "NoteSchedule.h"
#include "Test.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace phree;
using namespace phree::m3;
using namespace phree::m3::test;

namespace
{
    constexpr std::uint64_t kPinnedPlayThrough = 0xa91b87a45a328435ull;
    constexpr std::uint64_t kPinnedTransportLoop = 0xff113eccf2856f21ull;
    constexpr std::uint64_t kPinnedAutomationSteps = 0xd27b07d4db2e444bull;
    constexpr std::uint64_t kPinnedSeeks = 0x08754d02a156c949ull;
    constexpr std::uint64_t kPinnedUnsortedContent = 0x1a683c70a13f978bull;
    constexpr std::uint64_t kPinnedSampler = 0x324c2b84e7158d69ull;

    // A block size that changes: a note must land on its sample whichever block
    // holds it, and on none twice.
    constexpr std::array<int, 7> blockSizes { 512, 37, 128, 1, 256, 480, 64 };

    void noParameter (void*, int, float) noexcept {}

    enum class Pass { playThrough, transportLoop, automationSteps, seeks };

    /// Runs one pass and folds the instrument calls and the audio into `hash`.
    std::uint64_t run (const ScheduleProject& scene, bool useSampler, Pass pass)
    {
        std::uint64_t hash = kHashOffset;

        ArrangementPlayer player;
        player.prepare (scene.sampleRate, 512);

        ArrangementPlayer::InstrumentFactory factory;

        if (! useSampler)
            factory = [&hash] (const model::Track&) -> std::unique_ptr<NoteInstrument>
            {
                return std::make_unique<ScheduleRecorder> (&hash);
            };

        REQUIRE (player.build (scene.project, scene.bank, factory));

        const auto bar = (std::int64_t) std::llround (scene.sampleRate * 60.0 / 123.0 * 4.0);

        if (pass == Pass::transportLoop)
            player.setLoopRegion (true, bar * 2 + 13, bar * 5 + 101);

        if (pass == Pass::automationSteps)
            player.addParamLane ({ { 0, 0.5, model::AutomationInterpolation::Linear } }, noParameter, nullptr, 0);

        player.setPlaying (true);

        std::vector<float> left (512), right (512);
        std::int64_t done = 0;
        std::size_t nextBlock = 0;
        int blockIndex = 0;

        // Twice through in the loop pass, so the wrap happens several times.
        const auto total = pass == Pass::transportLoop ? bar * 12 : scene.lengthSamples + bar;

        while (done < total && player.isPlaying())
        {
            if (pass == Pass::seeks && ++blockIndex % 400 == 0)
                player.requestSeek (bar * (blockIndex % 7) + blockIndex);

            const int block = blockSizes[nextBlock];
            nextBlock = (nextBlock + 1) % blockSizes.size();

            player.process (left.data(), right.data(), block);
            done += block;

            for (int i = 0; i < block; ++i)
            {
                hash = hashSample (hash, left[(std::size_t) i]);
                hash = hashSample (hash, right[(std::size_t) i]);
            }
        }

        return hash;
    }

    void requirePinned (const char* name, std::uint64_t hash, std::uint64_t pinned)
    {
        std::printf ("note schedule %s: 0x%016llxull\n", name, (unsigned long long) hash);
        REQUIRE_EQ (hash, pinned);
    }
}

PHREE_TEST (note_schedule_play_through_is_unchanged)
{
    const auto scene = makeScheduleProject (8, 257);
    requirePinned ("play through", run (scene, false, Pass::playThrough), kPinnedPlayThrough);
}

PHREE_TEST (note_schedule_across_a_transport_loop_is_unchanged)
{
    const auto scene = makeScheduleProject (8, 257);
    requirePinned ("transport loop", run (scene, false, Pass::transportLoop), kPinnedTransportLoop);
}

// A device automation lane steps the graph 64 samples at a time, so one block
// schedules eight times.
PHREE_TEST (note_schedule_in_automation_steps_is_unchanged)
{
    const auto scene = makeScheduleProject (4, 257);
    requirePinned ("automation steps", run (scene, false, Pass::automationSteps), kPinnedAutomationSteps);
}

PHREE_TEST (note_schedule_across_seeks_is_unchanged)
{
    const auto scene = makeScheduleProject (8, 257);
    requirePinned ("seeks", run (scene, false, Pass::seeks), kPinnedSeeks);
}

PHREE_TEST (note_schedule_of_unsorted_content_is_unchanged)
{
    const auto scene = makeScheduleProject (8, 257, false);
    requirePinned ("unsorted content", run (scene, false, Pass::playThrough), kPinnedUnsortedContent);
}

PHREE_TEST (sampler_note_schedule_is_unchanged)
{
    const auto scene = makeScheduleProject (8, 257);
    requirePinned ("sampler", run (scene, true, Pass::playThrough), kPinnedSampler);
}
