#include "SandboxBridge.h"

#ifndef NOMINMAX
    #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

namespace phree::m3::sandbox
{

namespace
{
    std::atomic<std::uint32_t> nextBridgeId { 0 };
    std::atomic<std::uint32_t> nextStreamGeneration { 0 };

    /// Every node gets a fresh generation so a rebuilt effect cannot inherit
    /// events still queued for the node it replaced (the host filters by
    /// generation). 0 means "no generation yet" on the host side.
    std::uint32_t freshGeneration() noexcept
    {
        const auto value = nextStreamGeneration.fetch_add (1, std::memory_order_relaxed) + 1;
        return value == 0 ? 1u : value;
    }

    std::string fixedString (const char* text, std::size_t capacity)
    {
        const auto* end = std::find (text, text + capacity, '\0');
        return std::string (text, end);
    }

    std::wstring makeMappingName()
    {
        return L"Local\\PhreeDawSandbox-" + std::to_wstring (GetCurrentProcessId())
             + L"-" + std::to_wstring (nextBridgeId.fetch_add (1, std::memory_order_relaxed) + 1);
    }

    void writeError (Shared& shared, const char* text) noexcept
    {
        const auto length = std::min (std::strlen (text), sizeof (shared.errorMessage) - 1);
        std::memcpy (shared.errorMessage, text, length);
        shared.errorMessage[length] = '\0';
    }

    bool processRunning (void* handle) noexcept
    {
        return handle != nullptr
            && WaitForSingleObject (static_cast<HANDLE> (handle), 0) == WAIT_TIMEOUT;
    }

    /// One job for every host process, closed by the kernel when the DAW exits
    /// or crashes: a plugin host can then never outlive its owner (an orphan
    /// would keep the plugin's state alive with no window to close it).
    void* hostJob() noexcept
    {
        static void* job = [] () -> void*
        {
            auto* handle = CreateJobObjectW (nullptr, nullptr);

            if (handle == nullptr)
                return nullptr;

            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;

            if (! SetInformationJobObject (handle, JobObjectExtendedLimitInformation,
                                           &limits, sizeof (limits)))
            {
                CloseHandle (handle);
                return nullptr;
            }

            return handle;
        }();

        return job;
    }
} // namespace

std::wstring currentExecutablePath()
{
    wchar_t buffer[32768];
    const auto length = GetModuleFileNameW (nullptr, buffer, (DWORD) (sizeof (buffer) / sizeof (buffer[0])));

    if (length == 0 || length >= sizeof (buffer) / sizeof (buffer[0]))
        return {};

    return std::wstring (buffer, length);
}

// ===================================================================== view

BridgeView::BridgeView (const std::wstring& name)
{
    mapping_ = OpenFileMappingW (FILE_MAP_ALL_ACCESS, FALSE, name.c_str());

    if (mapping_ == nullptr)
        return;

    shared_ = static_cast<Shared*> (MapViewOfFile (mapping_, FILE_MAP_ALL_ACCESS,
                                                   0, 0, sizeof (Shared)));

    if (shared_ == nullptr)
    {
        CloseHandle (static_cast<HANDLE> (mapping_));
        mapping_ = nullptr;
    }
}

BridgeView::~BridgeView()
{
    if (shared_ != nullptr)
        UnmapViewOfFile (shared_);

    if (mapping_ != nullptr)
        CloseHandle (static_cast<HANDLE> (mapping_));
}

// ================================================================ host

HostProcess::HostProcess (std::wstring executable, std::string descriptionXml,
                          std::string initialState, double sampleRate, int maxBlockSize,
                          int readyTimeoutMs, int testCrashAfterBlocks,
                          std::uintptr_t ownerWindow)
    : mappingName_ (makeMappingName())
{
    if (maxBlockSize < 1 || maxBlockSize > kMaxBridgeDelay - kBlockSamples)
    {
        error_ = "bridge does not support this block size";
        return;
    }

    if (descriptionXml.size() > kDescriptionCapacity
        || initialState.size() > kStateCapacity)
    {
        error_ = "plugin description or state is too large for the bridge";
        return;
    }

    mapping_ = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                   (DWORD) ((sizeof (Shared) >> 32) & 0xFFFFFFFFu),
                                   (DWORD) (sizeof (Shared) & 0xFFFFFFFFu),
                                   mappingName_.c_str());

    if (mapping_ == nullptr)
    {
        error_ = "cannot create the shared memory section";
        return;
    }

    shared_ = static_cast<Shared*> (MapViewOfFile (mapping_, FILE_MAP_ALL_ACCESS,
                                                   0, 0, sizeof (Shared)));

    if (shared_ == nullptr)
    {
        error_ = "cannot map the shared memory section";
        return;
    }

    storeRelaxed (shared_->magic, kMagic);
    storeRelaxed (shared_->version, kVersion);
    storeRelaxed (shared_->sampleRate, (std::uint32_t) std::lround (sampleRate));
    storeRelaxed (shared_->maxBlock, (std::uint32_t) maxBlockSize);

    std::memcpy (shared_->description, descriptionXml.data(), descriptionXml.size());
    storeRelaxed (shared_->descriptionSize, (std::uint32_t) descriptionXml.size());

    std::memcpy (shared_->state, initialState.data(), initialState.size());
    storeRelaxed (shared_->stateSize, (std::uint32_t) initialState.size());

    storeRelaxed (shared_->testCrashAfterBlocks,
                  (std::uint32_t) std::max (0, testCrashAfterBlocks));
    storeRelease (shared_->initialised, 1u);

    std::wstring command = L"\"" + executable + L"\" --plugin-host \"" + mappingName_ + L"\"";

    // The editor window is owned by the DAW window so it stays above it and
    // disappears with it; the host process cannot find that HWND itself.
    if (ownerWindow != 0)
        command += L" " + std::to_wstring (ownerWindow);

    STARTUPINFOW startup {};
    startup.cb = sizeof (startup);
    PROCESS_INFORMATION process {};

    if (! CreateProcessW (nullptr, command.data(), nullptr, nullptr, FALSE, 0,
                          nullptr, nullptr, &startup, &process))
    {
        error_ = "cannot start the plugin host process";
        return;
    }

    CloseHandle (process.hThread);
    process_ = process.hProcess;

    // Best effort: a parent already inside a restrictive job cannot host
    // nested jobs, and then the shared quit flag remains the only teardown.
    if (auto* job = hostJob())
        (void) AssignProcessToJobObject (static_cast<HANDLE> (job), process.hProcess);

    const auto deadline = std::chrono::steady_clock::now()
                        + std::chrono::milliseconds (std::max (1, readyTimeoutMs));

    for (;;)
    {
        if (loadAcquire (shared_->helperReady) != 0)
        {
            ready_ = true;
            break;
        }

        if (loadAcquire (shared_->helperFailed) != 0)
        {
            error_ = shared_->errorMessage[0] != '\0'
                         ? std::string (shared_->errorMessage)
                         : std::string ("the plugin could not be loaded");
            break;
        }

        if (! isAlive())
        {
            DWORD code = 0;
            (void) GetExitCodeProcess (static_cast<HANDLE> (process_), &code);
            char text[96];
            std::snprintf (text, sizeof (text),
                           "the plugin host process exited while loading (0x%08lx)",
                           (unsigned long) code);
            error_ = text;
            break;
        }

        if (std::chrono::steady_clock::now() >= deadline)
        {
            error_ = "the plugin host did not load in time";
            break;
        }

        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }

    if (! ready_)
        stop();

    // The host published the parameter list before setting helperReady; the
    // acquire in the wait loop above makes every entry visible here.
    if (ready_ && shared_ != nullptr)
    {
        const auto count = std::min (loadRelaxed (shared_->paramCount),
                                     (std::uint32_t) kParamCapacity);
        parameters_.reserve ((std::size_t) count);

        for (std::uint32_t i = 0; i < count; ++i)
        {
            ParameterInfo info;
            info.index = i;
            info.defaultValue = std::clamp (shared_->params[i].defaultValue, 0.0f, 1.0f);
            info.name = fixedString (shared_->params[i].name, (std::size_t) kParamNameBytes);
            info.unit = fixedString (shared_->params[i].unit, (std::size_t) kParamUnitBytes);

            if (info.name.empty())
                info.name = "Param " + std::to_string (i);

            parameters_.push_back (std::move (info));
        }
    }
}

HostProcess::~HostProcess()
{
    stop();

    if (shared_ != nullptr)
        UnmapViewOfFile (shared_);

    if (mapping_ != nullptr)
        CloseHandle (static_cast<HANDLE> (mapping_));
}

bool HostProcess::isAlive() const noexcept
{
    return processRunning (process_);
}

int HostProcess::pluginLatencySamples() const noexcept
{
    return shared_ != nullptr ? (int) loadRelaxed (shared_->pluginLatency) : 0;
}

std::uint32_t HostProcess::underruns() const noexcept
{
    return shared_ != nullptr ? loadRelaxed (shared_->underruns) : 0;
}

std::uint64_t HostProcess::renderedSamples() const noexcept
{
    return shared_ != nullptr ? loadAcquire (shared_->outputHead) : 0;
}

std::uint64_t HostProcess::publishedHead() const noexcept
{
    return shared_ != nullptr ? loadAcquire (shared_->inputHead) : 0;
}

std::uint32_t HostProcess::heldGeneration() const noexcept
{
    return shared_ != nullptr ? loadAcquire (shared_->helperGeneration) : 0;
}

void HostProcess::pushEvent (const Event& event) noexcept
{
    if (shared_ == nullptr)
        return;

    const auto write = loadRelaxed (shared_->eventWrite);
    const auto read = loadAcquire (shared_->eventRead);

    if ((std::uint32_t) (write - read) >= (std::uint32_t) kEventCapacity)
        return;   // host is behind; dropping is better than blocking audio

    shared_->events[write & (kEventCapacity - 1)] = event;
    storeRelease (shared_->eventWrite, write + 1);
}

void HostProcess::pushParameter (std::uint32_t index, float normalised,
                                 std::uint64_t sample, std::uint32_t generation) noexcept
{
    if (shared_ == nullptr)
        return;

    const auto write = loadRelaxed (shared_->paramWrite);
    const auto read = loadAcquire (shared_->paramRead);

    if ((std::uint32_t) (write - read) >= (std::uint32_t) kParamEventCapacity)
        return;   // host is behind; dropping is better than blocking audio

    ParamEvent event;
    event.sample = sample;
    event.generation = generation;
    event.index = index;
    event.value = std::clamp (normalised, 0.0f, 1.0f);

    shared_->paramEvents[write & (kParamEventCapacity - 1)] = event;
    storeRelease (shared_->paramWrite, write + 1);
}

void HostProcess::publishHead (std::uint64_t head) noexcept
{
    if (shared_ != nullptr)
        storeRelease (shared_->inputHead, head);
}

void HostProcess::seek (std::uint64_t sample, std::uint32_t generation) noexcept
{
    if (shared_ == nullptr)
        return;

    // Start, head, then the generation: a host that sees the new generation
    // also sees where that generation begins (it must not skip to the head,
    // which may already be ahead of the seek target).
    storeRelease (shared_->generationStart, sample);
    storeRelease (shared_->inputHead, sample);
    storeRelease (shared_->generation, generation);
}

void HostProcess::writeInput (std::uint64_t start, const float* left, const float* right,
                              int numSamples) noexcept
{
    if (shared_ == nullptr || left == nullptr || right == nullptr)
        return;

    const auto mask = (std::uint64_t) (kRingSamples - 1);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto index = (start + (std::uint64_t) i) & mask;
        shared_->input[0][index] = left[i];
        shared_->input[1][index] = right[i];
    }
}

bool HostProcess::readBlock (std::uint64_t start, std::uint32_t generation,
                             float* left, float* right, int numSamples) const noexcept
{
    if (shared_ == nullptr || numSamples <= 0 || left == nullptr || right == nullptr)
        return false;

    if (loadAcquire (shared_->helperGeneration) != generation)
        return false;

    const auto available = loadAcquire (shared_->outputHead);

    if (available < start + (std::uint64_t) numSamples)
        return false;

    const auto mask = (std::uint64_t) (kRingSamples - 1);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto index = (start + (std::uint64_t) i) & mask;
        left[i] = shared_->audio[0][index];
        right[i] = shared_->audio[1][index];
    }

    return true;
}

void HostProcess::addUnderrun() noexcept
{
    if (shared_ != nullptr)
        std::atomic_ref<std::uint32_t> (shared_->underruns)
            .fetch_add (1, std::memory_order_relaxed);
}

bool HostProcess::captureState (std::string& out, int timeoutMs)
{
    out.clear();

    if (shared_ == nullptr || ! ready_ || ! isAlive())
        return false;

    const auto sequence = loadRelaxed (shared_->stateRequest) + 1;
    storeRelease (shared_->stateRequest, sequence);

    const auto deadline = std::chrono::steady_clock::now()
                        + std::chrono::milliseconds (std::max (1, timeoutMs));

    while (std::chrono::steady_clock::now() < deadline)
    {
        if (loadAcquire (shared_->stateDone) == sequence)
        {
            const auto size = loadAcquire (shared_->stateSize);

            if (size > kStateCapacity)
                return false;

            out.assign (shared_->state, (std::size_t) size);
            return true;
        }

        if (! isAlive())
            return false;

        std::this_thread::sleep_for (std::chrono::milliseconds (1));
    }

    return false;
}

bool HostProcess::setEditorOpen (bool open)
{
    if (shared_ == nullptr || ! isAlive())
        return false;

    storeRelaxed (shared_->editorOpen, open ? 1u : 0u);
    storeRelease (shared_->editorRequest, ++nextEditorRequest_);
    return true;
}

void HostProcess::stop() noexcept
{
    if (process_ == nullptr)
        return;

    if (shared_ != nullptr)
        storeRelease (shared_->quit, 1u);

    const auto handle = static_cast<HANDLE> (process_);

    if (WaitForSingleObject (handle, 2000) == WAIT_TIMEOUT)
    {
        TerminateProcess (handle, 1);
        WaitForSingleObject (handle, 500);
    }

    CloseHandle (handle);
    process_ = nullptr;
    ready_ = false;
}

// ================================================================= node

SandboxInstrumentNode::SandboxInstrumentNode (HostProcess& host) noexcept
    : host_ (host), generation_ (freshGeneration())
{
}

void SandboxInstrumentNode::prepare (double, int maxBlockSize)
{
    // A full process() call must already be inside the published head when the
    // call starts; one extra bridge block of slack keeps that true for every
    // sub-chunk without ever waiting on the audio thread.
    bridgeDelay_ = std::clamp (maxBlockSize + kBlockSamples, 2 * kBlockSamples,
                               kMaxBridgeDelay);
    latency_ = bridgeDelay_ + host_.pluginLatencySamples();

    generation_ = freshGeneration();
    position_ = 0;
    validFrom_ = 0;
    pendingCount_ = 0;
    host_.seek (0, generation_);
}

void SandboxInstrumentNode::reset() noexcept
{
    generation_ += 1;
    validFrom_ = position_;
    pendingCount_ = 0;   // staged values belonged to the pass being dropped
    host_.seek ((std::uint64_t) std::max<std::int64_t> (0, position_), generation_);
}

void SandboxInstrumentNode::queue (EventKind kind, std::int64_t sample, int pitch,
                                   float velocity) noexcept
{
    Event event;
    event.sample = (std::uint64_t) std::max<std::int64_t> (0, sample);
    event.generation = generation_;
    event.kind = (std::uint8_t) kind;

    if (pitch >= 0 && pitch <= 127)
        event.pitch = (std::uint8_t) pitch;

    event.velocity = (std::uint8_t) std::clamp (
        (int) std::lround (velocity * 127.0f), 1, 127);

    host_.pushEvent (event);
}

void SandboxInstrumentNode::noteOn (std::int64_t sample, int pitch, float velocity) noexcept
{
    if (pitch < 0 || pitch > 127)
        return;

    queue (EventKind::noteOn, sample, pitch, velocity);
}

void SandboxInstrumentNode::noteOff (std::int64_t sample, int pitch) noexcept
{
    if (pitch < 0 || pitch > 127)
        return;

    queue (EventKind::noteOff, sample, pitch, 0.0f);
}

void SandboxInstrumentNode::allNotesOff() noexcept
{
    // A flush is a timeline reset for the host: queued notes belong to the
    // old pass and must not leak into the next one.
    reset();
}

void SandboxInstrumentNode::setPosition (std::int64_t sample) noexcept
{
    if (sample == position_)
        return;

    position_ = sample;
    validFrom_ = sample;
    generation_ += 1;
    host_.seek ((std::uint64_t) std::max<std::int64_t> (0, sample), generation_);
}

void SandboxInstrumentNode::queueParameter (int index, float normalised) noexcept
{
    if (index < 0)
        return;

    const auto value = std::clamp (normalised, 0.0f, 1.0f);

    for (int i = 0; i < pendingCount_; ++i)
        if (pending_[(std::size_t) i].index == (std::uint32_t) index)
        {
            pending_[(std::size_t) i].value = value;
            return;
        }

    if (pendingCount_ < maxPendingParameters)
    {
        pending_[(std::size_t) pendingCount_] = { (std::uint32_t) index, value };
        ++pendingCount_;
    }
}

void SandboxInstrumentNode::pushPendingParameters() noexcept
{
    // The instrument follows the transport, so the playhead is the correct
    // timestamp: the value starts in the block being published (AGENTS.md
    // rule 3). An effect stamps its own stream clock instead (ADR 0072).
    const auto sample = (std::uint64_t) std::max<std::int64_t> (0, position_);

    for (int i = 0; i < pendingCount_; ++i)
        host_.pushParameter (pending_[(std::size_t) i].index,
                             pending_[(std::size_t) i].value, sample, generation_);

    pendingCount_ = 0;
}

void SandboxInstrumentNode::goSilent (float* left, float* right, int numSamples) noexcept
{
    std::fill (left, left + numSamples, 0.0f);

    if (right != nullptr)
        std::fill (right, right + numSamples, 0.0f);
}

void SandboxInstrumentNode::process (float* const* channels, int numChannels,
                                     int numSamples) noexcept
{
    if (channels == nullptr || numChannels < 1 || channels[0] == nullptr || numSamples <= 0)
        return;

    auto* left = channels[0];
    auto* right = numChannels > 1 ? channels[1] : nullptr;

    // No process liveness check here: it is a syscall, and the audio thread
    // must not make one (AGENTS.md rule 1). A dead host simply stops advancing
    // outputHead, so every read below misses and the track goes silent.
    if (! host_.isReady())
    {
        goSilent (left, right, numSamples);
        position_ += numSamples;
        return;
    }

    int done = 0;

    while (done < numSamples)
    {
        const int chunk = std::min (kBlockSamples, numSamples - done);

        // Events for this chunk were queued by the player before process();
        // publishing the head lets the host render them. Automation values
        // (ADR 0073) ride along, stamped at this chunk's first sample.
        pushPendingParameters();
        host_.publishHead ((std::uint64_t) std::max<std::int64_t> (0, position_ + chunk));

        const auto readStart = position_ - bridgeDelay_;
        bool read = false;
        auto* targetRight = right != nullptr ? right + done : monoScratch_;

        if (readStart >= validFrom_)
        {
            read = host_.readBlock ((std::uint64_t) readStart, generation_,
                                    left + done, targetRight, chunk);

            // Silence before the seek target is the bridge's latency, not a
            // miss; only a read that should have data counts as an underrun.
            if (! read)
                host_.addUnderrun();
        }

        if (! read)
            goSilent (left + done, right != nullptr ? right + done : nullptr, chunk);

        position_ += chunk;
        done += chunk;
    }
}

// --------------------------------------------------------- SandboxEffectNode

SandboxEffectNode::SandboxEffectNode (HostProcess& host) noexcept
    : host_ (host), generation_ (freshGeneration())
{
}

void SandboxEffectNode::prepare (double, int maxBlockSize)
{
    // Same slack rule as the instrument node: a whole process() call is
    // published before it is read back.
    bridgeDelay_ = std::clamp (maxBlockSize + kBlockSamples, 2 * kBlockSamples, kMaxBridgeDelay);
    latency_ = bridgeDelay_ + host_.pluginLatencySamples();
    position_ = 0;
    pendingCount_ = 0;
    host_.seek (0, generation_);
}

void SandboxEffectNode::reset() noexcept
{
    pendingCount_ = 0;
}

void SandboxEffectNode::queueParameter (int index, float normalised) noexcept
{
    if (index < 0)
        return;

    const auto value = std::clamp (normalised, 0.0f, 1.0f);

    for (int i = 0; i < pendingCount_; ++i)
        if (pending_[(std::size_t) i].index == (std::uint32_t) index)
        {
            pending_[(std::size_t) i].value = value;
            return;
        }

    if (pendingCount_ < maxPendingParameters)
    {
        pending_[(std::size_t) pendingCount_] = { (std::uint32_t) index, value };
        ++pendingCount_;
    }
}

void SandboxEffectNode::pushPendingParameters() noexcept
{
    const auto sample = (std::uint64_t) std::max<std::int64_t> (0, position_);

    for (int i = 0; i < pendingCount_; ++i)
        host_.pushParameter (pending_[(std::size_t) i].index,
                             pending_[(std::size_t) i].value, sample, generation_);

    pendingCount_ = 0;
}

void SandboxEffectNode::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr || numChannels < 2 || channels[0] == nullptr
        || channels[1] == nullptr || numSamples <= 0)
        return;

    auto* left = channels[0];
    auto* right = channels[1];

    if (! host_.isReady())
    {
        pendingCount_ = 0;
        std::fill (left, left + numSamples, 0.0f);
        std::fill (right, right + numSamples, 0.0f);
        position_ += numSamples;
        return;
    }

    pushPendingParameters();

    int done = 0;

    while (done < numSamples)
    {
        const int chunk = std::min (kBlockSamples, numSamples - done);

        // Input first, then the head that makes it visible to the host.
        host_.writeInput ((std::uint64_t) position_, left + done, right + done, chunk);
        host_.publishHead ((std::uint64_t) (position_ + chunk));

        const auto readStart = position_ - bridgeDelay_;
        bool read = false;

        if (readStart >= 0)
        {
            read = host_.readBlock ((std::uint64_t) readStart, generation_, left + done, right + done, chunk);

            if (! read)
                host_.addUnderrun();
        }

        if (! read)
        {
            std::fill (left + done, left + done + chunk, 0.0f);
            std::fill (right + done, right + done + chunk, 0.0f);
        }

        position_ += chunk;
        done += chunk;
    }
}

} // namespace phree::m3::sandbox
