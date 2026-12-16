// Render and meter stream hashes for track overhead in ArrangementPlayer.
//
// Pinned FIRST from unoptimised code per task instructions (Step 2).
// Must never be updated to make an invalid optimization pass.
//
// Covers:
// - 64-track project like the bench (makeLargeProject)
// - Silent tracks (tracks with no clips)
// - Muted and soloed tracks (both at build time and mid-render via setTrackSilenced)
// - Sends (multiple sends to return tracks 57..60)
// - Groups (group tracks 49..56, including nested groups)
// - Automation moving gain and pan
// - Meters read every block (takeTrackPeaks for all 64 tracks)
// - Odd block sizes: { 1, 37, 512, 129, 7, 300, 64, 511 }
// - Seek backwards and forwards mid-render
// - Stop / Start mid-render
// - Re-prepare at 96 kHz after 44.1 kHz
// - Hashes both master audio output AND track meter peak values into FNV-1a

#include "ArrangementPlayer.h"
#include "LargeProject.h"
#include "RenderHash.h"
#include "Test.h"

#include <phree/model/Commands.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

using namespace phree;
using namespace phree::m3;
using namespace phree::m3::test;

namespace
{
    // Pinned hashes from unoptimized code run twice (repeatable).
    constexpr std::uint64_t kPinnedOverheadComprehensive = 0xa574a5ca04926eb5ull;
    constexpr std::uint64_t kPinnedOverheadReprepare96k = 0x8f16dc4ad90cc4f4ull;

    constexpr int kOddBlocks[] = { 1, 37, 512, 129, 7, 300, 64, 511 };
    constexpr int kOddBlockCount = (int) (sizeof (kOddBlocks) / sizeof (kOddBlocks[0]));

    int oddBlockAt (int index) noexcept
    {
        return kOddBlocks[index % kOddBlockCount];
    }

    LargeProjectContext makeOverheadTestProject (double sampleRate)
    {
        auto ctx = makeLargeProject (sampleRate);
        model::UndoStack undo;

        // 1. Silent tracks: remove clips from tracks 41..48
        for (model::TrackId id = 41; id <= 48; ++id)
        {
            const auto* t = ctx.project.findTrack (id);
            if (t != nullptr)
            {
                for (const auto cid : t->clipOrder)
                    undo.execute (std::make_unique<model::RemoveClip> (cid), ctx.project);
            }
        }

        // 2. Muted tracks: mute track 5 and track 25
        undo.execute (std::make_unique<model::SetTrackMute> (5, true), ctx.project);
        undo.execute (std::make_unique<model::SetTrackMute> (25, true), ctx.project);

        return ctx;
    }

    void renderAndHashBlock (ArrangementPlayer& player,
                             int blockSize,
                             int trackCount,
                             std::vector<float>& left,
                             std::vector<float>& right,
                             std::uint64_t& hash)
    {
        player.process (left.data(), right.data(), blockSize);

        for (int i = 0; i < blockSize; ++i)
        {
            hash = hashSample (hash, left[(std::size_t) i]);
            hash = hashSample (hash, right[(std::size_t) i]);
        }

        for (int t = 0; t < trackCount; ++t)
        {
            float lPeak = 0.0f;
            float rPeak = 0.0f;
            player.takeTrackPeak (t, lPeak, rPeak);
            hash = hashSample (hash, lPeak);
            hash = hashSample (hash, rPeak);
        }
    }
} // namespace

PHREE_TEST (track_overhead_identity_comprehensive)
{
    auto ctx = makeOverheadTestProject (48000.0);
    const int trackCount = (int) ctx.project.tracks().size();
    REQUIRE_EQ (trackCount, 64);

    ArrangementPlayer player;
    player.prepare (ctx.sampleRate, 512);
    const bool built = player.build (ctx.project, ctx.bank, {}, &ctx.audio, ctx.inserts, &ctx.warps);
    REQUIRE (built);
    player.setPlaying (true);

    std::vector<float> left (512, 0.0f);
    std::vector<float> right (512, 0.0f);
    std::uint64_t hash = kHashOffset;

    int blockIndex = 0;

    // Phase 1: Play initial arrangement with silent tracks, muted tracks, groups, sends, automation
    for (int b = 0; b < 16; ++b)
        renderAndHashBlock (player, oddBlockAt (blockIndex++), trackCount, left, right, hash);

    // Phase 2: Dynamic mute / solo changes via setTrackSilenced
    player.setTrackSilenced (2, true);   // silence track 2
    player.setTrackSilenced (5, false);  // un-silence track 5
    for (int b = 0; b < 16; ++b)
        renderAndHashBlock (player, oddBlockAt (blockIndex++), trackCount, left, right, hash);

    // Phase 3: Seeks backwards and forwards
    player.setPositionImmediately (1000);
    for (int b = 0; b < 16; ++b)
        renderAndHashBlock (player, oddBlockAt (blockIndex++), trackCount, left, right, hash);

    player.setPositionImmediately (48000);
    for (int b = 0; b < 16; ++b)
        renderAndHashBlock (player, oddBlockAt (blockIndex++), trackCount, left, right, hash);

    // Phase 4: Stop and Start
    player.setPlaying (false);
    for (int b = 0; b < 8; ++b)
        renderAndHashBlock (player, oddBlockAt (blockIndex++), trackCount, left, right, hash);

    player.setPlaying (true);
    for (int b = 0; b < 16; ++b)
        renderAndHashBlock (player, oddBlockAt (blockIndex++), trackCount, left, right, hash);

    std::printf ("track_overhead_identity_comprehensive hash: 0x%016llxull\n",
                 (unsigned long long) hash);

    if (kPinnedOverheadComprehensive != 0ull)
    {
        REQUIRE_EQ (hash, kPinnedOverheadComprehensive);
    }
}

PHREE_TEST (track_overhead_identity_reprepare_96k)
{
    auto ctx = makeOverheadTestProject (44100.0);
    const int trackCount = (int) ctx.project.tracks().size();
    REQUIRE_EQ (trackCount, 64);

    ArrangementPlayer player;
    player.prepare (44100.0, 512);
    const bool built = player.build (ctx.project, ctx.bank, {}, &ctx.audio, ctx.inserts, &ctx.warps);
    REQUIRE (built);
    player.setPlaying (true);

    std::vector<float> left (512, 0.0f);
    std::vector<float> right (512, 0.0f);
    std::uint64_t hash = kHashOffset;

    int blockIndex = 0;

    // Render at 44.1 kHz
    for (int b = 0; b < 24; ++b)
        renderAndHashBlock (player, oddBlockAt (blockIndex++), trackCount, left, right, hash);

    // Re-prepare at 96 kHz
    player.prepare (96000.0, 512);
    player.setPositionImmediately (0);

    // Render at 96 kHz
    for (int b = 0; b < 32; ++b)
        renderAndHashBlock (player, oddBlockAt (blockIndex++), trackCount, left, right, hash);

    std::printf ("track_overhead_identity_reprepare_96k hash: 0x%016llxull\n",
                 (unsigned long long) hash);

    if (kPinnedOverheadReprepare96k != 0ull)
    {
        REQUIRE_EQ (hash, kPinnedOverheadReprepare96k);
    }
}
