#include "phree/graph/AudioGraph.h"

#include <vector>

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace phree::graph
{

namespace
{
// Absurd latency reported by a buggy node would otherwise turn into a huge
// allocation. ~23 s at 44.1 kHz; no real plug-in is close.
constexpr int maxCompensationSamples = 1 << 20;

// A plain loop over non-aliasing buffers: the compiler vectorises it with the
// x64 baseline (SSE2), so no CPU feature check is needed. Each sample is one
// add, so the result is the same at any vector width.
inline void sumStereoZeroDelay (float* __restrict dl, float* __restrict dr,
                                const float* __restrict sl, const float* __restrict sr,
                                int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
    {
        dl[i] += sl[i];
        dr[i] += sr[i];
    }
}
} // namespace

NodeId AudioGraph::addNode (std::unique_ptr<engine::AudioNode> node)
{
    if (node == nullptr)
        return invalidNode;

    int slot = -1;
    for (int i = 0; i < (int) slots_.size(); ++i)
    {
        if (! slots_[i].node) { slot = i; break; }
    }

    // The pool grows on the message thread instead of refusing the node, so a
    // project is not capped by the initial 1024 slots. Never concurrent with
    // process(): addNode() is a message-thread call.
    if (slot < 0)
    {
        slot = (int) slots_.size();
        slots_.resize (slots_.size() * 2);
        order_.resize (slots_.size(), 0);
    }

    Slot& s = slots_[slot];
    s.node = std::move (node);
    s.firstIn = -1;
    s.firstOut = -1;
    s.outLatency = 0;
    s.left.clear();
    s.right.clear();

    // A node added after prepare() must be renderable immediately: the host
    // does not re-prepare just because the topology grew. Still off the audio
    // thread, so allocating here is fine.
    if (prepared_)
    {
        s.left.assign (static_cast<std::size_t> (maxBlockSize_), 0.0f);
        s.right.assign (static_cast<std::size_t> (maxBlockSize_), 0.0f);
        s.node->prepare (sampleRate_, maxBlockSize_);
        s.node->reset();
    }

    ++nodeCount_;

    // prepare() rebuilds once everything is wired; before that the order is unused.
    if (prepared_)
        rebuild();

    return static_cast<NodeId> (slot) + 1;
}

std::unique_ptr<engine::AudioNode> AudioGraph::releaseNode (NodeId id) noexcept
{
    const int slot = slotIndex (id);

    if (slot < 0 || ! slots_[slot].node)
        return nullptr;

    --nodeCount_;
    orderCount_ = 0;   // process() now outputs silence and reads no node
    return std::move (slots_[slot].node);
}

bool AudioGraph::connect (NodeId from, NodeId to)
{
    const int f = slotIndex (from);
    const int t = slotIndex (to);

    if (f < 0 || t < 0 || f == t)
        return false;

    if (! slots_[f].node || ! slots_[t].node)
        return false;

    // Duplicate?
    for (int e = slots_[t].firstIn; e != -1; e = edges_[e].nextIn)
    {
        if (edges_[e].from == f)
            return false;
    }

    if (edgeCount_ >= (int) edges_.size())
        edges_.resize (edges_.size() * 2);

    // Cycle check before any mutation: from -> to closes a cycle iff from is
    // already reachable from to.
    if (hasPath (t, f))
        return false;

    Edge& e = edges_[edgeCount_];
    e = Edge {};
    e.from = f;
    e.to = t;
    e.nextIn = slots_[t].firstIn;
    e.nextOut = slots_[f].firstOut;
    slots_[t].firstIn = edgeCount_;
    slots_[f].firstOut = edgeCount_;
    ++edgeCount_;

    if (prepared_)
        rebuild();

    return true;
}

void AudioGraph::setMasterNode (NodeId node)
{
    if (node == invalidNode)
    {
        master_ = -1;
    }
    else
    {
        const int m = slotIndex (node);
        if (m < 0 || ! slots_[m].node)
            return; // invalid id: leave the graph as it was
        master_ = m;
    }

    if (prepared_)
        rebuild();
}

void AudioGraph::prepare (double sampleRate, int maxBlockSize)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    maxBlockSize_ = maxBlockSize > 0 ? maxBlockSize : 0;
    prepared_ = maxBlockSize_ > 0;

    const std::size_t frames = static_cast<std::size_t> (maxBlockSize_);

    for (Slot& s : slots_)
    {
        if (! s.node)
            continue;

        s.left.assign (frames, 0.0f);
        s.right.assign (frames, 0.0f);

        s.node->prepare (sampleRate_, maxBlockSize_);
    }

    // After prepare(): latencySamples() is only guaranteed fresh at this point.
    rebuild();
    reset();
}

void AudioGraph::reset() noexcept
{
    for (Slot& s : slots_)
    {
        if (s.node)
            s.node->reset();

        std::fill (s.left.begin(), s.left.end(), 0.0f);
        std::fill (s.right.begin(), s.right.end(), 0.0f);
    }

    for (int i = 0; i < edgeCount_; ++i)
    {
        Edge& e = edges_[i];
        std::fill (e.left.begin(), e.left.end(), 0.0f);
        std::fill (e.right.begin(), e.right.end(), 0.0f);
        e.writePos = 0;
    }
}

void AudioGraph::process (float* left, float* right, int numSamples) noexcept
{
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;

    if (! prepared_ || orderCount_ == 0)
    {
        silence (left, right, numSamples);
        return;
    }

    // The contract guarantees numSamples <= maxBlockSize; clamping keeps a
    // contract violation from overrunning the preallocated buffers.
    const int num = std::min (numSamples, maxBlockSize_);
    const std::size_t numBytes = static_cast<std::size_t> (num) * sizeof (float);

    for (int k = 0; k < orderCount_; ++k)
    {
        Slot& s = slots_[order_[k]];

        std::memset (s.left.data(), 0, numBytes);
        std::memset (s.right.data(), 0, numBytes);

        for (int e = s.firstIn; e != -1; e = edges_[e].nextIn)
        {
            Edge& edge = edges_[e];
            sumEdge (edge, slots_[edge.from], s, num);
        }

        float* channels[2] = { s.left.data(), s.right.data() };
        s.node->process (channels, 2, num);
    }

    const Slot& master = slots_[master_];
    std::memcpy (left, master.left.data(), numBytes);
    std::memcpy (right, master.right.data(), numBytes);

    if (num < numSamples)
    {
        const std::size_t tailBytes = static_cast<std::size_t> (numSamples - num) * sizeof (float);
        std::memset (left + num, 0, tailBytes);
        std::memset (right + num, 0, tailBytes);
    }
}

void AudioGraph::sumEdge (Edge& edge, const Slot& src, Slot& dst, int numSamples) noexcept
{
    const float* __restrict sl = src.left.data();
    const float* __restrict sr = src.right.data();
    float* __restrict dl = dst.left.data();
    float* __restrict dr = dst.right.data();

    // An unsized line can only happen if the graph was never prepared; summing
    // directly is wrong (no compensation) but never reads out of bounds.
    if (edge.delay <= 0 || edge.left.empty())
    {
        sumStereoZeroDelay (dl, dr, sl, sr, numSamples);
        return;
    }

    float* __restrict lineL = edge.left.data();
    float* __restrict lineR = edge.right.data();

    const std::uint32_t mask = edge.mask;
    const std::uint32_t back = static_cast<std::uint32_t> (edge.delay);
    std::uint32_t w = edge.writePos;

    if (numSamples <= 8)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            lineL[w] = sl[i];
            lineR[w] = sr[i];

            const std::uint32_t r = (w - back) & mask;
            dl[i] += lineL[r];
            dr[i] += lineR[r];

            w = (w + 1) & mask;
        }
        edge.writePos = w;
        return;
    }

    int i = 0;
    while (i < numSamples)
    {
        const int maxChunk = std::min (numSamples - i, static_cast<int> (back));
        const std::uint32_t r = (w - back) & mask;
        const std::uint32_t capacity = mask + 1;
        const std::uint32_t spaceW = capacity - w;
        const std::uint32_t spaceR = capacity - r;
        const int chunk = std::min ({ maxChunk, static_cast<int> (spaceW), static_cast<int> (spaceR) });

        sumStereoZeroDelay (dl + i, dr + i, lineL + r, lineR + r, chunk);

        const std::size_t chunkBytes = static_cast<std::size_t> (chunk) * sizeof (float);
        std::memcpy (lineL + w, sl + i, chunkBytes);
        std::memcpy (lineR + w, sr + i, chunkBytes);

        w = (w + static_cast<std::uint32_t> (chunk)) & mask;
        i += chunk;
    }

    edge.writePos = w;
}

bool AudioGraph::hasPath (int from, int to) const noexcept
{
    if (from == to)
        return true;

    std::vector<char> visited (slots_.size(), 0);
    std::vector<int> stack (slots_.size(), 0);

    int top = 0;
    visited[from] = 1;
    stack[top++] = from;

    while (top > 0)
    {
        const int n = stack[--top];

        for (int e = slots_[n].firstOut; e != -1; e = edges_[e].nextOut)
        {
            const int t = edges_[e].to;

            if (t == to)
                return true;

            if (! visited[t])
            {
                visited[t] = 1;
                stack[top++] = t; // each node is pushed at most once
            }
        }
    }

    return false;
}

void AudioGraph::sizeEdgeLine (Edge& edge)
{
    if (edge.delay <= 0)
    {
        if (! edge.left.empty())
        {
            edge.left.clear();
            edge.right.clear();
        }

        edge.mask = 0;
        edge.writePos = 0;
        return;
    }

    std::size_t n = 1;
    while (static_cast<int> (n) <= edge.delay)
        n <<= 1;

    if (edge.left.size() != n)
    {
        edge.left.assign (n, 0.0f);
        edge.right.assign (n, 0.0f);
        edge.writePos = 0;
    }

    edge.mask = static_cast<std::uint32_t> (n - 1);
}

void AudioGraph::rebuild()
{
    orderCount_ = 0;
    totalLatency_ = 0;

    for (Slot& s : slots_)
        s.outLatency = 0;

    // Stale compensation must never survive a topology change.
    for (int i = 0; i < edgeCount_; ++i)
        edges_[i].delay = 0;

    if (master_ < 0 || ! slots_[master_].node)
    {
        for (int i = 0; i < edgeCount_; ++i)
            sizeEdgeLine (edges_[i]);

        return;
    }

    // Reverse reachability from the master: everything else is dead and must
    // not be rendered.
    std::vector<char> active (slots_.size(), 0);
    std::vector<int> stack (slots_.size(), 0);

    int top = 0;
    active[master_] = 1;
    stack[top++] = master_;

    while (top > 0)
    {
        const int n = stack[--top];

        for (int e = slots_[n].firstIn; e != -1; e = edges_[e].nextIn)
        {
            const int f = edges_[e].from;

            if (! active[f])
            {
                active[f] = 1;
                stack[top++] = f;
            }
        }
    }

    // Kahn's algorithm over the active subgraph. Cycles are rejected in
    // connect(), so this cannot stall; if it ever does, the partial order is
    // still topologically valid and nothing downstream is corrupted.
    std::vector<int> indegree (slots_.size(), 0);
    std::vector<int> queue (slots_.size(), 0);

    int activeCount = 0;
    for (int i = 0; i < (int) slots_.size(); ++i)
    {
        if (! active[i])
            continue;

        ++activeCount;

        int indeg = 0;
        for (int e = slots_[i].firstIn; e != -1; e = edges_[e].nextIn)
            ++indeg;

        indegree[i] = indeg;
    }

    int head = 0;
    int tail = 0;

    for (int i = 0; i < (int) slots_.size(); ++i)
    {
        if (active[i] && indegree[i] == 0)
            queue[tail++] = i;
    }

    while (head < tail)
    {
        const int n = queue[head++];
        order_[orderCount_++] = n;

        for (int e = slots_[n].firstOut; e != -1; e = edges_[e].nextOut)
        {
            const int t = edges_[e].to;

            if (! active[t])
                continue;

            if (--indegree[t] == 0)
                queue[tail++] = t;
        }
    }

    // Latency propagation in topological order. inLatency is the longest
    // latency arriving at this node; every shorter branch is delayed by the
    // difference so all inputs are sample-aligned before the node processes.
    for (int k = 0; k < orderCount_; ++k)
    {
        Slot& s = slots_[order_[k]];

        int inLatency = 0;
        for (int e = s.firstIn; e != -1; e = edges_[e].nextIn)
            inLatency = std::max (inLatency, slots_[edges_[e].from].outLatency);

        for (int e = s.firstIn; e != -1; e = edges_[e].nextIn)
        {
            Edge& edge = edges_[e];
            int delay = inLatency - slots_[edge.from].outLatency;

            if (delay > maxCompensationSamples)
                delay = maxCompensationSamples;

            edge.delay = delay < 0 ? 0 : delay;
        }

        const int own = s.node->latencySamples();
        s.outLatency = inLatency + (own > 0 ? own : 0);
    }

    if (orderCount_ > 0)
        totalLatency_ = slots_[master_].outLatency;

    for (int i = 0; i < edgeCount_; ++i)
        sizeEdgeLine (edges_[i]);
}

} // namespace phree::graph
