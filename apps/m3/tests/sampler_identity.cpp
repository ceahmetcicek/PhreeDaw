// Render hashes for the sample-playing instruments and audio clip playback.
//
// These are the fixed input/output pairs for the "cheaper sampler" work: every
// performance change to SampleInstrumentNode, DrumRackNode, MultiSampleNode
// and AudioClipNode has to keep them bit-identical, not "close enough".
//
// Pinned from the unoptimised code (see build/dispatch/task-sampler-report.md
// for the two runs that produced them). A hash that moves means the
// optimisation changed the sound: revert it. Never edit a pinned value to make
// a change pass.
//
// What the hashes cover, per the task: each instrument with factory-style
// sounds, note-on/off at odd sample offsets, overlapping voices up to voice
// stealing, pitch far up and down, parameter changes mid render, blocks of 1,
// 37, 512 and other odd sizes, a second prepare at another sample rate
// (44.1 kHz then 96 kHz), and audio clips with offset, loop slice, fades, gain
// and a clip edge inside a block.
//
// The repo ships no factory sample pack (nothing in the checkout carries one),
// so "factory sounds" here are the deterministic generated sounds ContentBank
// uses for the demo kit, plus generated tones: the point is a fixed buffer, not
// the file it came from.

#include "AudioClipNode.h"
#include "DrumRack.h"
#include "MultiSample.h"
#include "RenderHash.h"
#include "SampleInstrument.h"

#include "Test.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    constexpr double kRate44 = 44100.0;
    constexpr double kRate96 = 96000.0;
    constexpr int kMaxBlock = 512;
    constexpr double kPi = 3.14159265358979323846;

    // Deterministic noise, as ContentBank does: never rand(), so the hash does
    // not depend on the CRT's RNG.
    struct Lcg
    {
        std::uint64_t state = 0x9e3779b97f4a7c15ull;

        double next() noexcept
        {
            state = state * 6364136223846793005ull + 1442695040888963407ull;
            return (double) ((state >> 11) & 0xffffffffull) / 4294967296.0 * 2.0 - 1.0;
        }
    };

    std::shared_ptr<dsp::SampleBuffer> makeBuffer (double sampleRate, double seconds, bool stereo)
    {
        auto buffer = std::make_shared<dsp::SampleBuffer>();
        buffer->sampleRate = sampleRate;
        const auto n = (std::size_t) (sampleRate * seconds);
        buffer->left.assign (n, 0.0f);

        if (stereo)
            buffer->right.assign (n, 0.0f);

        return buffer;
    }

    /// A tone with a little harmonic content, the "pad" a sampler is given.
    std::shared_ptr<dsp::SampleBuffer> makeTone (double sampleRate, double seconds, double hz, bool stereo)
    {
        auto buffer = makeBuffer (sampleRate, seconds, stereo);
        const double w = 2.0 * kPi * hz / sampleRate;

        for (std::size_t i = 0; i < buffer->left.size(); ++i)
        {
            const double t = (double) i / sampleRate;
            const double env = std::min (1.0, (double) i / (0.002 * sampleRate))
                               * std::exp (-t * 0.35);
            const double body = std::sin (w * (double) i) + 0.35 * std::sin (2.0 * w * (double) i)
                                + 0.12 * std::sin (3.0 * w * (double) i);

            buffer->left[i] = (float) (0.45 * body * env);

            if (! buffer->right.empty())
                buffer->right[i] = (float) (0.45 * body * env * (0.8 + 0.2 * std::sin (w * 0.5 * (double) i)));
        }

        return buffer;
    }

    /// The shapes ContentBank builds for the demo kit: 0 kick, 1 snare, 2 hat,
    /// 3 tom, 4 clap, 5 crash. Short, decaying, no randomness outside the Lcg.
    std::shared_ptr<dsp::SampleBuffer> makeDrum (double sampleRate, int kind, bool stereo)
    {
        const double seconds[] = { 0.25, 0.18, 0.06, 0.30, 0.10, 0.60 };
        const double hz[] = { 55.0, 180.0, 8000.0, 120.0, 900.0, 3000.0 };
        const double decay[] = { 18.0, 28.0, 90.0, 12.0, 55.0, 5.0 };

        auto buffer = makeBuffer (sampleRate, seconds[kind % 6], stereo);
        Lcg rng;
        rng.state ^= (std::uint64_t) kind * 0x9e3779b97f4a7c15ull;
        double previous = 0.0;
        const double w = 2.0 * kPi * hz[kind % 6] / sampleRate;

        for (std::size_t i = 0; i < buffer->left.size(); ++i)
        {
            const double t = (double) i / sampleRate;
            const double env = std::exp (-t * decay[kind % 6]);
            double value = 0.0;

            switch (kind % 6)
            {
                case 0: value = std::sin (w * (double) i) * 0.9; break;
                case 1: value = rng.next() * 0.6 + std::sin (w * (double) i) * 0.4; break;
                case 2: { const double n = rng.next(); value = (n - previous) * 0.5; previous = n; break; }
                case 3: value = std::sin (w * (double) i) * 0.7 + rng.next() * 0.05; break;
                case 4: value = rng.next() * 0.5; break;
                default: value = rng.next() * 0.4; break;
            }

            value *= env * 0.25;
            buffer->left[i] = (float) value;

            if (! buffer->right.empty())
                buffer->right[i] = (float) (value * (kind % 2 == 0 ? 0.85 : 1.0));
        }

        return buffer;
    }

    /// Renders blocks of the given sizes into one FNV-1a hash. Buffers are
    /// pre-filled with a sentinel so a node that stops writing its whole block
    /// changes the hash instead of leaking the previous block.
    struct Render
    {
        Render()
            : left ((std::size_t) kMaxBlock), right ((std::size_t) kMaxBlock)
        {
            channels[0] = left.data();
            channels[1] = right.data();
        }

        void block (engine::AudioNode& node, int numSamples)
        {
            std::fill (left.begin(), left.begin() + numSamples, 9.0f);
            std::fill (right.begin(), right.begin() + numSamples, 9.0f);
            node.process (channels, 2, numSamples);

            for (int i = 0; i < numSamples; ++i)
            {
                hash = hashSample (hash, left[(std::size_t) i]);
                hash = hashSample (hash, right[(std::size_t) i]);
            }
        }

        std::vector<float> left, right;
        float* channels[2] {};
        std::uint64_t hash = kHashOffset;
    };

    // 1, 37, 512 and other odd sizes: no block boundary is a power of two, and
    // 1-sample blocks exercise the split loop.
    constexpr int kBlockSizes[] = { 1, 37, 512, 283, 97, 64, 511, 7,
                                    128, 511, 37, 1, 300, 211, 99, 512,
                                    66, 401, 17, 383, 250, 129, 47, 509 };
    constexpr int kBlockCount = (int) (sizeof (kBlockSizes) / sizeof (kBlockSizes[0]));

    int blockSizeAt (int index) noexcept { return kBlockSizes[index % kBlockCount]; }

    int totalSamples() noexcept
    {
        int total = 0;

        for (int size : kBlockSizes)
            total += size;

        return total;
    }

    // Pinned on 3 Nov 2026 from the unoptimised code at 77b03f2: the two runs
    // in build/dispatch/task-sampler-report.md printed these exact values
    // before any optimisation was applied. Never edit them.
    constexpr std::uint64_t kPinnedSampleInstrument = 0x628452afb995f60bull;
    constexpr std::uint64_t kPinnedMonoSampler = 0x6da580da480b71f5ull;
    constexpr std::uint64_t kPinnedDrumRack = 0x5e0fd97fd7995ea0ull;
    constexpr std::uint64_t kPinnedMultiSample = 0x8c35b133ceb39d10ull;
    constexpr std::uint64_t kPinnedAudioClip = 0x9417a88d5ad27b7aull;

    void check (const char* label, std::uint64_t hash, std::uint64_t pinned)
    {
        if (hash != pinned)
            std::printf ("%s: 0x%016llxull (pinned 0x%016llxull)\n",
                         label, (unsigned long long) hash, (unsigned long long) pinned);

        REQUIRE_EQ (hash, pinned);
    }
} // namespace

// ------------------------------------------------------------------- sampler

namespace
{
    SamplerSettings samplerSettings()
    {
        SamplerSettings s;
        s.start = 0.02f;
        s.end = 0.97f;
        s.root = 60;
        s.attackMs = 3.0f;
        s.decayMs = 120.0f;
        s.sustain = 0.6f;
        s.releaseMs = 90.0f;
        s.gate = true;
        s.gainDb = -3.0f;
        s.loop = true;
        s.loopStart = 0.2f;
        s.loopEnd = 0.7f;
        s.filter = 1;
        s.cutoffHz = 6000.0f;
        s.resonance = 0.25f;
        return s;
    }

    /// Overlapping voices past the 16-voice pool (so voices are stolen), notes
    /// and note-offs on odd samples, pitches from 24 (-36 semitones) to 100.
    void renderSamplerPass (SampleInstrumentNode& node, Render& render)
    {
        constexpr int pitches[] = { 24, 30, 36, 43, 48, 55, 60, 62, 64, 67,
                                    72, 76, 84, 89, 96, 100, 36, 43, 60, 72 };
        constexpr float velocities[] = { 1.0f, 0.35f, 0.8f, 0.55f, 0.95f };
        const int total = totalSamples();

        for (int i = 0; i < 20; ++i)
        {
            // Odd offsets, spread over the whole pass; the last ones overlap
            // with earlier voices still sounding.
            const int at = (i * 233 + 17 * i * i) % total;
            node.noteOn (at, pitches[i], velocities[i % 5]);

            if (i % 2 == 1)
                node.noteOff (at + 397 + i * 3, pitches[i]);
        }

        for (int b = 0; b < kBlockCount; ++b)
            render.block (node, blockSizeAt (b));
    }
} // namespace

PHREE_TEST (sampler_instrument_render_is_bit_identical)
{
    auto sample = makeTone (kRate44, 2.0, 220.0, true);

    SamplerControls controls;
    controls.store (samplerSettings());

    SampleInstrumentNode node (sample, controls);
    node.prepare (kRate44, kMaxBlock);
    node.setPosition (0);

    Render render;
    renderSamplerPass (node, render);

    // Parameter changes mid render: a knob moved while voices sound must reach
    // them on the next block, and a decimated cache must follow.
    {
        auto s = samplerSettings();
        s.filter = 2;              // high-pass
        s.cutoffHz = 2500.0f;
        s.gainDb = 2.0f;
        controls.store (s);

        for (int b = 0; b < 8; ++b)
            render.block (node, blockSizeAt (b + 1));

        s = samplerSettings();
        s.loop = false;            // running voices stop looping
        s.gate = false;            // one-shot: note-offs no longer release
        s.sustain = 0.3f;
        s.decayMs = 30.0f;
        s.resonance = 0.85f;
        s.filter = 3;              // band-pass
        controls.store (s);

        for (int b = 0; b < 8; ++b)
            render.block (node, blockSizeAt (b + 4));
    }

    // A second prepare at another rate: the source is 44.1 kHz, the engine
    // 96 kHz, so every per-block rate ratio and filter coefficient changes.
    node.prepare (kRate96, kMaxBlock);
    node.setPosition (0);

    renderSamplerPass (node, render);
    check ("sampler instrument hash", render.hash, kPinnedSampleInstrument);
}

PHREE_TEST (sampler_mono_buffer_render_is_bit_identical)
{
    // The mono fallback (right channel empty) is the one place where the right
    // channel is read from the left: it must stay bit-identical too.
    SamplerControls controls;
    SamplerSettings s = samplerSettings();
    s.loop = false;
    s.gate = false;
    s.filter = 0;
    s.gainDb = 0.0f;
    controls.store (s);

    SampleInstrumentNode node (makeTone (kRate44, 1.0, 440.0, false), controls);
    node.prepare (kRate44, kMaxBlock);
    node.setPosition (0);

    node.noteOn (3, 60, 0.9f);
    node.noteOn (101, 67, 0.7f);
    node.noteOn (205, 55, 0.8f);
    node.noteOn (1103, 72, 0.45f);
    node.noteOff (4001, 60);
    node.noteOff (4103, 67);

    Render render;

    for (int b = 0; b < 16; ++b)
        render.block (node, blockSizeAt (b + 2));

    check ("sampler mono hash", render.hash, kPinnedMonoSampler);
}

// --------------------------------------------------------------- drum rack

PHREE_TEST (drum_rack_render_is_bit_identical)
{
    DrumRackControls controls;
    DrumRackNode::Samples samples;
    DrumKit kit;

    // All sixteen pads loaded: the same six factory-style shapes, stereo on
    // even pads and mono on odd ones.
    for (int pad = 0; pad < drumPadCount; ++pad)
        samples[(std::size_t) pad] = makeDrum (kRate44, pad % 6, pad % 2 == 0);

    for (int pad = 0; pad < drumPadCount; ++pad)
    {
        kit[(std::size_t) pad].levelDb = -6.0f + (float) pad * 0.75f;
        kit[(std::size_t) pad].pan = (float) (pad - 7) / 7.0f;
    }

    kit[0].tune = -24.0f;   // far down
    kit[15].tune = 24.0f;   // far up
    kit[5].tune = -12.0f;
    kit[9].tune = 12.0f;
    controls.store (kit);

    DrumRackNode node (samples, controls);
    node.prepare (kRate44, kMaxBlock);
    node.setPosition (0);

    // 40 hits over the pass: more than the 32-voice pool, so the oldest voice
    // is stolen while it is still sounding. Offsets are odd on purpose.
    const int total = totalSamples();

    for (int i = 0; i < 40; ++i)
    {
        const int at = (i * 127 + 61 * (i % 7)) % total;
        node.noteOn (at, drumFirstNote + (i * 5) % drumPadCount, 0.3f + 0.7f * (float) (i % 4) / 3.0f);
    }

    Render render;

    for (int b = 0; b < kBlockCount; ++b)
        render.block (node, blockSizeAt (b));

    // Pad settings changed mid render: level and pan are read at note-on, so
    // later hits use the new kit.
    for (int pad = 0; pad < drumPadCount; ++pad)
    {
        kit[(std::size_t) pad].levelDb = 3.0f - (float) pad * 0.5f;
        kit[(std::size_t) pad].pan = (float) (7 - pad) / 9.0f;
    }

    kit[3].tune = 19.0f;
    controls.store (kit);

    for (int i = 0; i < 24; ++i)
        node.noteOn (total + (i * 97 + 13) % total, drumFirstNote + (i * 11) % drumPadCount, 0.6f);

    for (int b = 0; b < kBlockCount; ++b)
        render.block (node, blockSizeAt (b + 3));

    node.prepare (kRate96, kMaxBlock);
    node.setPosition (0);

    for (int i = 0; i < 40; ++i)
        node.noteOn ((i * 127 + 61 * (i % 7)) % total, drumFirstNote + (i * 5) % drumPadCount, 0.7f);

    for (int b = 0; b < kBlockCount; ++b)
        render.block (node, blockSizeAt (b + 1));

    check ("drum rack hash", render.hash, kPinnedDrumRack);
}

// ------------------------------------------------------------- multisample

PHREE_TEST (multi_sample_render_is_bit_identical)
{
    MultiSampleControls controls;
    MultiSampleNode::Samples samples;
    ZoneMap zones;

    // Sixteen zones an octave-ish apart, roots 24..84, alternating stereo and
    // mono sources.
    constexpr int roots[] = { 24, 28, 33, 36, 40, 45, 48, 52, 57, 60, 64, 69, 72, 76, 81, 84 };

    for (int i = 0; i < multiZoneCount; ++i)
    {
        const int root = roots[i];
        const double hz = 440.0 * std::pow (2.0, (double) (root - 69) / 12.0);
        samples[(std::size_t) i] = makeTone (kRate44, 0.75, hz, i % 2 == 0);
        zones[(std::size_t) i].path = "zone" + std::to_string (i) + ".wav";
        zones[(std::size_t) i].root = (float) root;
        zones[(std::size_t) i].levelDb = -9.0f + (float) i * 0.9f;
        zones[(std::size_t) i].releaseMs = 40.0f + (float) i * 150.0f;
    }

    controls.store (zones);

    MultiSampleNode node (samples, controls);
    node.prepare (kRate44, kMaxBlock);
    node.setPosition (0);

    // Every zone, in-betweens, and pitches far below and above the map.
    constexpr int pitches[] = { 12, 24, 26, 33, 36, 41, 48, 55, 60, 63,
                                69, 72, 78, 84, 91, 108, 40, 45, 60, 76 };
    const int total = totalSamples();

    for (int i = 0; i < 20; ++i)
    {
        const int at = (i * 181 + 29 * i * i) % total;
        node.noteOn (at, pitches[i], 0.4f + 0.6f * (float) (i % 3) / 2.0f);
        node.noteOff (at + 211 + i * 5, pitches[i]);
    }

    Render render;

    for (int b = 0; b < kBlockCount; ++b)
        render.block (node, blockSizeAt (b));

    // Zones retuned mid render: new notes pick different zones, running voices
    // pick up the new release time on note-off.
    for (int i = 0; i < multiZoneCount; ++i)
    {
        zones[(std::size_t) i].root = (float) (roots[i] + 2);
        zones[(std::size_t) i].levelDb = 0.0f - (float) i * 0.4f;
        zones[(std::size_t) i].releaseMs = 25.0f + (float) (multiZoneCount - i) * 120.0f;
    }

    controls.store (zones);

    // Past 32 voices, so the oldest voice is stolen.
    for (int i = 0; i < 40; ++i)
        node.noteOn (total + (i * 53 + 7) % total, 20 + (i * 7) % 100, 0.5f + 0.1f * (float) (i % 4));

    for (int b = 0; b < kBlockCount; ++b)
        render.block (node, blockSizeAt (b + 5));

    node.prepare (kRate96, kMaxBlock);
    node.setPosition (0);

    for (int i = 0; i < 20; ++i)
        node.noteOn ((i * 181 + 29 * i * i) % total, pitches[i], 0.85f);

    for (int b = 0; b < kBlockCount; ++b)
        render.block (node, blockSizeAt (b + 2));

    check ("multi sample hash", render.hash, kPinnedMultiSample);
}

// -------------------------------------------------------------- audio clips

PHREE_TEST (audio_clip_render_is_bit_identical)
{
    auto stereo = makeTone (kRate44, 1.0, 261.63, true);
    auto mono = makeTone (kRate44, 0.6, 392.0, false);
    const std::int64_t stereoLength = stereo->numSamples();

    std::vector<AudioClipNode::Segment> segments;

    // Plain clip: offset into the file, gain, fades. Edges at 0 and 3000.
    {
        AudioClipNode::Segment seg;
        seg.start = 0;
        seg.length = 3000;
        seg.offset = 137;
        seg.audio = stereo;
        seg.gain = 0.75f;
        seg.fadeIn = 40;
        seg.fadeOut = 90;
        segments.push_back (seg);
    }

    // Loop slice: wraps inside blocks (loop is 3800 long, blocks are 1..512).
    {
        AudioClipNode::Segment seg;
        seg.start = 1000;
        seg.length = 8000;
        seg.offset = 200;
        seg.audio = stereo;
        seg.gain = 1.1f;
        seg.fadeIn = 100;
        seg.fadeOut = 250;
        seg.loopStart = 1200;
        seg.loopEnd = 5000;
        segments.push_back (seg);
    }

    // Mono content, minimum fade only (both fades at 0).
    {
        AudioClipNode::Segment seg;
        seg.start = 2500;
        seg.length = 2000;
        seg.offset = 0;
        seg.audio = mono;
        seg.gain = 0.5f;
        seg.fadeIn = 0;
        seg.fadeOut = 0;
        segments.push_back (seg);
    }

    // Runs past the end of its file: the tail is silence, not garbage.
    {
        AudioClipNode::Segment seg;
        seg.start = 0;
        seg.length = 7000;
        seg.offset = stereoLength - 500;
        seg.audio = stereo;
        seg.gain = 0.9f;
        seg.fadeIn = 64;
        seg.fadeOut = 200;
        segments.push_back (seg);
    }

    // A loop that never wraps (offset past loopEnd plays straight through) and
    // a one-sample clip whose whole edge falls inside a block.
    {
        AudioClipNode::Segment seg;
        seg.start = 1200;
        seg.length = 1500;
        seg.offset = 6000;
        seg.audio = stereo;
        seg.gain = 0.35f;
        seg.fadeIn = 300;
        seg.fadeOut = 300;
        seg.loopStart = 100;
        seg.loopEnd = 900;
        segments.push_back (seg);

        AudioClipNode::Segment oneSample;
        oneSample.start = 5001;
        oneSample.length = 1;
        oneSample.offset = 42;
        oneSample.audio = mono;
        oneSample.gain = 0.6f;
        oneSample.fadeIn = 0;
        oneSample.fadeOut = 0;
        segments.push_back (oneSample);
    }

    AudioClipNode node (segments);
    node.prepare (kRate44, kMaxBlock);
    node.setPosition (0);
    node.setActive (true);

    Render render;

    for (int b = 0; b < kBlockCount; ++b)
        render.block (node, blockSizeAt (b));

    // Parked (transport stopped): silence, and the position must not move.
    node.setActive (false);

    for (int b = 0; b < 3; ++b)
        render.block (node, blockSizeAt (b + 6));

    node.setActive (true);

    // A seek backwards, then a second pass from a different offset: the clip
    // edges land at different places inside the blocks.
    node.setPosition (700);

    for (int b = 0; b < kBlockCount; ++b)
        render.block (node, blockSizeAt (b + 4));

    check ("audio clip hash", render.hash, kPinnedAudioClip);
}

// ------------------------------------------------------- cache invalidation

PHREE_TEST (sampler_prepare_rescales_and_invalidates)
{
    // A ramp: sample i has value i, so the read position is readable directly.
    // Any cached per-block quantity (rate ratio, increment) must be rebuilt by
    // prepare() when the engine rate changes, or the ramp plays at a wrong
    // speed. A 48 kHz source, played at 48 kHz and then 96 kHz: 1.0 then 0.5.
    auto ramp = makeBuffer (48000.0, 0.5, true);

    for (std::size_t i = 0; i < ramp->left.size(); ++i)
    {
        ramp->left[i] = (float) i;
        ramp->right[i] = (float) i;
    }

    SamplerControls controls;
    SamplerSettings s;
    s.root = 60;
    s.attackMs = 0.0f;
    s.decayMs = 10.0f;
    s.sustain = 1.0f;
    s.releaseMs = 10.0f;
    s.gate = false;
    s.loop = false;
    controls.store (s);

    SampleInstrumentNode node (ramp, controls);
    std::vector<float> left (16), right (16);
    float* channels[] = { left.data(), right.data() };

    node.prepare (48000.0, kMaxBlock);
    node.setPosition (0);
    node.noteOn (0, 60, 1.0f);
    node.process (channels, 2, 16);
    REQUIRE (std::abs (left[0] - 0.0f) < 1.0e-4f);
    REQUIRE (std::abs (left[1] - 1.0f) < 1.0e-4f);
    REQUIRE (std::abs (left[2] - 2.0f) < 1.0e-4f);

    node.prepare (kRate96, kMaxBlock);
    node.setPosition (0);
    node.noteOn (0, 60, 1.0f);
    node.process (channels, 2, 16);
    REQUIRE (std::abs (left[0] - 0.0f) < 1.0e-4f);
    REQUIRE (std::abs (left[1] - 0.5f) < 1.0e-4f);
    REQUIRE (std::abs (left[2] - 1.0f) < 1.0e-4f);
    REQUIRE (std::abs (left[4] - 2.0f) < 1.0e-4f);

    // Multisample and drum rack share the rule.
    {
        MultiSampleControls zoneControls;
        MultiSampleNode::Samples samples;
        samples[0] = ramp;
        ZoneMap zones;
        zones[0].path = "ramp.wav";
        zones[0].root = 60.0f;
        zoneControls.store (zones);

        MultiSampleNode multi (samples, zoneControls);
        multi.prepare (kRate96, kMaxBlock);
        multi.setPosition (0);
        multi.noteOn (0, 60, 1.0f);
        multi.process (channels, 2, 16);
        REQUIRE (std::abs (left[1] - 0.5f) < 1.0e-4f);
        REQUIRE (std::abs (left[4] - 2.0f) < 1.0e-4f);
    }

    {
        DrumRackControls kitControls;
        DrumRackNode::Samples samples;
        samples[0] = ramp;
        DrumKit kit;
        kit[0].path = "ramp.wav";
        kitControls.store (kit);

        DrumRackNode drums (samples, kitControls);
        drums.prepare (kRate96, kMaxBlock);
        drums.setPosition (0);
        drums.noteOn (0, drumFirstNote, 1.0f);
        drums.process (channels, 2, 16);
        REQUIRE (std::abs (left[1] - 0.5f) < 1.0e-4f);
        REQUIRE (std::abs (left[4] - 2.0f) < 1.0e-4f);
    }
}
