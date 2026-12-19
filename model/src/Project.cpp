#include <phree/model/Project.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace phree::model
{

namespace
{
/// Binary-search key: first clip whose start is >= `start`. Precondition
/// (invariant 2): starts on a track are unique, so the position is exact.
std::vector<ClipId>::iterator positionFor (std::vector<ClipId>& order,
                                            const std::unordered_map<ClipId, Clip>& clips,
                                            std::int64_t start)
{
    return std::lower_bound (order.begin(), order.end(), start,
                             [&clips] (ClipId id, std::int64_t s)
                             { return clips.find (id)->second.placement.start < s; });
}
} // namespace

bool isValidTrackGainDb (double db) noexcept
{
    return std::isfinite (db) && db >= minTrackGainDb && db <= maxTrackGainDb;
}

bool isValidTrackPan (double pan) noexcept
{
    return std::isfinite (pan) && pan >= -1.0 && pan <= 1.0;
}

bool isValidSend (const Send& send) noexcept
{
    return send.target != 0 && std::isfinite (send.gain)
        && send.gain > 0.0 && send.gain <= maxSendGain;
}

bool isValid (const Snapshot& snapshot) noexcept
{
    if (snapshot.id == 0 || snapshot.name.empty()
        || snapshot.name.size() > maxSnapshotNameBytes
        || ! isValidTrackGainDb (snapshot.masterGainDb))
        return false;

    for (std::size_t i = 0; i < snapshot.tracks.size(); ++i)
    {
        const TrackSnapshot& track = snapshot.tracks[i];

        if (track.track == 0 || ! isValidTrackGainDb (track.gainDb)
            || ! isValidTrackPan (track.pan) || track.output == track.track)
            return false;

        if (i > 0 && snapshot.tracks[i - 1].track >= track.track)
            return false;

        for (std::size_t si = 0; si < track.sends.size(); ++si)
        {
            if (! isValidSend (track.sends[si]))
                return false;

            if (si > 0 && track.sends[si - 1].target >= track.sends[si].target)
                return false;
        }

        for (std::size_t ii = 0; ii < track.inserts.size(); ++ii)
        {
            const Insert& insert = track.inserts[ii];

            if (insert.id == 0 || insert.key.empty()
                || insert.key.size() > maxInstrumentKeyBytes
                || insert.state.size() > maxTrackPluginStateBytes)
                return false;

            for (std::size_t ji = 0; ji < ii; ++ji)
                if (track.inserts[ji].id == insert.id)
                    return false;

            // Insert ids are unique across the whole project, so they must be
            // unique across the snapshot too (automation names them).
            for (std::size_t ti = 0; ti < i; ++ti)
                for (const auto& earlier : snapshot.tracks[ti].inserts)
                    if (earlier.id == insert.id)
                        return false;
        }

        if (track.strip.eq.state.size() > maxStripStateBytes
            || track.strip.comp.state.size() > maxStripStateBytes)
            return false;
    }

    return true;
}

bool isValid (const TimeSignature& timeSignature) noexcept
{
    if (timeSignature.numerator < 1 || timeSignature.numerator > 32)
        return false;

    switch (timeSignature.denominator)
    {
        case 1:
        case 2:
        case 4:
        case 8:
        case 16:
        case 32:
            return true;
        default:
            return false;
    }
}

// ------------------------------------------------------------------ read

bool Project::empty() const noexcept
{
    return clips_.empty();
}

std::size_t Project::clipCount() const noexcept
{
    return clips_.size();
}

const Clip* Project::findClip (ClipId id) const noexcept
{
    if (id == 0)
        return nullptr;

    const auto it = clips_.find (id);
    return it == clips_.end() ? nullptr : &it->second;
}

const Track* Project::findTrack (TrackId id) const noexcept
{
    if (id == 0)
        return nullptr;

    if (id == masterTrackId)
        return &master_;

    const auto it = trackIndex_.find (id);
    return it == trackIndex_.end() ? nullptr : &tracks_[it->second];
}

const std::vector<Track>& Project::tracks() const noexcept
{
    return tracks_;
}

const std::vector<ClipId>* Project::clipsOn (TrackId id) const noexcept
{
    const Track* track = findTrack (id);
    return track == nullptr ? nullptr : &track->clipOrder;
}

const std::vector<Marker>& Project::markers() const noexcept
{
    return markers_;
}

const std::vector<Snapshot>& Project::snapshots() const noexcept
{
    return snapshots_;
}

const Snapshot* Project::findSnapshot (SnapshotId id) const noexcept
{
    if (id == 0)
        return nullptr;

    const auto it = std::lower_bound (
        snapshots_.begin(), snapshots_.end(), id,
        [] (const Snapshot& snapshot, SnapshotId key) { return snapshot.id < key; });

    return it != snapshots_.end() && it->id == id ? &*it : nullptr;
}

const std::vector<AudioFile>& Project::audioFiles() const noexcept
{
    return audioFiles_;
}

const AudioFile* Project::findAudioFile (AudioFileId id) const noexcept
{
    if (id == 0)
        return nullptr;

    const auto it = std::lower_bound (
        audioFiles_.begin(), audioFiles_.end(), id,
        [] (const AudioFile& file, AudioFileId key) { return file.id < key; });

    return it != audioFiles_.end() && it->id == id ? &*it : nullptr;
}

std::size_t Project::audioFileUseCount (AudioFileId id) const noexcept
{
    std::size_t count = 0;

    // Alternates count as users (ADR 0077): deleting the file under a take
    // would leave a take that cannot be switched back to.
    const auto uses = [id] (const ContentRef& content)
    {
        return content.kind == ContentKind::Audio && content.id == id;
    };

    for (const auto& [clipId, clip] : clips_)
    {
        if (uses (clip.content))
            ++count;

        for (const auto& take : clip.takes)
            if (uses (take.content))
                ++count;
    }

    // A frozen track plays its freeze file (ADR 0125): removing it would
    // leave the track with nothing to play.
    for (const auto& track : tracks_)
        if (track.freeze.has_value() && track.freeze->audio == id)
            ++count;

    return count;
}

bool Project::addAudioFile (AudioFile file)
{
    if (! isValid (file) || findAudioFile (file.id) != nullptr)
        return false;

    const auto pos = std::lower_bound (
        audioFiles_.begin(), audioFiles_.end(), file.id,
        [] (const AudioFile& existing, AudioFileId key) { return existing.id < key; });

    audioFiles_.insert (pos, std::move (file));
    return true;
}

bool Project::removeAudioFile (AudioFileId id)
{
    if (findAudioFile (id) == nullptr || audioFileUseCount (id) > 0)
        return false;

    std::erase_if (audioFiles_, [id] (const AudioFile& f) { return f.id == id; });
    return true;
}

const std::vector<Pattern>& Project::patterns() const noexcept
{
    return patterns_;
}

const Pattern* Project::findPattern (PatternId id) const noexcept
{
    if (id == 0)
        return nullptr;

    const auto it = std::lower_bound (
        patterns_.begin(), patterns_.end(), id,
        [] (const Pattern& pattern, PatternId key) { return pattern.id < key; });

    return it != patterns_.end() && it->id == id ? &*it : nullptr;
}

std::size_t Project::patternUseCount (PatternId id) const noexcept
{
    std::size_t count = 0;

    const auto uses = [id] (const ContentRef& content)
    {
        return content.kind == ContentKind::Pattern && content.id == id;
    };

    for (const auto& [clipId, clip] : clips_)
    {
        if (uses (clip.content))
            ++count;

        // A take holds a pattern too (ADR 0077).
        for (const auto& take : clip.takes)
            if (uses (take.content))
                ++count;
    }

    return count;
}

bool Project::addPattern (Pattern pattern)
{
    sortNotes (pattern.notes);

    if (! isValid (pattern) || findPattern (pattern.id) != nullptr)
        return false;

    const auto pos = std::lower_bound (
        patterns_.begin(), patterns_.end(), pattern.id,
        [] (const Pattern& existing, PatternId key) { return existing.id < key; });

    patterns_.insert (pos, std::move (pattern));
    return true;
}

bool Project::removePattern (PatternId id)
{
    if (findPattern (id) == nullptr || patternUseCount (id) > 0)
        return false;

    std::erase_if (patterns_, [id] (const Pattern& p) { return p.id == id; });
    return true;
}

bool Project::setPattern (Pattern pattern)
{
    sortNotes (pattern.notes);

    if (! isValid (pattern))
        return false;

    const auto it = std::lower_bound (
        patterns_.begin(), patterns_.end(), pattern.id,
        [] (const Pattern& existing, PatternId key) { return existing.id < key; });

    if (it == patterns_.end() || it->id != pattern.id)
        return false;

    *it = std::move (pattern);
    return true;
}

bool Project::setTrackInstrument (TrackId id, std::string key)
{
    if (key.size() > maxInstrumentKeyBytes)
        return false;

    const auto it = trackIndex_.find (id);

    if (it == trackIndex_.end())
        return false;

    tracks_[it->second].instrument = std::move (key);
    return true;
}

bool Project::setTrackName (TrackId id, std::string name)
{
    if (name.empty() || name.size() > maxTrackNameBytes)
        return false;

    const auto it = trackIndex_.find (id);

    if (it == trackIndex_.end())
        return false;

    tracks_[it->second].name = std::move (name);
    return true;
}

Track* Project::deviceTrack (TrackId id) noexcept
{
    if (id == masterTrackId)
        return &master_;

    const auto it = trackIndex_.find (id);
    return it == trackIndex_.end() ? nullptr : &tracks_[it->second];
}

bool Project::setTrackInserts (TrackId id, std::vector<Insert> inserts)
{
    const Track* track = deviceTrack (id);

    if (track == nullptr)
        return false;

    // The groups follow the chain: a member that left takes its mappings
    // along, and an insert naming a group the track no longer has is ungrouped.
    std::vector<InsertGroup> groups = track->insertGroups;

    for (auto& insert : inserts)
        if (insert.group != 0
            && std::none_of (groups.begin(), groups.end(),
                             [&insert] (const InsertGroup& g) { return g.id == insert.group; }))
            insert.group = 0;

    for (auto& group : groups)
        std::erase_if (group.mappings, [&inserts, &group] (const MacroMapping& m)
        {
            return std::none_of (inserts.begin(), inserts.end(), [&m, &group] (const Insert& i)
                                 { return i.id == m.insert && i.group == group.id; });
        });

    return setTrackInsertChain (id, std::move (inserts), std::move (groups));
}

bool Project::setTrackInsertChain (TrackId id, std::vector<Insert> inserts, std::vector<InsertGroup> groups)
{
    Track* const target = deviceTrack (id);

    if (target == nullptr)
        return false;

    std::sort (groups.begin(), groups.end(),
               [] (const InsertGroup& a, const InsertGroup& b) { return a.id < b.id; });

    for (std::size_t g = 0; g < groups.size(); ++g)
    {
        const auto& group = groups[g];

        if (group.id == 0 || (g > 0 && groups[g - 1].id == group.id)
            || group.name.size() > maxGroupNameBytes || group.mappings.size() > maxMacroMappings)
            return false;

        for (const auto macro : group.macros)
            if (! std::isfinite (macro) || macro < 0.0 || macro > 1.0)
                return false;

        for (const auto& mapping : group.mappings)
            if (mapping.macro < 0 || mapping.macro >= macrosPerGroup || mapping.param.empty()
                || ! std::isfinite (mapping.min) || ! std::isfinite (mapping.max)
                || std::none_of (inserts.begin(), inserts.end(), [&mapping, &group] (const Insert& i)
                                 { return i.id == mapping.insert && i.group == group.id; }))
                return false;
    }

    for (const auto& insert : inserts)
        if (insert.group != 0
            && ! std::binary_search (groups.begin(), groups.end(), InsertGroup { insert.group },
                                     [] (const InsertGroup& a, const InsertGroup& b) { return a.id < b.id; }))
            return false;

    std::erase_if (groups, [&inserts] (const InsertGroup& group)
    {
        return std::none_of (inserts.begin(), inserts.end(),
                             [&group] (const Insert& i) { return i.group == group.id; });
    });

    for (std::size_t i = 0; i < inserts.size(); ++i)
    {
        const auto& insert = inserts[i];

        if (insert.id == 0 || insert.key.empty() || insert.key.size() > maxInstrumentKeyBytes
            || insert.state.size() > maxTrackPluginStateBytes)
            return false;

        for (std::size_t j = 0; j < i; ++j)
            if (inserts[j].id == insert.id)
                return false;

        for (const auto& other : tracks_)
            if (other.id != id)
                for (const auto& taken : other.inserts)
                    if (taken.id == insert.id)
                        return false;

        if (id != masterTrackId)
            for (const auto& taken : master_.inserts)
                if (taken.id == insert.id)
                    return false;
    }

    target->inserts = std::move (inserts);
    target->insertGroups = std::move (groups);
    return true;
}

bool Project::setTrackArp (TrackId id, std::string arp)
{
    const auto it = trackIndex_.find (id);

    // A summing track plays no notes, and the text is a few short lines.
    if (it == trackIndex_.end() || tracks_[it->second].kind != TrackKind::normal || arp.size() > 256)
        return false;

    tracks_[it->second].arp = std::move (arp);
    return true;
}

bool Project::setTrackMidiFx (TrackId id, std::string midiFx)
{
    const auto it = trackIndex_.find (id);

    // A summing track plays no notes, and the text is at most eight short lines.
    if (it == trackIndex_.end() || tracks_[it->second].kind != TrackKind::normal
        || midiFx.size() > maxMidiFxBytes)
        return false;

    tracks_[it->second].midiFx = std::move (midiFx);
    return true;
}

bool Project::setTrackPluginState (TrackId id, std::string state)
{
    if (state.size() > maxTrackPluginStateBytes)
        return false;

    const auto it = trackIndex_.find (id);

    if (it == trackIndex_.end())
        return false;

    tracks_[it->second].pluginState = std::move (state);
    return true;
}

std::optional<TrackId> Project::trackOf (ClipId id) const noexcept
{
    if (id == 0)
        return std::nullopt;

    const auto it = clipTrack_.find (id);
    if (it == clipTrack_.end())
        return std::nullopt;

    return it->second;
}

bool Project::canPlace (TrackId track,
                        std::int64_t start,
                        std::int64_t length,
                        ClipId ignore) const noexcept
{
    if (track == 0 || start < 0 || length <= 0)
        return false;

    if (length > std::numeric_limits<std::int64_t>::max() - start)
        return false;

    const auto tit = trackIndex_.find (track);
    if (tit == trackIndex_.end())
        return false;

    const auto& order = tracks_[tit->second].clipOrder;

    // With invariant 2 held, checking the immediate neighbours of the
    // candidate span is sufficient: every other clip is further away.
    auto firstGe = std::lower_bound (order.begin(), order.end(), start,
                                     [this] (ClipId id, std::int64_t s)
                                     { return clips_.find (id)->second.placement.start < s; });

    // Nearest clip before the insertion point that is not the ignored one.
    const Clip* pred = nullptr;
    for (auto it = firstGe; it != order.begin();)
    {
        --it;
        if (*it != ignore)
        {
            pred = &clips_.find (*it)->second;
            break;
        }
    }

    // Nearest clip at or after the insertion point that is not the ignored
    // one. At most one clip can match `ignore`, so one step is enough.
    auto succIt = firstGe;
    if (succIt != order.end() && *succIt == ignore)
        ++succIt;
    const Clip* succ = succIt == order.end() ? nullptr : &clips_.find (*succIt)->second;

    if (pred != nullptr && pred->placement.start + pred->placement.length > start)
        return false; // would swallow into the previous clip

    if (succ != nullptr && start + length > succ->placement.start)
        return false; // would run into the next clip

    return true;
}

std::size_t Project::normalTrackCount() const noexcept
{
    std::size_t count = 0;

    for (const auto& track : tracks_)
        if (track.kind == TrackKind::normal)
            ++count;

    return count;
}

bool Project::trackAudible (TrackId id) const noexcept
{
    const Track* track = findTrack (id);

    if (track == nullptr)
        return false;

    // Returns are not part of the solo system: a send still arrives when a
    // normal track is soloed elsewhere.
    if (track->kind == TrackKind::returnTrack)
        return ! track->mute;

    bool anySolo = false;

    for (const auto& other : tracks_)
        if (other.kind != TrackKind::returnTrack && other.solo)
        {
            anySolo = true;
            break;
        }

    // Mute wins over solo and silences every descendant of a muted group.
    for (const Track* cur = track; cur != nullptr;)
    {
        if (cur->mute)
            return false;

        cur = cur->output == 0 ? nullptr : findTrack (cur->output);
    }

    if (! anySolo)
        return true;

    // Heard when this track or one of its ancestors is soloed.
    for (const Track* cur = track; cur != nullptr;)
    {
        if (cur->solo)
            return true;

        cur = cur->output == 0 ? nullptr : findTrack (cur->output);
    }

    // A group must stay open while a soloed descendant plays through it.
    if (track->kind == TrackKind::group)
    {
        for (const auto& other : tracks_)
        {
            if (other.kind == TrackKind::returnTrack || ! other.solo)
                continue;

            for (const Track* cur = &other; cur != nullptr;)
            {
                if (cur->id == track->id)
                    return true;

                cur = cur->output == 0 ? nullptr : findTrack (cur->output);
            }
        }
    }

    return false;
}

// ---------------------------------------------------------------- mutate

bool Project::addTrack (Track track)
{
    // Keep the kind order normal < group < return so a timeline lane
    // index stays equal to its project-track index (ADR 0047).
    std::size_t index = tracks_.size();

    if (track.kind == TrackKind::normal)
    {
        index = 0;
        while (index < tracks_.size() && tracks_[index].kind == TrackKind::normal)
            ++index;
    }
    else if (track.kind == TrackKind::group)
    {
        index = 0;
        while (index < tracks_.size() && tracks_[index].kind != TrackKind::returnTrack)
            ++index;
    }

    return insertTrackAt (std::move (track), index);
}

bool Project::insertTrackAt (Track track, std::size_t index)
{
    if (track.id == 0 || track.id == masterTrackId)
        return false;

    if (trackIndex_.contains (track.id))
        return false;

    if (! isValidTrackGainDb (track.gainDb) || ! isValidTrackPan (track.pan)
        || track.instrument.size() > maxInstrumentKeyBytes)
        return false;

    if (! track.clipOrder.empty())
        return false; // tracks are born empty; clips arrive via insertClip

    const auto kindRank = [] (TrackKind kind)
    {
        return static_cast<int> (kind);
    };

    if (kindRank (track.kind) < kindRank (TrackKind::normal)
        || kindRank (track.kind) > kindRank (TrackKind::returnTrack))
        return false;

    const bool bus = track.kind != TrackKind::normal;

    // Buses are pure summing points: no instrument, no plugin instrument state
    // (insert chains and automation are fine).
    if (bus && (! track.instrument.empty() || ! track.pluginState.empty()))
        return false;

    if (track.kind == TrackKind::returnTrack && track.output != 0)
        return false;

    for (std::size_t i = 0; i < track.sends.size(); ++i)
    {
        if (! isValidSend (track.sends[i]))
            return false;

        if (i > 0 && track.sends[i - 1].target >= track.sends[i].target)
            return false;
    }

    if (track.kind == TrackKind::returnTrack && ! track.sends.empty())
        return false;

    index = std::min (index, tracks_.size());

    if (index > 0 && kindRank (tracks_[index - 1].kind) > kindRank (track.kind))
        return false;

    if (index < tracks_.size() && kindRank (track.kind) > kindRank (tracks_[index].kind))
        return false;

    tracks_.insert (tracks_.begin() + static_cast<std::ptrdiff_t> (index), std::move (track));

    for (std::size_t i = index; i < tracks_.size(); ++i)
        trackIndex_[tracks_[i].id] = i;

    return true;
}

bool Project::moveTrack (TrackId id, std::size_t index)
{
    const auto it = trackIndex_.find (id);

    if (it == trackIndex_.end())
        return false;

    const auto from = it->second;
    const auto rank = static_cast<int> (tracks_[from].kind);

    // The track's own block. insertTrackAt keeps the kinds contiguous and in
    // order, so one run of equal kinds is all there is to find.
    std::size_t first = 0;
    std::size_t count = 0;

    for (const auto& track : tracks_)
    {
        const auto other = static_cast<int> (track.kind);

        if (other < rank)
            ++first;
        else if (other == rank)
            ++count;
    }

    // Clamped into the block rather than refused: a drag that lands on a track
    // of another kind moves the track to the edge of its own block instead of
    // doing nothing silently.
    const auto target = std::clamp (index, first, first + count - 1);

    if (target == from)
        return true;   // already there: a drop on its own row changes nothing

    Track moved = std::move (tracks_[from]);
    tracks_.erase (tracks_.begin() + static_cast<std::ptrdiff_t> (from));
    tracks_.insert (tracks_.begin() + static_cast<std::ptrdiff_t> (target),
                    std::move (moved));

    for (std::size_t i = 0; i < tracks_.size(); ++i)
        trackIndex_[tracks_[i].id] = i;

    return true;
}

bool Project::setMasterGainDb (double db) noexcept
{
    if (! isValidTrackGainDb (db))
        return false;

    masterGainDb_ = db;
    return true;
}

bool Project::addMarker (Marker marker)
{
    if (marker.id == 0 || marker.sample < 0 || marker.name.size() > 120)
        return false;

    for (const auto& existing : markers_)
        if (existing.id == marker.id)
            return false;

    const auto pos = std::lower_bound (
        markers_.begin(), markers_.end(), marker,
        [] (const Marker& a, const Marker& b)
        {
            if (a.sample != b.sample)
                return a.sample < b.sample;

            return a.id < b.id;
        });

    markers_.insert (pos, std::move (marker));
    return true;
}

bool isValid (const LoopRegion& loop) noexcept
{
    return loop.start >= 0 && loop.end >= loop.start
        && (! loop.enabled || loop.end > loop.start);
}

bool Project::setLoopRegion (LoopRegion loop)
{
    if (! isValid (loop))
        return false;

    loop_ = loop;
    return true;
}

bool Project::removeMarker (MarkerId id)
{
    const auto it = std::find_if (markers_.begin(), markers_.end(),
                                  [id] (const Marker& marker)
                                  { return marker.id == id; });

    if (it == markers_.end())
        return false;

    markers_.erase (it);
    return true;
}

bool Project::addSnapshot (Snapshot snapshot)
{
    if (! isValid (snapshot) || snapshots_.size() >= maxSnapshots)
        return false;

    for (const auto& existing : snapshots_)
        if (existing.id == snapshot.id || existing.name == snapshot.name)
            return false;

    const auto pos = std::lower_bound (
        snapshots_.begin(), snapshots_.end(), snapshot.id,
        [] (const Snapshot& s, SnapshotId key) { return s.id < key; });

    snapshots_.insert (pos, std::move (snapshot));
    return true;
}

bool Project::replaceSnapshot (Snapshot snapshot)
{
    if (! isValid (snapshot))
        return false;

    for (auto& existing : snapshots_)
    {
        if (existing.id != snapshot.id)
            continue;

        if (existing.name != snapshot.name)
            for (const auto& other : snapshots_)
                if (other.id != snapshot.id && other.name == snapshot.name)
                    return false;

        existing = std::move (snapshot);
        return true;
    }

    return false;
}

bool Project::removeSnapshot (SnapshotId id)
{
    const auto it = std::find_if (snapshots_.begin(), snapshots_.end(),
                                  [id] (const Snapshot& snapshot)
                                  { return snapshot.id == id; });

    if (it == snapshots_.end())
        return false;

    snapshots_.erase (it);
    return true;
}

bool Project::removeTrack (TrackId id)
{
    const auto tit = trackIndex_.find (id);
    if (tit == trackIndex_.end())
        return false;

    const std::size_t index = tit->second;
    const TrackKind kind = tracks_[index].kind;

    // A group with children must be emptied first; silently re-routing them
    // would change the mix without an undo step of its own.
    if (kind == TrackKind::group)
        for (const auto& track : tracks_)
            if (track.id != id && track.output == id)
                return false;

    // A return's senders lose that send with the return. RemoveTrack records
    // and restores them on undo; this is the only place sends are pruned
    // without a command of their own.
    if (kind == TrackKind::returnTrack)
        for (auto& track : tracks_)
            std::erase_if (track.sends, [id] (const Send& send) { return send.target == id; });

    // Drop every clip on the track so no map ever holds an orphan.
    for (const ClipId clipId : tracks_[index].clipOrder)
    {
        clips_.erase (clipId);
        clipTrack_.erase (clipId);
    }

    tracks_.erase (tracks_.begin() + static_cast<std::ptrdiff_t> (index));
    trackIndex_.erase (id);

    for (std::size_t i = index; i < tracks_.size(); ++i)
        trackIndex_[tracks_[i].id] = i;

    return true;
}

bool Project::insertClip (TrackId trackId, const Clip& clip)
{
    if (clip.id == 0)
        return false;

    if (clips_.contains (clip.id))
        return false;

    if (! isValid (clip.placement) || ! isValid (clip.loop)
        || ! isValid (clip.mix) || ! isValid (clip.warp))
        return false;

    if (clip.takes.size() > maxClipTakes)
        return false;

    for (const auto& take : clip.takes)
        if (! isValid (take))
            return false;

    const auto tit = trackIndex_.find (trackId);
    if (tit == trackIndex_.end())
        return false;

    // Buses carry no clips (ADR 0047).
    if (tracks_[tit->second].kind != TrackKind::normal)
        return false;

    if (! canPlace (trackId, clip.placement.start, clip.placement.length, 0))
        return false;

    Track& track = tracks_[tit->second];
    auto pos = positionFor (track.clipOrder, clips_, clip.placement.start);
    track.clipOrder.insert (pos, clip.id);

    clipTrack_[clip.id] = trackId;
    clips_.emplace (clip.id, clip);
    return true;
}

bool Project::removeClip (ClipId id)
{
    const auto cit = clips_.find (id);
    if (cit == clips_.end())
        return false;

    const std::int64_t start = cit->second.placement.start;

    const auto tit = trackIndex_.find (clipTrack_.at (id));
    // Invariant: every clip id in clipTrack_ lives on an existing track.
    Track& track = tracks_[tit->second];

    auto pos = positionFor (track.clipOrder, clips_, start);
    // Invariant: the clip really is at its binary-searched position.
    track.clipOrder.erase (pos);

    clipTrack_.erase (id);
    clips_.erase (cit);
    return true;
}

bool Project::moveClip (ClipId id, std::int64_t newStart)
{
    const auto cit = clips_.find (id);
    if (cit == clips_.end())
        return false;

    Clip& clip = cit->second;
    const TrackId trackId = clipTrack_.at (id);

    if (! canPlace (trackId, newStart, clip.placement.length, id))
        return false;

    Track& track = tracks_[trackIndex_.at (trackId)];
    auto& order = track.clipOrder;

    auto current = positionFor (order, clips_, clip.placement.start);
    const std::size_t oldIndex = static_cast<std::size_t> (current - order.begin());
    order.erase (order.begin() + static_cast<std::ptrdiff_t> (oldIndex));

    auto target = positionFor (order, clips_, newStart);
    clip.placement.start = newStart;
    order.insert (target, id);
    return true;
}

bool Project::setPlacement (ClipId id, Placement placement)
{
    const auto cit = clips_.find (id);
    if (cit == clips_.end())
        return false;

    if (! isValid (placement))
        return false;

    Clip& clip = cit->second;
    const TrackId trackId = clipTrack_.at (id);

    if (! canPlace (trackId, placement.start, placement.length, id))
        return false;

    Track& track = tracks_[trackIndex_.at (trackId)];
    auto& order = track.clipOrder;

    // Erase by position before writing the new start: positionFor() reads the
    // clip's old placement and would otherwise miss the entry.
    auto current = positionFor (order, clips_, clip.placement.start);
    order.erase (current);

    clip.placement = placement;

    auto target = positionFor (order, clips_, placement.start);
    order.insert (target, id);
    return true;
}

bool Project::switchClipTake (ClipId id, int index)
{
    const auto cit = clips_.find (id);

    if (cit == clips_.end())
        return false;

    Clip& clip = cit->second;

    if (index < 0 || (std::size_t) index >= clip.takes.size())
        return false;

    const TrackId trackId = clipTrack_.at (id);
    ClipTake taken = clip.takes[(std::size_t) index];

    // A take keeps its own placement, so it can be somewhere else entirely;
    // the track's non-overlap invariant is checked before anything moves.
    if (! canPlace (trackId, taken.placement.start, taken.placement.length, id))
        return false;

    // The active take goes back into the slot it came from, so the list keeps
    // its order and this function is its own inverse.
    clip.takes[(std::size_t) index] = { clip.content, clip.placement, clip.loop,
                                        clip.mix, clip.warp };

    const bool moved = taken.placement.start != clip.placement.start;
    clip.content = taken.content;
    clip.loop = taken.loop;
    clip.mix = taken.mix;
    clip.warp = taken.warp;

    if (moved)
        moveClipWithinTrack (id, trackId, taken.placement);
    else
        clip.placement = taken.placement;

    return true;
}

bool Project::addClipTake (ClipId id, ClipTake take)
{
    const auto cit = clips_.find (id);

    if (cit == clips_.end() || ! isValid (take))
        return false;

    Clip& clip = cit->second;

    if (clip.takes.size() >= maxClipTakes)
        return false;

    const TrackId trackId = clipTrack_.at (id);

    // The new take becomes the clip, so its span is the clip's span from now
    // on and the same non-overlap rule decides whether it can land.
    if (! canPlace (trackId, take.placement.start, take.placement.length, id))
        return false;

    // The performance being replaced is kept, not dropped: it goes to the end
    // of the list and SwitchClipTake can bring it back.
    clip.takes.push_back ({ clip.content, clip.placement, clip.loop, clip.mix, clip.warp });

    const bool moved = take.placement.start != clip.placement.start;

    clip.content = take.content;
    clip.loop = take.loop;
    clip.mix = take.mix;
    clip.warp = take.warp;

    if (moved)
        moveClipWithinTrack (id, trackId, take.placement);
    else
        clip.placement = take.placement;

    return true;
}

bool Project::removeLastClipTake (ClipId id)
{
    const auto cit = clips_.find (id);

    if (cit == clips_.end() || cit->second.takes.empty())
        return false;

    Clip& clip = cit->second;
    const TrackId trackId = clipTrack_.at (id);

    // The tail is the take addClipTake pushed: the performance it replaced.
    const ClipTake previous = clip.takes.back();
    clip.takes.pop_back();

    const bool moved = previous.placement.start != clip.placement.start;

    clip.content = previous.content;
    clip.loop = previous.loop;
    clip.mix = previous.mix;
    clip.warp = previous.warp;

    if (moved)
        moveClipWithinTrack (id, trackId, previous.placement);
    else
        clip.placement = previous.placement;

    return true;
}

void Project::moveClipWithinTrack (ClipId id, TrackId trackId, Placement placement)
{
    Clip& clip = clips_.at (id);
    auto& order = tracks_[trackIndex_.at (trackId)].clipOrder;

    // Same dance as setPlacement: erase before writing the new start, because
    // positionFor() looks the clip up by its old placement.
    order.erase (positionFor (order, clips_, clip.placement.start));
    clip.placement = placement;
    order.insert (positionFor (order, clips_, clip.placement.start), id);
}

bool Project::setClipMix (ClipId id, const ClipMix& mix) noexcept
{
    const auto it = clips_.find (id);

    if (it == clips_.end() || ! isValid (mix))
        return false;

    it->second.mix = mix;
    return true;
}

bool Project::setClipContent (ClipId id, ContentRef content) noexcept
{
    const auto it = clips_.find (id);

    if (it == clips_.end() || content.id == 0)
        return false;

    it->second.content = content;
    return true;
}

bool Project::setClipWarp (ClipId id, const ClipWarp& warp) noexcept
{
    const auto it = clips_.find (id);

    if (it == clips_.end() || ! isValid (warp))
        return false;

    it->second.warp = warp;
    return true;
}

bool Project::setLoop (ClipId id, const Loop& loop)
{
    const auto cit = clips_.find (id);
    if (cit == clips_.end())
        return false;

    if (! isValid (loop))
        return false;

    cit->second.loop = loop;
    return true;
}

bool Project::setTrackGainDb (TrackId id, double db) noexcept
{
    if (! isValidTrackGainDb (db))
        return false;

    const auto tit = trackIndex_.find (id);

    if (tit == trackIndex_.end())
        return false;

    tracks_[tit->second].gainDb = db;
    return true;
}

bool Project::setTrackPan (TrackId id, double pan) noexcept
{
    if (! isValidTrackPan (pan))
        return false;

    const auto tit = trackIndex_.find (id);

    if (tit == trackIndex_.end())
        return false;

    tracks_[tit->second].pan = pan;
    return true;
}

bool Project::setTrackMute (TrackId id, bool mute) noexcept
{
    const auto tit = trackIndex_.find (id);

    if (tit == trackIndex_.end())
        return false;

    tracks_[tit->second].mute = mute;
    return true;
}

bool Project::setTrackSolo (TrackId id, bool solo) noexcept
{
    const auto tit = trackIndex_.find (id);

    if (tit == trackIndex_.end())
        return false;

    tracks_[tit->second].solo = solo;
    return true;
}

bool Project::setTrackOutput (TrackId id, TrackId output) noexcept
{
    const auto tit = trackIndex_.find (id);

    if (tit == trackIndex_.end())
        return false;

    Track& track = tracks_[tit->second];

    if (track.kind == TrackKind::returnTrack)
    {
        if (output != 0)
            return false;

        track.output = 0;
        return true;
    }

    if (output == 0)
    {
        track.output = 0;
        return true;
    }

    if (output == id)
        return false;

    const auto oit = trackIndex_.find (output);

    if (oit == trackIndex_.end())
        return false;

    if (tracks_[oit->second].kind != TrackKind::group)
        return false;

    // Walk up from the proposed parent: reaching this track means a cycle.
    for (TrackId cur = output; cur != 0;)
    {
        if (cur == id)
            return false;

        const auto it = trackIndex_.find (cur);

        if (it == trackIndex_.end())
            return false;

        cur = tracks_[it->second].output;
    }

    track.output = output;
    return true;
}

bool Project::setTrackSend (TrackId id, TrackId target, double gain) noexcept
{
    const auto tit = trackIndex_.find (id);

    if (tit == trackIndex_.end())
        return false;

    Track& track = tracks_[tit->second];

    if (track.kind == TrackKind::returnTrack || target == 0)
        return false;

    if (! std::isfinite (gain) || gain < 0.0 || gain > maxSendGain)
        return false;

    const auto rit = trackIndex_.find (target);

    if (rit == trackIndex_.end() || tracks_[rit->second].kind != TrackKind::returnTrack)
        return false;

    const auto it = std::lower_bound (track.sends.begin(), track.sends.end(), target,
                                      [] (const Send& send, TrackId value)
                                      { return send.target < value; });

    if (gain == 0.0)
    {
        if (it != track.sends.end() && it->target == target)
            track.sends.erase (it);

        return true;
    }

    if (it != track.sends.end() && it->target == target)
        it->gain = gain;
    else
        track.sends.insert (it, Send { target, gain });

    return true;
}

bool Project::setTrackFreeze (TrackId id, std::optional<TrackFreeze> freeze)
{
    const auto it = trackIndex_.find (id);

    if (it == trackIndex_.end())
        return false;

    Track& track = tracks_[it->second];

    if (track.kind != TrackKind::normal)
        return false;

    if (freeze.has_value() && (freeze->start < 0 || findAudioFile (freeze->audio) == nullptr))
        return false;

    track.freeze = freeze;
    return true;
}

bool Project::setTrackStrip (TrackId id, ChannelStrip strip)
{
    Track* const track = deviceTrack (id);

    if (track == nullptr)
        return false;

    if (strip.eq.state.size() > maxStripStateBytes
        || strip.comp.state.size() > maxStripStateBytes)
        return false;

    track->strip = std::move (strip);
    return true;
}

bool Project::setTrackMidiCCBindings (TrackId id, std::vector<MidiCCBinding> bindings)
{
    const auto tit = trackIndex_.find (id);

    if (tit == trackIndex_.end() || ! isValid (bindings))
        return false;

    tracks_[tit->second].midiCCBindings = std::move (bindings);
    return true;
}

bool Project::routingIsValid() const noexcept
{
    for (const auto& track : tracks_)
    {
        const bool bus = track.kind != TrackKind::normal;

        if (bus && (! track.instrument.empty() || ! track.pluginState.empty()
                    || ! track.clipOrder.empty()))
            return false;

        if (track.kind == TrackKind::returnTrack && (track.output != 0 || ! track.sends.empty()))
            return false;

        if (track.output != 0)
        {
            if (track.output == track.id)
                return false;

            const auto it = trackIndex_.find (track.output);

            if (it == trackIndex_.end() || tracks_[it->second].kind != TrackKind::group)
                return false;
        }

        for (std::size_t i = 0; i < track.sends.size(); ++i)
        {
            if (! isValidSend (track.sends[i]))
                return false;

            if (i > 0 && track.sends[i - 1].target >= track.sends[i].target)
                return false;

            const auto it = trackIndex_.find (track.sends[i].target);

            if (it == trackIndex_.end() || tracks_[it->second].kind != TrackKind::returnTrack)
                return false;
        }
    }

    // No cycles: walking up from any track must reach master within n steps.
    for (const auto& track : tracks_)
    {
        TrackId cur = track.output;

        for (std::size_t steps = 0; cur != 0; ++steps)
        {
            if (steps >= tracks_.size())
                return false;

            const auto it = trackIndex_.find (cur);

            if (it == trackIndex_.end())
                return false;

            cur = tracks_[it->second].output;
        }
    }

    return true;
}

bool Project::setTimeSignature (TimeSignature timeSignature) noexcept
{
    if (! isValid (timeSignature))
        return false;

    timeSignature_ = timeSignature;
    return true;
}

bool Project::setSampleRate (double hz) noexcept
{
    if (! std::isfinite (hz) || hz < minProjectSampleRate || hz > maxProjectSampleRate)
        return false;

    sampleRate_ = hz;
    return true;
}

bool Project::setTempo (double bpm) noexcept
{
    if (! std::isfinite (bpm) || ! (bpm > 0.0))
        return false;

    tempo_ = bpm;
    return true;
}

// ------------------------------------------------------------- automation

bool isValidAutomationParameter (std::string_view parameter) noexcept
{
    if (parameter == "volume" || parameter == "pan")
        return true;

    // Device parameters (ADR 0057), normalised 0..1: "insert:<id>:<param>"
    // for a chain device, "sampler:<param>" for the track's sampler,
    // "plugin:<index>" for the track's own hosted VST3 instrument (ADR 0073)
    // where <index> is the plugin's own parameter order.
    const bool device = (parameter.rfind ("insert:", 0) == 0 && parameter.size() > 9)
                     || (parameter.rfind ("sampler:", 0) == 0 && parameter.size() > 8)
                     || (parameter.rfind ("plugin:", 0) == 0 && parameter.size() > 7);

    return device && parameter.size() <= 200;
}

bool isValidMasterAutomationParameter (std::string_view parameter) noexcept
{
    return isValidAutomationParameter (parameter)
        && (parameter == "volume" || parameter.rfind ("insert:", 0) == 0);
}

bool isValid (const AutomationLane& lane) noexcept
{
    if (lane.id == 0 || ! isValidAutomationParameter (lane.parameter)
        || lane.points.size() > maxAutomationPoints)
        return false;

    const bool volume = lane.parameter == "volume";
    const bool pan = lane.parameter == "pan";
    const bool device = ! volume && ! pan;

    std::int64_t previous = -1;

    for (const auto& point : lane.points)
    {
        if (point.sample <= previous || ! std::isfinite (point.value))
            return false;

        if (volume && ! isValidTrackGainDb (point.value))
            return false;

        if (pan && ! isValidTrackPan (point.value))
            return false;

        if (device && (point.value < 0.0 || point.value > 1.0))
            return false;

        if (point.interpolation != AutomationInterpolation::Step
            && point.interpolation != AutomationInterpolation::Linear)
            return false;

        previous = point.sample;
    }

    return true;
}

bool isValid (const std::vector<MidiCCBinding>& bindings) noexcept
{
    if (bindings.size() > maxMidiCCBindings)
        return false;

    for (std::size_t i = 0; i < bindings.size(); ++i)
    {
        const auto& binding = bindings[i];

        if (binding.controller < 0 || binding.controller > 127
            || ! isValidAutomationParameter (binding.parameter))
            return false;

        for (std::size_t j = 0; j < i; ++j)
            if (bindings[j].controller >= binding.controller
                || bindings[j].parameter == binding.parameter)
                return false;
    }

    return true;
}

bool Project::addAutomationLane (TrackId trackId, AutomationLane lane)
{
    Track* target = deviceTrack (trackId);

    if (target == nullptr || ! isValid (lane))
        return false;

    if (trackId == masterTrackId && ! isValidMasterAutomationParameter (lane.parameter))
        return false;

    // Lane ids are unique project-wide, the master's included; one lane per
    // parameter per track.
    const auto clashes = [&] (const Track& track)
    {
        for (const auto& existing : track.automationLanes)
            if (existing.id == lane.id
                || (track.id == trackId && existing.parameter == lane.parameter))
                return true;

        return false;
    };

    if (clashes (master_))
        return false;

    for (const auto& track : tracks_)
        if (clashes (track))
            return false;

    auto& lanes = target->automationLanes;
    const auto pos = std::lower_bound (lanes.begin(), lanes.end(), lane.id,
                                       [] (const AutomationLane& l, AutomationId id) { return l.id < id; });
    lanes.insert (pos, std::move (lane));
    return true;
}

bool Project::removeAutomationLane (TrackId trackId, AutomationId laneId)
{
    Track* target = deviceTrack (trackId);

    if (target == nullptr)
        return false;

    auto& lanes = target->automationLanes;
    return std::erase_if (lanes, [laneId] (const AutomationLane& l) { return l.id == laneId; }) > 0;
}

bool Project::setAutomationLane (TrackId trackId, AutomationLane lane)
{
    Track* target = deviceTrack (trackId);

    if (target == nullptr || ! isValid (lane))
        return false;

    for (auto& existing : target->automationLanes)
    {
        if (existing.id != lane.id)
            continue;

        if (existing.parameter != lane.parameter)
            return false;   // a lane never changes what it automates

        existing = std::move (lane);
        return true;
    }

    return false;
}

bool operator== (const Project& a, const Project& b) noexcept
{
    return a.tempo_ == b.tempo_
        && a.sampleRate_ == b.sampleRate_
        && a.masterGainDb_ == b.masterGainDb_
        && a.master_ == b.master_
        && a.loop_ == b.loop_
        && a.timeSignature_ == b.timeSignature_
        && a.markers_ == b.markers_
        && a.snapshots_ == b.snapshots_
        && a.patterns_ == b.patterns_
        && a.audioFiles_ == b.audioFiles_
        && a.tracks_ == b.tracks_   // includes clipOrder per track
        && a.clips_ == b.clips_;    // unordered compare — order lives in tracks
}

Project withRewrittenMedia (Project project,
                            const std::function<std::string (const std::string&)>& audioPath,
                            const std::function<std::string (const std::string&)>& instrument,
                            const std::function<std::string (const Insert&)>& insertState,
                            const std::function<std::string (const Track&)>& pluginState)
{
    for (auto& file : project.audioFiles_)
        file.path = audioPath (file.path);

    for (auto& track : project.tracks_)
    {
        track.pluginState = pluginState (track);
        track.instrument = instrument (track.instrument);

        for (auto& insert : track.inserts)
            insert.state = insertState (insert);
    }

    for (auto& insert : project.master_.inserts)
        insert.state = insertState (insert);

    for (auto& snapshot : project.snapshots_)
        for (auto& track : snapshot.tracks)
            for (auto& insert : track.inserts)
                insert.state = insertState (insert);

    return project;
}

} // namespace phree::model
