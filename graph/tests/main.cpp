// Stream 2 — audio graph / PDC tests.
//
// Plain assert-style harness: no framework, no JUCE, headless. Every case must
// assert behaviour; a silently passing `return 0` is worthless.

#include "phree/graph/AudioGraph.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace
{

using phree::engine::AudioNode;
using phree::graph::AudioGraph;
using phree::graph::NodeId;

// ---------------------------------------------------------------- harness ---

int g_failures = 0;
int g_checks = 0;
const char* g_case = "?";

void check (bool ok, const char* what, int line)
{
    ++g_checks;

    if (! ok)
    {
        ++g_failures;
        std::printf ("  FAIL  [%s] line %d: %s\n", g_case, line, what);
    }
}

void checkInt (long long actual, long long expected, const char* what, int line)
{
    ++g_checks;

    if (actual != expected)
    {
        ++g_failures;
        std::printf ("  FAIL  [%s] line %d: %s == %lld, expected %lld\n",
                     g_case, line, what, actual, expected);
    }
}

void checkNear (float actual, float expected, float tol, const char* what, int line)
{
    ++g_checks;

    if (! (std::fabs (actual - expected) <= tol))
    {
        ++g_failures;
        std::printf ("  FAIL  [%s] line %d: %s == %.9g, expected %.9g (tol %.3g)\n",
                     g_case, line, what, (double) actual, (double) expected, (double) tol);
    }
}

#define CHECK(expr)                    check ((expr), #expr, __LINE__)
#define CHECK_INT(actual, expected)    checkInt ((actual), (expected), #actual, __LINE__)
#define CHECK_NEAR(actual, exp, tol)   checkNear ((actual), (exp), (tol), #actual, __LINE__)

bool bitsEqual (const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size()
           && std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0;
}

// ------------------------------------------------------------- stub nodes ---

/// Deterministic test signal. One definition, used both by the source stub and
/// by the expected-value checks, so bit-exact comparisons are meaningful.
float rampAt (float base, std::int64_t pos)
{
    return base + 0.001f * (float) (pos % 97);
}

class SourceNode final : public AudioNode
{
public:
    enum class Mode { constant, impulse, ramp };

    explicit SourceNode (float value, Mode mode = Mode::constant)
        : value_ (value), mode_ (mode) {}

    void prepare (double, int) override {}
    void reset() noexcept override { pos_ = 0; }

    void process (float* const* channels, int, int numSamples) noexcept override
    {
        ++processCount;

        for (int i = 0; i < numSamples; ++i)
        {
            float v = 0.0f;

            switch (mode_)
            {
                case Mode::constant: v = value_; break;
                case Mode::impulse:  v = (pos_ == 0) ? value_ : 0.0f; break;
                case Mode::ramp:     v = rampAt (value_, pos_); break;
            }

            channels[0][i] = v;
            channels[1][i] = v;
            ++pos_;
        }
    }

    const char* name() const noexcept override { return "source"; }

    int processCount = 0;

private:
    float value_;
    Mode mode_;
    std::int64_t pos_ = 0;
};

/// In-place pass-through: the graph already summed the input into our buffer.
class PassNode final : public AudioNode
{
public:
    void prepare (double, int) override {}
    void reset() noexcept override {}

    void process (float* const*, int, int numSamples) noexcept override
    {
        ++processCount;
        lastNumSamples = numSamples;
    }

    const char* name() const noexcept override { return "pass"; }

    int processCount = 0;
    int lastNumSamples = 0;
};

class GainNode2 final : public AudioNode
{
public:
    void prepare (double, int) override {}
    void reset() noexcept override {}

    void process (float* const* channels, int, int numSamples) noexcept override
    {
        ++processCount;

        for (int i = 0; i < numSamples; ++i)
        {
            channels[0][i] *= 2.0f;
            channels[1][i] *= 2.0f;
        }
    }

    const char* name() const noexcept override { return "gain2"; }

    int processCount = 0;
};

/// Delays by N samples and honestly reports N — a stand-in for a plug-in that
/// adds latency without changing the signal's alignment upstream.
class DelayNode : public AudioNode
{
public:
    explicit DelayNode (int delayInSamples) : delay_ (delayInSamples) {}

    void prepare (double, int) override
    {
        std::size_t n = 1;
        while ((int) n <= delay_)
            n <<= 1;

        lineL_.assign (n, 0.0f);
        lineR_.assign (n, 0.0f);
        mask_ = (std::uint32_t) (n - 1);
        writePos_ = 0;
    }

    void reset() noexcept override
    {
        std::fill (lineL_.begin(), lineL_.end(), 0.0f);
        std::fill (lineR_.begin(), lineR_.end(), 0.0f);
        writePos_ = 0;
    }

    void process (float* const* channels, int, int numSamples) noexcept override
    {
        ++processCount;

        float* outL = channels[0];
        float* outR = channels[1];

        std::uint32_t w = writePos_;

        for (int i = 0; i < numSamples; ++i)
        {
            lineL_[w] = outL[i];
            lineR_[w] = outR[i];

            const std::uint32_t r = (w - (std::uint32_t) delay_) & mask_;
            outL[i] = lineL_[r];
            outR[i] = lineR_[r];

            w = (w + 1) & mask_;
        }

        writePos_ = w;
    }

    int latencySamples() const noexcept override { return delay_; }
    const char* name() const noexcept override { return "delay"; }

    int delay() const noexcept { return delay_; }

    int processCount = 0;

protected:
    int delay_;

private:
    std::vector<float> lineL_, lineR_;
    std::uint32_t mask_ = 0;
    std::uint32_t writePos_ = 0;
};

/// Reports 0 until prepare() has run, then a real latency. Catches a topology
/// rebuilt before the nodes are prepared (latency is usually rate dependent).
class RateLatencyNode final : public DelayNode
{
public:
    RateLatencyNode (int delayInSamples, int reported)
        : DelayNode (delayInSamples), reported_ (reported) {}

    void prepare (double sampleRate, int maxBlockSize) override
    {
        DelayNode::prepare (sampleRate, maxBlockSize);
        ready_ = true;
    }

    int latencySamples() const noexcept override { return ready_ ? reported_ : 0; }

    const char* name() const noexcept override { return "rate-latency"; }

private:
    int reported_;
    bool ready_ = false;
};

// ---------------------------------------------------------------- helpers ---

struct Stereo
{
    explicit Stereo (int n) : left ((std::size_t) n, 0.0f), right ((std::size_t) n, 0.0f) {}
    std::vector<float> left, right;
};

int countNonZero (const std::vector<float>& v, float eps = 0.0f)
{
    int n = 0;
    for (float x : v)
        if (std::fabs (x) > eps)
            ++n;
    return n;
}

int firstNonZero (const std::vector<float>& v, float eps = 0.0f)
{
    for (std::size_t i = 0; i < v.size(); ++i)
        if (std::fabs (v[i]) > eps)
            return (int) i;
    return -1;
}

bool allEqual (const std::vector<float>& v, float expected)
{
    for (float x : v)
        if (x != expected)
            return false;
    return true;
}

// ------------------------------------------------------------------ cases ---

void case1_sourceGainMaster()
{
    AudioGraph g;

    auto source = std::make_unique<SourceNode> (0.25f);
    auto* sourcePtr = source.get();

    const NodeId s = g.addNode (std::move (source));
    const NodeId gain = g.addNode (std::make_unique<GainNode2>());

    auto masterNode = std::make_unique<PassNode>();
    auto* masterPtr = masterNode.get();
    const NodeId master = g.addNode (std::move (masterNode));

    CHECK (s != AudioGraph::invalidNode);
    CHECK (gain != AudioGraph::invalidNode);
    CHECK (master != AudioGraph::invalidNode);
    CHECK_INT (g.nodeCount(), 3);

    CHECK (g.connect (s, gain));
    CHECK (g.connect (gain, master));
    g.setMasterNode (master);
    g.prepare (48000.0, 256);

    CHECK_INT (g.latencySamples(), 0);

    Stereo out (256);
    g.process (out.left.data(), out.right.data(), 256);

    CHECK (allEqual (out.left, 0.5f));
    CHECK (allEqual (out.right, 0.5f));
    CHECK_INT (sourcePtr->processCount, 1);
    CHECK_INT (masterPtr->lastNumSamples, 256);
}

// THE PDC case. Two parallel branches of different latency must land on the
// same sample at the summing point.
void case2_pdcParallelBranches()
{
    constexpr int blockSize = 256;
    constexpr int branchDelay = 100;

    AudioGraph g;

    auto source = std::make_unique<SourceNode> (1.0f, SourceNode::Mode::impulse);
    const NodeId s = g.addNode (std::move (source));
    const NodeId d = g.addNode (std::make_unique<DelayNode> (branchDelay));
    const NodeId m = g.addNode (std::make_unique<PassNode>());

    CHECK (g.connect (s, m)); // short branch
    CHECK (g.connect (s, d)); // long branch
    CHECK (g.connect (d, m));
    g.setMasterNode (m);
    g.prepare (48000.0, blockSize);

    Stereo out (blockSize);
    g.process (out.left.data(), out.right.data(), blockSize);

    const int peaks = countNonZero (out.left, 1.0e-9f);
    const int position = firstNonZero (out.left, 1.0e-9f);

    // One peak, not two peaks 100 samples apart.
    CHECK_INT (peaks, 1);
    CHECK_INT (position, branchDelay);

    // Both contributions landed on the same sample and summed.
    CHECK_NEAR (out.left[(std::size_t) branchDelay], 2.0f, 1.0e-6f);
    CHECK_NEAR (out.right[(std::size_t) branchDelay], 2.0f, 1.0e-6f);

    // Nothing leaked early: the short branch really was delayed.
    CHECK_NEAR (out.left[0], 0.0f, 1.0e-9f);
    CHECK_NEAR (out.left[(std::size_t) branchDelay - 1], 0.0f, 1.0e-9f);
    CHECK_NEAR (out.left[(std::size_t) branchDelay + 1], 0.0f, 1.0e-9f);

    CHECK (bitsEqual (out.left, out.right));

    CHECK_INT (g.latencySamples(), branchDelay);
}

// Latency must be the longest path, and compensation must work through a chain.
void case3_longestPath()
{
    constexpr int blockSize = 512;

    AudioGraph g;

    const NodeId s = g.addNode (std::make_unique<SourceNode> (1.0f, SourceNode::Mode::impulse));
    const NodeId a = g.addNode (std::make_unique<DelayNode> (50));
    const NodeId b = g.addNode (std::make_unique<DelayNode> (70));
    const NodeId m = g.addNode (std::make_unique<PassNode>());

    CHECK (g.connect (s, a));
    CHECK (g.connect (a, b));
    CHECK (g.connect (b, m));
    CHECK (g.connect (s, m)); // short parallel branch, must be delayed 120

    g.setMasterNode (m);
    g.prepare (48000.0, blockSize);

    CHECK_INT (g.latencySamples(), 120);

    Stereo out (blockSize);
    g.process (out.left.data(), out.right.data(), blockSize);

    CHECK_INT (countNonZero (out.left, 1.0e-9f), 1);
    CHECK_INT (firstNonZero (out.left, 1.0e-9f), 120);
    CHECK_NEAR (out.left[120], 2.0f, 1.0e-6f);
}

// A->B, A->C, B->D, C->D: fan-in sums, fan-out renders A once.
void case4_diamond()
{
    constexpr int blockSize = 128;

    AudioGraph g;

    auto source = std::make_unique<SourceNode> (1.0f);
    auto* sourcePtr = source.get();

    const NodeId a = g.addNode (std::move (source));
    auto gain = std::make_unique<GainNode2>();
    auto* gainPtr = gain.get();
    const NodeId b = g.addNode (std::move (gain));

    auto pass = std::make_unique<PassNode>();
    auto* passPtr = pass.get();
    const NodeId c = g.addNode (std::move (pass));

    auto master = std::make_unique<PassNode>();
    auto* masterPtr = master.get();
    const NodeId d = g.addNode (std::move (master));

    CHECK (g.connect (a, b));
    CHECK (g.connect (a, c));
    CHECK (g.connect (b, d));
    CHECK (g.connect (c, d));
    g.setMasterNode (d);
    g.prepare (48000.0, blockSize);

    Stereo out (blockSize);
    g.process (out.left.data(), out.right.data(), blockSize);

    // 1.0 * 2 (gain) + 1.0 (pass)
    CHECK_NEAR (out.left[0], 3.0f, 1.0e-6f);
    CHECK (allEqual (out.left, 3.0f));

    CHECK_INT (sourcePtr->processCount, 1);
    CHECK_INT (gainPtr->processCount, 1);
    CHECK_INT (passPtr->processCount, 1);
    CHECK_INT (masterPtr->processCount, 1);
}

// Cycles and duplicates are rejected without touching the graph.
void case5_cycleRejection()
{
    constexpr int blockSize = 64;

    AudioGraph g;

    const NodeId a = g.addNode (std::make_unique<SourceNode> (1.0f));
    const NodeId b = g.addNode (std::make_unique<PassNode>());
    const NodeId c = g.addNode (std::make_unique<PassNode>());

    CHECK (g.connect (a, b));
    CHECK (g.connect (b, c));

    // b -> a would close a cycle (a -> b -> a).
    CHECK (! g.connect (b, a));
    // c -> a closes the longer cycle a -> b -> c -> a.
    CHECK (! g.connect (c, a));
    // Self connection.
    CHECK (! g.connect (a, a));
    // Duplicate.
    CHECK (! g.connect (a, b));
    // Invalid ids.
    CHECK (! g.connect (AudioGraph::invalidNode, a));
    CHECK (! g.connect (a, 9999));

    g.setMasterNode (c);
    g.prepare (48000.0, blockSize);

    // The graph still processes after the rejected edges.
    Stereo out (blockSize);
    g.process (out.left.data(), out.right.data(), blockSize);
    CHECK (allEqual (out.left, 1.0f));
    CHECK (allEqual (out.right, 1.0f));

    // An invalid master id is ignored, not applied.
    g.setMasterNode (9999);
    CHECK_INT (g.latencySamples(), 0);
    g.process (out.left.data(), out.right.data(), blockSize);
    CHECK (allEqual (out.left, 1.0f));
}

void case6_silence()
{
    constexpr int blockSize = 32;

    // Empty graph.
    {
        AudioGraph g;
        g.prepare (44100.0, blockSize);
        CHECK_INT (g.nodeCount(), 0);
        CHECK_INT (g.latencySamples(), 0);

        Stereo out (blockSize);
        std::fill (out.left.begin(), out.left.end(), 42.0f);
        std::fill (out.right.begin(), out.right.end(), 42.0f);
        g.process (out.left.data(), out.right.data(), blockSize);

        CHECK (allEqual (out.left, 0.0f));
        CHECK (allEqual (out.right, 0.0f));
    }

    // Nodes but no master.
    {
        AudioGraph g;
        g.addNode (std::make_unique<SourceNode> (1.0f));
        g.prepare (44100.0, blockSize);

        Stereo out (blockSize);
        std::fill (out.left.begin(), out.left.end(), 42.0f);
        g.process (out.left.data(), out.right.data(), blockSize);
        CHECK (allEqual (out.left, 0.0f));
        CHECK (allEqual (out.right, 0.0f));
    }

    // Master cleared again.
    {
        AudioGraph g;
        const NodeId s = g.addNode (std::make_unique<SourceNode> (1.0f));
        g.setMasterNode (s);
        g.prepare (44100.0, blockSize);

        Stereo out (blockSize);
        g.process (out.left.data(), out.right.data(), blockSize);
        CHECK (allEqual (out.left, 1.0f));

        g.setMasterNode (AudioGraph::invalidNode);
        g.process (out.left.data(), out.right.data(), blockSize);
        CHECK (allEqual (out.left, 0.0f));
        CHECK_INT (g.latencySamples(), 0);
    }

    // Degenerate calls.
    {
        AudioGraph g;
        g.prepare (44100.0, blockSize);
        Stereo out (blockSize);
        g.process (out.left.data(), out.right.data(), 0);
        g.process (nullptr, nullptr, blockSize);
        CHECK (allEqual (out.left, 0.0f));
    }

    // process() before prepare() must not crash or read unallocated buffers.
    {
        AudioGraph g;
        const NodeId s = g.addNode (std::make_unique<SourceNode> (1.0f));
        g.setMasterNode (s);

        Stereo out (blockSize);
        std::fill (out.left.begin(), out.left.end(), 42.0f);
        g.process (out.left.data(), out.right.data(), blockSize);
        CHECK (allEqual (out.left, 0.0f));
    }
}

void case7_noDriftOverManyBlocks()
{
    constexpr int blockSize = 64;

    // Plain chain: exact constant, forever.
    {
        AudioGraph g;
        const NodeId s = g.addNode (std::make_unique<SourceNode> (0.25f));
        const NodeId m = g.addNode (std::make_unique<PassNode>());
        CHECK (g.connect (s, m));
        g.setMasterNode (m);
        g.prepare (48000.0, blockSize);

        Stereo out (blockSize);
        Stereo first (blockSize);
        bool stable = true;

        for (int i = 0; i < 1000; ++i)
        {
            std::fill (out.left.begin(), out.left.end(), 0.0f);
            std::fill (out.right.begin(), out.right.end(), 0.0f);
            g.process (out.left.data(), out.right.data(), blockSize);

            if (i == 0)
                first = out;
            else
                stable = stable && bitsEqual (out.left, first.left)
                                && bitsEqual (out.right, first.right);

            if (! allEqual (out.left, 0.25f))
                stable = false;
        }

        CHECK (stable);
    }

    // With PDC in the graph: same, after the delay line has filled.
    {
        AudioGraph g;
        const NodeId s = g.addNode (std::make_unique<SourceNode> (0.5f));
        const NodeId d = g.addNode (std::make_unique<DelayNode> (32));
        const NodeId m = g.addNode (std::make_unique<PassNode>());
        CHECK (g.connect (s, m));
        CHECK (g.connect (s, d));
        CHECK (g.connect (d, m));
        g.setMasterNode (m);
        g.prepare (48000.0, blockSize);

        Stereo out (blockSize);
        Stereo reference (blockSize);
        bool captured = false;
        bool stable = true;

        for (int i = 0; i < 1000; ++i)
        {
            g.process (out.left.data(), out.right.data(), blockSize);

            // 2 blocks is enough for both branches (32 samples) to be live.
            if (i == 2)
            {
                reference = out;
                captured = true;
            }
            else if (captured && i > 2)
            {
                stable = stable && bitsEqual (out.left, reference.left)
                                && bitsEqual (out.right, reference.right);
            }
        }

        CHECK (captured);
        CHECK (stable);
        CHECK (allEqual (out.left, 1.0f)); // 0.5 + 0.5
    }
}

// Block-size independence: sample-accurate summing and delay must not depend
// on how the caller chops the stream.
void case8_blockSizeIndependence()
{
    constexpr int total = 512;
    constexpr int branchDelay = 37;

    std::vector<float> referenceL, referenceR;

    const int sizes[] = { 1, 7, 64, 128, 512 };

    for (int size : sizes)
    {
        AudioGraph g;
        const NodeId s = g.addNode (std::make_unique<SourceNode> (0.125f, SourceNode::Mode::ramp));
        const NodeId d = g.addNode (std::make_unique<DelayNode> (branchDelay));
        const NodeId m = g.addNode (std::make_unique<PassNode>());
        CHECK (g.connect (s, m));
        CHECK (g.connect (s, d));
        CHECK (g.connect (d, m));
        g.setMasterNode (m);
        g.prepare (48000.0, size);

        Stereo out (total);

        for (int offset = 0; offset < total; offset += size)
        {
            const int n = std::min (size, total - offset);
            g.process (out.left.data() + offset, out.right.data() + offset, n);
        }

        if (referenceL.empty())
        {
            referenceL = out.left;
            referenceR = out.right;
            CHECK_INT (g.latencySamples(), branchDelay);
        }
        else
        {
            CHECK (bitsEqual (out.left, referenceL));
            CHECK (bitsEqual (out.right, referenceR));
        }
    }
}

// Null test: with no latency and nothing doing gain, the graph output is a
// bit-identical copy of the source.
void case9_nullChain()
{
    constexpr int blockSize = 128;
    constexpr int total = 512;

    AudioGraph g;
    const NodeId s = g.addNode (std::make_unique<SourceNode> (0.125f, SourceNode::Mode::ramp));
    const NodeId p1 = g.addNode (std::make_unique<PassNode>());
    const NodeId p2 = g.addNode (std::make_unique<PassNode>());
    const NodeId m = g.addNode (std::make_unique<PassNode>());

    CHECK (g.connect (s, p1));
    CHECK (g.connect (p1, p2));
    CHECK (g.connect (p2, m));
    g.setMasterNode (m);
    g.prepare (48000.0, blockSize);

    Stereo out (total);
    for (int offset = 0; offset < total; offset += blockSize)
        g.process (out.left.data() + offset, out.right.data() + offset, blockSize);

    bool identical = true;
    for (int i = 0; i < total; ++i)
    {
        const float expected = rampAt (0.125f, i);
        identical = identical && out.left[(std::size_t) i] == expected
                              && out.right[(std::size_t) i] == expected;
    }

    CHECK (identical);
    CHECK_INT (g.latencySamples(), 0);
}

// Dead nodes are not rendered and do not leak into the output.
void case10_deadNodes()
{
    constexpr int blockSize = 64;

    AudioGraph g;

    const NodeId liveId = g.addNode (std::make_unique<SourceNode> (0.75f));

    auto dead = std::make_unique<SourceNode> (100.0f);
    auto* deadPtr = dead.get();
    const NodeId deadId = g.addNode (std::move (dead));

    // A second dead node that is connected, but not to anything the master
    // depends on.
    auto deadTail = std::make_unique<PassNode>();
    auto* deadTailPtr = deadTail.get();
    const NodeId deadTailId = g.addNode (std::move (deadTail));
    CHECK (g.connect (deadId, deadTailId));

    const NodeId m = g.addNode (std::make_unique<PassNode>());
    CHECK (g.connect (liveId, m));

    g.setMasterNode (m);
    g.prepare (48000.0, blockSize);

    Stereo out (blockSize);
    g.process (out.left.data(), out.right.data(), blockSize);

    CHECK_INT (deadPtr->processCount, 0);
    CHECK_INT (deadTailPtr->processCount, 0);
    CHECK (allEqual (out.left, 0.75f));

    // Sanity: the dead pair is still a valid subgraph, not removed.
    CHECK_INT (g.nodeCount(), 4);
}

// Latency must be read after the nodes were prepared.
void case11_latencyAfterPrepare()
{
    constexpr int blockSize = 128;

    AudioGraph g;

    const NodeId s = g.addNode (std::make_unique<SourceNode> (1.0f, SourceNode::Mode::impulse));
    const NodeId lat = g.addNode (std::make_unique<RateLatencyNode> (96, 96));
    const NodeId m = g.addNode (std::make_unique<PassNode>());

    CHECK (g.connect (s, lat));
    CHECK (g.connect (lat, m));
    CHECK (g.connect (s, m));
    g.setMasterNode (m);

    // Before prepare the node reports nothing: the graph must not invent it.
    CHECK_INT (g.latencySamples(), 0);

    g.prepare (48000.0, blockSize);

    CHECK_INT (g.latencySamples(), 96);

    Stereo out (blockSize);
    g.process (out.left.data(), out.right.data(), blockSize);

    CHECK_INT (countNonZero (out.left, 1.0e-9f), 1);
    CHECK_INT (firstNonZero (out.left, 1.0e-9f), 96);
    CHECK_NEAR (out.left[96], 2.0f, 1.0e-6f);
}

void case12_nodePoolGrows()
{
    AudioGraph g;

    for (int i = 0; i < AudioGraph::maxNodes; ++i)
        CHECK (g.addNode (std::make_unique<PassNode>()) != AudioGraph::invalidNode);

    CHECK_INT (g.nodeCount(), AudioGraph::maxNodes);
    CHECK_INT (g.nodeCapacity(), AudioGraph::maxNodes);

    // Passing the initial pool grows it instead of refusing the node (no
    // track/insert cap, ADR 0097).
    CHECK (g.addNode (std::make_unique<PassNode>()) != AudioGraph::invalidNode);
    CHECK_INT (g.nodeCount(), AudioGraph::maxNodes + 1);
    CHECK (g.nodeCapacity() > AudioGraph::maxNodes);

    CHECK_INT (g.addNode (nullptr), AudioGraph::invalidNode);
    CHECK_INT (g.nodeCount(), AudioGraph::maxNodes + 1);
}

void case13_topologyChangeAfterPrepare()
{
    constexpr int blockSize = 64;

    AudioGraph g;

    const NodeId s = g.addNode (std::make_unique<SourceNode> (0.25f));
    const NodeId m = g.addNode (std::make_unique<PassNode>());
    CHECK (g.connect (s, m));
    g.setMasterNode (m);
    g.prepare (48000.0, blockSize);

    Stereo out (blockSize);
    g.process (out.left.data(), out.right.data(), blockSize);
    CHECK (allEqual (out.left, 0.25f));

    // A node wired in after prepare() must be usable without another prepare:
    // it has no buffers, and a latency-reporting node also needs a fresh PDC
    // delay line on the existing edge.
    const NodeId d = g.addNode (std::make_unique<DelayNode> (10));
    CHECK (d != AudioGraph::invalidNode);
    CHECK (g.connect (s, d));
    CHECK (g.connect (d, m));

    CHECK_INT (g.latencySamples(), 10);

    g.process (out.left.data(), out.right.data(), blockSize);

    // Both branches alive and aligned: the direct one is compensated by 10.
    for (int i = 0; i < 10; ++i)
        CHECK_NEAR (out.left[(std::size_t) i], 0.0f, 1.0e-9f);

    for (int i = 10; i < blockSize; ++i)
        CHECK_NEAR (out.left[(std::size_t) i], 0.5f, 1.0e-6f);
}

// Handing a node to another graph: it comes back whole, the graph stops
// rendering (a released node must never be processed again), and a second ask
// for the same slot is a no-op.
void case14_releaseNode()
{
    constexpr int blockSize = 64;

    AudioGraph g;

    auto source = std::make_unique<SourceNode> (0.5f);
    auto* sourcePtr = source.get();
    const NodeId s = g.addNode (std::move (source));
    const NodeId m = g.addNode (std::make_unique<PassNode>());
    CHECK (g.connect (s, m));
    g.setMasterNode (m);
    g.prepare (48000.0, blockSize);

    Stereo out (blockSize);
    g.process (out.left.data(), out.right.data(), blockSize);
    CHECK (allEqual (out.left, 0.5f));

    auto released = g.releaseNode (s);
    CHECK (released.get() == sourcePtr);
    CHECK_INT (g.nodeCount(), 1);

    // The node is gone from the graph: process() renders silence, and the node
    // itself is not called again.
    std::fill (out.left.begin(), out.left.end(), 42.0f);
    std::fill (out.right.begin(), out.right.end(), 42.0f);
    g.process (out.left.data(), out.right.data(), blockSize);
    CHECK (allEqual (out.left, 0.0f));
    CHECK (allEqual (out.right, 0.0f));
    CHECK_INT (sourcePtr->processCount, 1);

    // Already released, invalid, and out-of-range ids give nothing back.
    CHECK (g.releaseNode (s) == nullptr);
    CHECK (g.releaseNode (AudioGraph::invalidNode) == nullptr);
    CHECK (g.releaseNode (9999) == nullptr);
    CHECK_INT (g.nodeCount(), 1);
}

} // namespace

int main()
{
    struct Entry { const char* name; void (*fn)(); };

    const Entry entries[] = {
        { "1 source->gain2->master",        case1_sourceGainMaster },
        { "2 PDC parallel branches",        case2_pdcParallelBranches },
        { "3 latency is the longest path",  case3_longestPath },
        { "4 diamond fan-in/fan-out",       case4_diamond },
        { "5 cycle rejection",              case5_cycleRejection },
        { "6 empty graph silence",          case6_silence },
        { "7 no drift over 1000 blocks",    case7_noDriftOverManyBlocks },
        { "8 block-size independence",      case8_blockSizeIndependence },
        { "9 null chain bit-exact",         case9_nullChain },
        { "10 dead nodes",                  case10_deadNodes },
        { "11 latency read after prepare",  case11_latencyAfterPrepare },
        { "12 node pool grows",             case12_nodePoolGrows },
        { "13 topology change post-prepare", case13_topologyChangeAfterPrepare },
        { "14 release a node",               case14_releaseNode },
    };

    for (const Entry& e : entries)
    {
        g_case = e.name;
        e.fn();
    }

    std::printf ("graph_unit: %d checks, %d failures\n", g_checks, g_failures);

    if (g_checks < 60)
    {
        std::printf ("graph_unit: suspiciously few assertions (%d)\n", g_checks);
        return 2;
    }

    return g_failures == 0 ? 0 : 1;
}
