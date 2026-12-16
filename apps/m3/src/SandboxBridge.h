#pragma once

#include "NoteInstrument.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace phree::m3::sandbox
{

/// One bridge block is short so the graph can split any process() call into
/// these without quantising notes (AGENTS.md rule 3 keeps working inside the
/// hosted plugin, which gets MIDI offsets).
inline constexpr int kBlockSamples = 512;

/// Power-of-two sample ring. Must exceed latency + the largest process() call;
/// 65536 covers a max block of 16384 with plenty of margin.
inline constexpr int kRingSamples = 65536;

/// Fixed event queue. A stalled host drops events rather than stalling audio.
inline constexpr int kEventCapacity = 4096;

inline constexpr std::size_t kDescriptionCapacity = 64u * 1024u;
inline constexpr std::size_t kStateCapacity = 4u * 1024u * 1024u;
inline constexpr int kMaxBridgeDelay = 16384;

inline constexpr std::uint32_t kMagic = 0x50485253;   // "PHRS"
inline constexpr std::uint32_t kVersion = 3;   // 3: parameter list + automation events

enum class EventKind : std::uint8_t
{
    noteOn = 1,
    noteOff = 2,
    allNotesOff = 3
};

/// Absolute sample positions in the arrangement timeline. The host consumes
/// only events below the published input head, so a block is complete when it
/// becomes visible.
struct Event
{
    std::uint64_t sample = 0;
    std::uint32_t generation = 0;
    std::uint8_t kind = 0;
    std::uint8_t pitch = 0;
    std::uint8_t velocity = 0;
    std::uint8_t reserved = 0;
};

static_assert (sizeof (Event) == 16);

/// One automatable plugin parameter, published by the host before helperReady.
/// Names are NUL-terminated inside the fixed buffers.
inline constexpr int kParamCapacity = 512;
inline constexpr int kParamEventCapacity = 4096;
inline constexpr int kParamNameBytes = 64;
inline constexpr int kParamUnitBytes = 24;

struct ParamInfo
{
    float defaultValue = 0.0f;
    float reserved = 0.0f;
    char name[kParamNameBytes] {};
    char unit[kParamUnitBytes] {};
};

/// A normalised parameter value at an absolute stream sample. Kept in its own
/// queue so an 8-bit note event never has to carry a 32-bit value or index.
struct ParamEvent
{
    std::uint64_t sample = 0;
    std::uint32_t generation = 0;
    std::uint32_t index = 0;
    float value = 0.0f;
    std::uint32_t reserved = 0;
};

static_assert (sizeof (ParamEvent) == 24);

/**
    Shared layout. Plain integers accessed through std::atomic_ref, so it is
    valid in a memory-mapped file created by another process (no C++ object
    construction is assumed on the host side).

    Direction summary:
      main   -> host : inputHead, events, generation, stateRequest, editor*
      host   -> main : outputHead, helperGeneration, pluginLatency, stateDone,
                       helperReady/helperFailed, heartbeat
*/
struct Shared
{
    std::uint32_t magic;
    std::uint32_t version;
    std::uint32_t sampleRate;
    std::uint32_t maxBlock;

    std::uint32_t helperReady;      // 1 after the plugin is prepared
    std::uint32_t helperFailed;     // 1 with errorMessage filled in
    std::uint32_t helperGeneration; // generation the ring currently holds
    std::uint32_t pluginLatency;    // samples, constant after prepare
    std::uint32_t quit;             // main asks the host to exit

    std::uint64_t inputHead;        // timeline samples whose events are complete
    std::uint64_t outputHead;       // timeline samples rendered into the ring
    std::uint64_t heartbeat;        // bumped per rendered block (stall detection)

    std::uint32_t eventWrite;       // free-running producer index
    std::uint32_t eventRead;        // free-running consumer index
    std::uint32_t generation;       // bumped on seek/reset
    std::uint32_t underruns;        // main could not read in time
    std::uint64_t generationStart;  // timeline position the new generation begins at

    std::uint32_t stateRequest;     // main increments to ask for a chunk
    std::uint32_t stateDone;        // host copies the request when written
    std::uint32_t stateSize;
    std::uint32_t editorOpen;       // 0 closed, 1 open
    std::uint32_t editorRequest;    // main increments per request
    std::uint32_t editorHandled;    // host copies the request when applied

    std::uint32_t descriptionSize;
    std::uint32_t initialised;      // main wrote description + state
    std::uint32_t testCrashAfterBlocks;   // fake host only: exit after N blocks
    char errorMessage[256];

    char description[kDescriptionCapacity];
    char state[kStateCapacity];
    Event events[kEventCapacity];

    /// Automation (main -> host). paramCount/params are written once before
    /// helperReady; the event queue follows the same free-running ring rules
    /// as `events`.
    std::uint32_t paramCount;
    std::uint32_t paramWrite;
    std::uint32_t paramRead;
    ParamInfo params[kParamCapacity];
    ParamEvent paramEvents[kParamEventCapacity];

    alignas (64) float audio[2][kRingSamples];

    /// main -> host audio for effect plugins (ADR 0041), written at the same
    /// timeline positions before inputHead covers them. Instruments never
    /// write it, so their hosts see silence on any input bus.
    alignas (64) float input[2][kRingSamples];
};

static_assert (std::atomic_ref<std::uint64_t>::is_always_lock_free);
static_assert (std::atomic_ref<std::uint32_t>::is_always_lock_free);

template <typename T>
T loadRelaxed (const T& value) noexcept
{
    return std::atomic_ref<T> (const_cast<T&> (value)).load (std::memory_order_relaxed);
}

template <typename T>
T loadAcquire (const T& value) noexcept
{
    return std::atomic_ref<T> (const_cast<T&> (value)).load (std::memory_order_acquire);
}

template <typename T>
void storeRelaxed (T& value, T next) noexcept
{
    std::atomic_ref<T> (value).store (next, std::memory_order_relaxed);
}

template <typename T>
void storeRelease (T& value, T next) noexcept
{
    std::atomic_ref<T> (value).store (next, std::memory_order_release);
}

/// Full path of this executable: the bridge spawns the same binary in
/// --plugin-host mode.
[[nodiscard]] std::wstring currentExecutablePath();

/// Maps an existing section. The plugin host process uses this; it must not
/// create or initialise anything.
class BridgeView
{
public:
    explicit BridgeView (const std::wstring& name);
    ~BridgeView();

    BridgeView (const BridgeView&) = delete;
    BridgeView& operator= (const BridgeView&) = delete;

    [[nodiscard]] Shared* get() const noexcept { return shared_; }
    [[nodiscard]] bool valid() const noexcept { return shared_ != nullptr; }

private:
    void* mapping_ = nullptr;
    Shared* shared_ = nullptr;
};

/**
    One automatable parameter as seen by the DAW. Copied out of the shared
    section once, after the host reports ready; message-thread data.
*/
struct ParameterInfo
{
    std::uint32_t index = 0;
    float defaultValue = 0.0f;
    std::string name;
    std::string unit;
};

/**
    Owns one plugin host process and its shared section. Message-thread only
    for construction, readiness, state, editor and teardown; the audio-thread
    methods only touch atomics and the mapped ring.
*/
class HostProcess
{
public:
    HostProcess (std::wstring executable, std::string descriptionXml,
                 std::string initialState, double sampleRate, int maxBlockSize,
                 int readyTimeoutMs = 60000, int testCrashAfterBlocks = 0,
                 std::uintptr_t ownerWindow = 0);
    ~HostProcess();

    HostProcess (const HostProcess&) = delete;
    HostProcess& operator= (const HostProcess&) = delete;

    [[nodiscard]] bool isReady() const noexcept { return ready_; }
    [[nodiscard]] bool isAlive() const noexcept;
    [[nodiscard]] int pluginLatencySamples() const noexcept;
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] std::uint32_t underruns() const noexcept;
    [[nodiscard]] std::uint64_t renderedSamples() const noexcept;
    [[nodiscard]] std::uint64_t publishedHead() const noexcept;
    [[nodiscard]] std::uint32_t heldGeneration() const noexcept;   // diagnostics

    /// Message thread. The list the host published before helperReady.
    [[nodiscard]] const std::vector<ParameterInfo>& parameters() const noexcept
    {
        return parameters_;
    }

    /// Audio thread. Absolute timeline samples.
    void pushEvent (const Event& event) noexcept;
    /// Audio thread. One normalised parameter value at an absolute stream
    /// sample; dropped when the host is behind rather than blocking audio.
    void pushParameter (std::uint32_t index, float normalised, std::uint64_t sample,
                        std::uint32_t generation) noexcept;
    void publishHead (std::uint64_t head) noexcept;
    /// Audio thread. Effect input for [start, start + numSamples); call before
    /// publishing a head that covers it.
    void writeInput (std::uint64_t start, const float* left, const float* right,
                     int numSamples) noexcept;
    void seek (std::uint64_t sample, std::uint32_t generation) noexcept;

    /// Copies one block if the host rendered it for this generation.
    [[nodiscard]] bool readBlock (std::uint64_t start, std::uint32_t generation,
                                  float* left, float* right, int numSamples) const noexcept;

    void addUnderrun() noexcept;

    /// Message thread. Bounded wait; false when the host did not answer.
    [[nodiscard]] bool captureState (std::string& out, int timeoutMs = 1000);
    bool setEditorOpen (bool open);

    /// Message thread. Graceful quit, then terminate after a timeout.
    void stop() noexcept;

private:
    std::wstring mappingName_;
    void* mapping_ = nullptr;
    void* process_ = nullptr;
    Shared* shared_ = nullptr;
    std::string error_;
    bool ready_ = false;
    std::uint32_t nextEditorRequest_ = 0;
    std::vector<ParameterInfo> parameters_;
};

/**
    The track source node. Replaces the sampler with audio produced by the
    host process, delayed by a fixed bridge latency so the audio thread never
    waits. Reports bridge + plugin latency to the graph for PDC; all other
    tracks are delayed to match by the graph.

    Automation values for the plugin's own parameters are queued exactly like
    notes (ADR 0073): they are staged in `pending_` and pushed with the block
    that is being published.
*/
class SandboxInstrumentNode final : public NoteInstrument
{
public:
    explicit SandboxInstrumentNode (HostProcess& host) noexcept;

    void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override;
    void noteOff (std::int64_t sample, int pitch) noexcept override;
    void allNotesOff() noexcept override;
    void setPosition (std::int64_t sample) noexcept override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    int latencySamples() const noexcept override { return latency_; }
    const char* name() const noexcept override { return "SandboxInstrumentNode"; }

    [[nodiscard]] int bridgeDelaySamples() const noexcept { return bridgeDelay_; }

    /// Audio thread, called by the player before process() (ADR 0073). Two
    /// writes to one index before the next process() collapse to the latest
    /// value. The instrument follows the transport, so the node stamps the
    /// value with the playhead — an effect stamps its own stream clock
    /// instead (ADR 0072), because effects survive seeks.
    void queueParameter (int index, float normalised) noexcept;

private:
    static constexpr int maxPendingParameters = 16;
    struct PendingParameter
    {
        std::uint32_t index = 0;
        float value = 0.0f;
    };

    void queue (EventKind kind, std::int64_t sample, int pitch, float velocity) noexcept;
    void goSilent (float* left, float* right, int numSamples) noexcept;
    void pushPendingParameters() noexcept;

    HostProcess& host_;
    std::uint32_t generation_ = 1;
    std::int64_t position_ = 0;
    std::int64_t validFrom_ = 0;
    int bridgeDelay_ = 2 * kBlockSamples;
    int latency_ = 0;
    float monoScratch_[kBlockSamples] {};   // only for a mono port (contract says stereo)
    std::array<PendingParameter, maxPendingParameters> pending_ {};
    int pendingCount_ = 0;
};

/**
    An insert effect hosted in a sandbox process (ADR 0041). Each process()
    writes its input into the bridge, publishes it, and returns what the host
    rendered `bridgeDelay` samples earlier, so the audio thread never waits.
    Runs on its own stream clock (effects do not follow seeks); a dead or
    late host makes the insert silent. Reports bridge + plugin latency.
*/
class SandboxEffectNode final : public engine::AudioNode
{
public:
    explicit SandboxEffectNode (HostProcess& host) noexcept;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    int latencySamples() const noexcept override { return latency_; }
    const char* name() const noexcept override { return "SandboxEffectNode"; }

    /// Audio thread, called by the player before process(). The effect runs on
    /// its own stream clock, so the node stamps the event itself rather than
    /// trusting the transport sample (which diverges after a seek/loop).
    void queueParameter (int index, float normalised) noexcept;

private:
    static constexpr int maxPendingParameters = 16;
    struct PendingParameter
    {
        std::uint32_t index = 0;
        float value = 0.0f;
    };

    void pushPendingParameters() noexcept;

    HostProcess& host_;
    std::uint32_t generation_ = 1;
    std::int64_t position_ = 0;
    int bridgeDelay_ = 2 * kBlockSamples;
    int latency_ = 0;
    std::array<PendingParameter, maxPendingParameters> pending_ {};
    int pendingCount_ = 0;
};

} // namespace phree::m3::sandbox
