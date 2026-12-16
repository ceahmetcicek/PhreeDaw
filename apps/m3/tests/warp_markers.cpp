// Zaman germe (ADR 0046, 0094): elle hız çarpanı ve kaynak->içerik
// çapaları. Saf eşlemeler, içerik uzunluğu ve parçalı render burada;
// proje/komut yolu piano roll'un ve sample editörün tek SetClipWarp'ında.

#include "Warp.h"

#include "Test.h"

#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    constexpr double kRate = 48000.0;

    std::shared_ptr<dsp::SampleBuffer> sineBuffer (int samples, double hz = 220.0)
    {
        auto buffer = std::make_shared<dsp::SampleBuffer>();
        buffer->sampleRate = kRate;

        for (int i = 0; i < samples; ++i)
            buffer->left.push_back ((float) (0.5 * std::sin (2.0 * 3.14159265358979 * hz * i / kRate)));

        buffer->right = buffer->left;
        return buffer;
    }

    int zeroCrossings (const std::vector<float>& samples)
    {
        int crossings = 0;

        for (std::size_t i = 1; i < samples.size(); ++i)
            if ((samples[i - 1] < 0.0f && samples[i] >= 0.0f)
                || (samples[i - 1] >= 0.0f && samples[i] < 0.0f))
                ++crossings;

        return crossings;
    }

    std::shared_ptr<dsp::SampleBuffer> noiseBuffer (int samples, float amplitude = 0.25f)
    {
        auto buffer = std::make_shared<dsp::SampleBuffer>();
        buffer->sampleRate = kRate;
        std::uint32_t state = 0x12345678u;

        for (int i = 0; i < samples; ++i)
        {
            state = state * 1664525u + 1013904223u;
            buffer->left.push_back (amplitude * ((float) (state >> 8) / 8388608.0f - 1.0f));
        }

        buffer->right = buffer->left;
        return buffer;
    }

    /// 4th-order Butterworth high-pass (two RBJ biquads at 2 kHz): a click is
    /// broadband, the 220-440 Hz material is not.
    std::vector<float> highPassed (const std::vector<float>& input)
    {
        const double w0 = 2.0 * 3.14159265358979 * 2000.0 / kRate;
        const double alpha = std::sin (w0) / (2.0 * 0.7071067811865476);
        const double b0 = (1.0 + std::cos (w0)) / 2.0;
        const double b1 = -(1.0 + std::cos (w0));
        const double a0 = 1.0 + alpha;
        const double a1 = -2.0 * std::cos (w0);
        const double a2 = 1.0 - alpha;

        std::vector<float> output = input;

        for (int pass = 0; pass < 2; ++pass)
        {
            double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;

            for (auto& sample : output)
            {
                const double x0 = (double) sample;
                const double y0 = (b0 * x0 + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2) / a0;
                x2 = x1; x1 = x0; y2 = y1; y1 = y0;
                sample = (float) y0;
            }
        }

        return output;
    }

    double bandRms (const std::vector<float>& highPassed, std::size_t join, std::size_t half = 96)
    {
        double sum = 0.0;

        for (std::size_t i = join - half; i < join + half; ++i)
            sum += (double) highPassed[i] * (double) highPassed[i];

        return std::sqrt (sum / (double) (2 * half));
    }

    /// dBFS of the >2 kHz band around the join (full scale is 1.0).
    double bandLevelDb (const std::vector<float>& highPassed, std::size_t join)
    {
        return 20.0 * std::log10 (std::max (1.0e-9, bandRms (highPassed, join)));
    }

    /// How much louder the join's >2 kHz band is than a clean window of the
    /// same segment: 1 means the join looks like the material around it.
    double highFrequencyRatio (const std::vector<float>& highPassed, std::size_t join,
                               std::size_t half = 96)
    {
        return bandRms (highPassed, join, half)
             / std::max (1.0e-12, bandRms (highPassed, join - 4000, half));
    }

    model::Clip audioClip (double originalBpm, double stretch,
                           std::vector<model::WarpMarker> markers = {})
    {
        model::Clip clip;
        clip.id = 1;
        clip.content = { model::ContentKind::Audio, 7 };
        clip.warp.enabled = true;
        clip.warp.originalBpm = originalBpm;
        clip.warp.stretch = stretch;
        clip.warp.markers = std::move (markers);
        return clip;
    }
} // namespace

PHREE_TEST (warp_stretch_scales_the_ratio_and_the_key)
{
    model::Clip clip = audioClip (120.0, 1.0);

    REQUIRE_MSG (std::abs (warpRatio (clip, 120.0) - 1.0) < 1.0e-9, warpRatio (clip, 120.0));
    // Half speed and double speed, without touching the project tempo.
    REQUIRE (std::abs (warpRatio (audioClip (120.0, 0.5), 120.0) - 0.5) < 1.0e-9);
    REQUIRE (std::abs (warpRatio (audioClip (120.0, 2.0), 120.0) - 2.0) < 1.0e-9);

    // It multiplies the tempo ratio rather than replacing it.
    REQUIRE (std::abs (warpRatio (audioClip (90.0, 2.0), 120.0) - 1.5) < 1.0e-9);

    const auto key = warpKeyFor (audioClip (90.0, 2.0), 120.0);
    REQUIRE (key.has_value());
    REQUIRE_EQ (key->milliStretch, std::int32_t { 2000 });
    REQUIRE_EQ (key->milliBpm, std::int32_t { 90000 });

    // Anchors force a render even at a neutral ratio.
    const auto anchored = warpKeyFor (audioClip (120.0, 1.0, { { 1000, 1500 } }), 120.0);
    REQUIRE (anchored.has_value());
    REQUIRE (anchored->markersHash != 0);
    REQUIRE (anchored != key);
}

PHREE_TEST (warp_anchor_map_round_trips_and_tracks_the_stretch)
{
    const std::vector<model::WarpMarker> anchors { { 1000, 1500 }, { 3000, 4000 } };

    // Before the first anchor the base ratio applies, between anchors the
    // segment's own ratio, after the last one the base ratio again.
    REQUIRE_EQ (warpContentForSource (0, 2.0, anchors), std::int64_t { 0 });
    REQUIRE_EQ (warpContentForSource (1000, 2.0, anchors), std::int64_t { 1500 });
    REQUIRE_EQ (warpContentForSource (2000, 2.0, anchors), std::int64_t { 2750 });
    REQUIRE_EQ (warpContentForSource (3000, 2.0, anchors), std::int64_t { 4000 });
    REQUIRE_EQ (warpContentForSource (3500, 2.0, anchors), std::int64_t { 5000 });

    REQUIRE_EQ (warpSourceForContent (1500, 2.0, anchors), std::int64_t { 1000 });
    REQUIRE_EQ (warpSourceForContent (4000, 2.0, anchors), std::int64_t { 3000 });

    // Mapping source -> content -> source is stable across the whole span.
    for (const auto source : { 0, 250, 999, 1000, 2999, 3000, 4100 })
        REQUIRE_EQ (warpSourceForContent (warpContentForSource (source, 2.0, anchors), 2.0, anchors),
                    std::int64_t { source });
}

PHREE_TEST (warp_content_length_follows_the_anchors)
{
    REQUIRE_EQ (warpedContentLength (48000, 0.5, {}), std::int64_t { 24000 });
    REQUIRE_EQ (warpedContentLength (48000, 2.0, {}), std::int64_t { 96000 });

    // Last anchor content plus the tail at the base ratio.
    REQUIRE_EQ (warpedContentLength (48000, 1.0, { { 24000, 12000 } }), std::int64_t { 36000 });
    REQUIRE_EQ (warpedContentLength (48000, 1.0, { { 24000, 36000 } }), std::int64_t { 60000 });

    // A short input that ends before the last anchor is mapped, not clipped.
    REQUIRE_EQ (warpedContentLength (20000, 1.0, { { 24000, 12000 } }), std::int64_t { 10000 });
}

PHREE_TEST (warp_buffer_with_anchors_keeps_the_anchor_lengths_and_pitch)
{
    const auto sine = sineBuffer (48000);
    const std::vector<model::WarpMarker> anchors { { 24000, 12000 } };

    const auto stretched = warpBuffer (*sine, 1.0, kRate, 0.0, anchors);
    REQUIRE (stretched != nullptr);
    REQUIRE_EQ (stretched->numSamples(), std::int64_t { 36000 });
    REQUIRE_EQ (stretched->right.size(), stretched->left.size());

    // Deterministic: the same anchors give the same bytes.
    const auto again = warpBuffer (*sine, 1.0, kRate, 0.0, anchors);
    REQUIRE (again != nullptr);
    REQUIRE (std::memcmp (again->left.data(), stretched->left.data(),
                          stretched->left.size() * sizeof (float)) == 0);

    // Pitch survives the segment boundary: measure away from both joins.
    const std::vector<float> middle (stretched->left.begin() + 6000,
                                     stretched->left.begin() + 18000);
    const double expected = 220.0 * (double) middle.size() / kRate * 2.0;
    const double measured = (double) zeroCrossings (middle);
    REQUIRE_MSG (std::abs (measured - expected) <= expected * 0.05,
                 "zero crossings " << measured << " vs " << expected);
}

PHREE_TEST (warp_segment_joins_are_crossfaded_not_stepped)
{
    // Three local ratios (0.5, 2.0, 1.0): independent passes that land on
    // unrelated phases at both joins.
    const auto sine = sineBuffer (48000);
    const std::vector<model::WarpMarker> anchors { { 12000, 6000 }, { 36000, 54000 } };

    const auto stretched = warpBuffer (*sine, 1.0, kRate, 0.0, anchors);
    REQUIRE (stretched != nullptr);
    REQUIRE_EQ (stretched->numSamples(), std::int64_t { 66000 });

    auto maxStep = [] (const std::vector<float>& samples, std::size_t from, std::size_t to)
    {
        float worst = 0.0f;

        for (std::size_t i = from + 1; i < to && i < samples.size(); ++i)
            worst = std::max (worst, std::abs (samples[i] - samples[i - 1]));

        return worst;
    };

    // A 220 Hz sine at amplitude 0.5 moves at most ~0.015 per sample. Without
    // the overlap the joins step by ~0.041, three times the signal's own
    // slope; the 4 ms crossfade brings them back to ~0.018.
    for (const auto join : { std::size_t { 6000 }, std::size_t { 54000 } })
    {
        const auto step = maxStep (stretched->left, join - 300, join + 300);
        REQUIRE_MSG (step < 0.03f, "step at " << join << ": " << step);
    }

    // The anchors are still where they were: the crossfade covers the samples
    // after a join, never moves it.
    REQUIRE_EQ (stretched->right.size(), stretched->left.size());
}

PHREE_TEST (warp_join_measurement_sizes_the_crossfade)
{
    // Three ratios (0.5, 2.0, 1.0) and two joins at 6000 and 54000. The metric
    // is the >2 kHz band around a join, where a click lives and the 110-440 Hz
    // material does not.
    const std::vector<model::WarpMarker> anchors { { 12000, 6000 }, { 36000, 54000 } };
    const auto sine = sineBuffer (48000);
    const auto noise = noiseBuffer (48000);

    const auto noFade    = warpBuffer (*sine, 1.0, kRate, 0.0, anchors, 0);
    const auto fade2ms   = warpBuffer (*sine, 1.0, kRate, 0.0, anchors, 96);
    const auto fade4ms   = warpBuffer (*sine, 1.0, kRate, 0.0, anchors, 192);
    const auto automatic = warpBuffer (*sine, 1.0, kRate, 0.0, anchors);

    REQUIRE (noFade != nullptr);
    REQUIRE (fade2ms != nullptr);
    REQUIRE (fade4ms != nullptr);
    REQUIRE (automatic != nullptr);

    // -1 is 4 ms at 48 kHz, bit for bit.
    REQUIRE_EQ (automatic->left.size(), fade4ms->left.size());
    REQUIRE (std::memcmp (automatic->left.data(), fade4ms->left.data(),
                          fade4ms->left.size() * sizeof (float)) == 0);

    const auto highNoFade = highPassed (noFade->left);
    const auto high2ms = highPassed (fade2ms->left);
    const auto high4ms = highPassed (fade4ms->left);

    for (const auto join : { std::size_t { 6000 }, std::size_t { 54000 } })
    {
        // Every doubling of the overlap lowers the join band; at 4 ms it is
        // below -60 dBFS on both joins (measured -65.2 and -74.9).
        REQUIRE_MSG (bandLevelDb (highNoFade, join) > bandLevelDb (high2ms, join) + 1.0,
                     "2 ms join " << join << ": " << bandLevelDb (high2ms, join));
        REQUIRE_MSG (bandLevelDb (high2ms, join) > bandLevelDb (high4ms, join) + 1.0,
                     "4 ms join " << join << ": " << bandLevelDb (high4ms, join));
        REQUIRE_MSG (bandLevelDb (high4ms, join) < -60.0,
                     "4 ms join " << join << ": " << bandLevelDb (high4ms, join));
    }

    // Broadband material has no click to remove: the join must not get noisier
    // than the segment it joins (measured 0.94 and 0.61 at 4 ms).
    const auto noise4ms = warpBuffer (*noise, 1.0, kRate, 0.0, anchors);
    REQUIRE (noise4ms != nullptr);
    const auto highNoise = highPassed (noise4ms->left);

    REQUIRE (highFrequencyRatio (highNoise, 6000) < 1.1);
    REQUIRE (highFrequencyRatio (highNoise, 54000) < 1.1);
}

PHREE_TEST (warp_join_crossfade_keeps_the_attack)
{
    // Silence, then a 1 kHz burst starting exactly at the first anchor's
    // source (12000 -> content 6000): the attack is what the anchor pins.
    auto burst = std::make_shared<dsp::SampleBuffer>();
    burst->sampleRate = kRate;
    burst->left.assign (48000, 0.0f);

    for (int i = 0; i < 600; ++i)
    {
        const double t = (double) i / kRate;
        burst->left[(std::size_t) (12000 + i)] = (float) (0.8 * std::sin (2.0 * 3.14159265358979 * 1000.0 * t)
                                                          * std::exp (-t / 0.004));
    }

    burst->right = burst->left;

    const std::vector<model::WarpMarker> anchors { { 12000, 6000 }, { 36000, 54000 } };

    auto peakOf = [] (const dsp::SampleBuffer& buffer, std::size_t& peakAt)
    {
        float peak = 0.0f;
        peakAt = 0;

        for (std::size_t i = 6000; i < 8000; ++i)
            if (std::abs (buffer.left[i]) > peak)
            {
                peak = std::abs (buffer.left[i]);
                peakAt = i - 6000;
            }

        return peak;
    };

    // Without the overlap the new pass attenuates the attack: 0.528 at +118.
    const auto bare = warpBuffer (*burst, 1.0, kRate, 0.0, anchors, 0);
    REQUIRE (bare != nullptr);
    std::size_t bareAt = 0;
    REQUIRE (peakOf (*bare, bareAt) < 0.55f);

    // The measured knee keeps it: 0.637 at +5.
    const auto joined = warpBuffer (*burst, 1.0, kRate, 0.0, anchors);
    REQUIRE (joined != nullptr);
    std::size_t joinedAt = 0;
    const auto peak = peakOf (*joined, joinedAt);

    REQUIRE_MSG (peak > 0.60f, "peak " << peak);
    REQUIRE_MSG (joinedAt <= 10, "peak at +" << joinedAt);
}

PHREE_TEST (warp_anchors_from_transients_snap_and_invert)
{
    // Ratio 2: content 1900 is source 950. Both onsets snap to the nearest
    // 1000-sample grid line.
    const auto anchors = anchorsFromTransients ({ 1900, 4100 }, 2.0, {}, 1000);

    REQUIRE_EQ (anchors.size(), (std::size_t) 2);
    REQUIRE_EQ (anchors[0].content, std::int64_t { 2000 });
    REQUIRE_EQ (anchors[0].source, std::int64_t { 950 });
    REQUIRE_EQ (anchors[1].content, std::int64_t { 4000 });
    REQUIRE_EQ (anchors[1].source, std::int64_t { 2050 });
}

PHREE_TEST (warp_anchors_from_transients_drop_collisions_and_backwards)
{
    // 1400 and 1490 snap to the same line: only the first is kept. 0 is not
    // an anchor, and an empty/invalid grid yields nothing.
    const auto collapsed = anchorsFromTransients ({ 0, 1400, 1490 }, 1.0, {}, 1000);
    REQUIRE_EQ (collapsed.size(), (std::size_t) 1);
    REQUIRE_EQ (collapsed[0].content, std::int64_t { 1000 });

    REQUIRE (anchorsFromTransients ({ 1900 }, 1.0, {}, 0).empty());
    REQUIRE (anchorsFromTransients ({ 1900 }, 0.0, {}, 1000).empty());
}

PHREE_TEST (warp_anchors_from_transients_use_the_current_map_and_cap_the_count)
{
    // Under an existing anchor (source 1000 -> content 3000) the inverse map
    // puts content 4000 at source 2000.
    const std::vector<model::WarpMarker> current { { 1000, 3000 } };
    const auto anchored = anchorsFromTransients ({ 4000 }, 1.0, current, 1000);

    REQUIRE_EQ (anchored.size(), (std::size_t) 1);
    REQUIRE_EQ (anchored[0].source, std::int64_t { 2000 });
    REQUIRE_EQ (anchored[0].content, std::int64_t { 4000 });

    const auto capped = anchorsFromTransients ({ 1000, 2000, 3000 }, 1.0, {}, 1000, 2);
    REQUIRE_EQ (capped.size(), (std::size_t) 2);
    REQUIRE (model::isValid (model::ClipWarp { true, 120.0, 0.0, 1.0, capped }));
}

PHREE_TEST (markers_renderable_rejects_short_segments)
{
    REQUIRE (markersRenderable (48000, 1.0, {}, kRate));

    // A 100-sample first segment cannot hold the stretcher's analysis window.
    REQUIRE (! markersRenderable (48000, 1.0, { { 100, 50 } }, kRate));

    // A coarse anchor is fine, and so is the tail.
    REQUIRE (markersRenderable (48000, 1.0, { { 24000, 12000 } }, kRate));
    REQUIRE (markersRenderable (48000, 2.0, { { 24000, 24000 } }, kRate));

    // Non-increasing anchors, an anchor past the file and invalid arguments
    // are all refused rather than rendered wrong.
    REQUIRE (! markersRenderable (48000, 1.0, { { 2000, 3000 }, { 2000, 4000 } }, kRate));
    REQUIRE (! markersRenderable (48000, 1.0, { { 50000, 100 } }, kRate));
    REQUIRE (! markersRenderable (0, 1.0, {}, kRate));
    REQUIRE (! markersRenderable (48000, 1.0, {}, 0.0));
}
