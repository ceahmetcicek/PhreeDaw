// Render hashes for the mixer path (AudioGraph summing, PDC, GainNode).
//
// Pinned FIRST from unoptimised code per task instructions.
// Must never be updated to make an invalid optimization pass.
//
// Covers:
// - Multi-track routing with subgroup summing and return bus
// - Plugin delay compensation (PDC) edge delay lines
// - Odd block sizes (1, 37, 512, 283, 97, etc.)
// - Parameter changes mid-render (gain/pan ramps)
// - Idle stretches (sources silenced)
// - Re-prepare at 96 kHz after 44.1 kHz
// - Pre-filling destination buffers with a sentinel

#include "RenderHash.h"
#include "Test.h"

#include <phree/dsp/GainNode.h>
#include <phree/engine/AudioNode.h>
#include <phree/graph/AudioGraph.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr int kMaxBlock = 512;
    constexpr float kSentinel = 9.0f;

    // Standard odd block size sequence (shared with sampler_identity)
    constexpr int kBlockSizes[] = {
        1, 37, 512, 283, 97, 64, 511, 7,
        128, 511, 37, 1, 300, 211, 99, 512,
        66, 401, 17, 383, 250, 129, 47, 509
    };
    constexpr int kBlockCount = (int) (sizeof (kBlockSizes) / sizeof (kBlockSizes[0]));

    int blockSizeAt (int index) noexcept
    {
        return kBlockSizes[index % kBlockCount];
    }

    /// Deterministic sine/cosine tone generator for mixer testing.
    class TestToneNode final : public engine::AudioNode
    {
    public:
        TestToneNode (double freq = 440.0)
            : freq_ (freq)
        {
        }

        void prepare (double sampleRate, int) override
        {
            sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
        }

        void reset() noexcept override
        {
            phaseL_ = 0.0;
            phaseR_ = 0.0;
        }

        void setActive (bool active) noexcept
        {
            active_ = active;
        }

        void process (float* const* channels, int numChannels, int numSamples) noexcept override
        {
            if (channels == nullptr || numSamples <= 0)
                return;

            float* l = channels[0];
            float* r = numChannels > 1 ? channels[1] : nullptr;

            if (! active_)
            {
                std::fill_n (l, numSamples, 0.0f);
                if (r != nullptr)
                    std::fill_n (r, numSamples, 0.0f);
                return;
            }

            const double stepL = 2.0 * kPi * freq_ / sampleRate_;
            const double stepR = 2.0 * kPi * (freq_ * 1.5) / sampleRate_;

            for (int i = 0; i < numSamples; ++i)
            {
                l[i] = 0.25f * (float) std::sin (phaseL_);
                phaseL_ += stepL;
                if (phaseL_ >= 2.0 * kPi)
                    phaseL_ -= 2.0 * kPi;

                if (r != nullptr)
                {
                    r[i] = 0.25f * (float) std::cos (phaseR_);
                    phaseR_ += stepR;
                    if (phaseR_ >= 2.0 * kPi)
                        phaseR_ -= 2.0 * kPi;
                }
            }
        }

        const char* name() const noexcept override { return "TestToneNode"; }

    private:
        double freq_ = 440.0;
        double sampleRate_ = 48000.0;
        double phaseL_ = 0.0;
        double phaseR_ = 0.0;
        bool active_ = true;
    };

    /// Delay node that reports PDC latency.
    class PdcDelayNode final : public engine::AudioNode
    {
    public:
        PdcDelayNode (int delaySamples)
            : delay_ (std::max (delaySamples, 0))
        {
            const auto n = (std::size_t) (delay_ + 1);
            history_[0].assign (n, 0.0f);
            history_[1].assign (n, 0.0f);
        }

        void prepare (double, int) override {}

        void reset() noexcept override
        {
            std::fill (history_[0].begin(), history_[0].end(), 0.0f);
            std::fill (history_[1].begin(), history_[1].end(), 0.0f);
            writePos_ = 0;
        }

        void process (float* const* channels, int numChannels, int numSamples) noexcept override
        {
            if (channels == nullptr || numSamples <= 0)
                return;

            const std::size_t size = history_[0].size();
            for (int i = 0; i < numSamples; ++i)
            {
                for (int ch = 0; ch < std::min (numChannels, 2); ++ch)
                {
                    auto& line = history_[(std::size_t) ch];
                    const float in = channels[ch][i];
                    line[writePos_] = in;
                    const std::size_t readPos = (writePos_ + 1) % size;
                    channels[ch][i] = line[readPos];
                }
                writePos_ = (writePos_ + 1) % size;
            }
        }

        int latencySamples() const noexcept override { return delay_; }
        const char* name() const noexcept override { return "PdcDelayNode"; }

    private:
        int delay_ = 0;
        std::vector<float> history_[2];
        std::size_t writePos_ = 0;
    };

    /// Sentinel buffer renderer: pre-fills destination with sentinel before
    /// every graph.process() call to catch incomplete writes or buffer leaks.
    struct MixerRender
    {
        MixerRender()
            : left ((std::size_t) kMaxBlock, kSentinel),
              right ((std::size_t) kMaxBlock, kSentinel)
        {
        }

        void process (graph::AudioGraph& graph, int numSamples)
        {
            std::fill (left.begin(), left.begin() + numSamples, kSentinel);
            std::fill (right.begin(), right.begin() + numSamples, kSentinel);

            graph.process (left.data(), right.data(), numSamples);

            for (int i = 0; i < numSamples; ++i)
            {
                hash = hashSample (hash, left[(std::size_t) i]);
                hash = hashSample (hash, right[(std::size_t) i]);
            }
        }

        std::vector<float> left;
        std::vector<float> right;
        std::uint64_t hash = kHashOffset;
    };

    // Pinned hashes from unoptimized code run twice (repeatable).
    constexpr std::uint64_t kPinnedMixerRoutingAndPdc = 0x9e83952fffd18f85ull;
    constexpr std::uint64_t kPinnedMixerReprepare96k = 0xfce7e2c903d1e38eull;
    constexpr std::uint64_t kPinnedMixerDelayLineWrap = 0xe251e6fc1a5c1339ull;

    void checkHash (const char* label, std::uint64_t hash, std::uint64_t pinned)
    {
        std::printf ("%s: 0x%016llxull (pinned: 0x%016llxull)\n",
                     label, (unsigned long long) hash, (unsigned long long) pinned);

        if (pinned != 0ull)
        {
            REQUIRE_EQ (hash, pinned);
        }
    }
} // namespace

PHREE_TEST (mixer_multitrack_routing_and_pdc)
{
    graph::AudioGraph graph;

    // Track 0: Tone 220 Hz -> Gain
    auto tone0 = std::make_unique<TestToneNode> (220.0);
    auto* tone0Ptr = tone0.get();
    const auto nTone0 = graph.addNode (std::move (tone0));
    auto gain0 = std::make_unique<dsp::GainNode>();
    auto* gain0Ptr = gain0.get();
    gain0->setGainDb (-3.0f);
    gain0->setPan (-0.5f);
    const auto nGain0 = graph.addNode (std::move (gain0));
    graph.connect (nTone0, nGain0);

    // Track 1: Tone 330 Hz -> Delay(32) -> Gain
    auto tone1 = std::make_unique<TestToneNode> (330.0);
    const auto nTone1 = graph.addNode (std::move (tone1));
    const auto nDelay1 = graph.addNode (std::make_unique<PdcDelayNode> (32));
    const auto nGain1 = graph.addNode (std::make_unique<dsp::GainNode>());
    graph.connect (nTone1, nDelay1);
    graph.connect (nDelay1, nGain1);

    // Track 2: Tone 440 Hz -> Delay(67) -> Gain
    auto tone2 = std::make_unique<TestToneNode> (440.0);
    auto* tone2Ptr = tone2.get();
    const auto nTone2 = graph.addNode (std::move (tone2));
    const auto nDelay2 = graph.addNode (std::make_unique<PdcDelayNode> (67));
    const auto nGain2 = graph.addNode (std::make_unique<dsp::GainNode>());
    graph.connect (nTone2, nDelay2);
    graph.connect (nDelay2, nGain2);

    // Track 3: Tone 550 Hz -> Gain
    auto tone3 = std::make_unique<TestToneNode> (550.0);
    const auto nTone3 = graph.addNode (std::move (tone3));
    const auto nGain3 = graph.addNode (std::make_unique<dsp::GainNode>());
    graph.connect (nTone3, nGain3);

    // Subgroup Bus 1: sums Track 0 & Track 1
    const auto nGroup1 = graph.addNode (std::make_unique<dsp::GainNode>());
    graph.connect (nGain0, nGroup1);
    graph.connect (nGain1, nGroup1);

    // Subgroup Bus 2: sums Track 2 & Track 3
    const auto nGroup2 = graph.addNode (std::make_unique<dsp::GainNode>());
    graph.connect (nGain2, nGroup2);
    graph.connect (nGain3, nGroup2);

    // Return Bus: receives send from Track 0 and Track 2, has Delay(15)
    const auto nReturn = graph.addNode (std::make_unique<dsp::GainNode>());
    const auto nReturnDelay = graph.addNode (std::make_unique<PdcDelayNode> (15));
    graph.connect (nGain0, nReturn);
    graph.connect (nGain2, nReturn);
    graph.connect (nReturn, nReturnDelay);

    // Master Bus: sums Group 1, Group 2, and Return
    auto masterGain = std::make_unique<dsp::GainNode>();
    auto* masterGainPtr = masterGain.get();
    masterGain->setGainDb (-1.0f);
    const auto nMaster = graph.addNode (std::move (masterGain));
    graph.connect (nGroup1, nMaster);
    graph.connect (nGroup2, nMaster);
    graph.connect (nReturnDelay, nMaster);

    graph.setMasterNode (nMaster);
    graph.prepare (48000.0, kMaxBlock);
    graph.reset();

    MixerRender render;

    for (int b = 0; b < kBlockCount; ++b)
    {
        const int num = blockSizeAt (b);

        // Parameter changes mid-render
        if (b == 5)
        {
            gain0Ptr->setGainDb (-6.0f);
            gain0Ptr->setPan (0.75f);
        }
        else if (b == 10)
        {
            masterGainPtr->setGainDb (-2.5f);
        }
        else if (b == 14)
        {
            // Idle stretch start: silence tracks 0 and 2
            tone0Ptr->setActive (false);
            tone2Ptr->setActive (false);
        }
        else if (b == 19)
        {
            // Resume tracks
            tone0Ptr->setActive (true);
            tone2Ptr->setActive (true);
        }

        render.process (graph, num);
    }

    checkHash ("mixer_multitrack_routing_and_pdc", render.hash, kPinnedMixerRoutingAndPdc);
}

PHREE_TEST (mixer_reprepare_at_96khz)
{
    graph::AudioGraph graph;

    auto tone = std::make_unique<TestToneNode> (880.0);
    const auto nTone = graph.addNode (std::move (tone));
    const auto nDelay = graph.addNode (std::make_unique<PdcDelayNode> (45));
    const auto nGain = graph.addNode (std::make_unique<dsp::GainNode>());
    const auto nMaster = graph.addNode (std::make_unique<dsp::GainNode>());

    graph.connect (nTone, nDelay);
    graph.connect (nDelay, nGain);
    graph.connect (nGain, nMaster);
    graph.setMasterNode (nMaster);

    // 1. Prepare at 44.1 kHz and render
    graph.prepare (44100.0, kMaxBlock);
    graph.reset();

    MixerRender render;
    for (int b = 0; b < 12; ++b)
        render.process (graph, blockSizeAt (b));

    // 2. Re-prepare at 96 kHz and render
    graph.prepare (96000.0, kMaxBlock);
    graph.reset();

    for (int b = 0; b < 12; ++b)
        render.process (graph, blockSizeAt (b + 12));

    checkHash ("mixer_reprepare_at_96khz", render.hash, kPinnedMixerReprepare96k);
}

PHREE_TEST (mixer_delay_line_odd_blocks_and_sentinels)
{
    graph::AudioGraph graph;

    // Direct multi-branch delay compensation testing circular buffer wrap
    // Branch 1: Delay 11
    // Branch 2: Delay 257 (larger than many blocks)
    auto tone1 = std::make_unique<TestToneNode> (400.0);
    const auto nTone1 = graph.addNode (std::move (tone1));
    const auto nDelay1 = graph.addNode (std::make_unique<PdcDelayNode> (11));

    auto tone2 = std::make_unique<TestToneNode> (600.0);
    const auto nTone2 = graph.addNode (std::move (tone2));
    const auto nDelay2 = graph.addNode (std::make_unique<PdcDelayNode> (257));

    const auto nMaster = graph.addNode (std::make_unique<dsp::GainNode>());

    graph.connect (nTone1, nDelay1);
    graph.connect (nTone2, nDelay2);
    graph.connect (nDelay1, nMaster);
    graph.connect (nDelay2, nMaster);
    graph.setMasterNode (nMaster);

    graph.prepare (48000.0, kMaxBlock);
    graph.reset();

    MixerRender render;
    for (int b = 0; b < kBlockCount; ++b)
        render.process (graph, blockSizeAt (b));

    checkHash ("mixer_delay_line_odd_blocks_and_sentinels", render.hash, kPinnedMixerDelayLineWrap);
}
