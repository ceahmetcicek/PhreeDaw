#include "ContentBank.h"

#include <cmath>

namespace phree::m3
{

namespace
{
    /// The four demo channels are summed by the graph. Without headroom the
    /// kit peaks above 0 dBFS (+5.8 dBFS measured with the original gains), so
    /// every generated sample is scaled once here. 0.25 leaves ~6 dBFS of
    /// headroom for the full demo mix.
    constexpr double kKitHeadroom = 0.25;

    /// Deterministic noise (never rand(): the golden hash must not depend on
    /// the CRT's RNG implementation).
    struct Lcg
    {
        std::uint64_t state = 0x9e3779b97f4a7c15ull;

        double next() noexcept
        {
            state = state * 6364136223846793005ull + 1442695040888963407ull;
            return (double) ((state >> 11) & 0xffffffffull) / 4294967296.0 * 2.0 - 1.0;
        }
    };

    std::shared_ptr<dsp::SampleBuffer> makeBuffer (double sampleRate, double seconds)
    {
        auto buf = std::make_shared<dsp::SampleBuffer>();
        buf->sampleRate = sampleRate;
        const auto n = (std::size_t) (sampleRate * seconds);
        buf->left.assign (n, 0.0f);
        buf->right.assign (n, 0.0f);
        return buf;
    }
}

std::shared_ptr<const dsp::SampleBuffer> makePulseBuffer (double sampleRate)
{
    auto buf = makeBuffer (sampleRate, 256.0 / sampleRate);
    buf->left[0] = 1.0f;
    buf->right[0] = 1.0f;
    return buf;
}

ContentBank makeDefaultContent (double sampleRate)
{
    ContentBank bank;

    // --- kick: 55 Hz sine, exponential decay, 0.25 s -----------------------
    {
        auto buf = makeBuffer (sampleRate, 0.25);
        double phase = 0.0;
        const double w = 2.0 * 3.14159265358979323846 * 55.0 / sampleRate;

        for (std::size_t i = 0; i < buf->left.size(); ++i)
        {
            const double t = (double) i / sampleRate;
            const double env = std::exp (-t * 18.0);
            const float s = (float) (std::sin (phase) * env * kKitHeadroom);
            buf->left[i] = s;
            buf->right[i] = s;
            phase += w;
        }

        ClipContent c;
        c.lengthBeats = 4.0;
        c.notes = { { 0.0f, 1.0f }, { 1.0f, 0.9f }, { 2.0f, 1.0f }, { 3.0f, 0.9f } };
        c.sample = std::move (buf);
        bank.set (1, std::move (c));
    }

    // --- snare: noise burst + 180 Hz body, 0.18 s --------------------------
    {
        auto buf = makeBuffer (sampleRate, 0.18);
        Lcg rng;
        double phase = 0.0;
        const double w = 2.0 * 3.14159265358979323846 * 180.0 / sampleRate;

        for (std::size_t i = 0; i < buf->left.size(); ++i)
        {
            const double t = (double) i / sampleRate;
            const double env = std::exp (-t * 28.0);
            const double body = std::sin (phase) * 0.4;
            const float s = (float) ((rng.next() * 0.6 + body) * env * kKitHeadroom);
            buf->left[i] = s;
            buf->right[i] = s;
            phase += w;
        }

        ClipContent c;
        c.lengthBeats = 4.0;
        c.notes = { { 1.0f, 1.0f }, { 3.0f, 1.0f } };
        c.sample = std::move (buf);
        bank.set (2, std::move (c));
    }

    // --- hat: high-passed noise, 0.06 s ------------------------------------
    {
        auto buf = makeBuffer (sampleRate, 0.06);
        Lcg rng;
        double prev = 0.0;

        for (std::size_t i = 0; i < buf->left.size(); ++i)
        {
            const double t = (double) i / sampleRate;
            const double env = std::exp (-t * 90.0);
            const double n = rng.next();
            const double hp = n - prev;   // one-pole-ish high pass
            prev = n;
            const float s = (float) (hp * env * 0.5 * kKitHeadroom);
            buf->left[i] = s;
            buf->right[i] = s;
        }

        ClipContent c;
        c.lengthBeats = 4.0;
        // Eighth notes, alternating velocity.
        for (int step = 0; step < 8; ++step)
            c.notes.push_back ({ step * 0.5, (step % 2 == 0) ? 0.8f : 0.5f });
        c.sample = std::move (buf);
        bank.set (3, std::move (c));
    }

    // --- bass: 82.4 Hz (E2) sine, 0.4 s ------------------------------------
    {
        auto buf = makeBuffer (sampleRate, 0.4);
        double phase = 0.0;
        const double w = 2.0 * 3.14159265358979323846 * 82.41 / sampleRate;

        for (std::size_t i = 0; i < buf->left.size(); ++i)
        {
            const double t = (double) i / sampleRate;
            const double env = std::exp (-t * 6.0) * (t < 0.01 ? t / 0.01 : 1.0);
            const float s = (float) (std::sin (phase) * env * kKitHeadroom);
            buf->left[i] = s;
            buf->right[i] = s;
            phase += w;
        }

        ClipContent c;
        c.lengthBeats = 4.0;
        c.notes = { { 0.0f, 1.0f }, { 1.5f, 0.7f }, { 2.0f, 0.8f }, { 3.5f, 0.7f } };
        c.sample = std::move (buf);
        bank.set (4, std::move (c));
    }

    return bank;
}

} // namespace phree::m3
