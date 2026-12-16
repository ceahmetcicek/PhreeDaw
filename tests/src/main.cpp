#include "phree/engine/Engine.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{

int gFailures = 0;

void check (bool condition, const char* expression, int line)
{
    if (! condition)
    {
        std::printf ("FAIL  line %d: %s\n", line, expression);
        ++gFailures;
    }
}

#define CHECK(expr) check ((expr), #expr, __LINE__)

constexpr double kSampleRate = 48000.0;

std::vector<float> renderAll (phree::engine::Engine& engine, int64_t totalSamples, int blockSize)
{
    std::vector<float> out;
    out.reserve ((size_t) totalSamples);

    std::vector<float> left ((size_t) blockSize), right ((size_t) blockSize);
    int64_t done = 0;

    while (done < totalSamples)
    {
        const int n = (int) std::min<int64_t> (blockSize, totalSamples - done);
        engine.process (left.data(), right.data(), n);
        out.insert (out.end(), left.begin(), left.begin() + n);
        done += n;
    }

    return out;
}

/// First index at or after `from` where |x| exceeds a small threshold.
int64_t firstOnset (const std::vector<float>& buffer, int64_t from = 0)
{
    for (int64_t i = from; i < (int64_t) buffer.size(); ++i)
        if (std::abs (buffer[(size_t) i]) > 1.0e-4f)
            return i;

    return -1;
}

phree::engine::Engine makeEngine (double bpm)
{
    phree::engine::Engine engine;
    engine.prepare (kSampleRate, 512);
    engine.transport().setTempo (bpm);
    engine.transport().start();
    return engine;
}

} // namespace

int main()
{
    // --- transport maths ---------------------------------------------------
    {
        phree::engine::Transport t;
        t.prepare (kSampleRate);
        t.setTempo (120.0);

        CHECK (std::abs (t.samplesPerBeat() - 24000.0) < 1.0e-9);

        t.setTempo (60.0);
        CHECK (std::abs (t.samplesPerBeat() - 48000.0) < 1.0e-9);

        t.setTempo (140.0);
        CHECK (std::abs (t.samplesPerBeat() - (48000.0 * 60.0 / 140.0)) < 1.0e-6);

        // Tempo is clamped, never divides by zero.
        t.setTempo (-10.0);
        CHECK (t.tempo() >= 20.0);
    }

    // --- position ----------------------------------------------------------
    {
        auto engine = makeEngine (120.0);
        auto buffer = renderAll (engine, 1024, 512);

        CHECK (buffer.size() == 1024);
        CHECK (engine.transport().position() == 1024);
    }

    // --- click lands on exact samples --------------------------------------
    {
        auto engine = makeEngine (120.0);
        auto buffer = renderAll (engine, 72000, 512);

        const int64_t first = firstOnset (buffer, 0);
        CHECK (first >= 0);
        CHECK (first <= 2); // sine starts at phase 0, so sample 0 itself is zero

        const int64_t second = firstOnset (buffer, 20000);
        CHECK (second >= 24000);
        CHECK (second <= 24002);

        const int64_t third = firstOnset (buffer, 40000);
        CHECK (third >= 48000);
        CHECK (third <= 48002);
    }

    // --- block size independence (the real sample-accuracy test) -----------
    {
        constexpr int64_t total = 50000;

        auto a = makeEngine (133.0);
        auto b = makeEngine (133.0);
        auto c = makeEngine (133.0);

        const auto wide = renderAll (a, total, 512);
        const auto narrow = renderAll (b, total, 64);
        const auto single = renderAll (c, total, 1);

        bool identical = true;

        for (size_t i = 0; i < wide.size(); ++i)
        {
            if (wide[i] != narrow[i] || wide[i] != single[i])
            {
                identical = false;
                std::printf ("  block-size mismatch at sample %zu\n", i);
                break;
            }
        }

        CHECK (identical);
    }

    // --- determinism --------------------------------------------------------
    {
        auto a = makeEngine (97.0);
        auto b = makeEngine (97.0);

        const auto first = renderAll (a, 96000, 512);
        const auto second = renderAll (b, 96000, 512);

        CHECK (first == second);
    }

    // --- stopped transport is silent ---------------------------------------
    {
        phree::engine::Engine engine;
        engine.prepare (kSampleRate, 512);
        engine.transport().setTempo (120.0);

        const auto buffer = renderAll (engine, 8192, 512);
        bool silent = true;

        for (float sample : buffer)
            if (sample != 0.0f)
                silent = false;

        CHECK (silent);
    }

    // --- output stays in range ---------------------------------------------
    {
        auto engine = makeEngine (120.0);
        const auto buffer = renderAll (engine, 48000, 512);

        bool inRange = true;

        for (float sample : buffer)
            if (! (sample > -2.0f && sample < 2.0f))
                inRange = false;

        CHECK (inRange);
    }

    if (gFailures == 0)
    {
        std::printf ("all tests passed\n");
        return 0;
    }

    std::printf ("%d test(s) failed\n", gFailures);
    return 1;
}
