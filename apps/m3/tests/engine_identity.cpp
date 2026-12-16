// Render hashes for the large engine benchmark project.
//
// Pinned FIRST from unoptimised code per task instructions.
// Must never be updated to make an invalid optimization pass.

#include "LargeProject.h"
#include "Test.h"

#include <cstdint>
#include <cstdio>
#include <vector>

using namespace phree;
using namespace phree::m3;
using namespace phree::m3::test;

namespace
{
    // Pinned FIRST from unoptimised code per task instructions (Step 2).
    constexpr std::uint64_t kPinnedLargeProjectHash = 0xf557597f98fe0fcfull;
}

PHREE_TEST (large_engine_project_render_is_bit_identical)
{
    auto ctx = makeLargeProject (48000.0);

    ArrangementPlayer player;
    player.prepare (ctx.sampleRate, 512);
    const bool built = player.build (ctx.project, ctx.bank, {}, &ctx.audio, ctx.inserts, &ctx.warps);
    REQUIRE (built);
    player.setPlaying (true);

    const auto length = ctx.lengthSamples;
    REQUIRE (length > 0);

    std::vector<float> left (512), right (512);
    std::uint64_t hash = m3::kHashOffset;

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

    std::printf ("large engine project render: %lld samples, hash 0x%016llxull\n",
                 (long long) length, (unsigned long long) hash);

    if (kPinnedLargeProjectHash != 0ull)
    {
        REQUIRE_EQ (hash, kPinnedLargeProjectHash);
    }
}
