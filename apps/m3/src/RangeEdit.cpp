#include "RangeEdit.h"

#include "SessionContent.h"

#include <algorithm>
#include <cmath>

namespace phree::m3
{

std::int64_t stepOnGrid (std::int64_t position, double step, int direction) noexcept
{
    if (! (step > 0.0))
        return position;

    // Lines rarely fall on a whole sample, so a position on one is up to half a
    // sample off it. That must not count as "between lines": the press would go
    // nowhere, because it would only finish the step it already took.
    const double onLine = std::min (0.25, 0.51 / step);
    const double lines = (double) position / step;
    const double target = direction > 0 ? std::floor (lines + onLine) + 1.0
                                        : std::ceil (lines - onLine) - 1.0;

    return std::max<std::int64_t> (0, (std::int64_t) std::llround (target * step));
}

namespace
{
    /// One clip's placement and mix after a range edge cut it: what the piece
    /// that keeps the clip id looks like, and what each new piece looks like.
    model::Placement piecePlacement (const model::Placement& p, std::int64_t from,
                                     std::int64_t length)
    {
        return { from, length, p.offset + (from - p.start) };
    }

    bool isChosen (const std::vector<model::TrackId>* tracks, model::TrackId id)
    {
        return tracks == nullptr || std::find (tracks->begin(), tracks->end(), id) != tracks->end();
    }
}

TimeRange movedRange (TimeRange range, std::int64_t grab, std::int64_t at) noexcept
{
    const auto length = range.end - range.start;

    if (length <= 0)
        return range;

    // Clamped as a whole, not edge by edge: the range keeps its length and
    // slides until it touches the start of the timeline.
    const auto moved = std::max<std::int64_t> (0, range.start + (at - grab));
    return { moved, moved + length };
}

TimeRange resizedRange (TimeRange range, bool startEdge, std::int64_t at) noexcept
{
    if (range.end - range.start <= 0)
        return range;

    if (startEdge)
        return { std::clamp (at, (std::int64_t) 0, range.end - 1), range.end };

    return { range.start, std::max (at, range.start + 1) };
}

std::vector<std::unique_ptr<model::Command>>
rangeDeleteSteps (const model::Project& project, std::int64_t start, std::int64_t end,
                  const std::vector<model::TrackId>* onlyTracks)
{
    std::vector<std::unique_ptr<model::Command>> steps;

    if (end <= start)
        return steps;

    // One counter for the whole edit: every split tail on every track takes a
    // fresh id from it, so two pieces can never be given the same id.
    model::ClipId nextId = nextClipId (project);
    const auto span = end - start;

    for (int track = 0; track < (int) project.tracks().size(); ++track)
    {
        if (! isChosen (onlyTracks, project.tracks()[(std::size_t) track].id))
            continue;

        for (auto& step : spanClearingSteps (project, 0, track, { start, span, 0 }, nextId))
            steps.push_back (std::move (step));
    }

    return steps;
}

std::vector<std::unique_ptr<model::Command>>
rangeSplitSteps (const model::Project& project, std::int64_t start, std::int64_t end,
                 const std::vector<model::TrackId>* onlyTracks)
{
    std::vector<std::unique_ptr<model::Command>> steps;

    if (end <= start)
        return steps;

    model::ClipId nextId = nextClipId (project);

    for (const auto& track : project.tracks())
    {
        if (! isChosen (onlyTracks, track.id))
            continue;

        // The steps are built before any of them is applied, so clipOrder is
        // still the order of the timeline as the user sees it.
        const auto order = track.clipOrder;

        for (const auto clipId : order)
        {
            const auto* clip = project.findClip (clipId);

            if (clip == nullptr)
                continue;

            const auto& p = clip->placement;
            const auto clipEnd = p.start + p.length;

            // The edges that fall strictly inside this clip, in time order.
            std::vector<std::int64_t> edges;

            if (p.start < start && start < clipEnd)
                edges.push_back (start);

            if (p.start < end && end < clipEnd)
                edges.push_back (end);

            if (edges.empty())
                continue;

            std::int64_t pieceStart = p.start;

            for (std::size_t i = 0; i <= edges.size(); ++i)
            {
                const auto pieceEnd = i < edges.size() ? edges[i] : clipEnd;
                const auto length = pieceEnd - pieceStart;
                const bool last = i == edges.size();

                if (i == 0)
                {
                    // The head keeps the id, the fade-in and the session slot;
                    // a cut edge fades out at the boundary, like a split does.
                    auto head = p;
                    head.length = length;

                    auto mix = clip->mix;
                    mix.fadeIn = std::min (mix.fadeIn, length);
                    mix.fadeOut = last ? std::min (clip->mix.fadeOut, length) : 0;

                    steps.push_back (std::make_unique<model::SetPlacement> (clipId, head));

                    if (mix != clip->mix)
                        steps.push_back (std::make_unique<model::SetClipMix> (clipId, mix));
                }
                else
                {
                    model::Clip piece = *clip;
                    piece.id = nextId++;
                    piece.placement = piecePlacement (p, pieceStart, length);
                    piece.mix.fadeIn = 0;
                    piece.mix.fadeOut = last ? std::min (clip->mix.fadeOut, length) : 0;

                    steps.push_back (std::make_unique<model::AddClip> (track.id, std::move (piece)));
                }

                pieceStart = pieceEnd;
            }
        }
    }

    return steps;
}

std::vector<std::unique_ptr<model::Command>>
rangeDuplicateSteps (const model::Project& project, std::int64_t start, std::int64_t end,
                     const std::vector<model::TrackId>& tracks)
{
    std::vector<std::unique_ptr<model::Command>> steps;
    const auto length = end - start;

    if (length <= 0 || tracks.empty())
        return steps;

    // The copies are made against the project as it will be once the
    // destination is cleared, so their ids are free after the clearing's
    // split pieces; the clearing itself is then built again for the caller.
    auto scratch = project;

    for (auto& step : rangeDeleteSteps (scratch, end, end + length, &tracks))
        step->apply (scratch);

    model::ClipId nextClip = nextClipId (scratch);
    auto nextPattern = nextPatternId (scratch);
    std::vector<std::unique_ptr<model::Command>> copies;

    for (const auto& track : project.tracks())
    {
        if (std::find (tracks.begin(), tracks.end(), track.id) == tracks.end())
            continue;

        for (const auto clipId : track.clipOrder)
        {
            const auto* clip = project.findClip (clipId);

            if (clip == nullptr)
                continue;

            const auto clipStart = clip->placement.start;
            const auto from = std::max (clipStart, start);
            const auto to = std::min (clipStart + clip->placement.length, end);

            if (to <= from)
                continue;

            auto piece = *clip;
            piece.placement = { from, to - from, clip->placement.offset + (from - clipStart) };

            const model::Pattern* pattern = piece.content.kind == model::ContentKind::Pattern
                                                ? project.findPattern (piece.content.id)
                                                : nullptr;

            if (auto copy = makeClipCopy (piece, pattern, track.id, from + length, nextClip++, nextPattern++))
                copies.push_back (std::move (copy));
        }
    }

    if (copies.empty())
        return steps;

    steps = rangeDeleteSteps (project, end, end + length, &tracks);

    for (auto& copy : copies)
        steps.push_back (std::move (copy));

    return steps;
}

} // namespace phree::m3
