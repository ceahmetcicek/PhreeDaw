#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "phree/engine/AudioNode.h"

namespace phree::graph
{

/// Graph-local node handle. 0 is "none".
using NodeId = std::uint32_t;

/**
    Directed acyclic audio graph with plug-in delay compensation.

    Topology
    --------
    Every node owns one preallocated stereo buffer. In topological order each
    node's buffer is zeroed, its inputs are summed into it (delayed for PDC
    where needed), and then the node processes that buffer in place. Fan-out is
    therefore free: a producer runs once and every consumer reads the same
    buffer. Fan-in sums instead of overwriting. Nodes not reachable from the
    master are never processed.

    Plug-in delay compensation
    --------------------------
    A node's output latency is its own reported latency plus the longest
    latency among its inputs. At every summing point the shorter input branches
    are delayed by the difference, so all contributions stay sample-aligned.
    Compensation lives on the edge, not on the node, so a node reporting latency
    is not second-guessed. latencySamples() is the longest path through the
    active graph, including the master's own latency; that number goes to the
    host, it is never "fixed" inside the graph.

    Threading contract
    ------------------
      - addNode(), connect(), setMasterNode(), prepare(): message thread. These
        allocate (pool sizing, delay lines) and must never run on the audio
        thread. They also mutate the topology the audio thread walks, so the
        caller must not run them concurrently with process() — serialize them
        the way the engine already serializes structural changes (suspend the
        callback, or hand the change to process() through the queue). The graph
        deliberately takes no lock.
      - reset(): may be called on the audio thread. No allocation.
      - process(): audio thread. No allocation, no locks, no I/O, no exceptions,
        no std::function, bounded time — O(active nodes + active edges) plus the
        sample loops. Everything it touches is sized in prepare().

    The graph itself has no event/transport notion: it renders whole blocks.
    Sample-accurate scheduling of events belongs to the nodes and the engine.
*/
class AudioGraph
{
public:
    static constexpr NodeId invalidNode = 0;

    /// Initial pool sizes. addNode()/connect() grow the pools on demand (both
    /// are message-thread calls, never the audio thread), so track and insert
    /// counts are not capped by these; process() still never allocates.
    static constexpr int maxNodes = 1024;
    static constexpr int maxEdges = 4096;

    AudioGraph() = default;
    ~AudioGraph() = default;

    AudioGraph (const AudioGraph&) = delete;
    AudioGraph& operator= (const AudioGraph&) = delete;

    /// Takes ownership of the node. Returns invalidNode if the node is null or
    /// the pool is exhausted. Message thread.
    NodeId addNode (std::unique_ptr<engine::AudioNode> node);

    /// Message thread, never while process() can run. Gives a node back to the
    /// caller, for handing it to the next graph. The graph renders silence from
    /// here on and may only be destroyed.
    [[nodiscard]] std::unique_ptr<engine::AudioNode> releaseNode (NodeId id) noexcept;

    /// Adds the edge from -> to. Returns false, leaving the graph untouched, if
    /// either id is invalid, the connection already exists, the edge pool is
    /// full, or the edge would close a cycle (directly or indirectly).
    /// Message thread.
    bool connect (NodeId from, NodeId to);

    /// The node whose output leaves the graph. invalidNode means "no master",
    /// which renders silence. Message thread.
    void setMasterNode (NodeId node);

    /// Calls AudioNode::prepare() on every node, then reads latencySamples()
    /// and sizes the PDC delay lines. Order matters: latency in samples is
    /// usually sample-rate dependent, so the topology is rebuilt *after* the
    /// nodes have been prepared. Message thread, allocates.
    void prepare (double sampleRate, int maxBlockSize);

    /// Clears node state, node buffers and delay lines. Safe on the audio
    /// thread: no allocation, no locks.
    void reset() noexcept;

    /// Audio thread. Writes numSamples of stereo output; silence if there is no
    /// master or nothing is prepared. Never allocates.
    void process (float* left, float* right, int numSamples) noexcept;

    /// Longest path latency in samples through the active graph, including the
    /// master's own latency. 0 when there is no master. Message thread.
    int latencySamples() const noexcept { return totalLatency_; }

    int nodeCount() const noexcept { return nodeCount_; }
    int nodeCapacity() const noexcept { return (int) slots_.size(); }
    int edgeCapacity() const noexcept { return (int) edges_.size(); }

private:
    struct Edge
    {
        int from = -1;
        int to = -1;

        /// PDC delay applied on this edge, in samples. 0 means "sum directly".
        int delay = 0;

        // Intrusive adjacency: an edge lives in its source's out-list and in
        // its destination's in-list.
        int nextOut = -1;
        int nextIn = -1;

        // Circular PDC delay line. Ring size is a power of two > delay, so the
        // read index never collides with the write index. Sized in prepare()
        // (and on topology change), never in process().
        std::uint32_t mask = 0;
        std::uint32_t writePos = 0;
        std::vector<float> left;
        std::vector<float> right;
    };

    struct Slot
    {
        std::unique_ptr<engine::AudioNode> node;
        int firstIn = -1;
        int firstOut = -1;

        /// Latency of this node's output relative to the graph input: the
        /// longest input latency plus the node's own reported latency.
        int outLatency = 0;

        // Sized to maxBlockSize in prepare().
        std::vector<float> left;
        std::vector<float> right;
    };

    int slotIndex (NodeId id) const noexcept
    {
        return (id == invalidNode || id > static_cast<NodeId> (slots_.size())) ? -1 : static_cast<int> (id) - 1;
    }

    /// Recomputes reverse reachability, topological order, per-node latencies
    /// and per-edge PDC delays, then (re)sizes the delay lines. Off the audio
    /// thread: may allocate. No-op-safe when the graph is empty.
    void rebuild();

    /// Forward reachability over committed edges. Used by connect() for cycle
    /// rejection before anything is mutated.
    bool hasPath (int from, int to) const noexcept;

    /// Sizes one PDC delay line to match edge.delay. Allocation only when the
    /// required size changed; content is preserved otherwise.
    static void sizeEdgeLine (Edge& edge);

    /// Adds src into dst, going through the edge's delay line when delay > 0.
    void sumEdge (Edge& edge, const Slot& src, Slot& dst, int numSamples) noexcept;

    static void silence (float* left, float* right, int numSamples) noexcept
    {
        if (numSamples > 0)
        {
            const std::size_t bytes = static_cast<std::size_t> (numSamples) * sizeof (float);
            if (left != nullptr)
                std::memset (left, 0, bytes);
            if (right != nullptr)
                std::memset (right, 0, bytes);
        }
    }

    // Pools start at maxNodes/maxEdges and only grow from message-thread
    // calls (addNode/connect), never while process() runs, so the audio thread
    // never allocates through them (AGENTS.md rule 1).
    std::vector<Slot> slots_ = std::vector<Slot> ((std::size_t) maxNodes);
    std::vector<Edge> edges_ = std::vector<Edge> ((std::size_t) maxEdges);
    std::vector<int> order_ = std::vector<int> ((std::size_t) maxNodes, 0);

    int orderCount_ = 0;
    int edgeCount_ = 0;
    int nodeCount_ = 0;
    int master_ = -1;
    int totalLatency_ = 0;
    double sampleRate_ = 44100.0;
    int maxBlockSize_ = 0;
    bool prepared_ = false;
};

} // namespace phree::graph
