#include "ArrangementPlayer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <utility>

namespace phree::m3
{

namespace
{
    constexpr std::int64_t kMaxCyclesPerBlock = 64;

    double sanitiseTempo (double bpm) noexcept
    {
        if (! (bpm >= 20.0))
            return 20.0;

        return bpm > 999.0 ? 999.0 : bpm;
    }
} // namespace

const std::shared_ptr<const dsp::SampleBuffer>* ArrangementPlayer::frozenAudio (
    const model::Track& track, const AudioBank* audio) noexcept
{
    if (! track.freeze.has_value() || audio == nullptr)
        return nullptr;

    const auto it = audio->find (track.freeze->audio);
    return it != audio->end() && it->second != nullptr && it->second->numSamples() > 0
         ? &it->second : nullptr;
}

ArrangementPlayer::ArrangementPlayer() = default;

ArrangementPlayer::~ArrangementPlayer()
{
    delete pendingClips_.load();
    delete retiredClips_.load();
}

void ArrangementPlayer::updateClipGeometry() noexcept
{
    for (auto& track : tracks_)
    {
        for (auto& clip : track.clips)
        {
            clip.loopStart = clip.loopWindow.active ? clip.loopWindow.startBeat : 0.0;
            clip.loopEnd = clip.loopWindow.active ? clip.loopWindow.endBeat : clip.lengthBeats;
            clip.cycleSamples = (clip.loopEnd - clip.loopStart) * samplesPerBeat_;
            clip.invCycleSamples = clip.cycleSamples > 0.0 ? (1.0 / clip.cycleSamples) : 0.0;
            clip.maxNoteLookBack = clip.maxNoteBeats * samplesPerBeat_;
            clip.resetCursors();
        }
    }
}

void ArrangementPlayer::resetPlaybackCursors() noexcept
{
    for (auto& track : tracks_)
        for (auto& clip : track.clips)
            clip.resetCursors();
}

void ArrangementPlayer::prepare (double sampleRate, int maxBlockSize)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlockSize_ = maxBlockSize > 0 ? maxBlockSize : 0;

    transport_.prepare (sampleRate_);

    if (built_)
    {
        graph_.prepare (sampleRate_, maxBlockSize_);
        samplesPerBeat_ = transport_.samplesPerBeat();
        beatsPerSample_ = samplesPerBeat_ > 0.0 ? (1.0 / samplesPerBeat_) : 0.0;
        updateClipGeometry();
        resetPlaybackCursors();
    }
}

bool ArrangementPlayer::collectClips (const model::Project& project, const m3::ContentBank& bank,
                                      const AudioBank* audio, const WarpBank* warped,
                                      std::vector<std::shared_ptr<const dsp::SampleBuffer>>& trackSamples,
                                      std::vector<Track>& runtimeTracks,
                                      std::vector<std::vector<AudioClipNode::Segment>>& audioSegments,
                                      std::int64_t& arrangementEnd)
{
    const auto& projectTracks = project.tracks();
    runtimeTracks.reserve (projectTracks.size());

    for (std::size_t trackIndex = 0; trackIndex < projectTracks.size(); ++trackIndex)
    {
        const auto& projectTrack = projectTracks[trackIndex];
        Track runtimeTrack;

        // A frozen track (ADR 0125) plays its freeze file as one segment,
        // with no fades, in place of every clip it renders; its clips are
        // still collected for the active-clip display and the length.
        const auto* frozen = frozenAudio (projectTrack, audio);

        if (frozen != nullptr)
        {
            AudioClipNode::Segment segment;
            segment.start = projectTrack.freeze->start;
            segment.length = (*frozen)->numSamples();
            segment.audio = *frozen;
            segment.exactEdges = true;
            audioSegments[trackIndex].push_back (std::move (segment));
        }

        for (const auto clipId : projectTrack.clipOrder)
        {
            const model::Clip* source = project.findClip (clipId);

            if (source == nullptr
                || source->placement.start < 0
                || source->placement.length <= 0)
                return false;

            // Audio clips play from the audio pool, not the note bank. A
            // missing decode is a silent clip, never a failed build.
            if (source->content.kind == model::ContentKind::Audio)
            {
                // A warped clip plays its stretched buffer; a missing render
                // (too short, or warp disabled) falls back to the plain file.
                const std::shared_ptr<const dsp::SampleBuffer>* buffer = nullptr;

                if (warped != nullptr)
                    if (const auto key = warpKeyFor (*source, project.tempo()))
                        if (const auto it = warped->find (*key); it != warped->end())
                            buffer = &it->second.buffer;

                if (buffer == nullptr && audio != nullptr)
                    if (const auto it = audio->find (source->content.id); it != audio->end())
                        buffer = &it->second;

                if (buffer != nullptr && frozen == nullptr)
                {
                    // The loop slice is content samples of the buffer that was
                    // chosen here, warped or plain, so the sample editor's
                    // LOOP button (ADR 0046) is what the node repeats.
                    const bool loops = source->loop.enabled
                                    && source->loop.end > source->loop.start;

                    audioSegments[trackIndex].push_back ({ source->placement.start,
                                                           source->placement.length,
                                                           source->placement.offset,
                                                           *buffer,
                                                           (float) std::pow (10.0, source->mix.gainDb / 20.0),
                                                           source->mix.fadeIn,
                                                           source->mix.fadeOut,
                                                           loops ? source->loop.start : 0,
                                                           loops ? source->loop.end : 0 });
                }

                Clip clip;   // no events: only for the active-clip display
                clip.id = source->id;
                clip.start = source->placement.start;
                clip.length = source->placement.length;
                arrangementEnd = std::max (arrangementEnd, clip.start + clip.length);
                runtimeTrack.clips.push_back (std::move (clip));
                continue;
            }

            const m3::ClipContent* content = bank.find (source->content.id);

            if (content == nullptr || content->sample == nullptr
                || ! (content->lengthBeats > 0.0)
                || ! std::isfinite (content->lengthBeats))
                return false;

            // One sampler per track means one instrument per track. Mixing
            // samples here would silently play the wrong sound on later clips.
            if (trackSamples[trackIndex] == nullptr)
                trackSamples[trackIndex] = content->sample;
            else if (trackSamples[trackIndex].get() != content->sample.get())
                return false;

            Clip clip;
            clip.id = source->id;
            clip.start = source->placement.start;
            clip.length = source->placement.length;
            // A split or left-trimmed pattern clip plays its content from
            // `offset` in: the cycle is anchored before the visible start.
            clip.origin = source->placement.start - source->placement.offset;
            clip.lengthBeats = content->lengthBeats;
            clip.loopWindow = loopWindowFor (source->loop, content->lengthBeats,
                                             samplesPerBeat_);
            clip.playOnce = source->loop.once;

            // Live play uses the same pitch mapping as the clip events below:
            // the content's root note is the one that plays at 1x.
            runtimeTrack.rootNote = content->rootNote;
            clip.events.reserve (content->notes.size());

            // Note lengths live in the model pattern; the bank keeps the notes
            // in the same order (contentFromProject), so index i matches.
            const auto* pattern = project.findPattern (source->content.id);
            const bool lengthsMatch = pattern != nullptr
                                   && pattern->notes.size() == content->notes.size();

            for (std::size_t noteIndex = 0; noteIndex < content->notes.size(); ++noteIndex)
            {
                const auto& note = content->notes[noteIndex];
                const double noteBeats = lengthsMatch
                    ? pattern->notes[noteIndex].length : 0.25;

                if (! std::isfinite (note.beat)
                    || note.beat < 0.0
                    || note.beat >= content->lengthBeats)
                    continue;

                clip.events.push_back ({
                    note.beat,
                    note.velocity,
                    std::pow (2.0, (double) (std::clamp (note.pitch, 0, 127)
                                              - content->rootNote)
                                      / 12.0),
                    std::clamp (note.pitch, 0, 127),
                    noteBeats > 0.0 && std::isfinite (noteBeats) ? noteBeats : 0.25
                });
                clip.maxNoteBeats = std::max (clip.maxNoteBeats, clip.events.back().lengthBeats);
            }

            clip.eventsSorted = std::is_sorted (clip.events.begin(), clip.events.end(),
                                                [] (const Event& a, const Event& b) { return a.beat < b.beat; });

            clip.loopStart = clip.loopWindow.active ? clip.loopWindow.startBeat : 0.0;
            clip.loopEnd = clip.loopWindow.active ? clip.loopWindow.endBeat : clip.lengthBeats;
            clip.cycleSamples = (clip.loopEnd - clip.loopStart) * samplesPerBeat_;
            clip.invCycleSamples = clip.cycleSamples > 0.0 ? (1.0 / clip.cycleSamples) : 0.0;
            clip.maxNoteLookBack = clip.maxNoteBeats * samplesPerBeat_;
            clip.resetCursors();

            arrangementEnd = std::max (arrangementEnd,
                                       clip.start + clip.length);
            runtimeTrack.clips.push_back (std::move (clip));
        }

        runtimeTracks.push_back (std::move (runtimeTrack));
    }

    return true;
}

bool ArrangementPlayer::updateClips (const model::Project& project, const m3::ContentBank& bank,
                                     const AudioBank* audio, const WarpBank* warped)
{
    if (! built_ || project.tracks().size() != tracks_.size())
        return false;

    // Audio-thread leftovers from the last swap are freed here, off that thread.
    delete retiredClips_.exchange (nullptr, std::memory_order_acquire);

    std::vector<std::shared_ptr<const dsp::SampleBuffer>> samples (tracks_.size());
    std::vector<Track> fresh;
    std::vector<std::vector<AudioClipNode::Segment>> segments (tracks_.size());
    std::int64_t end = 0;

    if (! collectClips (project, bank, audio, warped, samples, fresh, segments, end))
        return false;

    // A sampler file lives in the graph's nodes: that edit still needs the rebuild.
    if (samples != builtSamples_)
        return false;

    auto table = std::make_unique<ClipTable>();
    table->length = end;

    for (std::size_t i = 0; i < fresh.size(); ++i)
    {
        if (project.tracks()[i].id != tracks_[i].id || fresh[i].rootNote != builtRootNotes_[i])
            return false;

        // The first audio on a track needs a node the graph does not have yet.
        if (tracks_[i].audio == nullptr && ! segments[i].empty())
            return false;

        table->clips.push_back (std::move (fresh[i].clips));
        table->segments.push_back (AudioClipNode::usable (std::move (segments[i])));
    }

    publishedLength_ = end;

    // One still waiting was never applied, so the audio thread cannot be using it.
    delete pendingClips_.exchange (table.release(), std::memory_order_acq_rel);
    return true;
}

void ArrangementPlayer::applyPendingClips() noexcept
{
    // Only once the last table has been collected: this thread must never free one.
    if (retiredClips_.load (std::memory_order_acquire) != nullptr)
        return;

    auto* table = pendingClips_.exchange (nullptr, std::memory_order_acq_rel);

    if (table == nullptr)
        return;

    for (std::size_t i = 0; i < tracks_.size(); ++i)
    {
        // A note-off that was due may have just left with its note. Sampler
        // one-shots end by themselves; an instrument note would hang.
        if (tracks_[i].instrument != nullptr && tracks_[i].clips != table->clips[i])
            tracks_[i].instrument->allNotesOff();

        tracks_[i].clips.swap (table->clips[i]);   // no allocation

        if (tracks_[i].audio != nullptr)
            tracks_[i].audio->swapSegments (table->segments[i]);
    }

    lengthSamples_ = table->length;
    resetPlaybackCursors();
    retiredClips_.store (table, std::memory_order_release);
}

bool ArrangementPlayer::build (const model::Project& project,
                               const m3::ContentBank& bank,
                               const InstrumentFactory& instruments,
                               const AudioBank* audio,
                               const InsertFactory& inserts,
                               const WarpBank* warped,
                               const StripFactory& strips)
{
    if (built_ || buildAttempted_ || maxBlockSize_ <= 0)
        return false;

    buildAttempted_ = true;

    const auto& projectTracks = project.tracks();

    activeClip_ = std::vector<std::atomic<model::ClipId>> (projectTracks.size());

    for (auto& clip : activeClip_)
        clip.store (0, std::memory_order_relaxed);

    transport_.prepare (sampleRate_);
    transport_.setTempo (sanitiseTempo (project.tempo()));
    samplesPerBeat_ = transport_.samplesPerBeat();
    beatsPerSample_ = samplesPerBeat_ > 0.0 ? (1.0 / samplesPerBeat_) : 0.0;

    if (! (samplesPerBeat_ > 0.0) || ! std::isfinite (samplesPerBeat_))
        return false;

    std::vector<std::shared_ptr<const dsp::SampleBuffer>> trackSamples (projectTracks.size());
    std::vector<Track> runtimeTracks;
    std::vector<std::vector<AudioClipNode::Segment>> audioSegments (projectTracks.size());

    std::int64_t arrangementEnd = 0;

    if (! collectClips (project, bank, audio, warped, trackSamples, runtimeTracks, audioSegments, arrangementEnd))
        return false;

    builtSamples_ = trackSamples;
    builtRootNotes_.clear();

    for (const auto& runtime : runtimeTracks)
        builtRootNotes_.push_back (runtime.rootNote);

    publishedLength_ = arrangementEnd;

    tracks_ = std::move (runtimeTracks);
    lengthSamples_ = arrangementEnd;

    // ---------------------------------------------------------------- graph
    //
    // Routing (ADR 0047): every track gets a fader; normal tracks also get a
    // source and an insert chain, while buses are pure summing points. The
    // fader's output (or its automation node) is the post-fader signal, which
    // fans out to the track's output and to one GainNode per send. AudioGraph
    // sums and PDC-aligns every group and return input.

    // Master volume lane (ADR 0124): while it has points the fader holds
    // unity and an AutomationNode after it carries the level, exactly as a
    // track's volume lane does. Without one nothing changes, bit for bit.
    std::vector<model::AutomationPoint> masterVolume;

    for (const auto& lane : project.masterTrack().automationLanes)
        if (lane.parameter == "volume" && ! lane.points.empty())
            masterVolume = lane.points;

    masterVolumeAutomated_ = ! masterVolume.empty();

    auto master = std::make_unique<dsp::GainNode>();
    master->setGainDb (masterVolumeAutomated_ ? 0.0f
                                              : (float) project.masterGainDb());   // master fader (ADR 0069)
    master->setPan (0.0f);

    master_ = master.get();
    const graph::NodeId masterId = graph_.addNode (std::move (master));

    if (masterId == graph::AudioGraph::invalidNode)
        return false;

    graph::NodeId masterOut = masterId;

    if (masterVolumeAutomated_)
    {
        auto automation = std::make_unique<AutomationNode> (std::move (masterVolume),
                                                            std::vector<model::AutomationPoint> {});
        masterAutomation_ = automation.get();
        const graph::NodeId autoId = graph_.addNode (std::move (automation));

        if (autoId == graph::AudioGraph::invalidNode || ! graph_.connect (masterId, autoId))
            return false;

        masterOut = autoId;
    }

    // Master devices (ADR 0123): the mix -> inserts -> [strip] -> master
    // fader, built like a bus's chain. The first node is where every track
    // lands, so the graph sums (and PDC-aligns) the whole mix there. With no
    // devices the tracks land on the fader as before, bit for bit.
    graph::NodeId masterSum = masterId;
    {
        const model::Track& masterTrack = project.masterTrack();
        graph::NodeId tail = masterId;   // chain is built back to front

        if (strips)
            for (const auto slot : { model::StripSlot::comp, model::StripSlot::eq })
            {
                if (! masterTrack.strip.device (slot).on)
                    continue;

                auto node = strips (masterTrack, slot);

                if (node == nullptr)
                    continue;

                const graph::NodeId id = graph_.addNode (std::move (node));

                if (id == graph::AudioGraph::invalidNode || ! graph_.connect (id, tail))
                    return false;

                tail = id;
            }

        if (inserts)
            for (auto it = masterTrack.inserts.rbegin(); it != masterTrack.inserts.rend(); ++it)
            {
                if (it->bypass)
                    continue;   // not in the path at all: bypass is bit-exact

                auto node = inserts (masterTrack, *it);

                if (node == nullptr)
                    continue;

                auto* sidechain = dynamic_cast<SidechainCompNode*> (node.get());
                const graph::NodeId id = graph_.addNode (std::move (node));

                if (id == graph::AudioGraph::invalidNode || ! graph_.connect (id, tail))
                    return false;

                if (sidechain != nullptr)
                    sidechainUses_.push_back ({ id, sidechain });

                tail = id;
            }

        masterSum = tail;
    }

    const auto indexOf = [&projectTracks] (model::TrackId id) -> std::size_t
    {
        for (std::size_t i = 0; i < projectTracks.size(); ++i)
            if (projectTracks[i].id == id)
                return i;

        return projectTracks.size();
    };

    // Pass 1: create every node. Connections are made in pass 2, so a group
    // may appear after the tracks that feed it in the project list.
    for (std::size_t trackIndex = 0; trackIndex < projectTracks.size(); ++trackIndex)
    {
        const model::Track& projectTrack = projectTracks[trackIndex];
        Track& runtime = tracks_[trackIndex];

        runtime.id = projectTrack.id;

        for (const auto& lane : projectTrack.automationLanes)
        {
            if (lane.points.empty())
                continue;

            if (lane.parameter == "volume")
                runtime.volumeAutomated = true;
            else if (lane.parameter == "pan")
                runtime.panAutomated = true;
        }

        auto gain = std::make_unique<dsp::GainNode>();
        const bool audible = project.trackAudible (projectTrack.id);

        // An automated parameter is carried by the automation node; the fader
        // holds it neutral (ADR 0034). Mute/solo stay on the fader, and a
        // silenced track's fader is 0 so its post-fader sends die too.
        runtime.silenced = ! audible;
        runtime.gainDb = projectTrack.gainDb;

        if (audible)
            gain->setGainDb (runtime.volumeAutomated ? 0.0f : (float) runtime.gainDb);
        else
            gain->setGain (0.0f);

        gain->setPan (runtime.panAutomated ? 0.0f : (float) projectTrack.pan);

        runtime.gain = gain.get();
        const graph::NodeId gainId = graph_.addNode (std::move (gain));

        if (gainId == graph::AudioGraph::invalidNode)
            return false;

        runtime.postId = gainId;

        if (runtime.volumeAutomated || runtime.panAutomated)
        {
            std::vector<model::AutomationPoint> volumeLane, panLane;

            for (const auto& lane : projectTrack.automationLanes)
            {
                if (lane.points.empty())
                    continue;

                if (lane.parameter == "volume")
                    volumeLane = lane.points;
                else if (lane.parameter == "pan")
                    panLane = lane.points;
            }

            auto automation = std::make_unique<AutomationNode> (std::move (volumeLane),
                                                                std::move (panLane));
            runtime.automation = automation.get();
            const graph::NodeId autoId = graph_.addNode (std::move (automation));

            if (autoId == graph::AudioGraph::invalidNode || ! graph_.connect (gainId, autoId))
                return false;

            runtime.postId = autoId;
        }

        // Post-fader meter (ADR 0097): every track publishes its own L/R peaks
        // for the header meters. Pass-through, so the mix is unchanged.
        {
            auto meter = std::make_unique<TrackMeterNode>();
            TrackMeterNode* meterPtr = meter.get();
            const graph::NodeId meterId = graph_.addNode (std::move (meter));

            if (meterId == graph::AudioGraph::invalidNode
                || ! graph_.connect (runtime.postId, meterId))
                return false;

            runtime.meter = meterPtr;
            runtime.postId = meterId;
        }

        // A frozen track's file already holds its instrument, MIDI effects,
        // inserts and strip (ADR 0125): it feeds the fader straight.
        const bool frozen = projectTrack.kind == model::TrackKind::normal
                         && frozenAudio (projectTrack, audio) != nullptr;

        // Fixed channel strip (ADR 0082): inserts -> EQ -> dynamics -> fader.
        // Both devices default off, and a device that is off (or that the
        // factory could not build) is not in the path at all, so an untouched
        // strip stays bit-exact.
        graph::NodeId stripEntry = graph::AudioGraph::invalidNode;
        graph::NodeId stripTail = graph::AudioGraph::invalidNode;

        if (strips && ! frozen)
        {
            for (const auto slot : { model::StripSlot::eq, model::StripSlot::comp })
            {
                if (! projectTrack.strip.device (slot).on)
                    continue;

                auto node = strips (projectTrack, slot);

                if (node == nullptr)
                    continue;

                const graph::NodeId id = graph_.addNode (std::move (node));

                if (id == graph::AudioGraph::invalidNode)
                    return false;

                if (stripTail == graph::AudioGraph::invalidNode)
                    stripEntry = id;
                else if (! graph_.connect (stripTail, id))
                    return false;

                stripTail = id;
            }

            if (stripTail != graph::AudioGraph::invalidNode
                && ! graph_.connect (stripTail, gainId))
                return false;
        }

        // Sources -> insert 1 -> ... -> insert N -> [strip] -> fader. The
        // first node in that chain is the track's summing point, so the graph
        // PDC-aligns sources and children before the chain. Buses have no
        // source; their children connect to the same point.
        const graph::NodeId chainOutput = stripEntry != graph::AudioGraph::invalidNode
                                        ? stripEntry : gainId;
        graph::NodeId chainEntry = chainOutput;

        if (inserts && ! frozen)
        {
            graph::NodeId previous = graph::AudioGraph::invalidNode;

            for (const auto& insert : projectTrack.inserts)
            {
                if (insert.bypass)
                    continue;   // not in the path at all: bypass is bit-exact

                auto node = inserts (projectTrack, insert);

                if (node == nullptr)
                    continue;

                auto* sidechain = dynamic_cast<SidechainCompNode*> (node.get());
                const graph::NodeId id = graph_.addNode (std::move (node));

                if (id == graph::AudioGraph::invalidNode)
                    return false;

                if (sidechain != nullptr)
                    sidechainUses_.push_back ({ id, sidechain });

                if (previous == graph::AudioGraph::invalidNode)
                    chainEntry = id;
                else if (! graph_.connect (previous, id))
                    return false;

                previous = id;
            }

            if (previous != graph::AudioGraph::invalidNode
                && ! graph_.connect (previous, chainOutput))
                return false;
        }

        runtime.sumId = chainEntry;

        if (projectTrack.kind != model::TrackKind::normal)
            continue;   // a bus is just the fader/inserts/automation chain

        if (frozen)
        {
            // No instrument, sampler or input monitor: nothing on a frozen
            // track plays notes or records. Its one source is the file.
            auto node = std::make_unique<AudioClipNode> (std::move (audioSegments[trackIndex]));
            auto* nodePtr = node.get();
            const graph::NodeId audioId = graph_.addNode (std::move (node));

            if (audioId == graph::AudioGraph::invalidNode || ! graph_.connect (audioId, chainEntry))
                return false;

            runtime.audio = nodePtr;
            continue;
        }

        // A hosted instrument replaces the sampler as the track's source node.
        std::unique_ptr<NoteInstrument> instrument;

        if (instruments)
            instrument = instruments (projectTrack);

        dsp::SamplerNode* samplerPtr = nullptr;
        NoteInstrument* instrumentPtr = instrument.get();
        graph::NodeId sourceId = graph::AudioGraph::invalidNode;

        if (instrument != nullptr)
        {
            sourceId = graph_.addNode (std::move (instrument));
            runtime.instrumentId = sourceId;
        }
        else
        {
            auto sampler = std::make_unique<dsp::SamplerNode>();

            if (trackSamples[trackIndex] != nullptr)
                sampler->setBuffer (trackSamples[trackIndex]);

            samplerPtr = sampler.get();
            sourceId = graph_.addNode (std::move (sampler));
        }

        if (sourceId == graph::AudioGraph::invalidNode || ! graph_.connect (sourceId, chainEntry))
            return false;

        runtime.sampler = samplerPtr;
        runtime.instrument = instrumentPtr;

        // Audio clips get their own source on the same summing point, so a
        // track can hold patterns and audio; the graph's fan-in sums (and
        // PDC-aligns) the two.
        if (! audioSegments[trackIndex].empty())
        {
            auto node = std::make_unique<AudioClipNode> (std::move (audioSegments[trackIndex]));
            auto* nodePtr = node.get();
            const graph::NodeId audioId = graph_.addNode (std::move (node));

            if (audioId == graph::AudioGraph::invalidNode || ! graph_.connect (audioId, chainEntry))
                return false;

            runtime.audio = nodePtr;
        }

        // Live input monitoring (ADR 0074): the armed track's own source, so
        // the input takes the same inserts, fader, pan and post-fader sends as
        // the take it becomes. Only a normal track records, so only it gets
        // one; the node is silent until the owner routes a block into it.
        auto monitor = std::make_unique<MonitorNode>();
        auto* monitorPtr = monitor.get();
        const graph::NodeId monitorId = graph_.addNode (std::move (monitor));

        if (monitorId == graph::AudioGraph::invalidNode || ! graph_.connect (monitorId, chainEntry))
            return false;

        runtime.monitor = monitorPtr;
    }

    // Pass 2: outputs and sends. A return always lands on the master; normal
    // and group tracks land on their group's summing point.
    for (std::size_t trackIndex = 0; trackIndex < projectTracks.size(); ++trackIndex)
    {
        const model::Track& projectTrack = projectTracks[trackIndex];
        Track& runtime = tracks_[trackIndex];

        graph::NodeId destination = masterSum;

        if (projectTrack.kind != model::TrackKind::returnTrack && projectTrack.output != 0)
        {
            const auto target = indexOf (projectTrack.output);

            if (target >= projectTracks.size())
                return false;

            destination = tracks_[target].sumId;
        }

        if (! graph_.connect (runtime.postId, destination))
            return false;

        for (const auto& send : projectTrack.sends)
        {
            const auto target = indexOf (send.target);

            if (target >= projectTracks.size())
                return false;

            auto sendGain = std::make_unique<dsp::GainNode>();
            sendGain->setGain ((float) send.gain);
            sendGain->setPan (0.0f);

            dsp::GainNode* sendPtr = sendGain.get();
            const graph::NodeId sendId = graph_.addNode (std::move (sendGain));

            if (sendId == graph::AudioGraph::invalidNode
                || ! graph_.connect (runtime.postId, sendId)
                || ! graph_.connect (sendId, tracks_[target].sumId))
                return false;

            runtime.sendNodes.push_back ({ send.target, sendPtr });
        }
    }

    // Sidechain taps (ADR 0058): source post-fader -> tap (copies into a
    // buffer, outputs silence) -> compressor input. The silent edge only
    // orders the graph; a cycle (source fed by the compressor's track) is
    // refused by connect() and leaves that compressor unbound (no ducking).
    {
        std::map<std::size_t, graph::NodeId> taps;
        std::map<std::size_t, std::size_t> tapBuffer;

        for (auto& use : sidechainUses_)
        {
            const int position = use.comp->source();   // 1-based track position

            if (position < 1 || position > (int) projectTracks.size())
                continue;

            const auto source = (std::size_t) (position - 1);

            if (taps.count (source) == 0)
            {
                sidechainBuffers_.emplace_back ((std::size_t) maxBlockSize_, 0.0f);
                sidechainBuffers_.emplace_back ((std::size_t) maxBlockSize_, 0.0f);
                const auto index = sidechainBuffers_.size() - 2;
                auto tap = std::make_unique<SidechainTapNode> (sidechainBuffers_[index].data(),
                                                               sidechainBuffers_[index + 1].data(),
                                                               maxBlockSize_);
                const auto tapId = graph_.addNode (std::move (tap));

                if (tapId == graph::AudioGraph::invalidNode
                    || ! graph_.connect (tracks_[source].postId, tapId))
                    continue;

                taps[source] = tapId;
                tapBuffer[source] = index;
            }

            if (graph_.connect (taps[source], use.compId))
            {
                const auto index = tapBuffer[source];
                use.comp->bind (sidechainBuffers_[index].data(), sidechainBuffers_[index + 1].data());
            }
        }
    }

    graph_.setMasterNode (masterOut);
    graph_.prepare (sampleRate_, maxBlockSize_);

    transport_.setPosition (0);
    uiPosition_.store (0, std::memory_order_relaxed);
    uiPlaying_.store (false, std::memory_order_relaxed);
    built_ = true;
    publishActive (0);
    return true;
}

ArrangementPlayer::Handover ArrangementPlayer::releaseInstruments (const std::set<model::TrackId>& wanted)
{
    Handover handover;

    // Keyboard monitoring moves the nodes on while the transport stands still, so
    // only a running transport leaves them on the playhead the next player starts from.
    if (! built_ || ! transport_.isPlaying() || nodeClock_ != transport_.position())
        return handover;

    for (auto& track : tracks_)
    {
        if (track.instrument == nullptr || wanted.count (track.id) == 0)
            continue;

        // The node in this slot is the one build() was given, a NoteInstrument.
        auto released = graph_.releaseNode (track.instrumentId);

        if (released == nullptr)
            continue;

        std::unique_ptr<NoteInstrument> node (static_cast<NoteInstrument*> (released.release()));

        if (auto* wrapper = dynamic_cast<CarriedInstrument*> (node.get()))
            node = wrapper->takeInner();

        track.instrument = nullptr;
        handover.instruments.emplace (track.id, std::make_unique<CarriedInstrument> (std::move (node), sampleRate_,
                                                                                     maxBlockSize_));
        handover.clips.emplace (track.id, std::move (track.clips));
    }

    // The graph has lost nodes it would render; this player only gets destroyed now.
    if (! handover.instruments.empty())
        built_ = false;

    return handover;
}

void ArrangementPlayer::resumePlaying (std::int64_t sample, const Handover& handover) noexcept
{
    if (! built_)
        return;

    const auto target = std::max<std::int64_t> (0, sample);

    transport_.setPosition (target);
    transport_.start();
    freewheel_ = target > lengthSamples_;
    nodeClock_ = target;
    liveTail_ = 0;

    if (masterAutomation_ != nullptr)
        masterAutomation_->setPosition (target);

    // As resetSamplers, without allNotesOff: new nodes have nothing sounding and
    // carried ones are meant to keep what they have.
    for (auto& track : tracks_)
    {
        if (track.audio != nullptr)
        {
            track.audio->setPosition (target);
            track.audio->setActive (true);
        }

        if (track.automation != nullptr)
            track.automation->setPosition (target);

        if (track.instrument != nullptr)
        {
            const auto played = handover.clips.find (track.id);

            // A carried node already stands here. Seeking it would also wipe what
            // its MIDI effects remember about held notes, and the note-offs to come
            // would release nothing. If its clips changed, a note-off it waits for
            // may have left with its note, as in applyPendingClips().
            if (played == handover.clips.end())
                track.instrument->setPosition (target);
            else if (played->second != track.clips)
                track.instrument->allNotesOff();
        }

        if (track.sampler != nullptr)
            track.sampler->setPosition (target);
    }

    resetPlaybackCursors();
    publishActive (target);
    uiPosition_.store (target, std::memory_order_relaxed);
    playingRequest_.store (true, std::memory_order_release);
    uiPlaying_.store (true, std::memory_order_relaxed);
}

void ArrangementPlayer::setPlaying (bool shouldPlay) noexcept
{
    playingRequest_.store (shouldPlay, std::memory_order_release);
    uiPlaying_.store (shouldPlay, std::memory_order_relaxed);
}

void ArrangementPlayer::addParamLane (std::vector<model::AutomationPoint> points,
                                      ParamApply apply, void* context, int param)
{
    if (apply == nullptr || points.empty())
        return;

    paramLanes_.push_back ({ std::move (points), apply, context, param });
}

void ArrangementPlayer::setLoopRegion (bool enabled, std::int64_t start,
                                       std::int64_t end) noexcept
{
    loopStart_.store (std::max<std::int64_t> (0, start),
                      std::memory_order_relaxed);
    loopEnd_.store (std::max<std::int64_t> (0, end),
                    std::memory_order_relaxed);
    loopEnabled_.store (enabled && end > start, std::memory_order_release);
}

void ArrangementPlayer::requestSeek (std::int64_t sample) noexcept
{
    if (! built_)
        return;

    // Anywhere from 0 on, the empty tail included: clicking bar 12 in an
    // eight-bar arrangement must put the playhead on bar 12, not on the end.
    seekRequest_.store (std::max<std::int64_t> (0, sample),
                        std::memory_order_release);
}

void ArrangementPlayer::setPositionImmediately (std::int64_t sample) noexcept
{
    if (! built_)
        return;

    applySeek (sample);
}

model::ClipId ArrangementPlayer::activeClipId (int track) const noexcept
{
    if (track < 0 || track >= (int) tracks_.size())
        return 0;

    return activeClip_[(std::size_t) track].load (std::memory_order_relaxed);
}

void ArrangementPlayer::setTrackGainDb (model::TrackId id, double db) noexcept
{
    if (! built_ || ! model::isValidTrackGainDb (db))
        return;

    for (auto& track : tracks_)
        if (track.id == id)
        {
            track.gainDb = db;

            if (track.gain != nullptr && ! track.volumeAutomated && ! track.silenced)
                track.gain->setGainDb ((float) db);

            return;
        }
}

void ArrangementPlayer::setMasterGainDb (double db) noexcept
{
    if (master_ == nullptr || masterVolumeAutomated_ || ! model::isValidTrackGainDb (db))
        return;

    master_->setGainDb ((float) db);
}

void ArrangementPlayer::setTrackSilenced (model::TrackId id, bool silenced) noexcept
{
    if (! built_)
        return;

    for (auto& track : tracks_)
        if (track.id == id)
        {
            track.silenced = silenced;

            if (track.gain == nullptr)
                return;

            // Restoring a volume-automated fader means neutral, not the model
            // value: the automation node supplies the level.
            if (silenced)
                track.gain->setGain (0.0f);
            else if (track.volumeAutomated)
                track.gain->setGainDb (0.0f);
            else
                track.gain->setGainDb ((float) track.gainDb);

            return;
        }
}

void ArrangementPlayer::setTrackPan (model::TrackId id, double pan) noexcept
{
    if (! built_ || ! model::isValidTrackPan (pan))
        return;

    for (auto& track : tracks_)
        if (track.id == id)
        {
            if (track.gain != nullptr && ! track.panAutomated)
                track.gain->setPan ((float) pan);

            return;
        }
}

void ArrangementPlayer::setTrackSendGain (model::TrackId owner, model::TrackId target,
                                          double linearGain) noexcept
{
    if (! built_ || ! std::isfinite (linearGain))
        return;

    const auto gain = (float) std::clamp (linearGain, 0.0, model::maxSendGain);

    for (auto& track : tracks_)
        if (track.id == owner)
        {
            for (auto& send : track.sendNodes)
                if (send.target == target && send.gain != nullptr)
                    send.gain->setGain (gain);

            return;
        }
}

void ArrangementPlayer::resetSamplers (std::int64_t sample) noexcept
{
    // The node clock follows the nodes wherever they are reparked; live notes
    // are scheduled against it, so it must never drift from them.
    nodeClock_ = sample;

    if (masterAutomation_ != nullptr)
        masterAutomation_->setPosition (sample);

    for (auto& track : tracks_)
    {
        if (track.audio != nullptr)
            track.audio->setPosition (sample);

        if (track.automation != nullptr)
            track.automation->setPosition (sample);

        if (track.instrument != nullptr)
        {
            track.instrument->allNotesOff();
            track.instrument->setPosition (sample);
        }

        if (track.sampler == nullptr)
            continue;

        track.sampler->allNotesOff();
        track.sampler->setPosition (sample);
    }
}

void ArrangementPlayer::sendTransport (bool playing) noexcept
{
    // Audio thread: a virtual call per instrument, nothing else.
    for (auto& track : tracks_)
        if (track.instrument != nullptr)
            track.instrument->setTransport (samplesPerBeat_, playing);
}

void ArrangementPlayer::clearNotes() noexcept
{
    for (auto& track : tracks_)
    {
        if (track.sampler != nullptr)
            track.sampler->allNotesOff();

        if (track.instrument != nullptr)
            track.instrument->allNotesOff();
    }

    resetPlaybackCursors();
}

void ArrangementPlayer::applySeek (std::int64_t sample) noexcept
{
    const auto target = std::max<std::int64_t> (0, sample);

    // A seek is the user picking a spot: from here on the end of the
    // arrangement is the end again, unless the new spot is past it.
    freewheel_ = false;
    transport_.setPosition (target);
    resetSamplers (target);
    resetPlaybackCursors();
    publishActive (target);
    uiPosition_.store (target, std::memory_order_relaxed);
}

ArrangementPlayer::Track* ArrangementPlayer::liveTrack() noexcept
{
    const auto target = live_->target();

    if (target == 0)
        return nullptr;

    for (auto& track : tracks_)
        if (track.id == target)
            return &track;

    return nullptr;
}

void ArrangementPlayer::applyLive() noexcept
{
    if (live_ == nullptr)
        return;

    LiveNote notes[32];
    const int count = live_->drain (notes, 32);

    if (count <= 0)
        return;

    auto* track = liveTrack();

    if (track == nullptr)
        return;

    if (liveSounding_ != 0 && liveSounding_ != track->id && liveHeld_ > 0)
    {
        for (auto& old : tracks_)
            if (old.id == liveSounding_ && old.instrument != nullptr)
                old.instrument->allNotesOff();

        liveHeld_ = 0;
    }

    liveSounding_ = track->id;

    for (int i = 0; i < count; ++i)
    {
        const auto& note = notes[i];

        if (note.on)
        {
            ++liveHeld_;

            if (track->instrument != nullptr)
            {
                track->instrument->noteOn (nodeClock_, note.pitch, note.velocity);
            }
            else if (track->sampler != nullptr)
            {
                const double ratio = std::pow (2.0, (double) (note.pitch
                                                               - track->rootNote)
                                                        / 12.0);
                track->sampler->scheduleNoteOn (nodeClock_, note.velocity, ratio);
            }
        }
        else
        {
            liveHeld_ = std::max (0, liveHeld_ - 1);

            // Drums are one-shots: only a hosted instrument has note-offs to
            // hand on (and it decides what its release sounds like).
            if (track->instrument != nullptr)
                track->instrument->noteOff (nodeClock_, note.pitch);
        }
    }
}

void ArrangementPlayer::publishActive (std::int64_t atSample) noexcept
{
    for (std::size_t trackIndex = 0; trackIndex < tracks_.size(); ++trackIndex)
    {
        model::ClipId found = 0;

        for (const Clip& clip : tracks_[trackIndex].clips)
        {
            if (atSample >= clip.start && atSample < clip.start + clip.length)
            {
                found = clip.id;
                break;
            }
        }

        activeClip_[trackIndex].store (found, std::memory_order_relaxed);
    }
}

auto ArrangementPlayer::eventsNear (const Clip& clip, double cycleBase, double loopStart,
                                    double fromSample, double toSample) const noexcept
    -> std::span<const Event>
{
    std::size_t dummyCursor = 0;
    std::int64_t dummyLastCycle = std::numeric_limits<std::int64_t>::min();
    return eventsNear (clip, cycleBase, loopStart, fromSample, toSample,
                       dummyCursor, 0, dummyLastCycle, false);
}

auto ArrangementPlayer::eventsNear (const Clip& clip, double cycleBase, double loopStart,
                                    double fromSample, double toSample,
                                    std::size_t& cursor, std::int64_t cycle,
                                    std::int64_t& lastCycle, bool isContiguous) const noexcept
    -> std::span<const Event>
{
    const std::span<const Event> all (clip.events);

    if (! clip.eventsSorted || all.empty())
        return all;

    constexpr double marginSamples = 2.0;
    const double firstBeat = loopStart + (fromSample - marginSamples - cycleBase) * beatsPerSample_;
    const double lastBeat = loopStart + (toSample + marginSamples - cycleBase) * beatsPerSample_;

    if (lastBeat < all.front().beat)
        return { all.begin(), all.begin() };

    if (firstBeat > all.back().beat)
        return { all.end(), all.end() };

    if (isContiguous && cycle == lastCycle)
    {
        while (cursor < all.size() && all[cursor].beat < firstBeat)
            ++cursor;
    }
    else
    {
        const auto it = std::lower_bound (all.begin(), all.end(), firstBeat,
                                          [] (const Event& event, double beat) { return event.beat < beat; });
        cursor = (std::size_t) (it - all.begin());
        lastCycle = cycle;
    }

    std::size_t end = cursor;
    while (end < all.size() && all[end].beat <= lastBeat)
        ++end;

    return { all.begin() + cursor, all.begin() + end };
}

void ArrangementPlayer::scheduleBlock (std::int64_t blockStart,
                                       int numSamples) noexcept
{
    const std::int64_t blockEnd = blockStart + numSamples;

    for (auto& track : tracks_)
    {
        if (track.instrument != nullptr)
        {
            scheduleInstrument (track, blockStart, numSamples);
            continue;
        }

        if (track.sampler == nullptr)
            continue;

        for (const Clip& clip : track.clips)
        {
            const std::int64_t clipEnd = clip.start + clip.length;

            if (clip.start >= blockEnd)
                break;

            if (clipEnd <= blockStart)
                continue;

            const double loopStart = clip.loopStart;
            const double loopEnd = clip.loopEnd;
            const double cycleSamples = clip.cycleSamples;
            const double invCycleSamples = clip.invCycleSamples;

            if (! (cycleSamples > 0.0) || ! std::isfinite (cycleSamples))
                continue;

            const std::int64_t windowStart = std::max (blockStart, clip.start);
            const std::int64_t windowEnd = std::min (blockEnd, clipEnd);

            if (windowEnd <= windowStart)
                continue;

            const auto firstCycle = (std::int64_t) std::floor (
                (double) (windowStart - clip.origin) * invCycleSamples) - 1;
            const auto lastCycle = (std::int64_t) std::floor (
                (double) (windowEnd - clip.origin) * invCycleSamples) + 1;

            std::int64_t first = std::max<std::int64_t> (0, firstCycle);
            const std::int64_t last = std::max<std::int64_t> (first, lastCycle);

            if (last - first > kMaxCyclesPerBlock)
                first = last - kMaxCyclesPerBlock;

            const std::int64_t maxCycle = clip.playOnce ? std::min<std::int64_t> (last, 0) : last;
            if (first > maxCycle)
                continue;

            const bool isContiguous = (blockStart == clip.lastOnBlockEnd);
            const double fromSample = (double) blockStart;
            const double toSample = (double) blockEnd;

            for (std::int64_t cycle = first; cycle <= maxCycle; ++cycle)
            {
                const double cycleBase = (double) clip.origin
                                       + (double) cycle * cycleSamples;

                if (cycleBase >= toSample)
                    break;

                if (cycleBase + cycleSamples <= fromSample)
                    continue;

                const double beatOffset = cycleBase - loopStart * samplesPerBeat_;

                for (const Event& event : eventsNear (clip, cycleBase, loopStart,
                                                      fromSample, toSample,
                                                      clip.onCursor, cycle, clip.lastOnCycle, isContiguous))
                {
                    if (event.beat < loopStart || event.beat >= loopEnd)
                        continue;

                    const auto sample = (std::int64_t) std::llround (
                        beatOffset + event.beat * samplesPerBeat_);

                    if (sample < blockStart || sample >= blockEnd
                        || sample < clip.start || sample >= clipEnd)
                        continue;

                    track.sampler->scheduleNoteOn (sample, event.velocity,
                                                   event.pitchRatio);
                }
            }

            clip.lastOnBlockEnd = blockEnd;
        }
    }
}

void ArrangementPlayer::scheduleInstrument (Track& track, std::int64_t blockStart,
                                            int numSamples) noexcept
{
    const std::int64_t blockEnd = blockStart + numSamples;

    // Two passes so that, at a shared sample, a note-off always precedes the
    // next note-on of the same pitch (back-to-back notes must retrigger).
    for (int pass = 0; pass < 2; ++pass)
    {
        const bool offs = pass == 0;

        for (const Clip& clip : track.clips)
        {
            const std::int64_t clipEnd = clip.start + clip.length;

            if (clip.start >= blockEnd)
                break;

            // A note-off can land after its clip's last note-on block, but
            // never after the clip end: notes are cut at the clip boundary.
            if (clipEnd < blockStart)
                continue;

            const double loopStart = clip.loopStart;
            const double loopEnd = clip.loopEnd;
            const double cycleSamples = clip.cycleSamples;
            const double invCycleSamples = clip.invCycleSamples;

            if (! (cycleSamples > 0.0) || ! std::isfinite (cycleSamples))
                continue;

            // Note-offs come from notes that started up to maxNoteBeats ago.
            const double lookBack = offs ? clip.maxNoteLookBack : 0.0;
            const std::int64_t windowStart = std::max (blockStart, clip.start);
            const std::int64_t windowEnd = std::min (blockEnd, clipEnd + (offs ? 1 : 0));

            if (windowEnd <= windowStart)
                continue;

            std::int64_t first = std::max<std::int64_t> (0, (std::int64_t) std::floor (
                ((double) (windowStart - clip.origin) - lookBack) * invCycleSamples) - 1);
            const std::int64_t last = std::max<std::int64_t> (first, (std::int64_t) std::floor (
                (double) (windowEnd - clip.origin) * invCycleSamples) + 1);

            if (last - first > kMaxCyclesPerBlock)
                first = last - kMaxCyclesPerBlock;

            const std::int64_t maxCycle = clip.playOnce ? std::min<std::int64_t> (last, 0) : last;
            if (first > maxCycle)
                continue;

            const bool isContiguous = offs ? (blockStart == clip.lastOffBlockEnd)
                                           : (blockStart == clip.lastOnBlockEnd);

            const double fromSample = offs ? ((double) blockStart - lookBack) : (double) blockStart;
            const double toSample = (double) blockEnd;

            for (std::int64_t cycle = first; cycle <= maxCycle; ++cycle)
            {
                const double cycleBase = (double) clip.origin + (double) cycle * cycleSamples;

                if (cycleBase >= toSample)
                    break;

                if (cycleBase + cycleSamples <= fromSample)
                    continue;

                const double beatOffset = cycleBase - loopStart * samplesPerBeat_;

                auto& cursor = offs ? clip.offCursor : clip.onCursor;
                auto& lastCycle = offs ? clip.lastOffCycle : clip.lastOnCycle;

                const auto events = eventsNear (clip, cycleBase, loopStart,
                                                fromSample, toSample,
                                                cursor, cycle, lastCycle, isContiguous);

                for (const Event& event : events)
                {
                    if (event.beat < loopStart || event.beat >= loopEnd)
                        continue;

                    const auto on = (std::int64_t) std::llround (
                        beatOffset + event.beat * samplesPerBeat_);

                    if (on < clip.start || on >= clipEnd)
                        continue;

                    if (! offs)
                    {
                        if (on >= blockStart && on < blockEnd)
                            track.instrument->noteOn (on, event.pitch, event.velocity);

                        continue;
                    }

                    const auto off = std::min (clipEnd, (std::int64_t) std::llround (
                        (double) on + event.lengthBeats * samplesPerBeat_));

                    if (off >= blockStart && off < blockEnd)
                        track.instrument->noteOff (off, event.pitch);
                }
            }

            if (offs)
                clip.lastOffBlockEnd = blockEnd;
            else
                clip.lastOnBlockEnd = blockEnd;
        }
    }
}

void ArrangementPlayer::setMonitorTrack (model::TrackId track) noexcept
{
    monitorTrack_.store (track, std::memory_order_relaxed);
}

void ArrangementPlayer::setMonitorInput (const float* left, const float* right, int samples) noexcept
{
    monitorLeft_ = left != nullptr && samples > 0 ? left : nullptr;
    monitorRight_ = monitorLeft_ != nullptr ? right : nullptr;
    monitorSamples_ = monitorLeft_ != nullptr ? samples : 0;
}

void ArrangementPlayer::routeMonitor (const float* left, const float* right, int samples,
                                      int offset, int chunk) noexcept
{
    MonitorNode* target = nullptr;

    if (const auto id = monitorTrack_.load (std::memory_order_relaxed); id != 0)
        for (auto& track : tracks_)
            if (track.id == id)
            {
                target = track.monitor;   // null for a group or a return
                break;
            }

    // Only the track that was routed last can still be holding a block.
    if (target != monitorRouted_)
    {
        if (monitorRouted_ != nullptr)
            monitorRouted_->setInput (nullptr, nullptr, 0);

        monitorRouted_ = target;
    }

    if (target == nullptr)
        return;

    // The graph may split this callback into several chunks (automation,
    // loop wraps): each one gets the slice that belongs to it, never the top
    // of the block again.
    if (left == nullptr || offset < 0 || offset >= samples || chunk <= 0)
    {
        target->setInput (nullptr, nullptr, 0);
        return;
    }

    target->setInput (left + offset, right != nullptr ? right + offset : nullptr,
                      std::min (chunk, samples - offset));
}

void ArrangementPlayer::process (float* left, float* right,
                                 int numSamples) noexcept
{
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;

    const int num = std::min (numSamples, maxBlockSize_);

    if (! built_ || num <= 0)
    {
        std::fill (left, left + numSamples, 0.0f);
        std::fill (right, right + numSamples, 0.0f);
        return;
    }

    applyPendingClips();

    const auto seek = seekRequest_.exchange (-1, std::memory_order_acquire);

    // Input monitoring (ADR 0074): this block's input is taken once, here, so
    // every render path below routes it and a block nobody fed is silence.
    const float* monitorLeft = monitorLeft_;
    const float* monitorRight = monitorRight_;
    const int monitorSamples = monitorLeft != nullptr ? monitorSamples_ : 0;

    monitorLeft_ = nullptr;
    monitorRight_ = nullptr;
    monitorSamples_ = 0;

    if (seek >= 0)
        applySeek (seek);

    const bool wantPlaying = playingRequest_.load (std::memory_order_acquire);

    if (! wantPlaying)
    {
        if (transport_.isPlaying())
        {
            transport_.stop();
            freewheel_ = false;

            // Everything the transport started ends here. Note-offs are only
            // emitted by the playing path, so a note that was on when Stop hit
            // would otherwise never get one - and the monitoring path below
            // keeps the graph running, so the voice stayed audible after the
            // playhead stopped (found in the window, 28 Oct). A held keyboard
            // note is cut too: the next press starts it again on the live path.
            clearNotes();
            liveHeld_ = 0;
            liveTail_ = 0;   // stopping cuts whatever the keyboard was holding
            nodeClock_ = transport_.position();
            beginStopTail();

            // Audio clips are timeline content, not voices: park them at the
            // stop point. The monitoring path below keeps the graph rendering,
            // so an un-parked node would play the rest of the file with the
            // transport stopped (found in the window, 28 Oct: Stop left the
            // remaining 5-10 s of the first clips running, and opening the
            // project played them before Play was ever pressed).
            for (auto& track : tracks_)
                if (track.audio != nullptr)
                {
                    track.audio->setActive (false);
                    track.audio->setPosition (transport_.position());
                }
        }

        // Monitor with the transport stopped: a keyboard is open with
        // something to sound (a queued note, a held one, a ringing voice), or
        // the armed track is monitoring the device input (ADR 0074). The graph
        // runs so the signal goes through inserts, fader and master; the
        // transport does not advance, so nothing is played back.
        const bool monitorWanted = monitorSamples > 0
            && monitorTrack_.load (std::memory_order_relaxed) != 0;

        if (monitorWanted
            || stopTailLeft_ > 0
            || (monitoring()
                && (live_->hasPending() || liveHeld_ > 0 || liveTail_ > 0)))
        {
            applyLive();
            routeMonitor (monitorLeft, monitorRight, monitorSamples, 0, num);
            sendTransport (false);
            graph_.process (left, right, num);

            // The nodes moved on by this block; live notes are timed on them.
            nodeClock_ += num;

            if (stopTailLeft_ > 0)
            {
                float peak = 0.0f;

                for (int i = 0; i < num; ++i)
                    peak = std::max ({ peak, std::abs (left[i]), std::abs (right[i]) });

                stopQuiet_ = peak < 1.0e-5f ? stopQuiet_ + num : 0;
                stopTailLeft_ -= num;

                if (stopQuiet_ >= (std::int64_t) (sampleRate_ * 0.25))
                    stopTailLeft_ = 0;
            }

            if (monitoring())
            {

                if (liveHeld_ > 0)
                    liveTail_ = liveTailBlocks;
                else if (liveTail_ > 0)
                    --liveTail_;
            }

            if (num < numSamples)
            {
                std::fill (left + num, left + numSamples, 0.0f);
                std::fill (right + num, right + numSamples, 0.0f);
            }

            uiPlaying_.store (false, std::memory_order_relaxed);
            uiPosition_.store (transport_.position(), std::memory_order_relaxed);
            return;
        }

        clearNotes();

        std::fill (left, left + numSamples, 0.0f);
        std::fill (right, right + numSamples, 0.0f);
        uiPlaying_.store (false, std::memory_order_relaxed);
        uiPosition_.store (transport_.position(), std::memory_order_relaxed);
        return;
    }

    if (lengthSamples_ <= 0 && stopAtEnd_)
    {
        transport_.stop();
        playingRequest_.store (false, std::memory_order_release);
        clearNotes();

        for (auto& track : tracks_)
            if (track.audio != nullptr)
            {
                track.audio->setActive (false);
                track.audio->setPosition (0);
            }

        std::fill (left, left + numSamples, 0.0f);
        std::fill (right, right + numSamples, 0.0f);
        uiPlaying_.store (false, std::memory_order_relaxed);
        uiPosition_.store (0, std::memory_order_relaxed);
        return;
    }

    // The loop may reach past the last clip (ADR 0045): the arrangement then
    // ends where the loop ends, and the empty part plays as silence.
    const bool loopEnabled = loopEnabled_.load (std::memory_order_acquire);
    const auto loopStart = loopStart_.load (std::memory_order_relaxed);
    const auto loopEnd = loopEnd_.load (std::memory_order_relaxed);
    const bool loopActive = loopEnabled && loopStart >= 0 && loopStart < loopEnd;
    const auto playEnd = loopActive ? std::max (lengthSamples_, loopEnd) : lengthSamples_;

    if (! transport_.isPlaying())
    {
        const bool pastEnd = transport_.position() > playEnd;

        // Pressing play at the end starts a new pass from the top. A seek to
        // the end while playing is handled by the end check below instead.
        // Past the end (a click into the empty tail) playback starts *there*
        // and runs until stop, so the playhead is never silently moved back.
        if (stopAtEnd_ && ! pastEnd && transport_.position() >= playEnd)
            applySeek (0);

        freewheel_ = pastEnd;
        transport_.start();

        // Live monitoring may have advanced the nodes past the frozen
        // transport; clip events are absolute, so park them back on the grid.
        resetSamplers (transport_.position());
        liveTail_ = 0;

        // Playback resumes the parked audio clips on the grid.
        for (auto& track : tracks_)
            if (track.audio != nullptr)
                track.audio->setActive (true);
    }

    if (loopActive && transport_.position() >= loopEnd)
        applySeek (loopStart);

    int rendered = 0;
    bool stoppedAtEnd = false;

    while (rendered < num)
    {
        const std::int64_t start = transport_.position();

        if (stopAtEnd_ && ! freewheel_ && start >= playEnd)
        {
            stoppedAtEnd = true;
            break;
        }

        std::int64_t boundary = stopAtEnd_ && ! freewheel_
            ? playEnd
            : std::numeric_limits<std::int64_t>::max();

        if (loopActive && start < loopEnd)
            boundary = std::min (boundary, loopEnd);

        // With device automation the graph runs in short steps so a moving
        // parameter follows its envelope closely (ADR 0057).
        const int chunk = (int) std::min<std::int64_t> (
            paramLanes_.empty() ? num - rendered : std::min (num - rendered, paramStep),
            boundary - start);

        if (chunk <= 0)
        {
            if (loopActive)
            {
                // The block started exactly on the out point: wrap and keep
                // filling this callback instead of emitting silence.
                applySeek (loopStart);
                continue;
            }

            stoppedAtEnd = true;
            break;
        }

        publishActive (start);
        scheduleBlock (start, chunk);
        applyLive();

        for (const auto& lane : paramLanes_)
            lane.apply (lane.context, lane.param,
                        (float) AutomationNode::valueAt (lane.points, start, 0.0));

        routeMonitor (monitorLeft, monitorRight, monitorSamples, rendered, chunk);
        sendTransport (true);
        graph_.process (left + rendered, right + rendered, chunk);

        nodeClock_ += chunk;
        transport_.advance (chunk);
        rendered += chunk;
        publishActive (transport_.position());

        if (loopActive && transport_.position() >= loopEnd)
        {
            // Loop wrap inside the same callback: no gap, no truncation of the
            // requested block; the remaining samples come from the in point.
            applySeek (loopStart);
            continue;
        }

        if (stopAtEnd_ && ! freewheel_ && transport_.position() >= playEnd)
        {
            stoppedAtEnd = true;
            break;
        }
    }

    if (rendered < numSamples)
    {
        std::fill (left + rendered, left + numSamples, 0.0f);
        std::fill (right + rendered, right + numSamples, 0.0f);
    }

    uiPosition_.store (transport_.position(), std::memory_order_relaxed);

    if (stoppedAtEnd)
    {
        // The arrangement is over. Clearing the play request prevents the
        // next block from treating "stopped at the end" as a fresh play.
        transport_.stop();
        freewheel_ = false;
        clearNotes();
        nodeClock_ = transport_.position();
        beginStopTail();
        playingRequest_.store (false, std::memory_order_release);
        uiPlaying_.store (false, std::memory_order_relaxed);

        for (auto& track : tracks_)
            if (track.audio != nullptr)
                track.audio->setActive (false);

        publishActive (lengthSamples_);
        uiPosition_.store (lengthSamples_, std::memory_order_relaxed);
    }
    else
    {
        uiPlaying_.store (true, std::memory_order_relaxed);
    }
}

} // namespace phree::m3
