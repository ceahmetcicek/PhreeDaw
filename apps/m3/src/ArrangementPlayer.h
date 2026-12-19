#pragma once

#include <phree/dsp/GainNode.h>
#include <phree/dsp/SamplerNode.h>
#include <phree/engine/Transport.h>
#include <phree/graph/AudioGraph.h>
#include "ContentBank.h"
#include <phree/model/Project.h>

#include "AudioClipNode.h"
#include "AutomationNode.h"
#include "ClipLoop.h"
#include "LiveMidi.h"
#include "MonitorNode.h"
#include "NoteInstrument.h"
#include "Sidechain.h"
#include "StripFactory.h"
#include "TrackMeterNode.h"
#include "Warp.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <utility>
#include <vector>

namespace phree::m3
{

/**
    M3 arrangement playback: model::Clip driven by Clip::placement.

    A clip is audible while the transport is inside

        [placement.start, placement.start + placement.length)

    on its own track. Content is beat-based: its note cycle repeats for as long
    as the placement lasts, so a two-bar clip can use a one-bar pattern. The
    arrangement length is the end of the last clip; playback stops there.

    There is no second clip type and no copied clip list: build() reads the
    project's clipOrder.

    Slice boundaries:
      - arrangement playback starts at sample 0 and can be seeked while stopped
        or playing;
      - editing happens in the model, then the owner rebuilds this player and
        restores the transport position/play state with
        setPositionImmediately() + setPlaying(), or, when it was playing, with
        resumePlaying() after releaseInstruments() carried the sounding ones
        across; the handover never cuts a held note.

    Threading:
      - prepare()/build() are message-thread only and allocate.
      - setPlaying()/requestSeek() are message-thread, lock free and safe while
        process() runs.
      - process() is the audio thread: no allocation, locks, I/O, exceptions or
        shared_ptr copies. The graph, clip tables and sample buffers live in
        build(); all event scheduling reuses SamplerNode's preallocated ring.
*/
class ArrangementPlayer
{
public:
    /// Track count follows the project (ADR 0097): `tracks_` and the published
    /// clip table are sized in build(), so there is no engine cap.

    /// Message thread, called once per track during build(). Returns the
    /// track's instrument node (a hosted plugin), or null to use the built-in
    /// sampler with the bank's sample. The player owns the returned node (it
    /// lives in the graph); whatever it wraps must outlive the player.
    using InstrumentFactory =
        std::function<std::unique_ptr<NoteInstrument> (const model::Track&)>;

    /// Decoded audio-pool entries at the engine sample rate (ADR 0031). An
    /// audio clip whose entry is missing here is silent (missing file).
    using AudioBank = std::map<model::AudioFileId, std::shared_ptr<const dsp::SampleBuffer>>;

    /// The decoded freeze file a frozen track plays (ADR 0125), or null when
    /// the track is not frozen or its file is not in `audio`; then the live
    /// chain plays. Message thread.
    [[nodiscard]] static const std::shared_ptr<const dsp::SampleBuffer>* frozenAudio (
        const model::Track& track, const AudioBank* audio) noexcept;

    /// Message thread, once per active (not bypassed) insert during build()
    /// (ADR 0041). Returns the effect node, or null to leave that insert out
    /// of the path (unknown or failed plugin: the track plays dry).
    using InsertFactory =
        std::function<std::unique_ptr<engine::AudioNode> (const model::Track&, const model::Insert&)>;

    ArrangementPlayer();
    ~ArrangementPlayer();

    ArrangementPlayer (const ArrangementPlayer&) = delete;
    ArrangementPlayer& operator= (const ArrangementPlayer&) = delete;

    /// Message thread. Call before build().
    void prepare (double sampleRate, int maxBlockSize);

    /// Message thread, once per player. Builds one sampler + gain per project
    /// track. Fails if a clip has no valid content, a track mixes samples
    /// across its clips (one sampler per track), or the graph is exhausted.
    bool build (const model::Project& project, const m3::ContentBank& bank,
                const InstrumentFactory& instruments = {},
                const AudioBank* audio = nullptr,
                const InsertFactory& inserts = {},
                const WarpBank* warped = nullptr,
                const StripFactory& strips = {});

    [[nodiscard]] bool isBuilt() const noexcept { return built_; }
    [[nodiscard]] int trackCount() const noexcept { return (int) tracks_.size(); }
    [[nodiscard]] int latencySamples() const noexcept { return graph_.latencySamples(); }

    /// Post-fader peaks published by the track's meter node. Exchanges the
    /// audio thread's block peaks for zero, so one UI reader per frame.
    /// Message thread, lock free. False when the index or meter is missing.
    bool takeTrackPeak (int track, float& left, float& right) noexcept
    {
        if (track < 0 || track >= (int) tracks_.size())
            return false;

        TrackMeterNode* meter = tracks_[(std::size_t) track].meter;

        if (meter == nullptr)
            return false;

        left = meter->takePeakLeft();
        right = meter->takePeakRight();
        return true;
    }

    /// End of the last clip, in samples. 0 for an empty arrangement.
    [[nodiscard]] std::int64_t lengthSamples() const noexcept { return publishedLength_; }

    /// Message thread, lock free. Starts/stops the arrangement transport.
    /// Stopping keeps the playhead; starting again at the end rewinds to 0.
    /// Starting past the end plays from there (freewheel) instead: the
    /// timeline is clickable wherever the ruler shows it.
    void setPlaying (bool shouldPlay) noexcept;
    [[nodiscard]] bool isPlaying() const noexcept
    {
        return uiPlaying_.load (std::memory_order_relaxed);
    }

    /// Message thread, lock free. Anywhere from 0 on, including the empty
    /// tail past the last clip, so a click in the timeline lands where it
    /// looks. Works while stopped, so the ruler can be scrubbed before play.
    void requestSeek (std::int64_t sample) noexcept;

    /// Message thread, lock free. Transport loop region in samples. When
    /// enabled, playback wraps from `end` back to `start` inside the same
    /// callback (no gap) instead of stopping at the arrangement end. An
    /// invalid/empty region disables wrapping.
    void setLoopRegion (bool enabled, std::int64_t start,
                        std::int64_t end) noexcept;

    /// Message thread. Seeks synchronously and resets all voices. Only call
    /// while the audio callback is detached; a rebuild uses this to keep the
    /// transport where it was before the edit.
    void setPositionImmediately (std::int64_t sample) noexcept;

    /// What one player leaves for the next.
    struct Handover;

    /// Message thread, callback detached, the last thing done with this player. It
    /// gives up the listed tracks' instruments still sounding, for the next player's
    /// factory to return, and renders silence from here on. Gives nothing unless the
    /// transport is running.
    [[nodiscard]] Handover releaseInstruments (const std::set<model::TrackId>&);

    /// Message thread, callback detached, instead of setPositionImmediately() and
    /// setPlaying(): carries on from `sample`, where the last player stopped, as if
    /// the transport had never stopped. A carried instrument keeps ringing, unless
    /// its clips changed: then it is silenced, so no note waits for a lost note-off.
    void resumePlaying (std::int64_t sample, const Handover&) noexcept;

    /// Device parameter automation (ADR 0057). `apply` gets the envelope's
    /// normalised value (0..1) at least every 64 samples, on the audio thread:
    /// it must be real-time safe (atomic stores). Message thread, after
    /// build() and before the player is attached to a callback.
    using ParamApply = void (*) (void* context, int param, float normalised) noexcept;
    void addParamLane (std::vector<model::AutomationPoint> points, ParamApply apply,
                       void* context, int param);
    static constexpr int paramStep = 64;

    /// Message thread, never while attached to a callback. false keeps the
    /// graph running past the last clip, an empty arrangement included: plugin
    /// latency and release/reverb tails in an offline render, and the window's
    /// transport, which runs until Stop. Default true.
    void setStopAtEnd (bool stop) noexcept { stopAtEnd_ = stop; }

    /// Message thread, while audio runs. Takes new notes, audio segments and placements
    /// without touching the graph: no gap, and what is ringing keeps ringing. The
    /// audio thread picks them up at its next block. False when the edit reaches
    /// something the graph has no node for, or a sampler file: rebuild instead.
    [[nodiscard]] bool updateClips (const model::Project&, const m3::ContentBank&,
                                   const AudioBank* audio = nullptr, const WarpBank* warped = nullptr);

    /// Last position published by the audio thread.
    [[nodiscard]] std::int64_t positionSamples() const noexcept
    {
        return uiPosition_.load (std::memory_order_relaxed);
    }

    /// Clip sounding on a track at the last processed block, or 0.
    [[nodiscard]] model::ClipId activeClipId (int track) const noexcept;

    /// Message thread, lock free. Live mixer moves while dragging update the
    /// graph's atomic GainNode targets; the owner applies the model command
    /// and rebuilds on release. Ignored for automated parameters and for a
    /// silenced (muted/soloed-out) track, so a drag cannot override mute.
    void setTrackGainDb (model::TrackId, double db) noexcept;
    void setTrackPan (model::TrackId, double pan) noexcept;
    void setTrackSendGain (model::TrackId owner, model::TrackId target,
                           double linearGain) noexcept;

    /// Message thread, lock free: the master fader's GainNode target. The
    /// owner moves it while the fader is dragged and applies SetMasterGain to
    /// the model on release (ADR 0069). Ignored while the master's volume
    /// is automated (ADR 0124): the lane carries the level then.
    void setMasterGainDb (double db) noexcept;

    /// Message thread, lock free. Mute/solo without a rebuild: the fader goes
    /// to exactly 0 (so post-fader sends die too) and comes back to the model
    /// gain, or 0 dB when volume automation drives the fader. The owner
    /// recomputes audibility for every track after a mute/solo command.
    void setTrackSilenced (model::TrackId, bool silenced) noexcept;

    /// Message thread. The shared live-keyboard bridge (may be null). Both
    /// players hold the same queue; only the active view's process() drains
    /// it, so the SPSC contract holds.
    void setLiveInput (LiveMidi* live) noexcept { live_ = live; }

    /// Message thread, lock free. Which track hears the device input (ADR
    /// 0074); 0 turns input monitoring off. Only a normal track has a monitor
    /// source, so a group or return id monitors nothing. The input then takes
    /// that track's inserts, fader, pan and post-fader sends, exactly like the
    /// take it is about to become.
    void setMonitorTrack (model::TrackId track) noexcept;

    /// Audio thread, before process(): this block's device input. The pointers
    /// are read during that one process() and are dead afterwards, so every
    /// block needs a fresh call; a block without one is silence. A null right
    /// channel means mono and feeds both sides.
    void setMonitorInput (const float* left, const float* right, int samples) noexcept;

    /// Audio thread. Renders numSamples of stereo output.
    void process (float* left, float* right, int numSamples) noexcept;

private:
    struct Event
    {
        double beat = 0.0;
        float velocity = 1.0f;
        double pitchRatio = 1.0;   // sampler
        int pitch = 60;            // instrument node
        double lengthBeats = 0.25; // instrument node: note-off after this

        friend bool operator== (const Event&, const Event&) = default;
    };

    struct Clip
    {
        model::ClipId id = 0;
        std::int64_t start = 0;
        std::int64_t length = 0;
        std::int64_t origin = 0;     // where the content cycle begins: start - offset
        double lengthBeats = 4.0;
        LoopWindow loopWindow;
        double maxNoteBeats = 0.0;   // longest note, bounds the note-off scan
        bool playOnce = false;       // the pattern's first cycle only
        bool eventsSorted = false;   // by beat: eventsNear can search them
        std::vector<Event> events;

        // Precomputed cycle geometry (updated whenever samplesPerBeat_ or clips change)
        double loopStart = 0.0;
        double loopEnd = 4.0;
        double cycleSamples = 0.0;
        double invCycleSamples = 0.0;
        double maxNoteLookBack = 0.0;

        // Sequential playback search cursors (reset on seek, stop, gap, or loop wrap)
        mutable std::size_t offCursor = 0;
        mutable std::size_t onCursor = 0;
        mutable std::int64_t lastOffCycle = std::numeric_limits<std::int64_t>::min();
        mutable std::int64_t lastOnCycle = std::numeric_limits<std::int64_t>::min();
        mutable std::int64_t lastOffBlockEnd = std::numeric_limits<std::int64_t>::min();
        mutable std::int64_t lastOnBlockEnd = std::numeric_limits<std::int64_t>::min();

        void resetCursors() const noexcept
        {
            offCursor = 0;
            onCursor = 0;
            lastOffCycle = std::numeric_limits<std::int64_t>::min();
            lastOnCycle = std::numeric_limits<std::int64_t>::min();
            lastOffBlockEnd = std::numeric_limits<std::int64_t>::min();
            lastOnBlockEnd = std::numeric_limits<std::int64_t>::min();
        }

        bool operator== (const Clip& o) const noexcept
        {
            return id == o.id && start == o.start && length == o.length && origin == o.origin
                && lengthBeats == o.lengthBeats && loopWindow == o.loopWindow
                && maxNoteBeats == o.maxNoteBeats && playOnce == o.playOnce
                && eventsSorted == o.eventsSorted && events == o.events;
        }
    };

public:
    struct Handover
    {
        std::map<model::TrackId, std::unique_ptr<NoteInstrument>> instruments;
        std::map<model::TrackId, std::vector<Clip>> clips;   // what each of them was playing
    };

private:
    /// The events of `clip` whose onset, in the cycle starting at `cycleBase`,
    /// can fall between the two samples. A superset in the clip's own order: the
    /// caller still tests each one exactly. Audio thread: no allocation.
    [[nodiscard]] std::span<const Event> eventsNear (const Clip& clip, double cycleBase, double loopStart,
                                                     double fromSample, double toSample) const noexcept;
    [[nodiscard]] std::span<const Event> eventsNear (const Clip& clip, double cycleBase, double loopStart,
                                                     double fromSample, double toSample,
                                                     std::size_t& cursor, std::int64_t cycle,
                                                     std::int64_t& lastCycle, bool isContiguous) const noexcept;

    struct SendNode
    {
        model::TrackId target = 0;
        dsp::GainNode* gain = nullptr;   // owned by graph_; post-fader send level
    };

    struct Track
    {
        model::TrackId id = 0;
        dsp::SamplerNode* sampler = nullptr;   // owned by graph_
        NoteInstrument* instrument = nullptr;  // owned by graph_; replaces sampler
        graph::NodeId instrumentId = graph::AudioGraph::invalidNode;
        AudioClipNode* audio = nullptr;        // owned by graph_; audio clips
        AutomationNode* automation = nullptr;  // owned by graph_; volume/pan lanes
        dsp::GainNode* gain = nullptr;         // owned by graph_; the fader
        TrackMeterNode* meter = nullptr;       // owned by graph_; post-fader peaks
        MonitorNode* monitor = nullptr;        // owned by graph_; device input (ADR 0074)
        graph::NodeId sumId = graph::AudioGraph::invalidNode;   // children/sends land here
        graph::NodeId postId = graph::AudioGraph::invalidNode;  // post-fader/automation
        std::vector<SendNode> sendNodes;
        double gainDb = 0.0;                   // last model/live fader value
        bool volumeAutomated = false;
        bool panAutomated = false;
        bool silenced = false;                 // muted or soloed out
        int rootNote = 60;                     // live play: pitch at 1x
        std::vector<Clip> clips;               // sorted by placement.start
    };

    struct ClipTable
    {
        std::vector<std::vector<Clip>> clips;   // indexed like tracks_
        std::vector<std::vector<AudioClipNode::Segment>> segments;
        std::int64_t length = 0;
    };

    [[nodiscard]] bool collectClips (const model::Project&, const m3::ContentBank&,
                                     const AudioBank*, const WarpBank*,
                                     std::vector<std::shared_ptr<const dsp::SampleBuffer>>&,
                                     std::vector<Track>&,
                                     std::vector<std::vector<AudioClipNode::Segment>>&,
                                     std::int64_t& end);
    void applyPendingClips() noexcept;

    // Message thread to audio thread, one table at a time. The audio thread swaps
    // the vectors and hands the table back in retiredClips_ to be freed there.
    std::atomic<ClipTable*> pendingClips_ { nullptr };
    std::atomic<ClipTable*> retiredClips_ { nullptr };
    std::int64_t publishedLength_ = 0;   // the message thread's view of lengthSamples_
    std::vector<std::shared_ptr<const dsp::SampleBuffer>> builtSamples_;
    std::vector<int> builtRootNotes_;

    void applySeek (std::int64_t sample) noexcept;
    void resetSamplers (std::int64_t sample) noexcept;
    void clearNotes() noexcept;
    void sendTransport (bool playing) noexcept;
    void publishActive (std::int64_t atSample) noexcept;
    void scheduleBlock (std::int64_t blockStart, int numSamples) noexcept;
    void scheduleInstrument (Track&, std::int64_t blockStart, int numSamples) noexcept;

    /// Audio thread. Hands one slice of this block's pending input to the
    /// monitor track's source; `offset` is where that slice starts inside the
    /// callback, so a block the graph splits into chunks never repeats the
    /// beginning of the input. Any other track's source is left silent.
    void routeMonitor (const float* left, const float* right, int samples,
                       int offset, int chunk) noexcept;

    /// Audio thread. Applies queued keyboard notes to the live track at the
    /// node clock, which is always the start of the block being rendered.
    void applyLive() noexcept;
    [[nodiscard]] Track* liveTrack() noexcept;
    /// True while a keyboard is open and the engine should keep rendering the
    /// graph even with the transport stopped (monitor without playing).
    [[nodiscard]] bool monitoring() const noexcept
    {
        return live_ != nullptr && live_->isEnabled();
    }

    engine::Transport transport_;
    graph::AudioGraph graph_;
    dsp::GainNode* master_ = nullptr;   // owned by graph_; the master fader

    // Master volume automation (ADR 0124): after the fader, which then holds
    // unity, like a track's volume lane (ADR 0034). Null without a lane.
    AutomationNode* masterAutomation_ = nullptr;   // owned by graph_
    bool masterVolumeAutomated_ = false;
    std::vector<Track> tracks_;
    std::int64_t lengthSamples_ = 0;

    double sampleRate_ = 48000.0;
    double samplesPerBeat_ = 24000.0;
    double beatsPerSample_ = 1.0 / 24000.0;
    int maxBlockSize_ = 0;
    bool built_ = false;
    bool stopAtEnd_ = true;

    void updateClipGeometry() noexcept;
    void resetPlaybackCursors() noexcept;

    struct ParamLane
    {
        std::vector<model::AutomationPoint> points;
        ParamApply apply = nullptr;
        void* context = nullptr;
        int param = 0;
    };
    std::vector<ParamLane> paramLanes_;

    // Sidechain (ADR 0058): one buffer pair per source track, sized at build.
    struct SidechainUse
    {
        graph::NodeId compId = graph::AudioGraph::invalidNode;
        SidechainCompNode* comp = nullptr;
    };
    std::vector<SidechainUse> sidechainUses_;
    std::vector<std::vector<float>> sidechainBuffers_;
    /// Audio-thread only. Set when playback starts past the arrangement: the
    /// transport then runs to the stop button instead of ending on the last
    /// clip, because the playhead the user clicked is the one they hear from.
    bool freewheel_ = false;
    bool buildAttempted_ = false;

    std::atomic<bool> playingRequest_ { false };
    std::atomic<bool> uiPlaying_ { false };
    std::atomic<std::int64_t> uiPosition_ { 0 };
    std::atomic<std::int64_t> seekRequest_ { -1 };

    /// Live keyboard (message -> audio, fixed ring) and the node timeline it
    /// schedules against. The node clock tracks the samplers'/instruments'
    /// own absolute counters: synced wherever the nodes are reparked, advanced
    /// by every processed block. It diverges from the transport only while the
    /// transport is stopped and live notes are still sounding.
    LiveMidi* live_ = nullptr;
    std::int64_t nodeClock_ = 0;

    /// Input monitoring (ADR 0074). setMonitorInput() stores this block's
    /// pointers on the audio thread; process() consumes them once, so a block
    /// nobody fed is silence instead of the previous block replayed.
    std::atomic<model::TrackId> monitorTrack_ { 0 };
    const float* monitorLeft_ = nullptr;
    const float* monitorRight_ = nullptr;
    int monitorSamples_ = 0;
    /// Audio thread only: the source the last routed block went to, so exactly
    /// that one is cleared when the armed track (or its node) changes.
    MonitorNode* monitorRouted_ = nullptr;
    int liveHeld_ = 0;
    /// Audio thread only: the track the held keys sounded on. When the
    /// keyboard moves on with keys down, their note-offs go to the new track,
    /// so this one is let go of instead of droning (or sequencing) forever.
    model::TrackId liveSounding_ = 0;
    /// Blocks the graph keeps rendering after the last keyboard event, so a
    /// one-shot (or a plugin release) is not cut the moment the key is up.
    static constexpr int liveTailBlocks = 128;
    int liveTail_ = 0;
    /// Audio thread only. After a stop the graph keeps rendering until the
    /// output has been quiet for a moment (30 s at most), so releases and
    /// effect tails finish instead of freezing mid-way and coming back when
    /// a key on any track next wakes the graph (found in the window, 8 Nov).
    std::int64_t stopTailLeft_ = 0;
    std::int64_t stopQuiet_ = 0;
    void beginStopTail() noexcept
    {
        stopTailLeft_ = (std::int64_t) (sampleRate_ * 30.0);
        stopQuiet_ = 0;
    }

    std::atomic<bool> loopEnabled_ { false };
    std::atomic<std::int64_t> loopStart_ { 0 };
    std::atomic<std::int64_t> loopEnd_ { 0 };
    std::vector<std::atomic<model::ClipId>> activeClip_;
};

} // namespace phree::m3
