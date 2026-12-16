#pragma once

#include "ArrangementPlayer.h"
#include "ContentBank.h"
#include "RenderHash.h"
#include "Warp.h"

#include <phree/engine/AudioNode.h>
#include <phree/model/AudioFile.h>
#include <phree/model/Clip.h>
#include <phree/model/Commands.h>
#include <phree/model/Pattern.h>
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace phree::m3::test
{

class ScaleDelayNode final : public engine::AudioNode
{
public:
    ScaleDelayNode (float gain, int delay)
        : gain_ (gain), delay_ (delay)
    {
        const auto n = (std::size_t) std::max (delay_ + 1, 1);
        history_[0].assign (n, 0.0f);
        history_[1].assign (n, 0.0f);
    }

    void prepare (double, int) override {}
    void reset() noexcept override
    {
        std::fill (history_[0].begin(), history_[0].end(), 0.0f);
        std::fill (history_[1].begin(), history_[1].end(), 0.0f);
        write_ = 0;
    }

    void process (float* const* channels, int, int numSamples) noexcept override
    {
        for (int i = 0; i < numSamples; ++i)
        {
            for (int c = 0; c < 2; ++c)
            {
                auto& line = history_[(std::size_t) c];
                line[write_] = channels[c][i];
                channels[c][i] = gain_ * line[(write_ + 1) % line.size()];
            }
            write_ = (write_ + 1) % history_[0].size();
        }
    }

    int latencySamples() const noexcept override { return delay_; }
    const char* name() const noexcept override { return "ScaleDelayNode"; }

private:
    float gain_;
    int delay_;
    std::vector<float> history_[2];
    std::size_t write_ = 0;
};

struct LargeProjectContext
{
    model::Project project;
    ContentBank bank;
    ArrangementPlayer::AudioBank audio;
    WarpBank warps;
    ArrangementPlayer::InsertFactory inserts;
    double sampleRate = 48000.0;
    double tempo = 120.0;
    std::int64_t lengthSamples = 384000; // 4 bars at 120 BPM
};

inline LargeProjectContext makeLargeProject (double sampleRate = 48000.0)
{
    LargeProjectContext ctx;
    ctx.sampleRate = sampleRate;
    ctx.tempo = 120.0;
    ctx.lengthSamples = 384000;

    auto& project = ctx.project;
    model::UndoStack undo;

    undo.execute (std::make_unique<model::SetTimeSignature> (model::TimeSignature { 4, 4 }), project);
    undo.execute (std::make_unique<model::SetTempo> (120.0), project);
    undo.execute (std::make_unique<model::SetSampleRate> (sampleRate), project);

    ctx.inserts = [] (const model::Track&, const model::Insert& insert)
        -> std::unique_ptr<engine::AudioNode>
    {
        if (insert.key == "pdc:delay32")
            return std::make_unique<ScaleDelayNode> (0.95f, 32);
        if (insert.key == "pdc:delay48")
            return std::make_unique<ScaleDelayNode> (0.90f, 48);
        if (insert.key == "pdc:delay64")
            return std::make_unique<ScaleDelayNode> (0.85f, 64);
        if (insert.key == "pdc:delay96")
            return std::make_unique<ScaleDelayNode> (0.80f, 96);
        if (insert.key == "pdc:delay128")
            return std::make_unique<ScaleDelayNode> (0.75f, 128);
        return nullptr;
    };

    // 1. Create Normal Tracks (1..48 and 61..64) -> 52 tracks
    std::vector<model::TrackId> normalTrackIds;
    for (model::TrackId id = 1; id <= 48; ++id)
        normalTrackIds.push_back (id);
    for (model::TrackId id = 61; id <= 64; ++id)
        normalTrackIds.push_back (id);

    // 2. Create Group Tracks (49..56) -> 8 tracks
    std::vector<model::TrackId> groupTrackIds;
    for (model::TrackId id = 49; id <= 56; ++id)
        groupTrackIds.push_back (id);

    // 3. Create Return Tracks (57..60) -> 4 tracks
    std::vector<model::TrackId> returnTrackIds;
    for (model::TrackId id = 57; id <= 60; ++id)
        returnTrackIds.push_back (id);

    // Add Normal tracks to project first
    for (std::size_t i = 0; i < normalTrackIds.size(); ++i)
    {
        const auto id = normalTrackIds[i];
        model::Track t;
        t.id = id;
        t.name = "Track " + std::to_string (id);
        t.kind = model::TrackKind::normal;
        t.audioTrack = (id >= 25 && id <= 48) || (id >= 63);

        // Group routing
        if (id <= 8)
            t.output = 49;
        else if (id <= 16)
            t.output = 50;
        else if (id <= 24)
            t.output = 51;
        else if (id <= 32)
            t.output = 52;
        else if (id <= 40)
            t.output = 53;
        else if (id <= 48)
            t.output = 54;
        else
            t.output = 0; // Master

        // Sends to returns 57 and 58 (and 59/60 for some)
        t.sends.push_back ({ 57, 0.25 + 0.01 * (id % 5) });
        t.sends.push_back ({ 58, 0.30 + 0.01 * (id % 4) });
        if (id % 3 == 0)
            t.sends.push_back ({ 59, 0.20 });
        if (id % 4 == 0)
            t.sends.push_back ({ 60, 0.15 });

        // Inserts with latency on select tracks
        if (id == 3 || id == 11 || id == 19 || id == 27 || id == 35 || id == 43)
            t.inserts.push_back ({ (model::InsertId) (1000 + id), "pdc:delay64", false });
        if (id == 7 || id == 15 || id == 23 || id == 31 || id == 39 || id == 47)
            t.inserts.push_back ({ (model::InsertId) (1000 + id), "pdc:delay96", false });
        if (id == 61)
            t.inserts.push_back ({ (model::InsertId) (1000 + id), "pdc:delay128", false });

        // Automation
        if (id % 4 == 1)
        {
            model::AutomationLane lane;
            lane.id = 100 + id;
            lane.parameter = "volume";
            lane.points = {
                { 0, -6.0, model::AutomationInterpolation::Linear },
                { 96000, 0.0, model::AutomationInterpolation::Linear },
                { 192000, -3.0, model::AutomationInterpolation::Linear },
                { 288000, 0.0, model::AutomationInterpolation::Linear }
            };
            t.automationLanes.push_back (std::move (lane));
        }
        if (id % 4 == 2)
        {
            model::AutomationLane lane;
            lane.id = 200 + id;
            lane.parameter = "pan";
            lane.points = {
                { 0, -0.8, model::AutomationInterpolation::Linear },
                { 96000, 0.8, model::AutomationInterpolation::Linear },
                { 192000, -0.5, model::AutomationInterpolation::Linear },
                { 288000, 0.5, model::AutomationInterpolation::Linear }
            };
            t.automationLanes.push_back (std::move (lane));
        }

        undo.execute (std::make_unique<model::AddTrack> (std::move (t)), project);
    }

    // Add Group tracks
    for (const auto id : groupTrackIds)
    {
        model::Track t;
        t.id = id;
        t.name = "Group " + std::to_string (id);
        t.kind = model::TrackKind::group;

        // Nested grouping
        if (id == 51 || id == 52)
            t.output = 55; // Synth Submix
        else if (id == 53 || id == 54)
            t.output = 56; // Audio Submix
        else
            t.output = 0; // Master

        if (id == 49 || id == 50 || id == 55 || id == 56)
        {
            t.sends.push_back ({ 57, 0.2 });
            t.sends.push_back ({ 58, 0.15 });
        }

        if (id == 49)
            t.inserts.push_back ({ (model::InsertId) (2000 + id), "pdc:delay32", false });
        if (id == 55)
            t.inserts.push_back ({ (model::InsertId) (2000 + id), "pdc:delay64", false });

        undo.execute (std::make_unique<model::AddTrack> (std::move (t)), project);
    }

    // Add Return tracks
    for (const auto id : returnTrackIds)
    {
        model::Track t;
        t.id = id;
        t.name = "Return " + std::to_string (id);
        t.kind = model::TrackKind::returnTrack;
        t.output = 0; // Master

        if (id == 57)
            t.inserts.push_back ({ (model::InsertId) (3000 + id), "pdc:delay48", false });
        if (id == 58)
            t.inserts.push_back ({ (model::InsertId) (3000 + id), "pdc:delay96", false });

        undo.execute (std::make_unique<model::AddTrack> (std::move (t)), project);
    }

    // Content synthesis
    // MIDI / Sampler tracks: (1..24 and 61..62)
    for (const auto id : normalTrackIds)
    {
        const bool isAudio = (id >= 25 && id <= 48) || (id >= 63);
        if (! isAudio)
        {
            // Synthesize sample buffer for this track's sampler
            auto sampleBuf = std::make_shared<dsp::SampleBuffer>();
            sampleBuf->sampleRate = sampleRate;
            sampleBuf->left.resize (48000);
            sampleBuf->right.resize (48000);
            const double freq = 65.41 * std::pow (1.059463, (double) (id % 12));
            for (std::size_t i = 0; i < 48000; ++i)
            {
                const double phase = 2.0 * 3.14159265358979323846 * freq * (double) i / sampleRate;
                const float val = 0.20f * (float) (std::sin (phase) + 0.3 * std::sin (phase * 2.0));
                sampleBuf->left[i] = val;
                sampleBuf->right[i] = val;
            }

            model::Pattern pat;
            pat.id = (model::PatternId) (1000 + id);
            pat.lengthBeats = 4.0;
            pat.notes = {
                { 0.0, 0.5, 60, 0.9f },
                { 1.0, 0.5, 64, 0.8f },
                { 2.0, 0.5, 67, 0.85f },
                { 3.0, 0.5, 71, 0.75f }
            };
            undo.execute (std::make_unique<model::AddPattern> (pat), project);

            m3::ClipContent content;
            content.lengthBeats = 4.0;
            content.rootNote = 60;
            content.sample = sampleBuf;
            content.notes = {
                { 0.0, 0.9f, 60 },
                { 1.0, 0.8f, 64 },
                { 2.0, 0.85f, 67 },
                { 3.0, 0.75f, 71 }
            };
            ctx.bank.set (pat.id, std::move (content));

            model::Clip clip;
            clip.id = (model::ClipId) (10000 + id);
            clip.content = { model::ContentKind::Pattern, pat.id };
            clip.placement = { 0, ctx.lengthSamples, 0 };
            undo.execute (std::make_unique<model::AddClip> (id, clip), project);
        }
        else
        {
            // Audio track
            const auto fileId = (model::AudioFileId) (2000 + id);
            auto plainBuf = std::make_shared<dsp::SampleBuffer>();
            plainBuf->sampleRate = sampleRate;
            plainBuf->left.resize (96000);
            plainBuf->right.resize (96000);
            const double freq = 130.81 * (1.0 + 0.05 * (id % 12));
            for (std::size_t i = 0; i < 96000; ++i)
            {
                const double phase = 2.0 * 3.14159265358979323846 * freq * (double) i / sampleRate;
                plainBuf->left[i] = 0.15f * (float) std::sin (phase);
                plainBuf->right[i] = 0.15f * (float) std::cos (phase);
            }

            model::AudioFile af { fileId, "audio_" + std::to_string (id) + ".wav", 96000, sampleRate, 2 };
            undo.execute (std::make_unique<model::AddAudioFile> (af), project);
            ctx.audio[fileId] = plainBuf;

            model::Clip clip;
            clip.id = (model::ClipId) (20000 + id);
            clip.content = { model::ContentKind::Audio, fileId };
            clip.placement = { 0, ctx.lengthSamples, 0 };

            const bool isWarped = (id <= 36) || (id == 63);
            if (isWarped)
            {
                const double origBpm = 100.0 + (id % 4) * 10.0;
                clip.warp = { true, origBpm };

                const double ratio = origBpm / 120.0;
                const std::size_t warpedLen = (std::size_t) std::round (96000.0 * ratio);
                auto warpedBuf = std::make_shared<dsp::SampleBuffer>();
                warpedBuf->sampleRate = sampleRate;
                warpedBuf->left.resize (warpedLen);
                warpedBuf->right.resize (warpedLen);
                for (std::size_t i = 0; i < warpedLen; ++i)
                {
                    const double phase = 2.0 * 3.14159265358979323846 * freq * (double) i / sampleRate;
                    warpedBuf->left[i] = 0.15f * (float) std::sin (phase * 1.02);
                    warpedBuf->right[i] = 0.15f * (float) std::cos (phase * 1.02);
                }

                if (const auto key = warpKeyFor (clip, 120.0))
                    ctx.warps[*key] = WarpEntry { warpedBuf, {}, {}, {} };
            }
            else
            {
                clip.warp = { false, 120.0 };
            }

            undo.execute (std::make_unique<model::AddClip> (id, clip), project);
        }
    }

    return ctx;
}

} // namespace phree::m3::test
