#include <phree/model/Commands.h>

#include <algorithm>
#include <utility>

namespace phree::model
{

namespace
{
/// The mix a snapshot stores (ADR 0085). Instrument, plugin state, clips and
/// automation stay out: a snapshot is a mix, not a project save.
Snapshot captureMix (const Project& project, SnapshotId id, std::string name)
{
    Snapshot snapshot;
    snapshot.id = id;
    snapshot.name = std::move (name);
    snapshot.masterGainDb = project.masterGainDb();

    for (const auto& track : project.tracks())
    {
        TrackSnapshot captured;
        captured.track = track.id;
        captured.gainDb = track.gainDb;
        captured.pan = track.pan;
        captured.mute = track.mute;
        captured.solo = track.solo;
        captured.output = track.output;
        captured.sends = track.sends;
        captured.inserts = track.inserts;
        captured.strip = track.strip;
        snapshot.tracks.push_back (std::move (captured));
    }

    // Track ids are not necessarily in creation order in a loaded document;
    // Snapshot::tracks is sorted by id (the same rule persistence enforces).
    std::sort (snapshot.tracks.begin(), snapshot.tracks.end(),
               [] (const TrackSnapshot& a, const TrackSnapshot& b)
               { return a.track < b.track; });

    return snapshot;
}
} // namespace

// ---------------------------------------------------------------- AddClip

AddClip::AddClip (TrackId track, Clip clip) noexcept
    : track_ (track), clip_ (clip)
{
}

void AddClip::apply (Project& project)
{
    applied_ = project.insertClip (track_, clip_);
}

void AddClip::revert (Project& project)
{
    if (applied_)
        (void) project.removeClip (clip_.id);
}

// --------------------------------------------------------------- AddClips

AddClips::AddClips (std::vector<std::pair<TrackId, Clip>> clips) noexcept
    : clips_ (std::move (clips))
{
}

void AddClips::apply (Project& project)
{
    applied_ = false;

    if (clips_.empty())
        return;

    for (std::size_t i = 0; i < clips_.size(); ++i)
    {
        if (project.insertClip (clips_[i].first, clips_[i].second))
            continue;

        // Roll back in reverse so the project is exactly as it was.
        while (i > 0)
        {
            --i;
            (void) project.removeClip (clips_[i].second.id);
        }

        return;
    }

    applied_ = true;
}

void AddClips::revert (Project& project)
{
    if (! applied_)
        return;

    for (auto it = clips_.rbegin(); it != clips_.rend(); ++it)
        (void) project.removeClip (it->second.id);
}

// -------------------------------------------------------------- RemoveClip

RemoveClip::RemoveClip (ClipId clip) noexcept
    : clip_ (clip)
{
}

void RemoveClip::apply (Project& project)
{
    const Clip* victim = project.findClip (clip_);
    if (victim == nullptr)
    {
        applied_ = false;
        return;
    }

    removed_ = *victim; // full copy so revert restores every field
    track_ = project.trackOf (clip_).value_or (0);
    applied_ = project.removeClip (clip_);

    if (! applied_)
        removed_.reset();
}

void RemoveClip::revert (Project& project)
{
    if (applied_ && removed_.has_value())
        (void) project.insertClip (track_, *removed_);
}

// ---------------------------------------------------------------- MoveClip

MoveClip::MoveClip (ClipId clip, std::int64_t newStart) noexcept
    : clip_ (clip), newStart_ (newStart)
{
}

void MoveClip::apply (Project& project)
{
    const Clip* clip = project.findClip (clip_);
    if (clip == nullptr)
    {
        applied_ = false;
        return;
    }

    oldStart_ = clip->placement.start;
    applied_ = project.moveClip (clip_, newStart_);
}

void MoveClip::revert (Project& project)
{
    if (applied_)
        (void) project.moveClip (clip_, oldStart_);
}

// ------------------------------------------------------------- SetPlacement

SetPlacement::SetPlacement (ClipId clip, Placement placement) noexcept
    : clip_ (clip), placement_ (placement)
{
}

void SetPlacement::apply (Project& project)
{
    const Clip* clip = project.findClip (clip_);
    if (clip == nullptr)
    {
        applied_ = false;
        return;
    }

    oldPlacement_ = clip->placement;

    if (*oldPlacement_ == placement_)
    {
        // A drag that ends where it began is not an undoable edit.
        oldPlacement_.reset();
        applied_ = false;
        return;
    }

    applied_ = project.setPlacement (clip_, placement_);

    if (! applied_)
        oldPlacement_.reset();
}

void SetPlacement::revert (Project& project)
{
    if (applied_ && oldPlacement_.has_value())
        (void) project.setPlacement (clip_, *oldPlacement_);
}

// ----------------------------------------------------------------- SetLoop

SetLoop::SetLoop (ClipId clip, Loop loop) noexcept
    : clip_ (clip), loop_ (loop)
{
}

void SetLoop::apply (Project& project)
{
    const Clip* clip = project.findClip (clip_);
    if (clip == nullptr)
    {
        applied_ = false;
        return;
    }

    oldLoop_ = clip->loop;
    applied_ = project.setLoop (clip_, loop_);

    if (! applied_)
        oldLoop_.reset();
}

void SetLoop::revert (Project& project)
{
    if (applied_ && oldLoop_.has_value())
        (void) project.setLoop (clip_, *oldLoop_);
}

// -------------------------------------------------------- SetTimeSignature

SetTimeSignature::SetTimeSignature (TimeSignature timeSignature) noexcept
    : timeSignature_ (timeSignature)
{
}

void SetTimeSignature::apply (Project& project)
{
    old_ = project.timeSignature();
    applied_ = project.setTimeSignature (timeSignature_);
}

void SetTimeSignature::revert (Project& project)
{
    if (applied_)
        (void) project.setTimeSignature (old_);
}

// ----------------------------------------------------------------- SetTempo

SetTempo::SetTempo (double bpm) noexcept
    : tempo_ (bpm)
{
}

void SetTempo::apply (Project& project)
{
    oldTempo_ = project.tempo();
    applied_ = project.setTempo (tempo_);
}

void SetTempo::revert (Project& project)
{
    if (applied_)
        (void) project.setTempo (oldTempo_);
}

// ------------------------------------------------------------ SetSampleRate

SetSampleRate::SetSampleRate (double hz) noexcept
    : rate_ (hz)
{
}

void SetSampleRate::apply (Project& project)
{
    oldRate_ = project.sampleRate();
    applied_ = project.setSampleRate (rate_);
}

void SetSampleRate::revert (Project& project)
{
    if (applied_)
        (void) project.setSampleRate (oldRate_);
}

// ------------------------------------------------------------ SetTrackGain

SetTrackGain::SetTrackGain (TrackId track, double db) noexcept
    : track_ (track), db_ (db)
{
}

void SetTrackGain::apply (Project& project)
{
    const Track* track = project.findTrack (track_);

    if (track == nullptr)
    {
        applied_ = false;
        return;
    }

    oldDb_ = track->gainDb;
    applied_ = project.setTrackGainDb (track_, db_);
}

void SetTrackGain::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackGainDb (track_, oldDb_);
}

// ------------------------------------------------------------- SetTrackPan

SetTrackPan::SetTrackPan (TrackId track, double pan) noexcept
    : track_ (track), pan_ (pan)
{
}

void SetTrackPan::apply (Project& project)
{
    const Track* track = project.findTrack (track_);

    if (track == nullptr)
    {
        applied_ = false;
        return;
    }

    oldPan_ = track->pan;
    applied_ = project.setTrackPan (track_, pan_);
}

void SetTrackPan::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackPan (track_, oldPan_);
}

// ------------------------------------------------------------ SetTrackMute

SetTrackMute::SetTrackMute (TrackId track, bool mute) noexcept
    : track_ (track), mute_ (mute)
{
}

void SetTrackMute::apply (Project& project)
{
    const Track* track = project.findTrack (track_);

    if (track == nullptr)
    {
        applied_ = false;
        return;
    }

    oldMute_ = track->mute;
    applied_ = project.setTrackMute (track_, mute_);
}

void SetTrackMute::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackMute (track_, oldMute_);
}

// ------------------------------------------------------------ SetTrackSolo

SetTrackSolo::SetTrackSolo (TrackId track, bool solo) noexcept
    : track_ (track), solo_ (solo)
{
}

void SetTrackSolo::apply (Project& project)
{
    const Track* track = project.findTrack (track_);

    if (track == nullptr)
    {
        applied_ = false;
        return;
    }

    oldSolo_ = track->solo;
    applied_ = project.setTrackSolo (track_, solo_);
}

void SetTrackSolo::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackSolo (track_, oldSolo_);
}

// ---------------------------------------------------------- SetTrackOutput

SetTrackOutput::SetTrackOutput (TrackId track, TrackId output) noexcept
    : track_ (track), output_ (output)
{
}

void SetTrackOutput::apply (Project& project)
{
    const Track* track = project.findTrack (track_);

    if (track == nullptr)
    {
        applied_ = false;
        return;
    }

    oldOutput_ = track->output;
    applied_ = project.setTrackOutput (track_, output_);
}

void SetTrackOutput::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackOutput (track_, oldOutput_);
}

// ------------------------------------------------------------ SetTrackSend

SetTrackSend::SetTrackSend (TrackId track, TrackId target, double gain) noexcept
    : track_ (track), target_ (target), gain_ (gain)
{
}

void SetTrackSend::apply (Project& project)
{
    const Track* track = project.findTrack (track_);

    if (track == nullptr)
    {
        applied_ = false;
        return;
    }

    oldGain_ = 0.0;

    for (const auto& send : track->sends)
        if (send.target == target_)
            oldGain_ = send.gain;

    applied_ = project.setTrackSend (track_, target_, gain_);
}

void SetTrackSend::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackSend (track_, target_, oldGain_);
}

// -------------------------------------------------------------- SetTrackStrip

SetTrackStrip::SetTrackStrip (TrackId track, ChannelStrip strip) noexcept
    : track_ (track), strip_ (std::move (strip))
{
}

void SetTrackStrip::apply (Project& project)
{
    const Track* track = project.findTrack (track_);

    if (track == nullptr)
    {
        applied_ = false;
        return;
    }

    oldStrip_ = track->strip;
    applied_ = project.setTrackStrip (track_, strip_);
}

void SetTrackStrip::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackStrip (track_, oldStrip_);
}

// ----------------------------------------------------------- SetTrackFreeze

SetTrackFreeze::SetTrackFreeze (TrackId track, std::optional<TrackFreeze> freeze) noexcept
    : track_ (track), freeze_ (freeze)
{
}

void SetTrackFreeze::apply (Project& project)
{
    const Track* track = project.findTrack (track_);

    if (track == nullptr)
    {
        applied_ = false;
        return;
    }

    oldFreeze_ = track->freeze;
    applied_ = project.setTrackFreeze (track_, freeze_);
}

void SetTrackFreeze::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackFreeze (track_, oldFreeze_);
}

// --------------------------------------------------- SetTrackMidiCCBindings

SetTrackMidiCCBindings::SetTrackMidiCCBindings (TrackId track,
                                                std::vector<MidiCCBinding> bindings) noexcept
    : track_ (track), bindings_ (std::move (bindings))
{
}

void SetTrackMidiCCBindings::apply (Project& project)
{
    const Track* track = project.findTrack (track_);

    if (track == nullptr)
    {
        applied_ = false;
        return;
    }

    previous_ = track->midiCCBindings;
    applied_ = project.setTrackMidiCCBindings (track_, bindings_);
}

void SetTrackMidiCCBindings::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackMidiCCBindings (track_, previous_);
}

// --------------------------------------------------------------- AddMarker

AddMarker::AddMarker (Marker marker) noexcept
    : marker_ (std::move (marker))
{
}

void AddMarker::apply (Project& project)
{
    applied_ = project.addMarker (marker_);
}

void AddMarker::revert (Project& project)
{
    if (applied_)
        (void) project.removeMarker (marker_.id);
}

// ------------------------------------------------------------ RemoveMarker

SetMarker::SetMarker (Marker marker) noexcept
    : marker_ (std::move (marker))
{
}

void SetMarker::apply (Project& project)
{
    applied_ = false;
    previous_.reset();

    for (const auto& marker : project.markers())
        if (marker.id == marker_.id)
            previous_ = marker;

    if (! previous_.has_value() || ! project.removeMarker (marker_.id))
        return;

    applied_ = project.addMarker (marker_);

    if (! applied_)
        (void) project.addMarker (*previous_);   // invalid replacement: put it back
}

void SetMarker::revert (Project& project)
{
    if (! applied_ || ! previous_.has_value())
        return;

    (void) project.removeMarker (marker_.id);
    (void) project.addMarker (*previous_);
}

SetLoopRegion::SetLoopRegion (LoopRegion loop) noexcept
    : loop_ (loop)
{
}

void SetLoopRegion::apply (Project& project)
{
    previous_ = project.loopRegion();
    applied_ = project.setLoopRegion (loop_);
}

void SetLoopRegion::revert (Project& project)
{
    if (applied_)
        (void) project.setLoopRegion (previous_);
}

RemoveMarker::RemoveMarker (MarkerId marker) noexcept
    : marker_ (marker)
{
}

void RemoveMarker::apply (Project& project)
{
    for (const auto& marker : project.markers())
    {
        if (marker.id == marker_)
        {
            removed_ = marker;
            break;
        }
    }

    if (! removed_.has_value())
    {
        applied_ = false;
        return;
    }

    applied_ = project.removeMarker (marker_);

    if (! applied_)
        removed_.reset();
}

void RemoveMarker::revert (Project& project)
{
    if (applied_ && removed_.has_value())
        (void) project.addMarker (*removed_);
}

// ---------------------------------------------------------------- AddTrack

AddTrack::AddTrack (Track track) noexcept
    : track_ (std::move (track))
{
}

void AddTrack::apply (Project& project)
{
    applied_ = project.addTrack (track_);
}

void AddTrack::revert (Project& project)
{
    // LIFO order guarantees the track is still empty here (any AddClip on it
    // must have been undone first), so this cannot leave orphan clips.
    if (applied_)
        (void) project.removeTrack (track_.id);
}

// ------------------------------------------------------------- RemoveTrack

RemoveTrack::RemoveTrack (TrackId track) noexcept
    : track_ (track)
{
}

void RemoveTrack::apply (Project& project)
{
    applied_ = false;
    removed_.reset();
    clips_.clear();
    prunedSends_.clear();

    const Track* track = project.findTrack (track_);

    if (track == nullptr)
        return;

    const auto& tracks = project.tracks();

    for (std::size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].id == track_)
            index_ = i;

    removed_ = *track;

    for (const auto clipId : track->clipOrder)
        if (const Clip* clip = project.findClip (clipId))
            clips_.push_back (*clip);

    // Removing a return takes its incoming sends with it. Record them so
    // revert() can restore the exact mix.
    if (track->kind == TrackKind::returnTrack)
        for (const auto& other : tracks)
            for (const auto& send : other.sends)
                if (send.target == track_)
                    prunedSends_.push_back ({ other.id, send });

    applied_ = project.removeTrack (track_);
}

void RemoveTrack::revert (Project& project)
{
    if (! applied_ || ! removed_.has_value())
        return;

    Track empty = *removed_;
    empty.clipOrder.clear();

    if (! project.insertTrackAt (std::move (empty), index_))
        return;

    for (const auto& clip : clips_)
        (void) project.insertClip (track_, clip);

    for (const auto& [owner, send] : prunedSends_)
        (void) project.setTrackSend (owner, send.target, send.gain);
}

// -------------------------------------------------------------- MoveTrack

MoveTrack::MoveTrack (TrackId track, std::size_t index) noexcept
    : track_ (track), index_ (index)
{
}

void MoveTrack::apply (Project& project)
{
    applied_ = false;

    const auto& tracks = project.tracks();

    for (std::size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].id == track_)
            previous_ = i;

    if (project.findTrack (track_) == nullptr)
        return;

    applied_ = project.moveTrack (track_, index_);
}

void MoveTrack::revert (Project& project)
{
    if (applied_)
        (void) project.moveTrack (track_, previous_);
}

// ---------------------------------------------------------- SetMasterGain

SetMasterGain::SetMasterGain (double db) noexcept
    : db_ (db)
{
}

void SetMasterGain::apply (Project& project)
{
    previous_ = project.masterGainDb();
    applied_ = project.setMasterGainDb (db_);
}

void SetMasterGain::revert (Project& project)
{
    if (applied_)
        (void) project.setMasterGainDb (previous_);
}

// ------------------------------------------------------ automation lanes

namespace
{
    const AutomationLane* findLane (const Project& project, TrackId track, AutomationId id)
    {
        if (const auto* t = project.findTrack (track))
            for (const auto& lane : t->automationLanes)
                if (lane.id == id)
                    return &lane;

        return nullptr;
    }
}

AddAutomationLane::AddAutomationLane (TrackId track, AutomationLane lane) noexcept
    : track_ (track), lane_ (std::move (lane))
{
}

void AddAutomationLane::apply (Project& project)
{
    applied_ = project.addAutomationLane (track_, lane_);
}

void AddAutomationLane::revert (Project& project)
{
    if (applied_)
        (void) project.removeAutomationLane (track_, lane_.id);
}

RemoveAutomationLane::RemoveAutomationLane (TrackId track, AutomationId lane) noexcept
    : track_ (track), lane_ (lane)
{
}

void RemoveAutomationLane::apply (Project& project)
{
    removed_.reset();

    if (const auto* lane = findLane (project, track_, lane_))
        removed_ = *lane;

    applied_ = removed_.has_value() && project.removeAutomationLane (track_, lane_);
}

void RemoveAutomationLane::revert (Project& project)
{
    if (applied_ && removed_.has_value())
        (void) project.addAutomationLane (track_, *removed_);
}

SetAutomationLane::SetAutomationLane (TrackId track, AutomationLane lane) noexcept
    : track_ (track), lane_ (std::move (lane))
{
}

void SetAutomationLane::apply (Project& project)
{
    previous_.reset();

    if (const auto* lane = findLane (project, track_, lane_.id))
        previous_ = *lane;

    applied_ = previous_.has_value() && project.setAutomationLane (track_, lane_);
}

void SetAutomationLane::revert (Project& project)
{
    if (applied_ && previous_.has_value())
        (void) project.setAutomationLane (track_, *previous_);
}

// -------------------------------------------------------------- SetClipMix

SetClipMix::SetClipMix (ClipId clip, ClipMix mix) noexcept
    : clip_ (clip), mix_ (mix)
{
}

void SetClipMix::apply (Project& project)
{
    const Clip* clip = project.findClip (clip_);
    applied_ = false;

    if (clip == nullptr)
        return;

    previous_ = clip->mix;
    applied_ = project.setClipMix (clip_, mix_);
}

void SetClipMix::revert (Project& project)
{
    if (applied_)
        (void) project.setClipMix (clip_, previous_);
}

// --------------------------------------------------------- SetClipContent

SetClipContent::SetClipContent (ClipId clip, ContentRef content) noexcept
    : clip_ (clip), content_ (content)
{
}

void SetClipContent::apply (Project& project)
{
    const Clip* clip = project.findClip (clip_);
    applied_ = false;

    if (clip == nullptr)
        return;

    previous_ = clip->content;
    applied_ = project.setClipContent (clip_, content_);
}

void SetClipContent::revert (Project& project)
{
    if (applied_)
        (void) project.setClipContent (clip_, previous_);
}

// ------------------------------------------------------------ SetClipWarp

SetClipWarp::SetClipWarp (ClipId clip, ClipWarp warp) noexcept
    : clip_ (clip), warp_ (warp)
{
}

void SetClipWarp::apply (Project& project)
{
    const Clip* clip = project.findClip (clip_);
    applied_ = false;

    if (clip == nullptr)
        return;

    previous_ = clip->warp;
    applied_ = project.setClipWarp (clip_, warp_);
}

void SetClipWarp::revert (Project& project)
{
    if (applied_)
        (void) project.setClipWarp (clip_, previous_);
}

// ---------------------------------------------------------- SwitchClipTake

SwitchClipTake::SwitchClipTake (ClipId clip, int index) noexcept
    : clip_ (clip), index_ (index)
{
}

void SwitchClipTake::apply (Project& project)
{
    applied_ = project.switchClipTake (clip_, index_);
}

void SwitchClipTake::revert (Project& project)
{
    // The swap is its own inverse: the active take goes back into the slot.
    if (applied_)
        (void) project.switchClipTake (clip_, index_);
}

// ------------------------------------------------------------- AddClipTake

AddClipTake::AddClipTake (ClipId clip, ClipTake take) noexcept
    : clip_ (clip), take_ (std::move (take))
{
}

void AddClipTake::apply (Project& project)
{
    applied_ = project.addClipTake (clip_, take_);
}

void AddClipTake::revert (Project& project)
{
    // The take we replaced sits at the end of the list; the project puts it
    // back and drops the tail in one step (see removeLastClipTake).
    if (applied_)
        (void) project.removeLastClipTake (clip_);
}

// ------------------------------------------------------------ AddAudioFile

AddAudioFile::AddAudioFile (AudioFile file) noexcept
    : file_ (std::move (file))
{
}

void AddAudioFile::apply (Project& project)
{
    applied_ = project.addAudioFile (file_);
}

void AddAudioFile::revert (Project& project)
{
    if (applied_)
        (void) project.removeAudioFile (file_.id);
}

// --------------------------------------------------------- RemoveAudioFile

RemoveAudioFile::RemoveAudioFile (AudioFileId file) noexcept
    : file_ (file)
{
}

void RemoveAudioFile::apply (Project& project)
{
    const AudioFile* existing = project.findAudioFile (file_);
    removed_.reset();

    if (existing != nullptr)
        removed_ = *existing;

    applied_ = removed_.has_value() && project.removeAudioFile (file_);
}

void RemoveAudioFile::revert (Project& project)
{
    if (applied_ && removed_.has_value())
        (void) project.addAudioFile (*removed_);
}

// -------------------------------------------------------------- AddPattern

AddPattern::AddPattern (Pattern pattern) noexcept
    : pattern_ (std::move (pattern))
{
}

void AddPattern::apply (Project& project)
{
    applied_ = project.addPattern (pattern_);
}

void AddPattern::revert (Project& project)
{
    if (applied_)
        (void) project.removePattern (pattern_.id);
}

// ----------------------------------------------------------- RemovePattern

RemovePattern::RemovePattern (PatternId pattern) noexcept
    : pattern_ (pattern)
{
}

void RemovePattern::apply (Project& project)
{
    const Pattern* existing = project.findPattern (pattern_);
    removed_.reset();

    if (existing != nullptr)
        removed_ = *existing;

    applied_ = removed_.has_value() && project.removePattern (pattern_);
}

void RemovePattern::revert (Project& project)
{
    if (applied_ && removed_.has_value())
        (void) project.addPattern (*removed_);
}

// -------------------------------------------------------------- SetPattern

SetPattern::SetPattern (Pattern pattern) noexcept
    : pattern_ (std::move (pattern))
{
}

void SetPattern::apply (Project& project)
{
    const Pattern* existing = project.findPattern (pattern_.id);
    previous_.reset();

    if (existing != nullptr)
        previous_ = *existing;

    applied_ = previous_.has_value() && project.setPattern (pattern_);
}

void SetPattern::revert (Project& project)
{
    if (applied_ && previous_.has_value())
        (void) project.setPattern (*previous_);
}

// ------------------------------------------------------ SetTrackInstrument

SetTrackName::SetTrackName (TrackId track, std::string name) noexcept
    : track_ (track), name_ (std::move (name))
{
}

void SetTrackName::apply (Project& project)
{
    const Track* track = project.findTrack (track_);
    applied_ = false;

    if (track == nullptr)
        return;

    previous_ = track->name;
    applied_ = project.setTrackName (track_, name_);
}

void SetTrackName::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackName (track_, previous_);
}

SetTrackInstrument::SetTrackInstrument (TrackId track, std::string key) noexcept
    : track_ (track), key_ (std::move (key))
{
}

void SetTrackInstrument::apply (Project& project)
{
    const Track* track = project.findTrack (track_);
    applied_ = false;

    if (track == nullptr)
        return;

    previous_ = track->instrument;
    previousState_ = track->pluginState;
    applied_ = project.setTrackInstrument (track_, key_);

    // A chunk written by the old plugin is meaningless to the new one.
    if (applied_ && key_ != previous_)
        (void) project.setTrackPluginState (track_, {});
}

void SetTrackInstrument::revert (Project& project)
{
    if (! applied_)
        return;

    (void) project.setTrackInstrument (track_, previous_);
    (void) project.setTrackPluginState (track_, previousState_);
}

// ------------------------------------------------------------- SetTrackArp

SetTrackArp::SetTrackArp (TrackId track, std::string arp) noexcept
    : track_ (track), arp_ (std::move (arp))
{
}

void SetTrackArp::apply (Project& project)
{
    const Track* track = project.findTrack (track_);
    applied_ = false;

    if (track == nullptr)
        return;

    previous_ = track->arp;
    applied_ = project.setTrackArp (track_, arp_);
}

void SetTrackArp::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackArp (track_, previous_);
}

// ----------------------------------------------------------- SetTrackMidiFx

SetTrackMidiFx::SetTrackMidiFx (TrackId track, std::string midiFx) noexcept
    : track_ (track), midiFx_ (std::move (midiFx))
{
}

void SetTrackMidiFx::apply (Project& project)
{
    const Track* track = project.findTrack (track_);
    applied_ = false;

    if (track == nullptr)
        return;

    previous_ = track->midiFx;
    applied_ = project.setTrackMidiFx (track_, midiFx_);
}

void SetTrackMidiFx::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackMidiFx (track_, previous_);
}

// ----------------------------------------------------- SetTrackPluginState

SetTrackPluginState::SetTrackPluginState (TrackId track, std::string state) noexcept
    : track_ (track), state_ (std::move (state))
{
}

void SetTrackPluginState::apply (Project& project)
{
    const Track* track = project.findTrack (track_);
    applied_ = false;

    if (track == nullptr)
        return;

    previous_ = track->pluginState;
    applied_ = project.setTrackPluginState (track_, state_);
}

void SetTrackPluginState::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackPluginState (track_, previous_);
}

// ------------------------------------------------------------ SetTrackInserts

SetTrackInserts::SetTrackInserts (TrackId track, std::vector<Insert> inserts) noexcept
    : track_ (track), inserts_ (std::move (inserts))
{
}

void SetTrackInserts::apply (Project& project)
{
    const Track* track = project.findTrack (track_);
    applied_ = false;

    if (track == nullptr)
        return;

    previous_ = track->inserts;
    previousGroups_ = track->insertGroups;
    applied_ = project.setTrackInserts (track_, inserts_);
}

void SetTrackInserts::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackInsertChain (track_, previous_, previousGroups_);
}

// -------------------------------------------------------- SetTrackInsertChain

SetTrackInsertChain::SetTrackInsertChain (TrackId track, std::vector<Insert> inserts,
                                          std::vector<InsertGroup> groups) noexcept
    : track_ (track), inserts_ (std::move (inserts)), groups_ (std::move (groups))
{
}

void SetTrackInsertChain::apply (Project& project)
{
    const Track* track = project.findTrack (track_);
    applied_ = false;

    if (track == nullptr)
        return;

    previous_ = track->inserts;
    previousGroups_ = track->insertGroups;
    applied_ = project.setTrackInsertChain (track_, inserts_, groups_);
}

void SetTrackInsertChain::revert (Project& project)
{
    if (applied_)
        (void) project.setTrackInsertChain (track_, previous_, previousGroups_);
}

// ----------------------------------------------------------- CaptureSnapshot

CaptureSnapshot::CaptureSnapshot (SnapshotId id, std::string name) noexcept
    : id_ (id), name_ (std::move (name))
{
}

void CaptureSnapshot::apply (Project& project)
{
    applied_ = project.addSnapshot (captureMix (project, id_, name_));
}

void CaptureSnapshot::revert (Project& project)
{
    if (applied_)
        (void) project.removeSnapshot (id_);
}

// ------------------------------------------------------------ UpdateSnapshot

UpdateSnapshot::UpdateSnapshot (SnapshotId id) noexcept
    : id_ (id)
{
}

void UpdateSnapshot::apply (Project& project)
{
    applied_ = false;

    const Snapshot* existing = project.findSnapshot (id_);

    if (existing == nullptr)
        return;

    previous_ = *existing;
    applied_ = project.replaceSnapshot (captureMix (project, existing->id, existing->name));
}

void UpdateSnapshot::revert (Project& project)
{
    if (applied_)
        (void) project.replaceSnapshot (previous_);
}

// ------------------------------------------------------------ DeleteSnapshot

DeleteSnapshot::DeleteSnapshot (SnapshotId id) noexcept
    : id_ (id)
{
}

void DeleteSnapshot::apply (Project& project)
{
    applied_ = false;

    const Snapshot* existing = project.findSnapshot (id_);

    if (existing == nullptr)
        return;

    removed_ = *existing;
    applied_ = project.removeSnapshot (id_);
}

void DeleteSnapshot::revert (Project& project)
{
    if (applied_)
        (void) project.addSnapshot (removed_);
}

// ------------------------------------------------------------ RecallSnapshot

RecallSnapshot::RecallSnapshot (SnapshotId id) noexcept
    : id_ (id)
{
}

void RecallSnapshot::apply (Project& project)
{
    applied_ = false;
    group_.reset();

    const Snapshot* snapshot = project.findSnapshot (id_);

    if (snapshot == nullptr)
        return;

    // Only tracks that still exist take part; a snapshot outlives its tracks.
    std::vector<const TrackSnapshot*> capturedTracks;

    for (const auto& captured : snapshot->tracks)
        if (project.findTrack (captured.track) != nullptr)
            capturedTracks.push_back (&captured);

    const auto isRecalled = [&capturedTracks] (TrackId id)
    {
        return std::any_of (capturedTracks.begin(), capturedTracks.end(),
                            [id] (const TrackSnapshot* track)
                            { return track->track == id; });
    };

    // Insert ids are restored as captured because automation lanes name them.
    // An id may have moved to a track the snapshot does not cover (ids are
    // reused after deletion); applying would then fail halfway, so reject the
    // whole recall before touching anything. Reject, never silently renumber.
    for (const auto* captured : capturedTracks)
        for (const auto& insert : captured->inserts)
            for (const auto& other : project.tracks())
            {
                if (other.id == captured->track || isRecalled (other.id))
                    continue;

                for (const auto& taken : other.inserts)
                    if (taken.id == insert.id)
                        return;
            }

    // The master's chain (ADR 0123) is never recalled, so its ids are taken.
    for (const auto* captured : capturedTracks)
        for (const auto& insert : captured->inserts)
            for (const auto& taken : project.masterTrack().inserts)
                if (taken.id == insert.id)
                    return;

    std::vector<std::unique_ptr<Command>> steps;
    steps.push_back (std::make_unique<SetMasterGain> (snapshot->masterGainDb));

    struct Routing
    {
        TrackId track = 0;
        TrackId output = 0;
    };

    std::vector<Routing> routing;

    for (const TrackSnapshot* captured : capturedTracks)
    {
        const Track& track = *project.findTrack (captured->track);

        steps.push_back (std::make_unique<SetTrackGain> (captured->track, captured->gainDb));
        steps.push_back (std::make_unique<SetTrackPan> (captured->track, captured->pan));
        steps.push_back (std::make_unique<SetTrackMute> (captured->track, captured->mute));
        steps.push_back (std::make_unique<SetTrackSolo> (captured->track, captured->solo));
        steps.push_back (std::make_unique<SetTrackInserts> (captured->track, captured->inserts));
        steps.push_back (std::make_unique<SetTrackStrip> (captured->track, captured->strip));

        if (track.kind != TrackKind::returnTrack)
        {
            // One command per send target: the union of what the track has
            // now and what the snapshot captured. A target in the snapshot
            // but not now is restored; a current target the snapshot did not
            // know is removed (gain 0).
            std::vector<TrackId> targets;

            for (const auto& send : track.sends)
                targets.push_back (send.target);

            for (const auto& send : captured->sends)
                targets.push_back (send.target);

            std::sort (targets.begin(), targets.end());
            targets.erase (std::unique (targets.begin(), targets.end()), targets.end());

            for (const auto target : targets)
            {
                const Track* destination = project.findTrack (target);

                // A return that was deleted (and whose id was not reused by
                // another return) cannot receive a send any more.
                if (destination == nullptr
                    || destination->kind != TrackKind::returnTrack)
                    continue;

                double gain = 0.0;

                for (const auto& send : captured->sends)
                    if (send.target == target)
                        gain = send.gain;

                steps.push_back (std::make_unique<SetTrackSend> (captured->track, target, gain));
            }
        }

        TrackId destination = 0;

        if (track.kind != TrackKind::returnTrack && captured->output != 0)
        {
            const Track* output = project.findTrack (captured->output);

            // A deleted output target keeps the track where it routes today.
            destination = output != nullptr && output->kind == TrackKind::group
                              ? captured->output
                              : track.output;
        }

        routing.push_back ({ captured->track, destination });
    }

    // Two phases so no intermediate routing can form a cycle: every recalled
    // track drops to master first, then the final outputs are restored.
    for (const auto& routingStep : routing)
        steps.push_back (std::make_unique<SetTrackOutput> (routingStep.track, 0));

    for (const auto& routingStep : routing)
        steps.push_back (std::make_unique<SetTrackOutput> (routingStep.track, routingStep.output));

    auto group = std::make_unique<CommandGroup> ("RecallSnapshot", std::move (steps));
    group->apply (project);

    if (! group->succeeded())
        return;

    group_ = std::move (group);
    applied_ = true;
}

void RecallSnapshot::revert (Project& project)
{
    if (applied_ && group_ != nullptr)
        group_->revert (project);
}

// ------------------------------------------------------------ CommandGroup

CommandGroup::CommandGroup (std::string name,
                            std::vector<std::unique_ptr<Command>> commands) noexcept
    : name_ (std::move (name)), commands_ (std::move (commands))
{
}

void CommandGroup::apply (Project& project)
{
    applied_ = false;

    if (commands_.empty())
        return;

    for (std::size_t i = 0; i < commands_.size(); ++i)
    {
        auto& command = commands_[i];

        if (command != nullptr)
        {
            command->apply (project);

            if (command->succeeded())
                continue;
        }

        // Roll back in reverse so the project is exactly as it was.
        while (i > 0)
        {
            --i;
            commands_[i]->revert (project);
        }

        return;
    }

    applied_ = true;
}

void CommandGroup::revert (Project& project)
{
    if (! applied_)
        return;

    for (auto it = commands_.rbegin(); it != commands_.rend(); ++it)
        (*it)->revert (project);
}

} // namespace phree::model
