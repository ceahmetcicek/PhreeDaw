#include "PluginHost.h"
#include "PhlyDevices.h"

#ifndef NOMINMAX
    #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "ArrangementPlayer.h"
#include "M3Theme.h"
#include "SessionContent.h"

#include <phree/model/Commands.h>
#include <phree/model/Persistence.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

namespace phree::m3
{

namespace
{
    juce::AudioPluginFormat* findVst3 (juce::AudioPluginFormatManager& formats)
    {
        for (auto* format : formats.getFormats())
            if (format->getName() == "VST3")
                return format;

        return nullptr;
    }
} // namespace

// ===================================================================== scan

int PluginRack::runScanChild (const juce::String& bundle)
{
    juce::AudioPluginFormatManager formats;
    formats.addDefaultFormats();
    auto* vst3 = findVst3 (formats);

    if (vst3 == nullptr)
        return 2;

    juce::OwnedArray<juce::PluginDescription> found;
    vst3->findAllTypesForFile (found, bundle);

    juce::XmlElement root ("PLUGINS");

    for (auto* type : found)
        root.addChildElement (type->createXml().release());

    // The result goes to stdout (a pipe from the parent): no temp files.
    const auto text = root.toString();
    const auto* utf8 = text.toRawUTF8();
    const auto bytes = std::strlen (utf8);
    const bool written = std::fwrite (utf8, 1, bytes, stdout) == bytes;
    std::fflush (stdout);
    return written ? 0 : 3;
}

// ============================================================== host engine

namespace
{
   #if JUCE_WINDOWS
    /// A sandboxed plugin editor runs in the host process, so it cannot be a
    /// child of the DAW window. A tool window is the closest the OS allows:
    /// it floats over the app but adds no taskbar button and no Alt+Tab entry
    /// (ADR 0060). The owner is the DAW window (cross-process owner windows
    /// are allowed), so the editor stays above it and minimises with it.
    void hideFromTaskSwitcher (juce::Component& window, std::uintptr_t ownerWindow)
    {
        if (auto* handle = window.getWindowHandle())
        {
            auto* hwnd = static_cast<HWND> (handle);
            auto style = GetWindowLongPtrW (hwnd, GWL_EXSTYLE);
            style = (style | WS_EX_TOOLWINDOW) & ~WS_EX_APPWINDOW;
            SetWindowLongPtrW (hwnd, GWL_EXSTYLE, style);

            if (ownerWindow != 0)
                SetWindowLongPtrW (hwnd, GWLP_HWNDPARENT, (LONG_PTR) ownerWindow);

            SetWindowPos (hwnd, nullptr, 0, 0, 0, 0,
                          SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
                              | SWP_FRAMECHANGED);
        }
    }
   #endif

    class EditorWindow final : public juce::DocumentWindow
    {
    public:
        EditorWindow (const juce::String& title, juce::AudioProcessorEditor* editor,
                      std::uintptr_t ownerWindow)
            : DocumentWindow (title, theme::backgroundTop, DocumentWindow::closeButton)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (editor, true);
            setResizable (editor->isResizable(), false);
            centreWithSize (getWidth(), getHeight());

           #if JUCE_WINDOWS
            hideFromTaskSwitcher (*this, ownerWindow);
           #endif
        }

        void closeButtonPressed() override { setVisible (false); }
    };

    /**
        One plugin instance in its own process. The audio loop is the only
        real-time path; it reads the shared event queue, renders into the
        shared ring, and never touches the message thread.
    */
    class PluginHostEngine final : private juce::Timer
    {
    public:
        explicit PluginHostEngine (const juce::String& mappingName,
                                   std::uintptr_t ownerWindow);
        ~PluginHostEngine() override;

        void renderLoop();

    private:
        void timerCallback() override;
        void showEditor (bool open);
        void fail (const juce::String& message);
        void stopAudioLoop();

        sandbox::BridgeView view_;
        juce::AudioPluginFormatManager formats_;
        std::unique_ptr<juce::AudioPluginInstance> plugin_;
        std::vector<juce::AudioProcessorParameter*> pluginParameters_;
        std::unique_ptr<EditorWindow> editor_;
        std::thread audioThread_;
        std::atomic<bool> stopRequested_ { false };
        std::string name_;
        std::uint32_t handledState_ = 0;
        std::uint32_t handledEditor_ = 0;
        double sampleRate_ = 48000.0;
        int blockSize_ = 512;
        std::uintptr_t ownerWindow_ = 0;
    };

    PluginHostEngine::PluginHostEngine (const juce::String& mappingName,
                                        std::uintptr_t ownerWindow)
        : view_ (std::wstring (mappingName.toWideCharPointer())),
          ownerWindow_ (ownerWindow)
    {
        auto* shared = view_.get();

        if (shared == nullptr || sandbox::loadAcquire (shared->magic) != sandbox::kMagic)
        {
            juce::MessageManager::callAsync ([] { juce::JUCEApplication::getInstance()->quit(); });
            return;
        }

        sampleRate_ = (double) sandbox::loadRelaxed (shared->sampleRate);
        blockSize_ = (int) sandbox::loadRelaxed (shared->maxBlock);

        if (sampleRate_ <= 0.0)
            sampleRate_ = 48000.0;

        if (blockSize_ <= 0 || blockSize_ > sandbox::kMaxBridgeDelay - sandbox::kBlockSamples)
        {
            fail ("unsupported bridge block size");
            return;
        }

        formats_.addDefaultFormats();

        const auto descriptionSize = (int) sandbox::loadRelaxed (shared->descriptionSize);
        const auto descriptionText = juce::String::fromUTF8 (shared->description,
                                                            juce::jmin (descriptionSize,
                                                                       (int) sandbox::kDescriptionCapacity));
        auto descriptionXml = juce::XmlDocument::parse (descriptionText);
        juce::PluginDescription description;

        if (descriptionXml == nullptr || ! description.loadFromXml (*descriptionXml))
        {
            fail ("invalid plugin description");
            return;
        }

        auto* vst3 = findVst3 (formats_);

        if (vst3 == nullptr)
        {
            fail ("VST3 hosting is not compiled in");
            return;
        }

        juce::String error;
        plugin_ = formats_.createPluginInstance (description, sampleRate_,
                                                 blockSize_, error);

        if (plugin_ == nullptr)
        {
            fail (error.isNotEmpty() ? error : "the plugin failed to load");
            return;
        }

        auto layout = plugin_->getBusesLayout();

        if (! layout.outputBuses.isEmpty())
        {
            layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();

            // Effects take the track's stereo signal on their main input.
            if (! layout.inputBuses.isEmpty())
                layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();

            if (plugin_->checkBusesLayoutSupported (layout))
                plugin_->setBusesLayout (layout);
        }

        plugin_->enableAllBuses();
        plugin_->prepareToPlay (sampleRate_, blockSize_);
        name_ = plugin_->getName().toStdString();

        const auto stateSize = (std::size_t) sandbox::loadRelaxed (shared->stateSize);

        if (stateSize > 0 && stateSize <= sandbox::kStateCapacity)
        {
            try
            {
                plugin_->setStateInformation (shared->state, (int) stateSize);
            }
            catch (...)
            {
                fail ("the saved plugin state was rejected");
                return;
            }
        }

        sandbox::storeRelaxed (shared->pluginLatency,
                               (std::uint32_t) std::max (0, plugin_->getLatencySamples()));

        // Automation (ADR 0072): publish the parameter list before helperReady
        // so the DAW can build lanes without another round trip. Indices are
        // the plugin's own parameter order and never change while it lives.
        {
            const auto& parameters = plugin_->getParameters();
            const auto count = juce::jmin ((int) parameters.size(), sandbox::kParamCapacity);
            std::memset (shared->params, 0, sizeof (shared->params));

            pluginParameters_.reserve ((std::size_t) count);

            for (int i = 0; i < count; ++i)
            {
                auto* parameter = parameters[i];
                pluginParameters_.push_back (parameter);

                if (parameter == nullptr)
                    continue;

                const auto name = parameter->getName (sandbox::kParamNameBytes).toStdString();
                const auto unit = parameter->getLabel().toStdString();
                std::snprintf (shared->params[i].name, sizeof (shared->params[i].name),
                               "%s", name.c_str());
                std::snprintf (shared->params[i].unit, sizeof (shared->params[i].unit),
                               "%s", unit.c_str());
                shared->params[i].defaultValue = std::clamp (
                    parameter->getDefaultValue(), 0.0f, 1.0f);
            }

            sandbox::storeRelaxed (shared->paramCount, (std::uint32_t) count);
        }

        audioThread_ = std::thread ([this] { renderLoop(); });
        sandbox::storeRelease (shared->helperReady, 1u);
        startTimerHz (30);
    }

    PluginHostEngine::~PluginHostEngine()
    {
        stopTimer();
        stopAudioLoop();
        editor_.reset();
        plugin_.reset();
    }

    void PluginHostEngine::fail (const juce::String& message)
    {
        if (auto* shared = view_.get())
        {
            const auto text = message.toStdString();
            const auto length = std::min (text.size(), sizeof (shared->errorMessage) - 1);
            std::memcpy (shared->errorMessage, text.data(), length);
            shared->errorMessage[length] = '\0';
            sandbox::storeRelease (shared->helperFailed, 1u);
        }

        juce::MessageManager::callAsync ([] { juce::JUCEApplication::getInstance()->quit(); });
    }

    void PluginHostEngine::stopAudioLoop()
    {
        stopRequested_.store (true, std::memory_order_relaxed);

        if (audioThread_.joinable())
            audioThread_.join();
    }

    void PluginHostEngine::timerCallback()
    {
        auto* shared = view_.get();

        if (shared == nullptr)
            return;

        if (sandbox::loadRelaxed (shared->quit) != 0)
        {
            stopTimer();
            stopAudioLoop();
            juce::JUCEApplication::getInstance()->quit();
            return;
        }

        const auto stateRequest = sandbox::loadRelaxed (shared->stateRequest);

        if (stateRequest != handledState_)
        {
            handledState_ = stateRequest;
            juce::MemoryBlock block;

            if (plugin_ != nullptr)
            {
                try
                {
                    plugin_->getStateInformation (block);
                }
                catch (...)
                {
                    block.setSize (0);
                }
            }

            const auto size = std::min ((std::size_t) block.getSize(), sandbox::kStateCapacity);
            std::memcpy (shared->state, block.getData(), size);
            sandbox::storeRelaxed (shared->stateSize, (std::uint32_t) size);
            sandbox::storeRelease (shared->stateDone, stateRequest);
        }

        const auto editorRequest = sandbox::loadRelaxed (shared->editorRequest);

        if (editorRequest != handledEditor_)
        {
            handledEditor_ = editorRequest;
            showEditor (sandbox::loadRelaxed (shared->editorOpen) != 0);
        }
    }

    void PluginHostEngine::showEditor (bool open)
    {
        if (plugin_ == nullptr)
            return;

        if (! open)
        {
            if (editor_ != nullptr)
                editor_->setVisible (false);

            return;
        }

        if (editor_ == nullptr)
        {
            if (auto* editor = plugin_->createEditorIfNeeded())
                editor_ = std::make_unique<EditorWindow> (
                    juce::String (name_) + "  ·  PhreeDaw plugin host", editor,
                    ownerWindow_);
        }

        if (editor_ != nullptr)
        {
            editor_->setVisible (true);
            editor_->toFront (true);
        }
    }

    void PluginHostEngine::renderLoop()
    {
        auto* shared = view_.get();

        if (shared == nullptr || plugin_ == nullptr)
            return;

        // AGENTS rule 7: the host's processBlock is a DSP block too. FTZ/DAZ
        // on this thread, so a plugin's decaying tails do not turn denormal.
        const juce::ScopedNoDenormals noDenormals;

        // The parent's audio callback reads what this thread rendered and never
        // waits. Under load a normal-priority thread gets scheduled too late
        // and the track drops out, so ask for the highest non-realtime class.
        (void) SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

        const int channels = std::max ({ 2, plugin_->getTotalNumInputChannels(),
                                         plugin_->getTotalNumOutputChannels() });
        juce::AudioBuffer<float> scratch (channels, blockSize_);
        juce::MidiBuffer midi;
        midi.ensureSize ((size_t) sandbox::kEventCapacity * 8 + 4096);

        std::array<int, 128> sounding {};
        std::array<sandbox::Event, 512> due {};
        std::array<sandbox::ParamEvent, 256> paramDue {};

        const auto crashAfter = (std::uint64_t) sandbox::loadRelaxed (shared->testCrashAfterBlocks);
        std::uint64_t renderedBlocks = 0;

        std::uint64_t renderPos = 0;
        std::uint32_t generation = 0;
        const auto mask = (std::uint64_t) (sandbox::kRingSamples - 1);

        while (! stopRequested_.load (std::memory_order_relaxed))
        {
            if (sandbox::loadRelaxed (shared->quit) != 0)
                break;

            const auto newGeneration = sandbox::loadAcquire (shared->generation);
            const auto head = sandbox::loadAcquire (shared->inputHead);

            if (newGeneration != generation || head < renderPos)
            {
                const auto start = newGeneration != generation
                                       ? sandbox::loadAcquire (shared->generationStart)
                                       : head;

                generation = newGeneration;
                renderPos = start;
                sounding.fill (0);
                midi.clear();

                try
                {
                    plugin_->reset();
                }
                catch (...)
                {
                }

                sandbox::storeRelaxed (shared->outputHead, renderPos);
                sandbox::storeRelease (shared->helperGeneration, generation);
            }

            if (renderPos >= head)
            {
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
                continue;
            }

            const auto chunk = (int) std::min<std::uint64_t> (
                (std::uint64_t) sandbox::kBlockSamples, head - renderPos);
            const auto end = renderPos + (std::uint64_t) chunk;

            auto read = sandbox::loadAcquire (shared->eventRead);
            const auto write = sandbox::loadAcquire (shared->eventWrite);
            std::size_t count = 0;

            while (read != write && count < due.size())
            {
                const auto& event = shared->events[read & (sandbox::kEventCapacity - 1)];

                // A stale pass is dropped even when its sample is still in the
                // future: breaking on it would block the new pass behind it.
                if (event.generation != generation)
                {
                    sandbox::storeRelease (shared->eventRead, ++read);
                    continue;
                }

                if (event.sample >= end)
                    break;

                due[count++] = event;
                sandbox::storeRelease (shared->eventRead, ++read);
            }

            std::sort (due.begin(), due.begin() + (std::ptrdiff_t) count,
                       [] (const sandbox::Event& a, const sandbox::Event& b)
                       {
                           return a.sample < b.sample;
                       });

            auto paramRead = sandbox::loadAcquire (shared->paramRead);
            const auto paramWrite = sandbox::loadAcquire (shared->paramWrite);
            std::size_t paramCount = 0;

            while (paramRead != paramWrite && paramCount < paramDue.size())
            {
                const auto& event = shared->paramEvents[paramRead
                                                        & (sandbox::kParamEventCapacity - 1)];

                if (event.generation != generation)
                {
                    sandbox::storeRelease (shared->paramRead, ++paramRead);
                    continue;
                }

                if (event.sample >= end)
                    break;

                paramDue[paramCount++] = event;
                sandbox::storeRelease (shared->paramRead, ++paramRead);
            }

            std::sort (paramDue.begin(), paramDue.begin() + (std::ptrdiff_t) paramCount,
                       [] (const sandbox::ParamEvent& a, const sandbox::ParamEvent& b)
                       {
                           return a.sample < b.sample;
                       });

            const int inputs = juce::jmin (2, plugin_->getTotalNumInputChannels());

            // The block is split at every parameter event so a lane value lands
            // on its own sample, not at the start of the 512-sample host block
            // (AGENTS.md rule 3). Notes keep their offsets inside a segment.
            std::uint64_t cursor = renderPos;
            std::size_t noteIndex = 0;
            std::size_t paramIndex = 0;

            while (cursor < end)
            {
                for (; paramIndex < paramCount
                       && paramDue[paramIndex].sample <= cursor; ++paramIndex)
                {
                    const auto& event = paramDue[paramIndex];
                    const auto index = (std::size_t) event.index;

                    if (index < pluginParameters_.size()
                        && pluginParameters_[index] != nullptr)
                        pluginParameters_[index]->setValueNotifyingHost (
                            std::clamp (event.value, 0.0f, 1.0f));
                }

                std::uint64_t next = end;

                if (paramIndex < paramCount)
                    next = std::min<std::uint64_t> (
                        next, std::max<std::uint64_t> (paramDue[paramIndex].sample,
                                                       cursor + 1));

                const int segment = (int) (next - cursor);

                midi.clear();

                for (; noteIndex < count && due[noteIndex].sample < next; ++noteIndex)
                {
                    const auto& event = due[noteIndex];
                    const auto offset = (int) std::clamp<std::int64_t> (
                        (std::int64_t) event.sample - (std::int64_t) cursor,
                        0, segment - 1);

                    if (event.kind == (std::uint8_t) sandbox::EventKind::noteOn)
                    {
                        ++sounding[event.pitch];
                        midi.addEvent (juce::MidiMessage::noteOn (1, event.pitch,
                                                                  (juce::uint8) event.velocity),
                                       offset);
                    }
                    else if (event.kind == (std::uint8_t) sandbox::EventKind::noteOff)
                    {
                        if (--sounding[event.pitch] < 0)
                            sounding[event.pitch] = 0;
                        else
                            midi.addEvent (juce::MidiMessage::noteOff (1, event.pitch), offset);
                    }
                    else if (event.kind == (std::uint8_t) sandbox::EventKind::allNotesOff)
                    {
                        for (int pitch = 0; pitch < 128; ++pitch)
                            if (sounding[(std::size_t) pitch] > 0)
                            {
                                midi.addEvent (juce::MidiMessage::noteOff (1, pitch), offset);
                                sounding[(std::size_t) pitch] = 0;
                            }

                        midi.addEvent (juce::MidiMessage::allNotesOff (1), offset);
                    }
                }

                scratch.clear();

                // Main input bus (effects): the bridge input ring. Instruments
                // read silence here because the parent never writes it.
                for (int c = 0; c < inputs; ++c)
                {
                    auto* dest = scratch.getWritePointer (c);

                    for (int i = 0; i < segment; ++i)
                        dest[i] = shared->input[c][(cursor + (std::uint64_t) i) & mask];
                }

                juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(),
                                               scratch.getNumChannels(), segment);
                plugin_->processBlock (view, midi);

                const int sourceRight = juce::jmin (1, scratch.getNumChannels() - 1);

                for (int i = 0; i < segment; ++i)
                {
                    const auto index = (cursor + (std::uint64_t) i) & mask;
                    shared->audio[0][index] = scratch.getReadPointer (0)[i];
                    shared->audio[1][index] = scratch.getReadPointer (sourceRight)[i];
                }

                cursor = next;
            }

            renderPos = end;
            sandbox::storeRelease (shared->outputHead, renderPos);
            sandbox::storeRelease (shared->helperGeneration, generation);
            sandbox::storeRelaxed (shared->heartbeat,
                                   sandbox::loadRelaxed (shared->heartbeat) + 1);

            // Test hook only (shared->testCrashAfterBlocks is 0 in the app):
            // die the way a crashing plugin does, after a block the parent can
            // already read.
            if (crashAfter != 0 && ++renderedBlocks >= crashAfter)
                ExitProcess (3);
        }
    }

    std::unique_ptr<PluginHostEngine> hostEngine;
} // namespace

void startPluginHost (const juce::String& mappingName, std::uintptr_t ownerWindow)
{
    hostEngine = std::make_unique<PluginHostEngine> (mappingName, ownerWindow);
}

void stopPluginHost()
{
    hostEngine.reset();
}

// =================================================================== smoke

namespace
{
    void sayLine (const juce::String& line)
    {
        const auto text = line + "\n";
        std::fwrite (text.toRawUTF8(), 1, std::strlen (text.toRawUTF8()), stdout);
        std::fflush (stdout);
    }

    struct SmokeRun
    {
        enum class Outcome
        {
            ok,
            silent,
            loadFailed,
            buildFailed,
            crashed,
            stalled,
            stateMismatch
        };

        Outcome outcome = Outcome::buildFailed;
        float peak = 0.0f;
        double rms = 0.0;
        std::int64_t frames = 0;
        std::int64_t firstSound = -1;
        int latency = 0;
        std::uint32_t underruns = 0;
        int stateBytes = -1;
        bool stateRoundTrip = false;
        bool stateReloadFailed = false;
        bool crashTailSilent = false;
        bool healthReported = false;
        bool hostAlive = true;
        juce::String message;
    };

    void buildSmokeProject (model::Project& project, model::UndoStack& undo,
                            const std::string& key, double sampleRate)
    {
        undo.execute (std::make_unique<model::SetTempo> (120.0), project);

        model::Track track;
        track.id = 1;
        track.name = "Synth";
        track.instrument = key;
        undo.execute (std::make_unique<model::AddTrack> (track), project);

        model::Pattern pattern;
        pattern.id = 1;
        pattern.notes = { { 0.0, 0.9, 60, 0.9f }, { 1.0, 0.9, 63, 0.9f },
                          { 2.0, 0.9, 67, 0.9f }, { 3.0, 0.9, 72, 0.9f } };
        undo.execute (std::make_unique<model::AddPattern> (pattern), project);

        model::Clip clip;
        clip.id = 1;
        clip.content = { model::ContentKind::Pattern, 1 };
        clip.placement = { 0, (std::int64_t) (sampleRate * 2.0) };   // one bar at 120
        undo.execute (std::make_unique<model::AddClip> (1, clip), project);
    }

    /// Loads one plugin in its own host process and renders the same one-bar
    /// arpeggio for every caller (single smoke and matrix). Message thread.
    SmokeRun runOnePlugin (PluginRack& rack, const juce::PluginDescription& type,
                           int crashAfterBlocks, int timeoutMs)
    {
        constexpr double sampleRate = 48000.0;
        constexpr int block = 512;

        SmokeRun run;
        const auto key = PluginRack::keyFor (type);

        model::Project project;
        model::UndoStack undo;
        buildSmokeProject (project, undo, key, sampleRate);

        InstrumentBank instruments (sampleRate);
        m3::ContentBank bank;
        std::string why;

        if (! contentFromProject (project, instruments, bank, why))
        {
            run.message = "content: " + juce::String (why);
            return run;
        }

        juce::String error;
        auto* host = rack.hostFor (1, key, {}, error, crashAfterBlocks);

        if (host == nullptr)
        {
            run.outcome = SmokeRun::Outcome::loadFailed;
            run.message = error.isNotEmpty() ? error : juce::String ("the plugin host failed");
            return run;
        }

        ArrangementPlayer player;
        player.prepare (sampleRate, block);

        const bool built = player.build (project, bank, [&] (const model::Track& t)
                                         -> std::unique_ptr<NoteInstrument>
        {
            if (! isPluginInstrumentKey (t.instrument))
                return nullptr;

            return std::make_unique<sandbox::SandboxInstrumentNode> (*host);
        });

        if (! built)
        {
            run.message = "player build failed";
            return run;
        }

        run.latency = player.latencySamples();
        player.setPlaying (true);

        std::vector<float> left ((std::size_t) block), right ((std::size_t) block);
        double sum = 0.0;
        float peak = 0.0f;
        std::int64_t frames = 0, firstSound = -1;
        bool crashed = false;
        bool stalled = false;

        const auto deadline = std::chrono::steady_clock::now()
                            + std::chrono::milliseconds (std::max (1000, timeoutMs));

        for (int i = 0; i < (int) (sampleRate * 2.0) / block + 8; ++i)
        {
            player.process (left.data(), right.data(), block);

            // The loop runs far faster than real time, while the sandbox fills
            // its ring at device speed. Let the host catch up before the next
            // block, otherwise every read outruns the producer and the smoke
            // reports underruns a paced callback never sees.
            for (int wait = 0; wait < 500; ++wait)
            {
                if (host->renderedSamples() >= host->publishedHead())
                    break;

                if (! host->isAlive())
                {
                    crashed = true;
                    break;
                }

                if (std::chrono::steady_clock::now() >= deadline)
                {
                    stalled = true;
                    break;
                }

                std::this_thread::sleep_for (std::chrono::milliseconds (1));
            }

            for (int s = 0; s < block; ++s)
            {
                const float v = std::max (std::abs (left[(std::size_t) s]),
                                          std::abs (right[(std::size_t) s]));

                if (v > 1.0e-4f && firstSound < 0)
                    firstSound = frames + s;

                peak = std::max (peak, v);
                sum += (double) v * v;
            }

            frames += block;

            if (crashed || stalled)
                break;

            if (std::chrono::steady_clock::now() >= deadline)
            {
                stalled = true;
                break;
            }
        }

        run.peak = peak;
        run.rms = std::sqrt (sum / (double) std::max<std::int64_t> (1, frames));
        run.frames = frames;
        run.firstSound = firstSound;
        run.underruns = host->underruns();
        run.hostAlive = host->isAlive();

        if (crashAfterBlocks > 0)
        {
            // The child is gone; the player must still be usable and the track
            // silent, and the UI must be told what happened.
            // The bridge is a delay line: up to one bridgeDelay of already
            // rendered audio is still legitimately readable after the child
            // dies. Only what lies past that tail must be silent.
            bool silent = false;

            for (int afterCrash = 0; afterCrash < 4; ++afterCrash)
            {
                std::fill (left.begin(), left.end(), 1.0f);
                std::fill (right.begin(), right.end(), 1.0f);
                player.process (left.data(), right.data(), block);

                silent = std::all_of (left.begin(), left.end(),
                                      [] (float value) { return value == 0.0f; })
                      && std::all_of (right.begin(), right.end(),
                                      [] (float value) { return value == 0.0f; });
            }

            run.crashTailSilent = silent;
            run.healthReported = rack.pollHealth().isNotEmpty();
            run.hostAlive = host->isAlive();

            const bool isolated = ! run.hostAlive && peak > 1.0e-4f
                               && silent && run.healthReported;
            run.outcome = isolated ? SmokeRun::Outcome::ok : SmokeRun::Outcome::crashed;

            if (! isolated)
                run.message = run.hostAlive ? "the host did not die"
                                            : "isolation check failed after the crash";

            return run;
        }

        if (! run.hostAlive)
        {
            run.outcome = SmokeRun::Outcome::crashed;
            run.message = "the plugin host exited while rendering";
            return run;
        }

        if (stalled)
        {
            run.outcome = SmokeRun::Outcome::stalled;
            run.message = "the host stopped producing audio";
            return run;
        }

        std::string chunk;
        bool documentOk = true;

        if (rack.captureState (1, chunk) && ! chunk.empty())
        {
            run.stateBytes = (int) chunk.size();

            undo.executeTransient (
                std::make_unique<model::SetTrackPluginState> (1, chunk), project);

            std::string parseError;
            const auto restored = model::deserialise (model::serialise (project), parseError);

            if (! restored.has_value())
            {
                run.stateReloadFailed = true;
                run.message = juce::String (parseError);
                documentOk = false;
            }
            else
            {
                const auto* restoredTrack = restored->findTrack (1);
                documentOk = restoredTrack != nullptr && restoredTrack->pluginState == chunk;
                run.stateRoundTrip = documentOk;
            }
        }

        if (run.stateReloadFailed || ! documentOk)
            run.outcome = SmokeRun::Outcome::stateMismatch;
        else if (peak <= 1.0e-4f)
            run.outcome = SmokeRun::Outcome::silent;
        else
            run.outcome = SmokeRun::Outcome::ok;

        return run;
    }

    /// Same smoke for a track insert effect (ADR 0041): a one-bar bass pattern
    /// goes through the real bridge input ring, the sandbox effect node and the
    /// plugin host. This is the audio path the app uses, not a synthetic loop.
    SmokeRun runOneEffect (PluginRack& rack, const juce::PluginDescription& type,
                           int timeoutMs)
    {
        constexpr double sampleRate = 48000.0;
        constexpr int block = 512;

        SmokeRun run;
        const auto key = PluginRack::keyFor (type);

        model::Project project;
        model::UndoStack undo;
        buildSmokeProject (project, undo, "bass", sampleRate);
        undo.execute (std::make_unique<model::SetTrackInserts> (
            1, std::vector<model::Insert> { { 1, key, false, {} } }), project);

        InstrumentBank instruments (sampleRate);
        m3::ContentBank bank;
        std::string why;

        if (! contentFromProject (project, instruments, bank, why))
        {
            run.message = "content: " + juce::String (why);
            return run;
        }

        juce::String error;
        auto* host = rack.hostFor (PluginRack::insertSlot (1), key, {}, error);

        if (host == nullptr)
        {
            run.outcome = SmokeRun::Outcome::loadFailed;
            run.message = error.isNotEmpty() ? error : juce::String ("the plugin host failed");
            return run;
        }

        ArrangementPlayer player;
        player.prepare (sampleRate, block);

        const bool built = player.build (project, bank, {}, nullptr,
                                         [&] (const model::Track&, const model::Insert&)
                                             -> std::unique_ptr<engine::AudioNode>
        {
            return std::make_unique<sandbox::SandboxEffectNode> (*host);
        });

        if (! built)
        {
            run.message = "player build failed";
            return run;
        }

        run.latency = player.latencySamples();
        player.setPlaying (true);

        std::vector<float> left ((std::size_t) block), right ((std::size_t) block);
        double sum = 0.0;
        float peak = 0.0f;
        std::int64_t frames = 0, firstSound = -1;
        bool crashed = false;
        bool stalled = false;

        const auto deadline = std::chrono::steady_clock::now()
                            + std::chrono::milliseconds (std::max (1000, timeoutMs));

        for (int i = 0; i < (int) (sampleRate * 2.0) / block + 8; ++i)
        {
            player.process (left.data(), right.data(), block);

            for (int wait = 0; wait < 500; ++wait)
            {
                if (host->renderedSamples() >= host->publishedHead())
                    break;

                if (! host->isAlive())
                {
                    crashed = true;
                    break;
                }

                if (std::chrono::steady_clock::now() >= deadline)
                {
                    stalled = true;
                    break;
                }

                std::this_thread::sleep_for (std::chrono::milliseconds (1));
            }

            for (int s = 0; s < block; ++s)
            {
                const float v = std::max (std::abs (left[(std::size_t) s]),
                                          std::abs (right[(std::size_t) s]));

                if (v > 1.0e-4f && firstSound < 0)
                    firstSound = frames + s;

                peak = std::max (peak, v);
                sum += (double) v * v;
            }

            frames += block;

            if (crashed || stalled)
                break;

            if (std::chrono::steady_clock::now() >= deadline)
            {
                stalled = true;
                break;
            }
        }

        run.peak = peak;
        run.rms = std::sqrt (sum / (double) std::max<std::int64_t> (1, frames));
        run.frames = frames;
        run.firstSound = firstSound;
        run.underruns = host->underruns();
        run.hostAlive = host->isAlive();

        if (! run.hostAlive)
        {
            run.outcome = SmokeRun::Outcome::crashed;
            run.message = "the plugin host exited while rendering";
            return run;
        }

        if (stalled)
        {
            run.outcome = SmokeRun::Outcome::stalled;
            run.message = "the host stopped producing audio";
            return run;
        }

        std::string chunk;
        bool documentOk = true;

        if (rack.captureState (PluginRack::insertSlot (1), chunk) && ! chunk.empty())
        {
            run.stateBytes = (int) chunk.size();

            const auto* track = project.findTrack (1);
            auto chain = track != nullptr ? track->inserts : std::vector<model::Insert>();

            if (! chain.empty())
            {
                chain.front().state = chunk;
                undo.executeTransient (
                    std::make_unique<model::SetTrackInserts> (1, std::move (chain)), project);
            }

            std::string parseError;
            const auto restored = model::deserialise (model::serialise (project), parseError);

            if (! restored.has_value())
            {
                run.stateReloadFailed = true;
                run.message = juce::String (parseError);
                documentOk = false;
            }
            else
            {
                const auto* restoredTrack = restored->findTrack (1);
                documentOk = restoredTrack != nullptr && ! restoredTrack->inserts.empty()
                          && restoredTrack->inserts.front().state == chunk;
                run.stateRoundTrip = documentOk;
            }
        }

        if (run.stateReloadFailed || ! documentOk)
            run.outcome = SmokeRun::Outcome::stateMismatch;
        else if (peak <= 1.0e-4f)
            run.outcome = SmokeRun::Outcome::silent;
        else
            run.outcome = SmokeRun::Outcome::ok;

        return run;
    }
} // namespace

int PluginRack::runRenderSmoke (const juce::String& bundle, int crashAfterBlocks)
{
    constexpr double sampleRate = 48000.0;
    constexpr int block = 512;

    PluginRack rack;
    rack.setAudioConfig (sampleRate, block);

    juce::String report;
    rack.addVst3File (juce::File (bundle), report);
    const auto types = rack.instruments();

    if (types.empty())
    {
        sayLine ("no instrument in bundle " + report);
        return 2;
    }

    sayLine ("instrument: " + types.front().name + " (" + types.front().manufacturerName + ")");

    const auto run = runOnePlugin (rack, types.front(), crashAfterBlocks, 30000);

    if (run.outcome == SmokeRun::Outcome::loadFailed
        || run.outcome == SmokeRun::Outcome::buildFailed)
    {
        sayLine ("load failed: " + run.message);
        return 2;
    }

    if (run.outcome == SmokeRun::Outcome::crashed && crashAfterBlocks == 0)
    {
        sayLine ("crashed: " + run.message);
        return 4;
    }

    if (run.outcome == SmokeRun::Outcome::stalled)
    {
        sayLine ("stalled: " + run.message);
        return 5;
    }

    sayLine ("rendered " + juce::String (run.frames) + " frames, peak "
             + juce::String (run.peak, 4) + ", rms " + juce::String (run.rms, 5)
             + ", first sound at sample " + juce::String (run.firstSound)
             + ", latency " + juce::String (run.latency)
             + ", underruns " + juce::String ((int) run.underruns));

    if (crashAfterBlocks > 0)
    {
        sayLine (std::string ("crash: host ") + (run.hostAlive ? "still running" : "gone")
                 + ", silence after crash " + (run.crashTailSilent ? "yes" : "no")
                 + ", health report " + (run.healthReported ? "present" : "missing"));

        return run.outcome == SmokeRun::Outcome::ok ? 0 : 1;
    }

    if (run.stateBytes < 0)
    {
        sayLine ("state: the host returned no chunk");
        return run.peak > 1.0e-4f ? 0 : 1;
    }

    sayLine ("state: captured " + juce::String (run.stateBytes) + " bytes");

    if (run.stateReloadFailed)
    {
        sayLine ("state: document reload failed: " + run.message);
        return 3;
    }

    sayLine (std::string ("state: document round-trip ")
             + (run.stateRoundTrip ? "identical" : "changed"));

    return run.outcome == SmokeRun::Outcome::stateMismatch ? 3
                                                           : (run.peak > 1.0e-4f ? 0 : 1);
}

int PluginRack::runRenderEffect (const juce::String& bundle)
{
    constexpr double sampleRate = 48000.0;
    constexpr int block = 512;

    PluginRack rack;
    rack.setAudioConfig (sampleRate, block);

    juce::String report;
    rack.addVst3File (juce::File (bundle), report);
    const auto types = rack.effects();

    if (types.empty())
    {
        sayLine ("no effect in bundle " + report);
        return 2;
    }

    sayLine ("effect: " + types.front().name + " (" + types.front().manufacturerName + ")");

    const auto run = runOneEffect (rack, types.front(), 30000);

    if (run.outcome == SmokeRun::Outcome::loadFailed
        || run.outcome == SmokeRun::Outcome::buildFailed)
    {
        sayLine ("load failed: " + run.message);
        return 2;
    }

    if (run.outcome == SmokeRun::Outcome::crashed)
    {
        sayLine ("crashed: " + run.message);
        return 4;
    }

    if (run.outcome == SmokeRun::Outcome::stalled)
    {
        sayLine ("stalled: " + run.message);
        return 5;
    }

    sayLine ("rendered " + juce::String (run.frames) + " frames, peak "
             + juce::String (run.peak, 4) + ", rms " + juce::String (run.rms, 5)
             + ", first sound at sample " + juce::String (run.firstSound)
             + ", latency " + juce::String (run.latency)
             + ", underruns " + juce::String ((int) run.underruns));

    if (run.stateBytes < 0)
    {
        sayLine ("state: the host returned no chunk");
        return run.peak > 1.0e-4f ? 0 : 1;
    }

    sayLine ("state: captured " + juce::String (run.stateBytes) + " bytes");

    if (run.stateReloadFailed)
    {
        sayLine ("state: document reload failed: " + run.message);
        return 3;
    }

    sayLine (std::string ("state: document round-trip ")
             + (run.stateRoundTrip ? "identical" : "changed"));

    return run.outcome == SmokeRun::Outcome::stateMismatch ? 3
                                                           : (run.peak > 1.0e-4f ? 0 : 1);
}

juce::File PluginRack::defaultListFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("PhreeDaw")
               .getChildFile ("vst3-plugins.xml");
}

int PluginRack::runPluginMatrix (const juce::File& listFile)
{
    constexpr double sampleRate = 48000.0;
    constexpr int block = 512;

    const auto file = listFile == juce::File() ? defaultListFile() : listFile;

    PluginRack rack;
    rack.setAudioConfig (sampleRate, block);

    if (! rack.loadList (file))
    {
        sayLine ("matrix: cannot read the plugin list " + file.getFullPathName());
        return 2;
    }

    struct Item
    {
        juce::PluginDescription type;
        bool instrument = false;
    };

    std::vector<Item> items;

    for (const auto& type : rack.instruments())
        items.push_back ({ type, true });

    for (const auto& type : rack.effects())
        items.push_back ({ type, false });

    if (items.empty())
    {
        sayLine ("matrix: no plugin in " + file.getFullPathName()
                 + " (scan VST3 folders in the app first)");
        return 2;
    }

    int instrumentCount = 0;

    for (const auto& item : items)
        instrumentCount += item.instrument ? 1 : 0;

    sayLine ("matrix: " + juce::String (instrumentCount) + " instrument(s), "
             + juce::String ((int) items.size() - instrumentCount) + " effect(s) — "
             + file.getFullPathName());
    sayLine ("matrix: 2 s source per plugin, 15 s render timeout; each plugin runs in its own process");

    int ok = 0, silent = 0, loadFailed = 0, crashed = 0, stalled = 0, stateIssues = 0;
    juce::StringArray problems;

    for (std::size_t i = 0; i < items.size(); ++i)
    {
        const auto& type = items[i].type;
        const auto name = type.name.substring (0, 44);

        sayLine ("[" + juce::String ((int) i + 1).paddedLeft ('0', 2) + "/"
                 + juce::String ((int) items.size()) + "] " + name
                 + " (" + type.manufacturerName + ")"
                 + (items[i].instrument ? "  ·  instrument" : "  ·  effect"));

        const auto run = items[i].instrument ? runOnePlugin (rack, type, 0, 15000)
                                             : runOneEffect (rack, type, 15000);

        // The player built inside the run is gone by now; only here is it safe
        // to destroy the host, including a hung one (stop() kills it).
        rack.restart (1);
        rack.restart (PluginRack::insertSlot (1));

        juce::String status;
        juce::String details;

        switch (run.outcome)
        {
            case SmokeRun::Outcome::ok:
                ++ok;
                status = "OK";
                details = "peak " + juce::String (run.peak, 4)
                        + "  rms " + juce::String (run.rms, 5)
                        + "  latency " + juce::String (run.latency)
                        + (run.stateBytes >= 0 ? "  state " + juce::String (run.stateBytes) + " B"
                                               : juce::String ("  no state"));
                break;

            case SmokeRun::Outcome::silent:
                ++silent;
                status = "SILENT";
                details = "peak " + juce::String (run.peak, 4)
                        + (run.stateBytes >= 0 ? "  state " + juce::String (run.stateBytes) + " B"
                                               : juce::String());
                break;

            case SmokeRun::Outcome::loadFailed:
            case SmokeRun::Outcome::buildFailed:
                ++loadFailed;
                status = "LOAD";
                details = run.message;
                break;

            case SmokeRun::Outcome::crashed:
                ++crashed;
                status = "CRASH";
                details = run.message;
                break;

            case SmokeRun::Outcome::stalled:
                ++stalled;
                status = "STALL";
                details = run.message;
                break;

            case SmokeRun::Outcome::stateMismatch:
                ++stateIssues;
                status = "STATE";
                details = run.stateReloadFailed
                            ? "document reload: " + run.message
                            : juce::String ("state round-trip changed");
                break;
        }

        sayLine ("       " + status + "  " + details);

        if (run.outcome != SmokeRun::Outcome::ok)
            problems.add (name + " — " + status
                          + (details.isNotEmpty() ? ": " + details : juce::String()));
    }

    sayLine ("");
    sayLine ("matrix: " + juce::String (ok) + " ok, " + juce::String (silent) + " silent, "
             + juce::String (loadFailed) + " load/build failed, " + juce::String (crashed)
             + " crashed, " + juce::String (stalled) + " stalled, "
             + juce::String (stateIssues) + " state mismatch");

    if (problems.isEmpty())
        sayLine ("matrix: every plugin rendered audio and round-tripped its state");
    else
    {
        sayLine ("matrix: problems (" + juce::String (problems.size()) + "):");

        for (const auto& problem : problems)
            sayLine ("  " + problem);
    }

    return crashed > 0 || stalled > 0 ? 1 : 0;
}

// ===================================================================== rack

PluginRack::PluginRack()
{
    formats_.addDefaultFormats();
}

PluginRack::~PluginRack() = default;

void PluginRack::setAudioConfig (double sampleRate, int maxBlockSize)
{
    const double rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int block = std::max (1, maxBlockSize);

    if (rate != sampleRate_ || block != maxBlockSize_)
        slots_.clear();   // hosts prepared for the old config

    sampleRate_ = rate;
    maxBlockSize_ = block;
}

sandbox::HostProcess* PluginRack::hostFor (model::TrackId track, const std::string& key,
                                           const std::string& state, juce::String& error,
                                           int crashAfterBlocks)
{
    error.clear();

    if (auto it = slots_.find (track);
        it != slots_.end() && it->second.key == key
        && it->second.host != nullptr && it->second.host->isAlive())
    {
        return it->second.host.get();
    }

    if (key.rfind ("vst3:", 0) != 0 || key.size() <= 5)
    {
        error = "not a VST3 plugin";
        return nullptr;
    }

    const auto type = list_.getTypeForIdentifierString (juce::String (key.substr (5)));

    if (type == nullptr)
    {
        error = "plugin not in the scanned list (scan VST3 plugins)";
        return nullptr;
    }

    auto xml = type->createXml();

    if (xml == nullptr)
    {
        error = "the plugin description could not be serialised";
        return nullptr;
    }

    // The editor window the host creates later is owned by the DAW window, so
    // it stays above it and minimises with it (ADR 0060). Headless runs (the
    // render smoke tests) have no top-level window and pass 0.
    std::uintptr_t ownerWindow = 0;

    if (auto* top = juce::TopLevelWindow::getTopLevelWindow (0))
        ownerWindow = reinterpret_cast<std::uintptr_t> (top->getWindowHandle());

    auto host = std::make_unique<sandbox::HostProcess> (
        sandbox::currentExecutablePath(), xml->toString().toStdString(), state,
        sampleRate_, maxBlockSize_, 60000, crashAfterBlocks, ownerWindow);

    if (! host->isReady())
    {
        error = host->error().empty() ? juce::String ("the plugin host failed")
                                      : juce::String (host->error());
        return nullptr;
    }

    auto* raw = host.get();
    slots_.insert_or_assign (track, Slot { key, std::move (host), false });
    return raw;
}

sandbox::HostProcess* PluginRack::hostIfPresent (model::TrackId track) const
{
    const auto it = slots_.find (track);

    if (it == slots_.end() || it->second.host == nullptr || ! it->second.host->isAlive())
        return nullptr;

    return it->second.host.get();
}

bool PluginRack::captureState (model::TrackId track, std::string& bytes)
{
    const auto it = slots_.find (track);

    if (it == slots_.end() || it->second.host == nullptr)
        return false;

    // An empty chunk means the plugin did not answer usefully; keep the last
    // good state in the document rather than clearing it.
    return it->second.host->captureState (bytes, 700) && ! bytes.empty();
}

bool PluginRack::showEditor (model::TrackId track)
{
    const auto it = slots_.find (track);

    if (it == slots_.end() || it->second.host == nullptr)
        return false;

    return it->second.host->setEditorOpen (true);
}

void PluginRack::restart (model::TrackId track)
{
    slots_.erase (track);
}

void PluginRack::retain (const model::Project& project)
{
    const auto insertExists = [&project] (model::TrackId slot, const std::string& key)
    {
        for (const auto& track : project.tracks())
            for (const auto& insert : track.inserts)
                if (insertSlot (insert.id) == slot && insert.key == key)
                    return true;

        for (const auto& insert : project.masterTrack().inserts)   // ADR 0123
            if (insertSlot (insert.id) == slot && insert.key == key)
                return true;

        return false;
    };

    for (auto it = slots_.begin(); it != slots_.end();)
    {
        const bool isInsert = (it->first & insertSlot (0)) != 0;
        const auto* track = isInsert ? nullptr : project.findTrack (it->first);
        const bool keep = isInsert ? insertExists (it->first, it->second.key)
                                   : track != nullptr && track->instrument == it->second.key;

        if (! keep)
            it = slots_.erase (it);
        else
            ++it;
    }
}

juce::String PluginRack::pollHealth()
{
    for (auto& [track, slot] : slots_)
    {
        if (slot.host != nullptr && ! slot.host->isAlive() && ! slot.crashReported)
        {
            slot.crashReported = true;
            const bool isInsert = (track & insertSlot (0)) != 0;

            return "plugin crashed: " + displayName (slot.key)
                 + (isInsert
                        ? " — the insert is silent (track menu → Inserts → Restart effect)"
                        : " — the track is silent (track menu → Restart instrument)");
        }
    }

    return {};
}

int PluginRack::addVst3File (const juce::File& bundle, juce::String& report)
{
    auto* vst3 = findVst3 (formats_);

    if (vst3 == nullptr)
    {
        report = "VST3 hosting is not compiled in";
        return 0;
    }

    juce::OwnedArray<juce::PluginDescription> found;
    list_.scanAndAddFile (bundle.getFullPathName(), true, found, *vst3);
    report = found.isEmpty() ? "no plugin found in " + bundle.getFileName() : juce::String();
    return found.size();
}

bool PluginRack::loadList (const juce::File& file)
{
    if (const auto xml = juce::parseXML (file))
    {
        list_.recreateFromXml (*xml);
        return true;
    }

    return false;
}

bool PluginRack::saveList (const juce::File& file) const
{
    if (const auto xml = list_.createXml())
        return file.getParentDirectory().createDirectory() && xml->writeTo (file);

    return false;
}

std::vector<juce::PluginDescription> PluginRack::instruments() const
{
    std::vector<juce::PluginDescription> result;

    for (const auto& type : list_.getTypes())
        if (type.isInstrument)
            result.push_back (type);

    std::sort (result.begin(), result.end(), [] (const auto& a, const auto& b)
    {
        return a.name.compareIgnoreCase (b.name) < 0;
    });
    return result;
}

std::vector<juce::PluginDescription> PluginRack::effects() const
{
    std::vector<juce::PluginDescription> result;

    for (const auto& type : list_.getTypes())
        if (! type.isInstrument)
            result.push_back (type);

    std::sort (result.begin(), result.end(), [] (const auto& a, const auto& b)
    {
        return a.name.compareIgnoreCase (b.name) < 0;
    });
    return result;
}

std::string PluginRack::keyFor (const juce::PluginDescription& description)
{
    return "vst3:" + description.createIdentifierString().toStdString();
}

juce::String PluginRack::displayName (const std::string& key) const
{
    if (isPhlyKey (key))
        return phlyDisplayName (key);   // built-in device (ADR 0043)

    if (key == "phree:sidechain")
        return "SIDECHAIN";   // ADR 0058

    if (key.rfind ("vst3:", 0) != 0)
        return juce::String (key);

    if (const auto type = list_.getTypeForIdentifierString (juce::String (key.substr (5))))
        return type->name;

    return "missing plugin";
}

// ============================================================== scan job

/// Probes bundles one child process at a time on a background thread.
class PluginRack::ScanJob final : public juce::Thread
{
public:
    static constexpr int timeoutMs = 20000;

    explicit ScanJob (juce::StringArray bundles)
        : Thread ("PhreeDaw VST3 scan"), bundles_ (std::move (bundles))
    {
    }

    ~ScanJob() override
    {
        signalThreadShouldExit();
        stopThread (timeoutMs + 5000);
    }

    void run() override
    {
        const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        std::vector<juce::PluginDescription> found;
        juce::StringArray failed;

        for (int i = 0; i < bundles_.size() && ! threadShouldExit(); ++i)
        {
            done_.store (i, std::memory_order_relaxed);

            juce::ChildProcess child;
            const bool started = child.start (juce::StringArray { exe.getFullPathName(), "--scan-vst3",
                                                                  bundles_[i] },
                                              juce::ChildProcess::wantStdOut);

            // JUCE's pipe read blocks while the child runs, so a reader thread
            // drains stdout (a full pipe would stall the child) while this
            // thread keeps the timeout. Killing the child ends the read.
            juce::MemoryOutputStream text;
            std::thread reader ([&]
            {
                char buffer[4096];

                while (started)
                {
                    const int got = child.readProcessOutput (buffer, (int) sizeof (buffer));

                    if (got <= 0)
                        break;

                    text.write (buffer, (size_t) got);
                }
            });

            bool finished = false;

            for (int waited = 0; started && waited < timeoutMs && ! threadShouldExit(); waited += 100)
                if ((finished = child.waitForProcessToFinish (100)))
                    break;

            if (! finished)
                child.kill();

            reader.join();

            if (! finished)
            {
                failed.add (juce::File (bundles_[i]).getFileName() + " (timeout)");
                continue;
            }

            // Some plugins print their own diagnostics to stdout before the
            // XML (Arturia: "## ExtendedFilename : 0"), which used to make the
            // whole bundle look unscannable. Cut the payload out of the noise.
            const auto raw = text.toString();
            const auto first = raw.indexOf ("<PLUGINS");
            const auto last = raw.lastIndexOf ("</PLUGINS>");
            const auto payload = first >= 0 && last > first
                                     ? raw.substring (first, last + (int) std::strlen ("</PLUGINS>"))
                                     : raw;
            const auto xml = juce::parseXML (payload);

            if (child.getExitCode() != 0 || xml == nullptr)
            {
                failed.add (juce::File (bundles_[i]).getFileName());
                continue;
            }

            for (auto* element : xml->getChildIterator())
            {
                juce::PluginDescription type;

                if (type.loadFromXml (*element))
                    found.push_back (type);
            }
        }

        done_.store (bundles_.size(), std::memory_order_relaxed);

        if (! threadShouldExit())
            juce::MessageManager::callAsync ([callback = finished_, found, failed]
                                             { callback (found, failed); });
    }

    [[nodiscard]] int total() const noexcept { return bundles_.size(); }
    [[nodiscard]] int done() const noexcept { return done_.load (std::memory_order_relaxed); }

    std::function<void (std::vector<juce::PluginDescription>, juce::StringArray)> finished_;

private:
    juce::StringArray bundles_;
    std::atomic<int> done_ { 0 };
};

bool PluginRack::startScan (std::function<void (const juce::String&)> onDone)
{
    if (isScanning())
        return false;

    auto* vst3 = findVst3 (formats_);

    if (vst3 == nullptr)
    {
        if (onDone)
            onDone ("VST3 hosting is not compiled in");

        return true;
    }

    const auto bundles = vst3->searchPathsForPlugins (vst3->getDefaultLocationsToSearch(),
                                                      true, false);

    scan_ = std::make_unique<ScanJob> (bundles);
    scan_->finished_ = [this, alive = std::weak_ptr<bool> (alive_), onDone]
                       (std::vector<juce::PluginDescription> found, juce::StringArray failed)
    {
        if (alive.expired())
            return;   // the rack (and the window) are already gone

        for (const auto& type : found)
            list_.addType (type);

        scan_.reset();

        if (onDone)
            onDone (failed.isEmpty() ? juce::String()
                                     : juce::String (failed.size()) + " failed: "
                                           + failed.joinIntoString (", "));
    };
    scan_->startThread();
    return true;
}

bool PluginRack::isScanning() const noexcept
{
    return scan_ != nullptr;
}

juce::String PluginRack::scanProgress() const
{
    if (scan_ == nullptr)
        return {};

    return juce::String (scan_->done()) + "/" + juce::String (scan_->total());
}

} // namespace phree::m3
