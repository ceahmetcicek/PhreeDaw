#include "TrackFreeze.h"

#include "ArrangementPlayer.h"
#include "Sidechain.h"

#include <phree/model/Commands.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace phree::m3
{

FreezeRefusal freezeRefusal (const model::Project& project, model::TrackId id)
{
    const model::Track* track = id == model::masterTrackId ? nullptr : project.findTrack (id);

    if (track == nullptr)
        return FreezeRefusal::noTrack;

    if (track->kind != model::TrackKind::normal)
        return FreezeRefusal::notNormal;

    if (track->freeze.has_value())
        return FreezeRefusal::alreadyFrozen;

    if (track->clipOrder.empty())
        return FreezeRefusal::noClips;

    // The render holds this track alone (and sidechain sources are track
    // positions), so a compressor keyed from another track would hear nothing.
    for (const auto& insert : track->inserts)
        if (insert.key == sidechainKey && ! insert.bypass && decodeSidechain (insert.state).source > 0)
            return FreezeRefusal::sidechain;

    return FreezeRefusal::none;
}

std::optional<model::Project> makeFreezeRenderProject (const model::Project& project,
                                                       model::TrackId id)
{
    if (freezeRefusal (project, id) != FreezeRefusal::none)
        return std::nullopt;

    model::Project copy = project;
    model::UndoStack scratch;
    bool ok = true;

    const auto run = [&] (std::unique_ptr<model::Command> command)
    {
        const auto depth = scratch.depth();
        scratch.execute (std::move (command), copy);
        ok = ok && scratch.depth() > depth;
    };

    // Everything into the master first, so no group still has children when
    // it goes; then every other track goes (a return takes its sends along).
    std::vector<model::TrackId> others;

    for (const auto& track : project.tracks())
    {
        if (track.kind != model::TrackKind::returnTrack && track.output != 0)
            run (std::make_unique<model::SetTrackOutput> (track.id, 0));

        if (track.id != id)
            others.push_back (track.id);
    }

    for (const auto other : others)
        run (std::make_unique<model::RemoveTrack> (other));

    const model::Track track = *copy.findTrack (id);

    if (track.gainDb != 0.0)
        run (std::make_unique<model::SetTrackGain> (id, 0.0));

    if (track.pan != 0.0)
        run (std::make_unique<model::SetTrackPan> (id, 0.0));

    if (track.mute)
        run (std::make_unique<model::SetTrackMute> (id, false));

    if (track.solo)
        run (std::make_unique<model::SetTrackSolo> (id, false));

    for (const auto& lane : track.automationLanes)
        if (lane.parameter == "volume" || lane.parameter == "pan")
            run (std::make_unique<model::RemoveAutomationLane> (id, lane.id));

    const model::Track master = copy.masterTrack();

    if (copy.masterGainDb() != 0.0)
        run (std::make_unique<model::SetMasterGain> (0.0));

    if (! master.inserts.empty() || ! master.insertGroups.empty())
        run (std::make_unique<model::SetTrackInsertChain> (model::masterTrackId,
                                                           std::vector<model::Insert> {},
                                                           std::vector<model::InsertGroup> {}));

    if (master.strip != model::ChannelStrip {})
        run (std::make_unique<model::SetTrackStrip> (model::masterTrackId, model::ChannelStrip {}));

    for (const auto& lane : master.automationLanes)
        run (std::make_unique<model::RemoveAutomationLane> (model::masterTrackId, lane.id));

    if (! ok || copy.tracks().size() != 1 || ! copy.findTrack (id)->sends.empty())
        return std::nullopt;

    return copy;
}

bool renderFreeze (ArrangementPlayer& player, double sampleRate, int blockSize, FreezeRender& out,
                   const std::function<bool (std::int64_t, std::int64_t)>& afterBlock,
                   FreezeTail tail)
{
    out = {};

    if (! player.isBuilt() || blockSize <= 0 || ! (sampleRate > 0.0))
        return false;

    const std::int64_t end = player.lengthSamples();

    if (end <= 0)
        return false;

    // The graph output lags the timeline by its latency (PDC): render that
    // much more and drop it from the front, like renderOffline().
    const std::int64_t latency = std::max (0, player.latencySamples());
    const std::int64_t body = end + latency;
    const std::int64_t quiet = std::max<std::int64_t> (1, std::llround (tail.quietSeconds * sampleRate));
    const std::int64_t cap = body + std::max<std::int64_t> (0, std::llround (tail.capSeconds * sampleRate));

    auto& left = out.left;
    auto& right = out.right;
    left.reserve ((std::size_t) (body + quiet));
    right.reserve ((std::size_t) (body + quiet));

    player.setStopAtEnd (false);
    player.setPositionImmediately (0);
    player.setPlaying (true);

    std::int64_t done = 0;
    std::int64_t lastLoud = -1;

    while (done < cap)
    {
        const int n = (int) std::min<std::int64_t> (blockSize, cap - done);
        left.resize ((std::size_t) (done + n), 0.0f);
        right.resize ((std::size_t) (done + n), 0.0f);
        player.process (left.data() + done, right.data() + done, n);

        for (std::int64_t i = done; i < done + n; ++i)
            if (std::abs (left[(std::size_t) i]) > tail.threshold
                || std::abs (right[(std::size_t) i]) > tail.threshold)
                lastLoud = i;

        done += n;

        if (afterBlock && ! afterBlock (done, body))
        {
            player.setPlaying (false);
            player.setStopAtEnd (true);
            out = {};
            return false;
        }

        // Past the last clip (and its latency), stop once the tail is quiet.
        if (done >= body && done - (lastLoud + 1) >= quiet)
            break;
    }

    player.setPlaying (false);
    player.setStopAtEnd (true);

    left.erase (left.begin(), left.begin() + latency);
    right.erase (right.begin(), right.begin() + latency);

    // Exact zeros only: what stays is sample for sample the live chain.
    const auto audible = [&] (std::size_t i) { return left[i] != 0.0f || right[i] != 0.0f; };
    std::size_t first = 0;

    while (first < left.size() && ! audible (first))
        ++first;

    if (first == left.size())
    {
        out = {};
        return true;   // silent: nothing to freeze
    }

    std::size_t last = left.size() - 1;

    while (! audible (last))
        --last;

    left.resize (last + 1);
    right.resize (last + 1);
    left.erase (left.begin(), left.begin() + (std::ptrdiff_t) first);
    right.erase (right.begin(), right.begin() + (std::ptrdiff_t) first);
    out.start = (std::int64_t) first;
    left.shrink_to_fit();
    right.shrink_to_fit();
    return true;
}

} // namespace phree::m3
