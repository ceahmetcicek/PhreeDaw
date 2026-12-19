#include "SessionContent.h"

#include "MidiTake.h"

#include <phree/model/Commands.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <functional>
#include <cctype>
#include <map>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace phree::m3
{

namespace
{
    constexpr const char* trackNames[numDemoTracks] = { "Kick", "Snare", "Hat", "Bass" };
    constexpr const char* instrumentKeys[numDemoTracks] = { "kick", "snare", "hat", "bass" };
    constexpr int rootPitches[numDemoTracks] = { 36, 38, 42, 40 };

    struct NoteSpec
    {
        double beat;
        int pitch;
        float velocity;
    };

    struct SceneSpec
    {
        const char* name;
        std::vector<NoteSpec> notes[numDemoTracks];
    };

    const std::array<SceneSpec, numDemoPatterns>& sceneSpecs()
    {
        static const std::array<SceneSpec, numDemoPatterns> specs {{
            { "Four", {
                { { 0.0, 36, 1.0f }, { 1.0, 36, 0.85f }, { 2.0, 36, 1.0f }, { 3.0, 36, 0.85f } },
                { { 1.0, 38, 1.0f }, { 3.0, 38, 1.0f } },
                { { 0.0, 42, 0.85f }, { 0.5, 42, 0.5f }, { 1.0, 42, 0.8f }, { 1.5, 42, 0.5f },
                  { 2.0, 42, 0.85f }, { 2.5, 42, 0.5f }, { 3.0, 42, 0.8f }, { 3.5, 42, 0.5f } },
                { { 0.0, 40, 1.0f }, { 1.5, 45, 0.7f }, { 2.0, 47, 0.8f }, { 3.5, 50, 0.7f } }
            } },
            { "Half", {
                { { 0.0, 36, 1.0f }, { 2.5, 36, 0.9f } },
                { { 1.0, 38, 1.0f }, { 3.0, 38, 1.0f } },
                { { 0.5, 42, 0.7f }, { 1.5, 42, 0.7f }, { 2.5, 42, 0.7f }, { 3.5, 42, 0.7f } },
                { { 0.0, 40, 1.0f }, { 2.0, 43, 0.75f }, { 3.0, 45, 0.8f } }
            } },
            { "Break", {
                { { 0.0, 36, 1.0f }, { 0.75, 36, 0.65f }, { 2.0, 36, 0.9f }, { 2.75, 36, 0.7f } },
                { { 1.0, 38, 1.0f }, { 3.0, 38, 1.0f }, { 3.25, 38, 0.45f } },
                { { 0.0, 42, 0.75f }, { 0.25, 42, 0.35f }, { 0.5, 42, 0.6f }, { 0.75, 42, 0.35f },
                  { 1.0, 42, 0.7f }, { 1.5, 42, 0.6f }, { 2.0, 42, 0.75f }, { 2.25, 42, 0.35f },
                  { 2.5, 42, 0.6f }, { 3.0, 42, 0.7f }, { 3.5, 42, 0.55f } },
                { { 0.0, 40, 1.0f }, { 1.25, 47, 0.7f }, { 2.5, 43, 0.8f }, { 3.25, 50, 0.65f } }
            } },
            { "Roll", {
                { { 0.0, 36, 1.0f }, { 1.0, 36, 0.8f }, { 2.0, 36, 1.0f }, { 3.0, 36, 0.8f } },
                { { 1.0, 38, 0.9f }, { 2.0, 38, 0.5f }, { 3.0, 38, 1.0f }, { 3.75, 38, 0.45f } },
                { { 0.0, 42, 0.7f }, { 0.25, 42, 0.4f }, { 0.5, 42, 0.6f }, { 0.75, 42, 0.4f },
                  { 1.0, 42, 0.7f }, { 1.25, 42, 0.4f }, { 1.5, 42, 0.6f }, { 1.75, 42, 0.4f },
                  { 2.0, 42, 0.7f }, { 2.25, 42, 0.4f }, { 2.5, 42, 0.6f }, { 2.75, 42, 0.4f },
                  { 3.0, 42, 0.7f }, { 3.25, 42, 0.4f }, { 3.5, 42, 0.6f }, { 3.75, 42, 0.4f } },
                { { 0.0, 40, 1.0f }, { 0.5, 52, 0.8f }, { 1.0, 50, 0.7f }, { 2.5, 47, 0.8f },
                  { 3.0, 45, 0.7f }, { 3.5, 47, 0.6f } }
            } }
        }};

        return specs;
    }

    int contentIdFor (int track, int scene) noexcept
    {
        return 100 + track * 10 + scene;
    }

    /// The demo notes of one slot as a model pattern (one bar of 4/4).
    model::Pattern demoPattern (int track, int scene)
    {
        model::Pattern pattern;
        pattern.id = (model::PatternId) contentIdFor (track, scene);
        pattern.lengthBeats = 4.0;

        for (const auto& spec : sceneSpecs()[(std::size_t) scene].notes[track])
            pattern.notes.push_back ({ spec.beat, 0.25, spec.pitch, spec.velocity });

        model::sortNotes (pattern.notes);
        return pattern;
    }

} // namespace

model::ClipId nextClipId (const model::Project& project) noexcept
{
    model::ClipId maxId = 0;

    for (const auto& track : project.tracks())
        for (const auto id : track.clipOrder)
            maxId = std::max (maxId, id);

    return maxId + 1;
}

model::MarkerId nextMarkerId (const model::Project& project) noexcept
{
    model::MarkerId maxId = 0;

    for (const auto& marker : project.markers())
        maxId = std::max (maxId, marker.id);

    return maxId + 1;
}

std::optional<model::Marker> nearestMarker (const model::Project& project,
                                            std::int64_t sample)
{
    const model::Marker* best = nullptr;
    std::int64_t bestDistance = 0;

    for (const auto& marker : project.markers())
    {
        const std::int64_t distance = std::abs (marker.sample - sample);

        // Strictly closer wins; equal distance keeps the earlier marker because
        // the list is sorted by sample.
        if (best == nullptr || distance < bestDistance)
        {
            best = &marker;
            bestDistance = distance;
        }
    }

    if (best == nullptr)
        return std::nullopt;

    return *best;
}

std::optional<model::Clip> makeArrangementClip (const model::Project& project,
                                                model::TrackId trackId,
                                                std::int64_t start,
                                                std::int64_t length,
                                                model::ClipId id)
{
    if (id == 0)
        return std::nullopt;

    const auto* track = project.findTrack (trackId);

    if (track == nullptr || track->clipOrder.empty())
        return std::nullopt;

    const auto* source = project.findClip (track->clipOrder.front());

    if (source == nullptr)
        return std::nullopt;

    model::Clip clip;
    clip.id = id;
    clip.content = source->content;
    clip.placement = model::Placement { start, length };

    if (! model::isValid (clip.placement))
        return std::nullopt;

    return clip;
}

m3::ContentBank makeSessionBank (double sampleRate)
{
    return makeDemoProject (sampleRate).bank;
}

namespace
{
    /// Moves a warp's anchors with the content they point at. Rounding can put
    /// two anchors on one sample; the later ones are nudged forward so the
    /// result stays valid (ADR 0094).
    template <typename Scale>
    model::ClipWarp scaledMarkers (model::ClipWarp warp, Scale scale)
    {
        for (auto& marker : warp.markers)
            marker.content = std::max<std::int64_t> (1, scale (marker.content));

        for (std::size_t i = 1; i < warp.markers.size(); ++i)
            if (warp.markers[i].content <= warp.markers[i - 1].content)
                warp.markers[i].content = warp.markers[i - 1].content + 1;

        return warp;
    }

    std::shared_ptr<const dsp::SampleBuffer> silentBuffer (double sampleRate)
    {
        auto buffer = std::make_shared<dsp::SampleBuffer>();
        buffer->left.assign (1, 0.0f);
        buffer->right.assign (1, 0.0f);
        buffer->sampleRate = sampleRate;
        return buffer;
    }
} // namespace

InstrumentBank::InstrumentBank (double sampleRate)
{
    if (! (sampleRate > 0.0))
        sampleRate = 48000.0;

    // makeDefaultContent ids 1..4 are kick, snare, hat, bass.
    const auto base = m3::makeDefaultContent (sampleRate);

    for (int i = 0; i < numDemoTracks; ++i)
        if (const auto* content = base.find ((std::uint64_t) i + 1))
            byKey_[instrumentKeys[i]] = Instrument { content->sample, rootPitches[i] };

    silence_ = Instrument { silentBuffer (sampleRate), 60 };
    byKey_["phlysynth"] = silence_;
    byKey_["drumrack"] = silence_;   // ADR 0105: its sound comes from its own node
    byKey_["multisample"] = silence_;   // ADR 0107: same
}

const Instrument* InstrumentBank::find (const std::string& key) const noexcept
{
    const auto it = byKey_.find (key);
    return it == byKey_.end() ? nullptr : &it->second;
}

const std::vector<std::string>& InstrumentBank::keys()
{
    // What a user can pick. The demo kick / snare / hat / bass stay in the
    // bank for the golden render and old files, but are not offered. The
    // Sampler is not listed either: dropping a file onto a track makes one.
    static const std::vector<std::string> list { "phlysynth", "drumrack", "multisample" };
    return list;
}

void InstrumentBank::addSample (const std::string& key,
                                std::shared_ptr<const dsp::SampleBuffer> sample, int rootNote)
{
    if (sample == nullptr)
        sample = silence_.sample;

    byKey_[key] = Instrument { std::move (sample), rootNote };
}

bool isSampleInstrumentKey (const std::string& key) noexcept
{
    return key.rfind ("sample:", 0) == 0 && key.size() > 7;
}

std::string sampleInstrumentKey (const std::string& path)
{
    return "sample:" + path;
}

std::string sampleInstrumentPath (const std::string& key)
{
    return isSampleInstrumentKey (key) ? key.substr (7) : std::string();
}

bool isPluginInstrumentKey (const std::string& key) noexcept
{
    return key.rfind ("vst3:", 0) == 0 && key.size() > 5;
}

bool contentFromProject (const model::Project& project,
                         const InstrumentBank& instruments,
                         m3::ContentBank& out,
                         std::string& why)
{
    why.clear();
    m3::ContentBank bank;

    for (const auto& track : project.tracks())
    {
        const auto& instrumentKey = track.instrument;

        const Instrument* instrument = instrumentKey.empty()
                                           || isPluginInstrumentKey (instrumentKey)
            ? &instruments.silence()
            : instruments.find (instrumentKey);

        if (instrument == nullptr)
        {
            why = "track \"" + track.name + "\" has unknown instrument \""
                + track.instrument + "\"";
            return false;
        }

        for (const auto clipId : track.clipOrder)
        {
            const auto* clip = project.findClip (clipId);

            // Audio clips play from the audio pool (ADR 0031), not this bank.
            if (clip != nullptr && clip->content.kind == model::ContentKind::Audio)
                continue;

            if (clip == nullptr || clip->content.kind != model::ContentKind::Pattern)
            {
                why = "clip " + std::to_string (clipId) + " is not pattern content";
                return false;
            }

            const auto* pattern = project.findPattern (clip->content.id);

            if (pattern == nullptr)
            {
                why = "clip " + std::to_string (clipId) + " references missing pattern "
                    + std::to_string (clip->content.id);
                return false;
            }

            if (const auto* existing = bank.find (pattern->id))
            {
                if (existing->sample.get() != instrument->sample.get())
                {
                    why = "pattern " + std::to_string (pattern->id)
                        + " is used on tracks with different instruments";
                    return false;
                }

                continue;
            }

            m3::ClipContent content;
            content.lengthBeats = pattern->lengthBeats;
            content.sample = instrument->sample;
            content.rootNote = instrument->rootNote;
            content.notes.reserve (pattern->notes.size());

            for (const auto& note : pattern->notes)
                content.notes.push_back ({ note.beat, note.velocity, note.pitch });

            bank.set (pattern->id, std::move (content));
        }
    }

    out = std::move (bank);
    return true;
}

bool upgradeLegacyDemo (model::Project& project)
{
    model::UndoStack undo;
    bool changed = false;
    const auto& tracks = project.tracks();

    for (std::size_t i = 0; i < tracks.size() && i < (std::size_t) numDemoTracks; ++i)
    {
        if (! tracks[i].instrument.empty())
            continue;

        undo.execute (std::make_unique<model::SetTrackInstrument> (
                          tracks[i].id, instrumentKeys[i]), project);
        changed = true;
    }

    for (const auto& track : project.tracks())
    {
        for (const auto clipId : track.clipOrder)
        {
            const auto* clip = project.findClip (clipId);

            if (clip == nullptr || project.findPattern (clip->content.id) != nullptr)
                continue;

            const auto id = (int) clip->content.id - 100;
            const int demoTrack = id / 10;
            const int demoScene = id % 10;

            if (id < 0 || demoTrack >= numDemoTracks || demoScene >= numDemoPatterns)
                continue;

            undo.execute (std::make_unique<model::AddPattern> (
                              demoPattern (demoTrack, demoScene)), project);
            changed = true;
        }
    }

    return changed;
}

int retireRemovedInstruments (model::Project& project)
{
    model::UndoStack undo;
    int changed = 0;
    constexpr std::string_view grainPrefix = "grain:";

    // Ids first: the commands below change the track list they would walk.
    std::vector<std::pair<model::TrackId, std::string>> retired;

    for (const auto& track : project.tracks())
    {
        const auto& key = track.instrument;

        if (key == "pluck" || key == "wavefm" || key == "phlywave")
            retired.emplace_back (track.id, std::string());
        else if (key.size() > grainPrefix.size() && key.rfind (grainPrefix, 0) == 0)
            retired.emplace_back (track.id, sampleInstrumentKey (key.substr (grainPrefix.size())));
    }

    for (const auto& [id, key] : retired)
    {
        // The old settings mean nothing to whatever plays the track now.
        undo.execute (std::make_unique<model::SetTrackPluginState> (id, std::string()), project);
        undo.execute (std::make_unique<model::SetTrackInstrument> (id, key), project);
        ++changed;
    }

    return changed;
}

std::unique_ptr<model::Command> makeMoveClipToTrack (const model::Project& project,
                                                     model::ClipId clipId, int track,
                                                     model::Placement placement)
{
    const auto& tracks = project.tracks();
    const auto* clip = project.findClip (clipId);
    const auto sourceId = project.trackOf (clipId);

    if (clip == nullptr || ! sourceId.has_value()
        || track < 0 || track >= (int) tracks.size())
        return nullptr;

    const auto& target = tracks[(std::size_t) track];
    const auto* source = project.findTrack (*sourceId);

    model::Clip moved = *clip;
    moved.placement = placement;

    // Remove first so the clip id is free on the target track.
    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::RemoveClip> (clipId));

    const auto* pattern = clipPattern (project, *clip);

    if (pattern != nullptr && source != nullptr
        && source->instrument != target.instrument
        && project.patternUseCount (pattern->id) > 1)
    {
        model::Pattern copy = *pattern;
        copy.id = nextPatternId (project);
        moved.content.id = copy.id;
        steps.push_back (std::make_unique<model::AddPattern> (std::move (copy)));
    }

    steps.push_back (std::make_unique<model::AddClip> (target.id, moved));
    return std::make_unique<model::CommandGroup> ("MoveClipToTrack", std::move (steps));
}

std::vector<SpanCut> clipsCutByPlacement (const model::Project& project,
                                          model::ClipId placed, int track,
                                          model::Placement placement)
{
    const auto& tracks = project.tracks();
    std::vector<SpanCut> cuts;

    if (track < 0 || track >= (int) tracks.size() || placement.length <= 0)
        return cuts;

    const auto* onTarget = project.clipsOn (tracks[(std::size_t) track].id);

    if (onTarget == nullptr)
        return cuts;

    const auto begin = placement.start;
    const auto end = placement.start + placement.length;

    for (const auto neighbourId : *onTarget)
    {
        if (neighbourId == placed)
            continue;

        const auto* neighbour = project.findClip (neighbourId);

        if (neighbour == nullptr)
            continue;

        const auto nStart = neighbour->placement.start;
        const auto nEnd = nStart + neighbour->placement.length;

        if (nStart >= end || nEnd <= begin)
            continue;   // touching is not overlapping

        const bool keepHead = nStart < begin;
        const bool keepTail = nEnd > end;

        cuts.push_back ({ neighbourId, std::max (nStart, begin), std::min (nEnd, end),
                          ! keepHead && ! keepTail });
    }

    return cuts;
}

model::Placement takeCompSpan (model::Placement punchRegion, model::Placement captured) noexcept
{
    return punchRegion.length > 0 ? punchRegion : captured;
}

CountInPlan planCountIn (std::int64_t recordSample, std::int64_t countInSamples) noexcept
{
    CountInPlan plan;
    plan.seekSample = std::max<std::int64_t> (0, recordSample);
    plan.gateSample = recordSample;

    if (countInSamples <= 0)
        return plan;

    // Only the room before the record point can hold a count-in. What does not
    // fit is taken out of the record point instead of out of the count-in, so
    // the player always hears the full number of bars.
    const auto room = std::max<std::int64_t> (0, recordSample);
    const auto used = std::min (countInSamples, room);

    plan.seekSample = recordSample - used;
    plan.gateSample = plan.seekSample + countInSamples;
    plan.shortened = used < countInSamples;

    return plan;
}

const model::Clip* clipForRecordedTake (const model::Project& project,
                                        model::TrackId trackId, model::Placement span)
{
    const auto* track = project.findTrack (trackId);

    if (track == nullptr || span.length <= 0)
        return nullptr;

    // Exact match only: a take replaces the whole performance of a clip, so a
    // partial overlap has to keep behaving like a drop (ADR 0051).
    for (const auto clipId : track->clipOrder)
    {
        const auto* clip = project.findClip (clipId);

        if (clip == nullptr || clip->content.kind != model::ContentKind::Audio)
            continue;

        if (clip->placement.start == span.start && clip->placement.length == span.length)
            return clip;
    }

    return nullptr;
}

std::vector<std::unique_ptr<model::Command>> spanClearingSteps (const model::Project& project,
                                                                model::ClipId placed, int track,
                                                                model::Placement placement)
{
    model::ClipId nextId = nextClipId (project);
    return spanClearingSteps (project, placed, track, placement, nextId);
}

std::vector<std::unique_ptr<model::Command>> spanClearingSteps (const model::Project& project,
                                                                model::ClipId placed, int track,
                                                                model::Placement placement,
                                                                model::ClipId& nextId)
{
    const auto& tracks = project.tracks();
    std::vector<std::unique_ptr<model::Command>> steps;

    if (track < 0 || track >= (int) tracks.size() || placement.length <= 0)
        return steps;

    const auto& target = tracks[(std::size_t) track];
    const auto begin = placement.start;
    const auto end = placement.start + placement.length;

    // Which neighbours give way, and how much, is clipsCutByPlacement's job,
    // so the drag preview paints exactly this commit. `placed` 0 (an import)
    // exempts nothing.
    for (const auto& cut : clipsCutByPlacement (project, placed, track, placement))
    {
        const auto neighbourId = cut.clip;
        const auto* neighbour = project.findClip (neighbourId);

        if (neighbour == nullptr)
            continue;

        const auto nStart = neighbour->placement.start;
        const auto nEnd = nStart + neighbour->placement.length;

        if (cut.removed)
        {
            steps.push_back (std::make_unique<model::RemoveClip> (neighbourId));
            continue;
        }

        const bool keepHead = nStart < begin;
        const bool keepTail = nEnd > end;

        if (keepHead)
        {
            auto head = neighbour->placement;
            head.length = begin - nStart;

            steps.push_back (std::make_unique<model::SetPlacement> (neighbourId, head));

            // A fade that no longer fits would not survive validation on the
            // next load; a cut edge fades out at the boundary instead.
            auto mix = neighbour->mix;
            mix.fadeIn = std::min (mix.fadeIn, head.length);
            mix.fadeOut = 0;

            if (mix != neighbour->mix)
                steps.push_back (std::make_unique<model::SetClipMix> (neighbourId, mix));
        }

        if (! keepTail)
            continue;

        auto tail = neighbour->placement;
        tail.start = end;
        tail.length = nEnd - end;
        tail.offset = neighbour->placement.offset + (end - nStart);

        if (! keepHead)
        {
            // Only its head is covered: the clip survives, shorter and later,
            // and the audio content stays where it was.
            steps.push_back (std::make_unique<model::SetPlacement> (neighbourId, tail));

            auto mix = neighbour->mix;
            mix.fadeIn = 0;
            mix.fadeOut = std::min (mix.fadeOut, tail.length);

            if (mix != neighbour->mix)
                steps.push_back (std::make_unique<model::SetClipMix> (neighbourId, mix));

            continue;
        }

        // Straddled: the tail becomes a clip of its own, like a split.
        model::Clip rest = *neighbour;
        rest.id = nextId++;
        rest.placement = tail;
        rest.mix.fadeIn = 0;
        rest.mix.fadeOut = std::min (rest.mix.fadeOut, tail.length);

        steps.push_back (std::make_unique<model::AddClip> (target.id, std::move (rest)));
    }

    return steps;
}

std::unique_ptr<model::Command> makePlacementReplacing (const model::Project& project,
                                                        model::ClipId clipId, int track,
                                                        model::Placement placement)
{
    const auto* clip = project.findClip (clipId);
    const auto source = project.trackOf (clipId);
    const auto& tracks = project.tracks();

    if (clip == nullptr || ! source.has_value()
        || track < 0 || track >= (int) tracks.size()
        || ! model::isValid (placement))
    {
        return nullptr;
    }

    const auto& target = tracks[(std::size_t) track];

    // 1. Clear the span. The clip being placed keeps its own old span (it is
    //    the one moving), everything else on the target track gives way.
    auto steps = spanClearingSteps (project, clipId, track, placement);

    // 2. Place the clip itself, last: by now the span is free.
    if (target.id == *source)
    {
        steps.push_back (std::make_unique<model::SetPlacement> (clipId, placement));
    }
    else
    {
        // Crossing lanes keeps the track's sound, the pattern copy rule and
        // the session-slot rule that makeMoveClipToTrack already applies.
        auto move = makeMoveClipToTrack (project, clipId, track, placement);

        if (move == nullptr)
            return nullptr;

        steps.push_back (std::move (move));
    }

    return std::make_unique<model::CommandGroup> ("PlaceClip", std::move (steps));
}

std::string uniqueTrackName (const model::Project& project, const std::string& base,
                             model::TrackId except)
{
    const auto& tracks = project.tracks();
    const auto clipped = base.substr (0, model::maxTrackNameBytes - 4);
    std::string name = clipped.empty() ? std::string ("Track") : clipped;
    const std::string stem = name;

    for (int n = 2; std::any_of (tracks.begin(), tracks.end(),
                                 [&] (const model::Track& t)
                                 { return t.id != except && t.name == name; });
         ++n)
        name = stem + " " + std::to_string (n);

    return name;
}

bool isAutomaticTrackName (const std::string& name, const std::string& label)
{
    const auto lower = [] (std::string s)
    {
        for (auto& c : s)
            c = (char) std::tolower ((unsigned char) c);
        return s;
    };

    const auto matches = [&] (const std::string& stem)
    {
        if (stem.empty())
            return false;

        const auto n = lower (name), s = lower (stem);

        if (n == s)
            return true;

        // "stem N"
        if (n.size() <= s.size() + 1 || n.compare (0, s.size(), s) != 0 || n[s.size()] != ' ')
            return false;

        return std::all_of (n.begin() + (std::ptrdiff_t) s.size() + 1, n.end(),
                            [] (char c) { return std::isdigit ((unsigned char) c) != 0; });
    };

    // "Audio" / "MIDI" are the names CTRL+T / CTRL+SHIFT+T give (ADR 0067).
    return matches ("Track") || matches ("Audio") || matches ("MIDI") || matches (label);
}

std::unique_ptr<model::Command> makeAddTrack (const model::Project& project,
                                              const std::string& instrumentKey,
                                              const std::string& label,
                                              bool audioTrack)
{
    const auto& tracks = project.tracks();

    model::TrackId nextId = 1;

    for (const auto& track : tracks)
        nextId = std::max (nextId, track.id + 1);

    std::string base = ! label.empty() ? label
                     : instrumentKey.empty() ? std::string ("Track") : instrumentKey;
    base[0] = (char) std::toupper ((unsigned char) base[0]);

    const std::string name = uniqueTrackName (project, base);

    model::Track track;
    track.id = nextId;
    track.name = name;
    track.instrument = instrumentKey;
    track.audioTrack = audioTrack;
    return std::make_unique<model::AddTrack> (std::move (track));
}

std::unique_ptr<model::Command> makeAddBus (const model::Project& project,
                                            model::TrackKind kind)
{
    if (kind == model::TrackKind::normal)
        return nullptr;

    const auto& tracks = project.tracks();

    model::TrackId nextId = 1;

    for (const auto& track : tracks)
        nextId = std::max (nextId, track.id + 1);

    model::Track track;
    track.id = nextId;
    track.kind = kind;
    track.name = uniqueTrackName (project, kind == model::TrackKind::group ? "Group"
                                                                          : "Return");
    return std::make_unique<model::AddTrack> (std::move (track));
}

std::unique_ptr<model::Command> makeRemoveTrack (const model::Project& project, int track)
{
    const auto& tracks = project.tracks();

    if (track < 0 || track >= (int) tracks.size())
        return nullptr;

    // Never leave the project without a normal track: the timeline needs at
    // least one lane.
    if (tracks[(std::size_t) track].kind == model::TrackKind::normal
        && project.normalTrackCount() <= 1)
        return nullptr;

    const auto& doomed = tracks[(std::size_t) track];

    // Patterns whose every user is on this track become orphans; remove them
    // too (after the track, so they are no longer in use).
    std::map<model::PatternId, std::size_t> usesHere;

    for (const auto clipId : doomed.clipOrder)
        if (const auto* clip = project.findClip (clipId))
            ++usesHere[clip->content.id];

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::RemoveTrack> (doomed.id));

    for (const auto& [patternId, count] : usesHere)
        if (project.findPattern (patternId) != nullptr
            && project.patternUseCount (patternId) == count)
            steps.push_back (std::make_unique<model::RemovePattern> (patternId));

    return std::make_unique<model::CommandGroup> ("DeleteTrack", std::move (steps));
}

std::unique_ptr<model::Command> makeRemoveTracks (const model::Project& project,
                                                  std::vector<int> selected)
{
    const auto& tracks = project.tracks();
    std::set<model::TrackId> doomed;

    for (const int index : selected)
        if (index >= 0 && index < (int) tracks.size())
            doomed.insert (tracks[(std::size_t) index].id);

    if (doomed.empty())
        return nullptr;

    // Like Live: deleting a group takes its whole subtree with it. Expanding
    // here also makes the child-before-parent order below total.
    bool grew = true;

    while (grew)
    {
        grew = false;

        for (const auto& track : tracks)
            if (track.output != 0 && doomed.contains (track.output)
                && ! doomed.contains (track.id))
            {
                doomed.insert (track.id);
                grew = true;
            }
    }

    std::size_t normalsLeft = project.normalTrackCount();

    for (const auto& track : tracks)
        if (doomed.contains (track.id) && track.kind == model::TrackKind::normal)
            --normalsLeft;

    if (normalsLeft < 1)
    {
        // Never leave the project without a lane for the timeline.
        return nullptr;
    }

    std::vector<int> order;
    order.reserve (doomed.size());

    for (int i = 0; i < (int) tracks.size(); ++i)
        if (doomed.contains (tracks[(std::size_t) i].id))
            order.push_back (i);

    // Children before their group, so RemoveTrack never sees a group with
    // live children. Tracks of equal depth are independent.
    const auto depthOf = [&] (const model::Track& track)
    {
        int depth = 0;
        auto parent = track.output;

        while (parent != 0 && depth <= (int) tracks.size())
        {
            const auto it = std::find_if (tracks.begin(), tracks.end(),
                                          [parent] (const model::Track& candidate)
                                          { return candidate.id == parent; });

            if (it == tracks.end())
                break;

            parent = it->output;
            ++depth;
        }

        return depth;
    };

    std::stable_sort (order.begin(), order.end(),
                      [&] (int a, int b)
                      { return depthOf (tracks[(std::size_t) a])
                                 > depthOf (tracks[(std::size_t) b]); });

    // A pattern whose every user is on a doomed track becomes an orphan once
    // those tracks are gone; a pattern shared with a surviving track stays.
    std::map<model::PatternId, std::size_t> usesOnDoomed;

    for (const int index : order)
        for (const auto clipId : tracks[(std::size_t) index].clipOrder)
            if (const auto* clip = project.findClip (clipId);
                clip != nullptr && clip->content.kind == model::ContentKind::Pattern)
                ++usesOnDoomed[clip->content.id];

    std::vector<std::unique_ptr<model::Command>> steps;

    for (const int index : order)
        steps.push_back (std::make_unique<model::RemoveTrack> (tracks[(std::size_t) index].id));

    for (const auto& [patternId, count] : usesOnDoomed)
        if (project.findPattern (patternId) != nullptr
            && project.patternUseCount (patternId) == count)
            steps.push_back (std::make_unique<model::RemovePattern> (patternId));

    return std::make_unique<model::CommandGroup> ("DeleteTracks", std::move (steps));
}

std::unique_ptr<model::Command> makeSetTrackInstrument (const model::Project& project,
                                                        int track,
                                                        const std::string& instrumentKey,
                                                        const std::string& newLabel,
                                                        const std::string& oldLabel)
{
    const auto& tracks = project.tracks();

    if (track < 0 || track >= (int) tracks.size()
        || tracks[(std::size_t) track].instrument == instrumentKey)
        return nullptr;

    const auto& target = tracks[(std::size_t) track];

    std::map<model::PatternId, std::size_t> usesHere;

    for (const auto clipId : target.clipOrder)
        if (const auto* clip = project.findClip (clipId))
            ++usesHere[clip->content.id];

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::SetTrackInstrument> (target.id, instrumentKey));

    // A track still named after its instrument follows the new one (Ableton
    // habit); a name the user typed stays.
    if (! newLabel.empty() && isAutomaticTrackName (target.name, oldLabel))
    {
        auto base = newLabel;
        base[0] = (char) std::toupper ((unsigned char) base[0]);
        const auto renamed = uniqueTrackName (project, base, target.id);

        if (renamed != target.name)
            steps.push_back (std::make_unique<model::SetTrackName> (target.id, renamed));
    }

    auto nextId = nextPatternId (project);

    for (const auto& [patternId, count] : usesHere)
    {
        const auto* pattern = project.findPattern (patternId);

        if (pattern == nullptr || project.patternUseCount (patternId) == count)
            continue;   // used only here: changing the sound is fine

        model::Pattern copy = *pattern;
        copy.id = nextId++;
        steps.push_back (std::make_unique<model::AddPattern> (copy));

        for (const auto clipId : target.clipOrder)
        {
            const auto* clip = project.findClip (clipId);

            if (clip == nullptr || clip->content.id != patternId)
                continue;

            model::Clip relinked = *clip;
            relinked.content.id = copy.id;
            steps.push_back (std::make_unique<model::RemoveClip> (clipId));
            steps.push_back (std::make_unique<model::AddClip> (target.id, relinked));
        }
    }

    return std::make_unique<model::CommandGroup> ("SetInstrument", std::move (steps));
}

std::unique_ptr<model::Command> makeClipCopy (const model::Clip& source,
                                             const model::Pattern* pattern,
                                             model::TrackId track, std::int64_t start,
                                             model::ClipId newClip, model::PatternId newPattern)
{
    if (start < 0)
        return nullptr;

    model::Clip clip = source;
    clip.id = newClip;
    clip.placement.start = start;

    std::vector<std::unique_ptr<model::Command>> steps;

    if (source.content.kind == model::ContentKind::Pattern)
    {
        // Copies are independent (ADR 0039): editing one never edits the other.
        if (pattern == nullptr)
            return nullptr;

        auto copy = *pattern;
        copy.id = newPattern;
        clip.content.id = newPattern;
        steps.push_back (std::make_unique<model::AddPattern> (std::move (copy)));
    }

    steps.push_back (std::make_unique<model::AddClip> (track, std::move (clip)));
    return std::make_unique<model::CommandGroup> ("CopyClip", std::move (steps));
}

RecordedClip makeRecordedClip (const model::Project& project, int track, std::int64_t startSample,
                               double samplesPerBeat, const MidiTake& take)
{
    const auto& tracks = project.tracks();

    if (take.empty() || track < 0 || track >= (int) tracks.size() || startSample < 0
        || ! (samplesPerBeat > 0.0) || tracks[(std::size_t) track].audioTrack
        || tracks[(std::size_t) track].kind != model::TrackKind::normal)
        return {};

    const auto meter = project.timeSignature();
    const double beatsPerBar = (double) meter.numerator * 4.0 / (double) meter.denominator;
    const double bars = std::max (1.0, std::ceil (take.lastEndBeat() / beatsPerBar - 1.0e-9));

    model::Pattern pattern;
    pattern.id = nextPatternId (project);
    pattern.lengthBeats = std::min (bars * beatsPerBar, model::maxPatternBeats);
    take.appendTo (pattern);

    // Split neighbours take their ids from the same counter (spanClearingSteps).
    auto nextId = nextClipId (project);

    model::Clip clip;
    clip.id = nextId++;
    clip.content = { model::ContentKind::Pattern, pattern.id };
    clip.placement = { startSample,
                       (std::int64_t) std::llround (pattern.lengthBeats * samplesPerBeat), 0 };

    RecordedClip out;
    out.clip = clip.id;

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::AddPattern> (std::move (pattern)));

    for (auto& step : spanClearingSteps (project, 0, track, clip.placement, nextId))
        steps.push_back (std::move (step));

    steps.push_back (std::make_unique<model::AddClip> (tracks[(std::size_t) track].id, std::move (clip)));
    out.command = std::make_unique<model::CommandGroup> ("RecordMidi", std::move (steps));
    return out;
}

std::unique_ptr<model::Command> makeClipSplit (const model::Project& project, model::ClipId clipId,
                                              std::int64_t at, model::ClipId newId)
{
    const auto* clip = project.findClip (clipId);
    const auto track = project.trackOf (clipId);

    if (clip == nullptr || ! track.has_value() || project.findClip (newId) != nullptr)
        return nullptr;

    const auto& p = clip->placement;

    if (at <= p.start || at >= p.start + p.length)
        return nullptr;

    // Left keeps the id, the fade-in and the session slot; right continues
    // the content where left stops (offset), so playback does not change.
    auto left = p;
    left.length = at - p.start;

    model::Clip right = *clip;
    right.id = newId;
    right.placement.start = at;
    right.placement.length = p.start + p.length - at;
    right.placement.offset = p.offset + left.length;
    right.mix.fadeIn = 0;
    right.mix.fadeOut = std::min (clip->mix.fadeOut, right.placement.length);

    auto leftMix = clip->mix;
    leftMix.fadeIn = std::min (leftMix.fadeIn, left.length);
    leftMix.fadeOut = 0;

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::SetPlacement> (clipId, left));

    if (leftMix != clip->mix)
        steps.push_back (std::make_unique<model::SetClipMix> (clipId, leftMix));

    steps.push_back (std::make_unique<model::AddClip> (*track, std::move (right)));
    return std::make_unique<model::CommandGroup> ("SplitClip", std::move (steps));
}

std::unique_ptr<model::Command> makeClipSlice (const model::Project& project, model::ClipId clipId,
                                               const std::vector<std::int64_t>& points,
                                               model::ClipId firstNewId)
{
    if (points.empty() || firstNewId == 0)
        return nullptr;

    // Each split must see what the previous one left behind, but the commands
    // are applied for real only when the group runs. A copy gives every
    // makeClipSplit the right starting state; SetPlacement captures its undo
    // value in apply(), so applying it to the copy first does not lose the
    // project's own old placement.
    //
    // Right to left: the left piece keeps the original id, so every earlier
    // point is still inside it. Splitting left to right would move the rest
    // of the clip into a new id after the first cut.
    auto working = project;
    std::vector<std::unique_ptr<model::Command>> steps;

    for (std::size_t i = points.size(); i-- > 0;)
    {
        const auto newId = firstNewId + (model::ClipId) (points.size() - 1 - i);
        auto command = makeClipSplit (working, clipId, points[i], newId);

        if (command == nullptr)
            return nullptr;

        command->apply (working);

        if (! command->succeeded())
            return nullptr;

        steps.push_back (std::move (command));
    }

    return std::make_unique<model::CommandGroup> ("SliceClip", std::move (steps));
}

std::unique_ptr<model::Command> makeClipJoin (const model::Project& project, model::ClipId clipId)
{
    const auto* clip = project.findClip (clipId);
    const auto track = project.trackOf (clipId);

    if (clip == nullptr || ! track.has_value())
        return nullptr;

    const auto* owner = project.findTrack (*track);

    if (owner == nullptr)
        return nullptr;

    // The clip that starts exactly where this one ends.
    const auto end = clip->placement.start + clip->placement.length;
    const model::Clip* next = nullptr;

    for (const auto id : owner->clipOrder)
        if (const auto* other = project.findClip (id); other != nullptr && other->placement.start == end)
            next = other;

    // Only an undo of a split: same content, continuous, same loop and gain.
    if (next == nullptr || next->content != clip->content || next->loop != clip->loop
        || next->mix.gainDb != clip->mix.gainDb
        || next->placement.offset != clip->placement.offset + clip->placement.length)
        return nullptr;

    auto joined = clip->placement;
    joined.length += next->placement.length;

    auto mix = clip->mix;
    mix.fadeOut = next->mix.fadeOut;

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::RemoveClip> (next->id));
    steps.push_back (std::make_unique<model::SetPlacement> (clipId, joined));

    if (mix != clip->mix)
        steps.push_back (std::make_unique<model::SetClipMix> (clipId, mix));

    return std::make_unique<model::CommandGroup> ("JoinClips", std::move (steps));
}

std::unique_ptr<model::Command> makeSampleRateChange (const model::Project& project, double hz)
{
    const double old = project.sampleRate();

    if (! std::isfinite (hz) || hz < model::minProjectSampleRate
        || hz > model::maxProjectSampleRate || std::abs (hz - old) < 1.0e-6)
        return nullptr;

    const double factor = hz / old;   // the same second is factor x more samples
    const auto scale = [factor] (std::int64_t s)
    {
        return (std::int64_t) std::llround ((double) s * factor);
    };

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::SetSampleRate> (hz));

    for (const auto& track : project.tracks())
    {
        // Unlike a tempo change every clip keeps its duration in seconds, so
        // audio clips scale length and offset too. Rounding can make a clip
        // touch-overlap the next one by a sample: clamp to the next start.
        std::vector<std::pair<const model::Clip*, model::Placement>> moved;

        for (const auto clipId : track.clipOrder)
            if (const auto* clip = project.findClip (clipId))
            {
                auto p = clip->placement;
                p.start = scale (p.start);
                p.length = std::max<std::int64_t> (1, scale (p.length));
                p.offset = scale (p.offset);
                moved.emplace_back (clip, p);
            }

        for (std::size_t i = 0; i + 1 < moved.size(); ++i)
        {
            auto& p = moved[i].second;
            const auto next = moved[i + 1].second.start;
            p.length = std::max<std::int64_t> (1, std::min (p.length, next - p.start));
        }

        // Shrinking moves clips left: go left to right. Growing: right to left.
        if (factor > 1.0)
            std::reverse (moved.begin(), moved.end());

        for (const auto& [clip, placement] : moved)
        {
            if (placement != clip->placement)
                steps.push_back (std::make_unique<model::SetPlacement> (clip->id, placement));

            if (clip->loop.enabled)
            {
                auto loop = clip->loop;
                loop.start = scale (loop.start);
                loop.end = std::max (loop.start + 1, scale (loop.end));

                if (loop != clip->loop)
                    steps.push_back (std::make_unique<model::SetLoop> (clip->id, loop));
            }

            auto mix = clip->mix;
            mix.fadeIn = scale (mix.fadeIn);
            mix.fadeOut = scale (mix.fadeOut);

            if (mix != clip->mix)
                steps.push_back (std::make_unique<model::SetClipMix> (clip->id, mix));
        }

        for (const auto& lane : track.automationLanes)
        {
            auto scaled = lane;
            std::int64_t previous = -1;

            for (auto& point : scaled.points)
            {
                point.sample = std::max (scale (point.sample), previous + 1);
                previous = point.sample;
            }

            if (scaled != lane)
                steps.push_back (std::make_unique<model::SetAutomationLane> (track.id, scaled));
        }

        // A freeze file (ADR 0125) is resampled by the pool like any audio
        // clip; only where it starts is a timeline position.
        if (track.freeze.has_value() && track.freeze->start != 0)
        {
            auto freeze = *track.freeze;
            freeze.start = scale (freeze.start);
            steps.push_back (std::make_unique<model::SetTrackFreeze> (track.id, freeze));
        }
    }

    // The master's lanes (ADR 0124) are timeline positions too.
    for (const auto& lane : project.masterTrack().automationLanes)
    {
        auto scaled = lane;
        std::int64_t previous = -1;

        for (auto& point : scaled.points)
        {
            point.sample = std::max (scale (point.sample), previous + 1);
            previous = point.sample;
        }

        if (scaled != lane)
            steps.push_back (std::make_unique<model::SetAutomationLane> (model::masterTrackId, scaled));
    }

    for (const auto& marker : project.markers())
    {
        auto scaled = marker;
        scaled.sample = scale (marker.sample);

        if (scaled.sample != marker.sample)
        {
            steps.push_back (std::make_unique<model::RemoveMarker> (marker.id));
            steps.push_back (std::make_unique<model::AddMarker> (scaled));
        }
    }

    // The transport loop is a timeline position too.
    if (const auto loop = project.loopRegion(); loop.end > 0)
    {
        auto scaled = loop;
        scaled.start = scale (loop.start);
        scaled.end = std::max (scaled.start + 1, scale (loop.end));

        if (scaled != loop)
            steps.push_back (std::make_unique<model::SetLoopRegion> (scaled));
    }

    return std::make_unique<model::CommandGroup> ("SetSampleRate", std::move (steps));
}

std::unique_ptr<model::Command> makeTempoChange (const model::Project& project, double bpm)
{
    const double old = project.tempo();

    if (! std::isfinite (bpm) || ! (bpm > 0.0) || std::abs (bpm - old) < 1.0e-6)
        return nullptr;

    const double factor = old / bpm;   // sample positions scale with 1 / tempo
    const auto scale = [factor] (std::int64_t s)
    {
        return (std::int64_t) std::llround ((double) s * factor);
    };

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::make_unique<model::SetTempo> (bpm));

    for (const auto& track : project.tracks())
    {
        // Final placements first, so audio clips can be fitted to the next clip.
        std::vector<std::pair<const model::Clip*, model::Placement>> moved;

        for (const auto clipId : track.clipOrder)
            if (const auto* clip = project.findClip (clipId))
            {
                auto p = clip->placement;
                const bool audio = clip->content.kind == model::ContentKind::Audio;

                // Warped audio follows the tempo: its rendered content is
                // `originalBpm / tempo` long, so a tempo change rescales it
                // exactly like beat-based pattern content (ADR 0046). Plain
                // audio keeps its length in seconds; only its start moves.
                const bool followsTempo = ! audio || clip->warp.enabled;
                p.start = scale (p.start);

                if (followsTempo)
                {
                    p.length = std::max<std::int64_t> (1, scale (p.length));
                    p.offset = scale (p.offset);
                }

                moved.emplace_back (clip, p);
            }

        for (std::size_t i = 0; i + 1 < moved.size(); ++i)
        {
            auto& p = moved[i].second;
            const auto next = moved[i + 1].second.start;
            p.length = std::max<std::int64_t> (1, std::min (p.length, next - p.start));
        }

        // Shrinking moves clips left: go left to right. Growing: right to left.
        // Either way no intermediate state overlaps.
        if (factor > 1.0)
            std::reverse (moved.begin(), moved.end());

        for (const auto& [clip, placement] : moved)
        {
            if (placement != clip->placement)
                steps.push_back (std::make_unique<model::SetPlacement> (clip->id, placement));

            const bool followsTempo = clip->content.kind != model::ContentKind::Audio
                                   || clip->warp.enabled;

            if (followsTempo && clip->loop.enabled)
            {
                auto loop = clip->loop;
                loop.start = scale (loop.start);
                loop.end = std::max (loop.start + 1, scale (loop.end));

                if (loop != clip->loop)
                    steps.push_back (std::make_unique<model::SetLoop> (clip->id, loop));
            }

            // Fades live in content space for a warped clip: keep them on the
            // same musical place when the content scales.
            if (clip->content.kind == model::ContentKind::Audio && clip->warp.enabled)
            {
                auto mix = clip->mix;
                mix.fadeIn = scale (mix.fadeIn);
                mix.fadeOut = scale (mix.fadeOut);

                if (mix != clip->mix)
                    steps.push_back (std::make_unique<model::SetClipMix> (clip->id, mix));

                // Warp anchors are content positions as well (ADR 0094).
                if (! clip->warp.markers.empty())
                {
                    const auto warp = scaledMarkers (clip->warp, scale);

                    if (warp != clip->warp)
                        steps.push_back (std::make_unique<model::SetClipWarp> (clip->id, warp));
                }
            }
        }

        for (const auto& lane : track.automationLanes)
        {
            auto scaled = lane;
            std::int64_t previous = -1;

            for (auto& point : scaled.points)
            {
                point.sample = std::max (scale (point.sample), previous + 1);
                previous = point.sample;
            }

            if (scaled != lane)
                steps.push_back (std::make_unique<model::SetAutomationLane> (track.id, scaled));
        }
    }

    // The master's lanes (ADR 0124) are timeline positions too.
    for (const auto& lane : project.masterTrack().automationLanes)
    {
        auto scaled = lane;
        std::int64_t previous = -1;

        for (auto& point : scaled.points)
        {
            point.sample = std::max (scale (point.sample), previous + 1);
            previous = point.sample;
        }

        if (scaled != lane)
            steps.push_back (std::make_unique<model::SetAutomationLane> (model::masterTrackId, scaled));
    }

    for (const auto& marker : project.markers())
    {
        auto scaled = marker;
        scaled.sample = scale (marker.sample);

        if (scaled.sample != marker.sample)
        {
            steps.push_back (std::make_unique<model::RemoveMarker> (marker.id));
            steps.push_back (std::make_unique<model::AddMarker> (scaled));
        }
    }

    // The transport loop is a timeline position too.
    if (const auto loop = project.loopRegion(); loop.end > 0)
    {
        auto scaled = loop;
        scaled.start = scale (loop.start);
        scaled.end = std::max (scaled.start + 1, scale (loop.end));

        if (scaled != loop)
            steps.push_back (std::make_unique<model::SetLoopRegion> (scaled));
    }

    return std::make_unique<model::CommandGroup> ("SetTempo", std::move (steps));
}

std::unique_ptr<model::Command> makeWarpChange (const model::Project& project,
                                                model::ClipId clipId,
                                                model::ClipWarp warp)
{
    const auto* clip = project.findClip (clipId);

    if (clip == nullptr || clip->content.kind != model::ContentKind::Audio
        || ! model::isValid (warp) || warp == clip->warp)
        return nullptr;

    const double tempo = project.tempo();
    const auto ratioFor = [tempo] (const model::ClipWarp& w)
    {
        // Manual stretch is part of the rendered length (ADR 0094).
        return w.enabled ? w.originalBpm / tempo * w.stretch : 1.0;
    };

    const double oldRatio = ratioFor (clip->warp);
    const double newRatio = ratioFor (warp);

    std::vector<std::unique_ptr<model::Command>> steps;

    // Turning warp on at the project tempo (or changing only the flag) leaves
    // the rendered length alone.
    if (std::abs (newRatio - oldRatio) <= 1.0e-9)
    {
        steps.push_back (std::make_unique<model::SetClipWarp> (clipId, warp));
        return std::make_unique<model::CommandGroup> ("SetClipWarp", std::move (steps));
    }

    // Content positions are in the rendered buffer's samples, so they scale
    // with the ratio: the clip keeps playing the same slice of the loop.
    const double factor = newRatio / oldRatio;
    const auto scale = [factor] (std::int64_t s)
    {
        return (std::int64_t) std::llround ((double) s * factor);
    };

    // Anchors are content positions too, so they move with the stretch rather
    // than pinning to whatever content sample happens to be under them.
    const auto anchoredWarp = scaledMarkers (warp, scale);
    steps.push_back (std::make_unique<model::SetClipWarp> (clipId, anchoredWarp));

    auto placement = clip->placement;
    placement.length = std::max<std::int64_t> (1, scale (placement.length));
    placement.offset = std::max<std::int64_t> (0, scale (placement.offset));

    // Growing can run into the next clip. Trim the tail, as a tempo change
    // does, rather than fail the whole edit.
    if (const auto trackId = project.trackOf (clipId))
        if (const auto* track = project.findTrack (*trackId))
        {
            auto nextStart = std::numeric_limits<std::int64_t>::max();

            for (const auto id : track->clipOrder)
                if (const auto* other = project.findClip (id);
                    other != nullptr && other->placement.start > clip->placement.start)
                    nextStart = std::min (nextStart, other->placement.start);

            if (nextStart != std::numeric_limits<std::int64_t>::max())
                placement.length = std::max<std::int64_t> (
                    1, std::min (placement.length, nextStart - placement.start));
        }

    if (placement != clip->placement)
        steps.push_back (std::make_unique<model::SetPlacement> (clipId, placement));

    if (clip->loop.enabled)
    {
        auto loop = clip->loop;
        loop.start = std::max<std::int64_t> (0, scale (loop.start));
        loop.end = std::max (loop.start + 1, scale (loop.end));

        if (loop != clip->loop)
            steps.push_back (std::make_unique<model::SetLoop> (clipId, loop));
    }

    auto mix = clip->mix;
    mix.fadeIn = std::max<std::int64_t> (0, scale (mix.fadeIn));
    mix.fadeOut = std::max<std::int64_t> (0, scale (mix.fadeOut));

    if (mix != clip->mix)
        steps.push_back (std::make_unique<model::SetClipMix> (clipId, mix));

    return std::make_unique<model::CommandGroup> ("SetClipWarp", std::move (steps));
}

model::PatternId nextPatternId (const model::Project& project) noexcept
{
    const auto& patterns = project.patterns();
    return patterns.empty() ? 1 : patterns.back().id + 1;
}

const model::Pattern* clipPattern (const model::Project& project,
                                   const model::Clip& clip) noexcept
{
    if (clip.content.kind != model::ContentKind::Pattern)
        return nullptr;

    return project.findPattern (clip.content.id);
}

SessionProject makeDemoProject (double sampleRate, double bpm)
{
    if (! (sampleRate > 0.0))
        sampleRate = 48000.0;

    if (! (bpm > 0.0))
        bpm = 124.0;

    SessionProject result;

    model::UndoStack undo;

    undo.execute (std::make_unique<model::SetTempo> (bpm), result.project);
    undo.execute (std::make_unique<model::SetSampleRate> (sampleRate), result.project);
    undo.execute (std::make_unique<model::SetTimeSignature> (
                      model::TimeSignature { 4, 4 }), result.project);

    const auto samplesPerBeat = sampleRate * 60.0 / bpm;
    const auto clipLength = (std::int64_t) std::llround (samplesPerBeat * 4.0);

    for (int track = 0; track < numDemoTracks; ++track)
    {
        model::Track modelTrack;
        modelTrack.id = (model::TrackId) (track + 1);
        modelTrack.name = trackNames[track];
        modelTrack.instrument = instrumentKeys[track];

        undo.execute (std::make_unique<model::AddTrack> (std::move (modelTrack)),
                      result.project);

        for (int scene = 0; scene < numDemoPatterns; ++scene)
        {
            undo.execute (std::make_unique<model::AddPattern> (demoPattern (track, scene)),
                          result.project);

            model::Clip clip;
            clip.id = (model::ClipId) (track * numDemoPatterns + scene + 1);
            clip.content.kind = model::ContentKind::Pattern;
            clip.content.id = (std::uint64_t) contentIdFor (track, scene);
            clip.placement.start = (std::int64_t) scene * clipLength;
            clip.placement.length = clipLength;

            undo.execute (std::make_unique<model::AddClip> (
                              (model::TrackId) (track + 1), clip),
                          result.project);
        }
    }

    std::string why;
    [[maybe_unused]] const bool ok = contentFromProject (
        result.project, InstrumentBank (sampleRate), result.bank, why);
    return result;
}

SessionProject makeEmptyProject (double sampleRate, double bpm)
{
    if (! (sampleRate > 0.0))
        sampleRate = 48000.0;

    if (! (bpm > 0.0))
        bpm = 120.0;

    SessionProject result;
    model::UndoStack undo;

    undo.execute (std::make_unique<model::SetTempo> (bpm), result.project);
    undo.execute (std::make_unique<model::SetSampleRate> (sampleRate), result.project);
    undo.execute (std::make_unique<model::SetTimeSignature> (
                      model::TimeSignature { 4, 4 }), result.project);

    // Empty: what plays on them is picked from the browser (ADR 0109).
    model::Track midi;
    midi.id = 1;
    midi.name = "MIDI";
    undo.execute (std::make_unique<model::AddTrack> (std::move (midi)), result.project);

    model::Track audio;
    audio.id = 2;
    audio.name = "Audio";
    audio.audioTrack = true;
    undo.execute (std::make_unique<model::AddTrack> (std::move (audio)), result.project);

    std::string why;
    [[maybe_unused]] const bool ok = contentFromProject (
        result.project, InstrumentBank (sampleRate), result.bank, why);
    return result;
}

bool sessionProjectIsPlayable (const model::Project& project,
                               const m3::ContentBank& bank,
                               std::string& why)
{
    why.clear();

    if (project.normalTrackCount() == 0)
    {
        why = "project must have at least one normal track";
        return false;
    }

    for (const auto& track : project.tracks())
    {
        const std::shared_ptr<const dsp::SampleBuffer>* sample = nullptr;

        for (const auto clipId : track.clipOrder)
        {
            const auto* clip = project.findClip (clipId);

            if (clip == nullptr)
            {
                why = "clip " + std::to_string (clipId) + " is missing";
                return false;
            }

            if (! model::isValid (clip->placement))
            {
                why = "clip " + std::to_string (clipId) + " has an invalid placement";
                return false;
            }

            if (clip->content.kind == model::ContentKind::Audio)
                continue;   // audio pool, not the note bank

            const auto* content = bank.find (clip->content.id);

            if (content == nullptr)
            {
                why = "clip " + std::to_string (clipId) + " references missing content "
                    + std::to_string (clip->content.id);
                return false;
            }

            if (sample == nullptr)
                sample = &content->sample;
            else if (sample->get() != content->sample.get())
            {
                why = "track \"" + track.name + "\" mixes samples";
                return false;
            }
        }
    }

    return true;
}

std::vector<TrackRow> trackRows (const model::Project& project,
                                 const std::set<model::TrackId>& folded)
{
    const auto& tracks = project.tracks();
    const int count = (int) tracks.size();
    std::map<model::TrackId, int> indexOf;

    for (int i = 0; i < count; ++i)
        indexOf[tracks[(std::size_t) i].id] = i;

    // Parent of each track: its output when that is a group, else top level.
    std::vector<int> parent ((std::size_t) count, -1);
    std::vector<std::vector<int>> children ((std::size_t) count);

    for (int i = 0; i < count; ++i)
    {
        const auto& t = tracks[(std::size_t) i];

        if (t.kind == model::TrackKind::returnTrack || t.output == 0)
            continue;

        if (const auto it = indexOf.find (t.output);
            it != indexOf.end() && tracks[(std::size_t) it->second].kind == model::TrackKind::group)
        {
            parent[(std::size_t) i] = it->second;
            children[(std::size_t) it->second].push_back (i);
        }
    }

    // Sort key: the smallest index in the subtree, so a group sits where its
    // first child was. Returns sort after everything. Depth-limited by count
    // (routing is acyclic, ADR 0047).
    std::vector<int> key ((std::size_t) count, -1);
    std::function<int (int, int)> keyOf = [&] (int i, int guard) -> int
    {
        if (key[(std::size_t) i] >= 0 || guard > count)
            return std::max (0, key[(std::size_t) i]);

        int k = i + (tracks[(std::size_t) i].kind == model::TrackKind::returnTrack ? 100000 : 0);

        for (const int c : children[(std::size_t) i])
            k = std::min (k, keyOf (c, guard + 1));

        key[(std::size_t) i] = k;
        return k;
    };

    for (int i = 0; i < count; ++i)
        (void) keyOf (i, 0);

    const auto byKey = [&] (int a, int b) { return key[(std::size_t) a] < key[(std::size_t) b]; };
    std::vector<int> roots;

    for (int i = 0; i < count; ++i)
        if (parent[(std::size_t) i] < 0)
            roots.push_back (i);

    std::sort (roots.begin(), roots.end(), byKey);

    std::vector<TrackRow> rows;
    std::function<void (int, int)> emit = [&] (int i, int depth)
    {
        if (depth > count)
            return;

        auto kids = children[(std::size_t) i];
        std::sort (kids.begin(), kids.end(), byKey);
        const bool isFolded = folded.count (tracks[(std::size_t) i].id) != 0;
        rows.push_back ({ i, depth, ! kids.empty(), isFolded && ! kids.empty() });

        if (isFolded)
            return;

        for (const int c : kids)
            emit (c, depth + 1);
    };

    for (const int r : roots)
        emit (r, 0);

    return rows;
}

std::unique_ptr<model::Command> makeGroupTracks (const model::Project& project,
                                                 const std::vector<int>& selection)
{
    const auto& tracks = project.tracks();
    const int count = (int) tracks.size();

    const auto parentOf = [&] (int i) -> int
    {
        const auto out = tracks[(std::size_t) i].output;

        for (int j = 0; j < count; ++j)
            if (out != 0 && tracks[(std::size_t) j].id == out
                && tracks[(std::size_t) j].kind == model::TrackKind::group)
                return j;

        return -1;
    };

    const auto depthOf = [&] (int i)
    {
        int d = 0;

        for (int p = parentOf (i); p >= 0 && d <= count; p = parentOf (p))
            ++d;

        return d;
    };

    std::vector<int> chosen;

    for (const int i : selection)
        if (i >= 0 && i < count && tracks[(std::size_t) i].kind != model::TrackKind::returnTrack
            && std::find (chosen.begin(), chosen.end(), i) == chosen.end())
            chosen.push_back (i);

    if (chosen.empty())
        return nullptr;

    // Drop tracks whose ancestor is selected: they move with it.
    std::vector<int> moved;

    for (const int i : chosen)
    {
        bool underSelected = false;

        for (int p = parentOf (i), guard = 0; p >= 0 && guard <= count; p = parentOf (p), ++guard)
            underSelected = underSelected || std::find (chosen.begin(), chosen.end(), p) != chosen.end();

        if (! underSelected)
            moved.push_back (i);
    }

    // The new group sits under the parent of the topmost selected track.
    int topmost = moved.front();

    for (const int i : moved)
        if (depthOf (i) < depthOf (topmost))
            topmost = i;

    const int parent = parentOf (topmost);

    auto add = makeAddBus (project, model::TrackKind::group);

    if (add == nullptr)
        return nullptr;

    model::TrackId groupId = 1;

    for (const auto& t : tracks)
        groupId = std::max (groupId, t.id + 1);

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.push_back (std::move (add));

    if (parent >= 0)
        steps.push_back (std::make_unique<model::SetTrackOutput> (groupId, tracks[(std::size_t) parent].id));

    for (const int i : moved)
        steps.push_back (std::make_unique<model::SetTrackOutput> (tracks[(std::size_t) i].id, groupId));

    return std::make_unique<model::CommandGroup> ("GroupTracks", std::move (steps));
}

std::unique_ptr<model::Command> makeUngroup (const model::Project& project, int group)
{
    const auto& tracks = project.tracks();

    if (group < 0 || group >= (int) tracks.size()
        || tracks[(std::size_t) group].kind != model::TrackKind::group)
        return nullptr;

    const auto& g = tracks[(std::size_t) group];
    std::vector<std::unique_ptr<model::Command>> steps;

    for (const auto& t : tracks)
        if (t.output == g.id)
            steps.push_back (std::make_unique<model::SetTrackOutput> (t.id, g.output));

    steps.push_back (std::make_unique<model::RemoveTrack> (g.id));
    return std::make_unique<model::CommandGroup> ("UngroupTracks", std::move (steps));
}

} // namespace phree::m3
