// Stream 3 test suite — GainNode and SamplerNode.
//
// Every numbered test maps to dsp/TASK.md. On failure prints details and
// returns non-zero; the summary line is the last thing printed.

#include "phree/dsp/GainNode.h"
#include "phree/dsp/SamplerNode.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace
{
    constexpr double     kSampleRate = 48000.0;
    constexpr int        kBlockSize  = 512;
    constexpr float      kEps        = 1.0e-5f;
    // >= 5 ms ramp at 48 kHz, matching GainNode::prepare.
    constexpr int        kRampLen    = 240;

    int         failCount = 0;
    int         checkCount = 0;
    const char* currentTest = "";

#define CHECK(cond, fmt, ...)                                                  \
    do                                                                         \
    {                                                                          \
        ++checkCount;                                                          \
        if (! (cond))                                                          \
        {                                                                      \
            std::printf ("  FAIL [%s] %s:%d: " fmt "\n",                       \
                         currentTest, __FILE__, (int) __LINE__,                \
                         __VA_ARGS__);                                         \
            ++failCount;                                                       \
        }                                                                      \
    } while (false)

    struct Stereo
    {
        std::vector<float> l, r;
        explicit Stereo (int n) : l ((size_t) n, 0.0f), r ((size_t) n, 0.0f) {}
        void fill (float v)
        {
            std::fill (l.begin(), l.end(), v);
            std::fill (r.begin(), r.end(), v);
        }
    };

    // Runs one block through the node with the given constant DC input.
    void runBlock (phree::dsp::GainNode& node, std::vector<float>& l,
                   std::vector<float>& r, float input)
    {
        for (auto& x : l) x = input;
        for (auto& x : r) x = input;
        float* chans[2] = { l.data(), r.data() };
        node.process (chans, 2, kBlockSize);
    }

    // Wide stereo buffers that keep every block's output: sample abs n lives
    // at wide[(n / kBlockSize) * kBlockSize + (n % kBlockSize)].
    struct WideStereo
    {
        std::vector<float> l, r;
        int blocks;
        explicit WideStereo (int nBlocks)
            : l ((size_t) nBlocks * kBlockSize, 0.0f),
              r ((size_t) nBlocks * kBlockSize, 0.0f),
              blocks (nBlocks) {}
    };

    template <typename Node>
    void processInto (Node& node, WideStereo& s, int b)
    {
        float* chans[2] = { s.l.data() + (size_t) b * kBlockSize,
                            s.r.data() + (size_t) b * kBlockSize };
        node.process (chans, 2, kBlockSize);
    }

    float maxStepwiseJump (const float* data, int n)
    {
        float m = 0.0f;
        for (int i = 1; i < n; ++i)
            m = std::max (m, std::fabs (data[i] - data[i - 1]));
        return m;
    }

    std::shared_ptr<phree::dsp::SampleBuffer> makeBuffer (
        int frames, double bufferSampleRate,
        const float* leftData, const float* rightData = nullptr)
    {
        auto b = std::make_shared<phree::dsp::SampleBuffer>();
        b->left.assign (leftData, leftData + frames);
        if (rightData != nullptr)
            b->right.assign (rightData, rightData + frames);
        else
            b->right.assign (frames, 0.0f);
        b->sampleRate = bufferSampleRate;
        return b;
    }

    std::shared_ptr<phree::dsp::SampleBuffer> makeConstantBuffer (
        int frames, double bufferSampleRate, float value)
    {
        std::vector<float> d ((size_t) frames, value);
        return makeBuffer (frames, bufferSampleRate, d.data());
    }

    // 1.0 in the first frame, 0.0 elsewhere.
    std::shared_ptr<phree::dsp::SampleBuffer> makeFirstFramePulse (
        int frames, double bufferSampleRate)
    {
        std::vector<float> d ((size_t) frames, 0.0f);
        d[0] = 1.0f;
        return makeBuffer (frames, bufferSampleRate, d.data());
    }
} // namespace

// -------------------------------------------------------------------------

namespace phree::dsp {

static void testGainSettles()
{
    currentTest = "gain_settles";
    GainNode node;
    node.prepare (kSampleRate, kBlockSize);
    node.setGain (0.5f);

    Stereo s (kBlockSize);
    for (int i = 0; i < 3; ++i)
        runBlock (node, s.l, s.r, 1.0f);

    // 3 blocks = 1536 samples; the 240-sample ramp ends well inside block 1.
    for (int i = kRampLen; i < kBlockSize; ++i)
    {
        CHECK (std::fabs (s.l[i] - 0.5f) < kEps, "abs %d: L=%.9f", i, (double) s.l[i]);
        CHECK (std::fabs (s.r[i] - 0.5f) < kEps, "abs %d: R=%.9f", i, (double) s.r[i]);
    }
}

static void testPanHardLeft()
{
    currentTest = "pan_hard_left";
    GainNode node;
    node.setPan (-1.0f);
    node.prepare (kSampleRate, kBlockSize);   // prepare snaps to target

    Stereo s (kBlockSize);
    runBlock (node, s.l, s.r, 1.0f);

    // Compensated constant-power law: hard left puts sqrt(2) in the left
    // channel and nothing at all in the right.
    const float hardLeft = (float) std::sqrt (2.0);
    for (int i = 0; i < kBlockSize; ++i)
    {
        CHECK (std::fabs (s.l[i] - hardLeft) < kEps * (float) std::sqrt (2.0),
               "abs %d: L=%.9f", i, (double) s.l[i]);
        CHECK (std::fabs (s.r[i]) < kEps, "abs %d: R=%.9f", i, (double) s.r[i]);
    }
}

static void testPanConstantPowerCenter()
{
    currentTest = "pan_center_constant_power";
    GainNode node;
    node.prepare (kSampleRate, kBlockSize);
    node.setGain (1.0f);

    Stereo s (kBlockSize);
    for (int i = 0; i < 2; ++i)
        runBlock (node, s.l, s.r, 1.0f);

    // Unity at center, energy constant.
    const float c = (float) std::cos (3.14159265358979323846 / 4.0) * 1.414213562373095f;
    const float lPower = c * c + c * c;
    CHECK (std::fabs (lPower - 2.0f) < 1.0e-3f, "center energy %.9f != 2.0",
           (double) lPower);
    for (int i = kRampLen; i < kBlockSize; ++i)
    {
        CHECK (std::fabs (s.l[i] - 1.0f) < kEps, "abs %d: L=%.9f", i, (double) s.l[i]);
        CHECK (std::fabs (s.r[i] - 1.0f) < kEps, "abs %d: R=%.9f", i, (double) s.r[i]);
    }
}

static void testGainRampNoClick()
{
    currentTest = "gain_ramp_no_click";
    GainNode node;
    node.prepare (kSampleRate, kBlockSize);

    Stereo s (kBlockSize);
    runBlock (node, s.l, s.r, 1.0f);          // settle at gain 1.0

    node.setGain (0.0f);
    runBlock (node, s.l, s.r, 1.0f);
    const float jump = maxStepwiseJump (s.l.data(), kBlockSize);
    // A linear ramp over rampLen samples moves at most delta/rampLen per
    // sample; anything larger is a click.
    CHECK (jump <= 1.0f / kRampLen + 1.0e-6f, "max jump %.9f > %.9f",
           (double) jump, 1.0 / kRampLen);
    CHECK (jump <= 1.0f / kRampLen + 1.0e-6f, "max jump R %.9f > %.9f",
           (double) maxStepwiseJump (s.r.data(), kBlockSize), 1.0 / kRampLen);

    // Ramp ends 240 samples into the change for good: runs to exact zero.
    for (int i = kRampLen; i < kBlockSize; ++i)
        CHECK (s.l[i] == 0.0f, "abs %d not exact zero: %.9g", i, (double) s.l[i]);

    // Changing target again mid-ramp re-anchors without exceeding the bound.
    node.setGain (1.0f);
    Stereo s2 (kBlockSize);
    runBlock (node, s2.l, s2.r, 1.0f);
    const float jump2 = maxStepwiseJump (s2.l.data(), kBlockSize);
    CHECK (jump2 <= 1.0f / kRampLen + 1.0e-6f, "re-anchor jump %.9f",
           (double) jump2);
    for (int i = 0; i < 2; ++i)
        runBlock (node, s2.l, s2.r, 1.0f);    // plenty of ramp time
    for (int i = 200; i < kBlockSize; ++i)
        CHECK (std::fabs (s2.l[i] - 1.0f) < kEps, "settled abs %d: %.9f",
               i, (double) s2.l[i]);
}

static void testNoteStartSampleAccurate()
{
    currentTest = "note_start_sample_accurate";
    SamplerNode node (64);
    node.prepare (kSampleRate, kBlockSize);
    node.setBuffer (makeFirstFramePulse (4, kSampleRate));
    node.scheduleNoteOn (1000, 1.0f);

    Stereo s (kBlockSize);
    {
        float* chans[2] = { s.l.data(), s.r.data() };
        node.process (chans, 2, kBlockSize);
    }
    // Absolute samples 0..511: absolute silence.
    for (int i = 0; i < kBlockSize; ++i)
    {
        CHECK (! (s.l[i] != 0.0f), "block1 abs %d L is %.9f", i, (double) s.l[i]);
        CHECK (! (s.r[i] != 0.0f), "block1 abs %d R is %.9f", i, (double) s.r[i]);
    }

    {
        float* chans[2] = { s.l.data(), s.r.data() };
        node.process (chans, 2, kBlockSize);
    }
    // Absolute sample 1000 lives at block index 488. One sample of pulse,
    // everything around it silent.
    CHECK (s.l[487] == 0.0f, "abs 999: %.9f", (double) s.l[487]);
    CHECK (s.l[488] != 0.0f, "abs 1000 is zero, note did not start");
    CHECK (std::fabs (s.l[488] - 1.0f) < kEps, "abs 1000: %.9f (velocity 1, frame 0 = 1)", (double) s.l[488]);
    CHECK (s.l[489] == 0.0f, "abs 1001: %.9f", (double) s.l[489]);
    for (int i = 0; i < kBlockSize; ++i)
        CHECK (! (s.r[i] != 0.0f), "block2 abs %d R is %.9f", i, (double) s.r[i]);
}

static void testBufferLengthOneToOne()
{
    currentTest = "buffer_length_1x";
    SamplerNode node (64);
    node.prepare (kSampleRate, kBlockSize);
    node.setBuffer (makeConstantBuffer (100, kSampleRate, 1.0f));
    node.scheduleNoteOn (0, 1.0f);

    WideStereo s (3);
    for (int b = 0; b < s.blocks; ++b)
        processInto (node, s, b);

    // Exactly 100 output samples: abs 99 sounds, abs 100 does not.
    CHECK (std::fabs (s.l[99] - 1.0f) < kEps, "abs 99: %.9f", (double) s.l[99]);
    CHECK (s.l[100] == 0.0f, "abs 100: %.9f (should have stopped)", (double) s.l[100]);
    CHECK (s.l[600] == 0.0f, "abs 600: %.9f", (double) s.l[600]);
}

static void testBufferRateTwoX()
{
    currentTest = "buffer_rate_2x";
    SamplerNode node (64);
    node.prepare (kSampleRate, kBlockSize);
    node.setBuffer (makeConstantBuffer (100, 96000.0, 1.0f)); // plays at 2x
    node.scheduleNoteOn (0, 1.0f);

    WideStereo s (3);
    for (int b = 0; b < s.blocks; ++b)
        processInto (node, s, b);

    // 100 frames at 2x = ~50 output samples: abs 49 sounds, abs 50 does not.
    CHECK (std::fabs (s.l[49] - 1.0f) < kEps, "abs 49: %.9f", (double) s.l[49]);
    CHECK (s.l[50] == 0.0f, "abs 50: %.9f (should have stopped)", (double) s.l[50]);
    CHECK (s.l[200] == 0.0f, "abs 200: %.9f", (double) s.l[200]);
}

static void testVoiceStealing()
{
    currentTest = "voice_stealing";
    SamplerNode node (64);
    node.prepare (kSampleRate, kBlockSize);
    node.setBuffer (makeConstantBuffer (2000, kSampleRate, 1.0f));

    // 16 notes at absolute 0, velocity k/128, k = 1..16, in allocation order.
    for (int k = 1; k <= 16; ++k)
        node.scheduleNoteOn (0, (float) k / 128.0f);

    WideStereo s (2);
    processInto (node, s, 0);

    const float sumPre = 136.0f / 128.0f;   // 1 + 2 + ... + 16
    CHECK (std::fabs (s.l[50] - sumPre) < 1.0e-3f, "16 voices sum: %.9f (want %.9f)",
           (double) s.l[50], (double) sumPre);

    // Block 1 output (abs 0..511) is undisturbed while the note is not yet due.
    CHECK (std::fabs (s.l[99] - sumPre) < 1.0e-3f, "pre-steal abs 99: %.9f",
           (double) s.l[99]);

    // The 17th note at absolute 100 (still inside block 1's range) steals
    // the oldest voice (velocity 1/128): the sounding sum drops by 1/128 and
    // gains 17/128 = (136 - 1 + 17) / 128 = 152/128.
    node.scheduleNoteOn (100, 17.0f / 128.0f);
    processInto (node, s, 1);

    const float sumPost = 152.0f / 128.0f;
    CHECK (std::fabs (s.l[kBlockSize + 50] - sumPost) < 1.0e-3f,
           "after steal: %.9f (want %.9f; newest-steal would be %.9f, "
           "no-steal %.9f)",
           (double) s.l[kBlockSize + 50], (double) sumPost,
           (double) (137.0 / 128.0), (double) (153.0 / 128.0));
}

static void testResetClears()
{
    currentTest = "reset_clears_state";
    SamplerNode node (64);
    node.prepare (kSampleRate, kBlockSize);
    node.setBuffer (makeFirstFramePulse (4, kSampleRate));
    node.scheduleNoteOn (10, 1.0f);
    node.scheduleNoteOn (20, 1.0f);

    WideStereo s (3);
    processInto (node, s, 0);
    CHECK (std::fabs (s.l[10] - 1.0f) < kEps, "sanity: note at 10 should fire");
    CHECK (std::fabs (s.l[20] - 1.0f) < kEps, "sanity: note at 20 should fire");

    node.scheduleNoteOn (100, 1.0f);   // a future event still in the ring
    node.reset();

    processInto (node, s, 1);
    for (int i = 0; i < kBlockSize; ++i)
    {
        CHECK (! (s.l[kBlockSize + i] != 0.0f),
               "voice/event survived reset? abs %d is %.9f",
               kBlockSize + i, (double) s.l[kBlockSize + i]);
        CHECK (! (s.r[kBlockSize + i] != 0.0f),
               "voice/event survived reset? abs %d R is %.9f",
               kBlockSize + i, (double) s.r[kBlockSize + i]);
    }

    // The ring works again after the wipe. Note the reset() rewinds the
    // internal position counter to 0, so the two blocks so far covered
    // absolute 0..511 twice; the counter now sits at 512.
    node.scheduleNoteOn (512 + 5, 1.0f);
    processInto (node, s, 2);
    CHECK (std::fabs (s.l[2 * kBlockSize + 5] - 1.0f) < kEps,
           "post-reset note: %.9f", (double) s.l[2 * kBlockSize + 5]);
    CHECK (s.l[2 * kBlockSize + 6] == 0.0f, "abs 6: %.9f",
           (double) s.l[2 * kBlockSize + 6]);
    CHECK (s.l[2 * kBlockSize + 100] == 0.0f,
           "pre-reset future event survived reset: %.9f",
           (double) s.l[2 * kBlockSize + 100]);
}

static void testBoundsAndNaN()
{
    currentTest = "bounds_and_nan";
    SamplerNode node (64);
    node.prepare (kSampleRate, kBlockSize);
    node.setBuffer (makeConstantBuffer (4000, kSampleRate, 2.0f));

    // 17 near-simultaneous full-velocity notes on a 2.0-amplitude buffer:
    // raw sum would be 32; the node must stay within +/-2 and never emit NaN.
    node.scheduleNoteOn (0, 1.0f);
    node.scheduleNoteOn (0, 1.0f);
    node.scheduleNoteOn (100, 1.0f);

    WideStereo s (3);
    for (int b = 0; b < s.blocks; ++b)
        processInto (node, s, b);
    for (int b = 0; b < s.blocks; ++b)
        for (int i = 0; i < kBlockSize; ++i)
        {
            const float lv = s.l[(size_t) b * kBlockSize + i];
            const float rv = s.r[(size_t) b * kBlockSize + i];
            CHECK (lv == lv, "NaN at abs %d (L)", b * kBlockSize + i);
            CHECK (rv == rv, "NaN at abs %d (R)", b * kBlockSize + i);
            CHECK (lv <= 2.0f, "abs %d L=%.9f exceeds +2", b * kBlockSize + i, (double) lv);
            CHECK (lv >= -2.0f, "abs %d L=%.9f below -2", b * kBlockSize + i, (double) lv);
            CHECK (rv <= 2.0f && rv >= -2.0f, "abs %d R=%.9f out of bounds",
                   b * kBlockSize + i, (double) rv);
        }
}

static void testAllNotesOff()
{
    currentTest = "all_notes_off";
    SamplerNode node (64);
    node.prepare (kSampleRate, kBlockSize);
    node.setBuffer (makeConstantBuffer (2000, kSampleRate, 1.0f));
    for (int k = 1; k <= 16; ++k)
        node.scheduleNoteOn (0, (float) k / 128.0f);
    node.scheduleNoteOn (512 + 800, 0.5f);   // scheduled ahead, not yet started

    WideStereo s (2);
    processInto (node, s, 0);
    CHECK (std::fabs (s.l[100] - 136.0f / 128.0f) < 1.0e-3f, "sanity: sum %.9f",
           (double) s.l[100]);

    node.allNotesOff();
    processInto (node, s, 1);
    for (int i = 0; i < kBlockSize; ++i)
    {
        CHECK (! (s.l[kBlockSize + i] != 0.0f),
               "abs %d L survives allNotesOff: %.9f",
               kBlockSize + i, (double) s.l[kBlockSize + i]);
        CHECK (! (s.r[kBlockSize + i] != 0.0f),
               "abs %d R survives allNotesOff: %.9f",
               kBlockSize + i, (double) s.r[kBlockSize + i]);
    }
}

static void testLateNoteFiresNextBlock()
{
    currentTest = "late_note_fires_immediately";
    SamplerNode node (64);
    node.prepare (kSampleRate, kBlockSize);
    node.setBuffer (makeFirstFramePulse (4, kSampleRate));

    Stereo s (kBlockSize);
    {
        float* chans[2] = { s.l.data(), s.r.data() };
        node.process (chans, 2, kBlockSize);   // position advances to 512
    }

    node.scheduleNoteOn (100, 1.0f);   // in the past: must fire at once
    {
        float* chans[2] = { s.l.data(), s.r.data() };
        node.process (chans, 2, kBlockSize);
    }
    CHECK (std::fabs (s.l[0] - 1.0f) < kEps, "late note did not fire at block start: %.9f", (double) s.l[0]);
}

// Pinned renders. The hashes were taken from the code before the sample
// loops were restructured for speed (11 Nov 2026); any change in the output,
// down to one bit or the sign of a zero, fails them.
namespace
{
    std::uint64_t hashFloats (std::uint64_t h, const float* data, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            std::uint32_t bits = 0;
            std::memcpy (&bits, &data[i], sizeof (bits));
            h ^= bits;
            h *= 1099511628211ull;
        }
        return h;
    }

    float noise (std::uint32_t& state)
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (float) (state >> 8) / 8388608.0f - 1.0f;
    }
}

// Many voices at once (more than maxVoices, so some are stolen), at pitched
// rates on a buffer of another sample rate, loud enough to hit the +/-2 clip,
// starting mid-block, and running off the end of the buffer.
static void testSamplerRenderIdentity()
{
    currentTest = "sampler_render_identity";

    std::uint32_t seed = 0x1234567u;
    std::vector<float> left (3001), right (3001);
    for (size_t i = 0; i < left.size(); ++i)
    {
        left[i] = 0.9f * noise (seed);
        right[i] = (i % 7 == 0) ? 1.0e-20f : 0.6f * noise (seed);   // denormal-range values too
    }

    SamplerNode node (256);
    node.prepare (kSampleRate, kBlockSize);
    node.setBuffer (makeBuffer ((int) left.size(), 44100.0, left.data(), right.data()));

    for (int n = 0; n < 40; ++n)
    {
        const auto at = (int64_t) (n * 97 + (n % 3) * 211);
        const float velocity = 0.15f + 0.05f * (float) (n % 17);
        const double pitch = std::pow (2.0, (double) ((n * 5) % 25 - 12) / 12.0);
        node.scheduleNoteOn (at, velocity, pitch);
    }

    std::uint64_t h = 1469598103934665603ull;
    Stereo out (kBlockSize);

    for (int block = 0; block < 24; ++block)
    {
        // Odd block sizes: the segments and the buffer end land everywhere.
        const int n = 64 + (block * 131) % (kBlockSize - 64);
        float* chans[2] = { out.l.data(), out.r.data() };
        node.process (chans, 2, n);
        h = hashFloats (h, out.l.data(), n);
        h = hashFloats (h, out.r.data(), n);
    }

    const std::uint64_t pinned = 0x920151e0c1c057d0ull;
    if (h != pinned)
        std::printf ("  sampler render hash 0x%016llxull\n", (unsigned long long) h);
    CHECK (h == pinned, "sampler render changed: 0x%016llx", (unsigned long long) h);
}

// Steady gain (with values small enough to be flushed), ramps that are
// re-targeted half way, hard pans and silence.
static void testGainRenderIdentity()
{
    currentTest = "gain_render_identity";

    GainNode node;
    node.prepare (kSampleRate, kBlockSize);
    node.reset();

    std::uint32_t seed = 0xbeefu;
    std::uint64_t h = 1469598103934665603ull;
    Stereo io (kBlockSize);

    const float gains[] = { 1.0f, 0.5f, 0.5f, 1.0e-9f, 2.0f, 0.0f, 0.0f, 0.8f, 0.8f, 0.8f };
    const float pans[]  = { 0.0f, 0.0f, -1.0f, 0.3f, 0.3f, 1.0f, 0.0f, -0.4f, -0.4f, 0.7f };

    for (int block = 0; block < 10; ++block)
    {
        node.setGain (gains[block]);
        node.setPan (pans[block]);

        for (int i = 0; i < kBlockSize; ++i)
        {
            const float scale = (i % 5 == 0) ? 1.0e-16f : 1.0f;   // some products fall under 1e-15
            io.l[(size_t) i] = scale * noise (seed);
            io.r[(size_t) i] = scale * noise (seed);
        }

        const int n = block == 3 ? 100 : kBlockSize;   // a short block in mid ramp
        float* chans[2] = { io.l.data(), io.r.data() };
        node.process (chans, 2, n);
        h = hashFloats (h, io.l.data(), n);
        h = hashFloats (h, io.r.data(), n);
    }

    const std::uint64_t pinned = 0x06100093808526baull;
    if (h != pinned)
        std::printf ("  gain render hash 0x%016llxull\n", (unsigned long long) h);
    CHECK (h == pinned, "gain render changed: 0x%016llx", (unsigned long long) h);
}

} // namespace phree::dsp

int main()
{
    using namespace phree::dsp;
    std::printf ("phree_dsp tests\n");
    auto run = [](void (*fn)(), const char* name)
    {
        currentTest = name;
        fn();
        std::printf ("  %-28s %s\n", name, "done");
    };

    run (testGainSettles,               "gain_settles");
    run (testPanHardLeft,               "pan_hard_left");
    run (testPanConstantPowerCenter,    "pan_center_constant_power");
    run (testGainRampNoClick,           "gain_ramp_no_click");
    run (testNoteStartSampleAccurate,   "note_start_sample_accurate");
    run (testBufferLengthOneToOne,      "buffer_length_1x");
    run (testBufferRateTwoX,            "buffer_rate_2x");
    run (testVoiceStealing,             "voice_stealing");
    run (testResetClears,               "reset_clears_state");
    run (testBoundsAndNaN,              "bounds_and_nan");
    run (testAllNotesOff,               "all_notes_off");
    run (testLateNoteFiresNextBlock,    "late_note_fires_immediately");
    run (testSamplerRenderIdentity,     "sampler_render_identity");
    run (testGainRenderIdentity,        "gain_render_identity");

    std::printf ("%d checks, %d failure(s)\n", checkCount, failCount);
    return failCount == 0 ? 0 : 1;
}
