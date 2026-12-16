#include "Warp.h"

#include <signalsmith-stretch/signalsmith-stretch.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace phree::m3
{

namespace
{
    // Fixed seed: an offline render must be bit-identical across runs.
    constexpr long warpSeed = 0x50485245;   // "PHRE"

    constexpr double neutralEpsilon = 1.0e-6;

    // FNV-1a over the anchors: the render depends on them, so the bank key
    // must too (ADR 0094).
    std::uint64_t hashMarkers (const std::vector<model::WarpMarker>& markers) noexcept
    {
        // No anchors is the common case and must keep the old key shape, so a
        // plain warp still matches a zero-initialised key.
        if (markers.empty())
            return 0;

        std::uint64_t hash = 1469598103934665603ull;

        for (const auto& marker : markers)
        {
            hash = (hash ^ (std::uint64_t) marker.source) * 1099511628211ull;
            hash = (hash ^ (std::uint64_t) marker.content) * 1099511628211ull;
        }

        return hash ^ (std::uint64_t) markers.size();
    }

    bool validMarkers (const std::vector<model::WarpMarker>& markers) noexcept
    {
        if (markers.size() > model::maxWarpMarkers)
            return false;

        std::int64_t source = -1;
        std::int64_t content = -1;

        for (const auto& marker : markers)
        {
            if (marker.source <= source || marker.content <= content
                || marker.source < 0 || marker.content < 0)
                return false;

            source = marker.source;
            content = marker.content;
        }

        return true;
    }

    /// One constant-ratio pass over input[from, to) into `outSamples` samples
    /// starting at `outPos`. Shared by the flat and the anchored render.
    bool renderSegment (const dsp::SampleBuffer& input, std::int64_t from, std::int64_t to,
                        dsp::SampleBuffer& output, std::int64_t outPos, std::int64_t outSamples,
                        double sampleRate, double transposeSemitones)
    {
        const auto inSamples = to - from;

        if (inSamples <= 0 || outSamples <= 0
            || inSamples > (std::int64_t) std::numeric_limits<int>::max()
            || outSamples > (std::int64_t) std::numeric_limits<int>::max()
            || outPos < 0 || outPos + outSamples > (std::int64_t) output.left.size())
            return false;

        signalsmith::stretch::SignalsmithStretch<float> stretch (warpSeed);
        stretch.presetDefault (2, (float) sampleRate);
        stretch.setTransposeSemitones ((float) transposeSemitones);

        const float* inputs[2] = { input.left.data() + from, input.right.data() + from };
        float* outputs[2] = { output.left.data() + outPos, output.right.data() + outPos };

        return stretch.exact (inputs, (int) inSamples, outputs, (int) outSamples);
    }
} // namespace

double warpRatio (const model::Clip& clip, double projectTempo) noexcept
{
    if (! model::isValid (clip.warp)
        || ! std::isfinite (projectTempo) || projectTempo <= 0.0)
        return 1.0;

    const double ratio = clip.warp.originalBpm / projectTempo * clip.warp.stretch;
    return std::isfinite (ratio) && ratio > 0.0 ? ratio : 1.0;
}

std::int64_t warpContentForSource (std::int64_t source, double ratio,
                                   const std::vector<model::WarpMarker>& markers) noexcept
{
    if (source < 0)
        source = 0;

    if (! std::isfinite (ratio) || ratio <= 0.0)
        ratio = 1.0;

    std::int64_t prevSource = 0;
    std::int64_t prevContent = 0;

    for (const auto& marker : markers)
    {
        if (marker.source <= prevSource || marker.content <= prevContent)
            continue;

        if (source <= marker.source)
            return prevContent + (std::int64_t) std::llround ((double) (source - prevSource)
                                                              * (double) (marker.content - prevContent)
                                                              / (double) (marker.source - prevSource));

        prevSource = marker.source;
        prevContent = marker.content;
    }

    return prevContent + (std::int64_t) std::llround ((double) (source - prevSource) * ratio);
}

std::int64_t warpSourceForContent (std::int64_t content, double ratio,
                                   const std::vector<model::WarpMarker>& markers) noexcept
{
    if (content < 0)
        content = 0;

    if (! std::isfinite (ratio) || ratio <= 0.0)
        ratio = 1.0;

    std::int64_t prevSource = 0;
    std::int64_t prevContent = 0;

    for (const auto& marker : markers)
    {
        if (marker.source <= prevSource || marker.content <= prevContent)
            continue;

        if (content <= marker.content)
            return prevSource + (std::int64_t) std::llround ((double) (content - prevContent)
                                                             * (double) (marker.source - prevSource)
                                                             / (double) (marker.content - prevContent));

        prevSource = marker.source;
        prevContent = marker.content;
    }

    return prevSource + (std::int64_t) std::llround ((double) (content - prevContent) / ratio);
}

std::int64_t warpedContentLength (std::int64_t inputSamples, double ratio,
                                  const std::vector<model::WarpMarker>& markers) noexcept
{
    if (inputSamples <= 0 || ! std::isfinite (ratio) || ratio <= 0.0)
        return 0;

    if (markers.empty() || ! validMarkers (markers))
        return (std::int64_t) std::llround ((double) inputSamples * ratio);

    return warpContentForSource (inputSamples, ratio, markers);
}

std::optional<WarpKey> warpKeyFor (const model::Clip& clip, double projectTempo)
{
    if (clip.content.kind != model::ContentKind::Audio || ! model::isValid (clip.warp))
        return std::nullopt;

    const double ratio = clip.warp.enabled ? warpRatio (clip, projectTempo) : 1.0;
    // Anchors only shape the render while warp is on; a bypassed clip plays
    // its file untouched.
    const bool anchored = clip.warp.enabled && ! clip.warp.markers.empty();
    const bool stretched = anchored
                        || (std::isfinite (ratio) && std::abs (ratio - 1.0) > neutralEpsilon);
    const bool shifted = std::abs (clip.warp.transpose) > 1.0e-6;

    if (! stretched && ! shifted)
        return std::nullopt;

    const auto milliStretch = (std::int32_t) std::llround (clip.warp.stretch * 1000.0);
    const auto hash = hashMarkers (clip.warp.markers);

    // An unstretched shift keys on tempo 0 so tempo changes do not re-render it.
    if (! stretched)
        return WarpKey { clip.content.id, 0, 0,
                         (std::int32_t) std::llround (clip.warp.transpose * 100.0),
                         milliStretch, hash };

    return WarpKey { clip.content.id,
                     (std::int32_t) std::llround (clip.warp.originalBpm * 1000.0),
                     (std::int32_t) std::llround (projectTempo * 1000.0),
                     (std::int32_t) std::llround (clip.warp.transpose * 100.0),
                     milliStretch, hash };
}

std::shared_ptr<dsp::SampleBuffer> warpBuffer (const dsp::SampleBuffer& input,
                                               double ratio,
                                               double sampleRate,
                                               double transposeSemitones,
                                               const std::vector<model::WarpMarker>& markers,
                                               std::int64_t crossfadeSamples)
{
    const auto inputSamples = input.numSamples();

    if (inputSamples <= 0 || inputSamples > (std::int64_t) std::numeric_limits<int>::max()
        || ! std::isfinite (ratio) || ratio <= 0.0
        || ! std::isfinite (sampleRate) || sampleRate <= 0.0
        || ! validMarkers (markers))
        return nullptr;

    const auto outputSamples = warpedContentLength (inputSamples, ratio, markers);

    if (outputSamples < 1 || outputSamples > (std::int64_t) std::numeric_limits<int>::max())
        return nullptr;

    auto output = std::make_shared<dsp::SampleBuffer>();
    output->sampleRate = sampleRate;
    output->left.assign ((std::size_t) outputSamples, 0.0f);
    output->right.assign ((std::size_t) outputSamples, 0.0f);

    if (markers.empty())
    {
        if (! renderSegment (input, 0, inputSamples, *output, 0, outputSamples,
                             sampleRate, transposeSemitones))
            return nullptr;   // too short for the stretcher: play the plain buffer

        return output;
    }

    // Piecewise render (ADR 0094): every anchor gets exactly its content
    // sample, so the segments never drift; the tail runs at the base ratio.
    struct Segment
    {
        std::int64_t from = 0;     // source start
        std::int64_t to = 0;       // source end
        std::int64_t outPos = 0;   // content start
        std::int64_t outLen = 0;   // content length
    };

    std::vector<Segment> segments;
    std::int64_t prevSource = 0;
    std::int64_t outPos = 0;

    for (const auto& marker : markers)
    {
        if (marker.source > inputSamples)
            return nullptr;

        const auto outSamples = marker.content - outPos;

        if (outSamples <= 0)
            return nullptr;

        segments.push_back ({ prevSource, marker.source, outPos, outSamples });
        prevSource = marker.source;
        outPos = marker.content;
    }

    if (outPos < outputSamples)
        segments.push_back ({ prevSource, inputSamples, outPos, outputSamples - outPos });
    else if (outPos != outputSamples)
        return nullptr;

    // Crossfade the joins (ADR 0096): each segment is an independent stretcher
    // pass, so its phase need not meet the next one. Every segment is rendered
    // a few samples *past* its anchor (into the next segment's source, at this
    // segment's own ratio); the next segment then fades in over that overlap.
    // The anchor itself is still the new pass's first sample, so timing stays
    // exact. Linear, not equal power: both sides carry the same source just
    // before the join, and a linear ramp keeps a correlated sum at unity.
    // 4 ms is the measured knee (ADR 0096): on a 220 Hz tone the join's
    // >2 kHz band falls to -65/-75 dBFS, 5-19 dB below the 2 ms overlap, while
    // a burst pinned to an anchor keeps its peak (0.637 vs 0.528 without).
    const auto fadeLimit = crossfadeSamples >= 0
        ? crossfadeSamples
        : std::max<std::int64_t> (8, (std::int64_t) std::llround (sampleRate * 0.004));

    std::vector<float> oldLeft, oldRight;
    std::int64_t fade = 0;   // overlap at the boundary that starts this segment

    for (std::size_t i = 0; i < segments.size(); ++i)
    {
        const auto& segment = segments[i];

        if (segment.to <= segment.from || segment.outLen <= 0)
            return nullptr;

        // Overlap for the *next* boundary, taken from this segment's ratio.
        std::int64_t nextFade = 0;
        std::int64_t extra = 0;

        if (i + 1 < segments.size())
        {
            const auto& next = segments[i + 1];
            const auto span = segment.to - segment.from;
            const auto spare = inputSamples - segment.to;

            nextFade = std::min ({ fadeLimit, segment.outLen / 8, next.outLen / 8 });

            if (spare > 0 && span > 0)
                nextFade = std::min (nextFade, (std::int64_t) std::llround (
                    (double) spare * (double) segment.outLen / (double) span));
            else
                nextFade = 0;

            if (nextFade >= 8)
            {
                extra = std::min (spare, (std::int64_t) std::llround (
                    (double) span * (double) nextFade / (double) segment.outLen));

                if (extra <= 0)
                    nextFade = 0;
            }
            else
            {
                nextFade = 0;
            }
        }

        if (fade > 0)
        {
            const auto at = (std::size_t) segment.outPos;
            oldLeft.assign (output->left.begin() + (std::ptrdiff_t) at,
                            output->left.begin() + (std::ptrdiff_t) (at + (std::size_t) fade));
            oldRight.assign (output->right.begin() + (std::ptrdiff_t) at,
                             output->right.begin() + (std::ptrdiff_t) (at + (std::size_t) fade));
        }

        if (! renderSegment (input, segment.from, segment.to + extra, *output,
                             segment.outPos, segment.outLen + nextFade,
                             sampleRate, transposeSemitones))
            return nullptr;

        for (std::int64_t k = 0; k < fade; ++k)
        {
            const auto at = (std::size_t) (segment.outPos + k);
            const auto wIn = (float) (k + 1) / (float) fade;
            const auto wOld = 1.0f - wIn;

            output->left[at] = wIn * output->left[at] + wOld * oldLeft[(std::size_t) k];
            output->right[at] = wIn * output->right[at] + wOld * oldRight[(std::size_t) k];
        }

        fade = nextFade;
    }

    return output;
}

std::vector<model::WarpMarker> anchorsFromTransients (
    const std::vector<std::int64_t>& contentPositions, double ratio,
    const std::vector<model::WarpMarker>& current, std::int64_t gridSamples,
    std::size_t maxAnchors)
{
    std::vector<model::WarpMarker> anchors;

    if (gridSamples <= 0 || ! std::isfinite (ratio) || ratio <= 0.0
        || ! validMarkers (current) || maxAnchors == 0)
        return anchors;

    auto positions = contentPositions;
    std::sort (positions.begin(), positions.end());

    std::int64_t lastContent = 0;
    std::int64_t lastSource = -1;

    for (const auto content : positions)
    {
        if (content <= 0)
            continue;

        // Nearest grid line, in content samples. Integer maths keeps the
        // snapping stable for long files.
        const auto snapped = ((content + gridSamples / 2) / gridSamples) * gridSamples;

        if (snapped <= lastContent)
            continue;

        const auto source = warpSourceForContent (content, ratio, current);

        if (source <= lastSource)
            continue;

        anchors.push_back ({ source, snapped });
        lastContent = snapped;
        lastSource = source;

        if (anchors.size() >= maxAnchors)
            break;
    }

    return anchors;
}

bool markersRenderable (std::int64_t inputSamples, double ratio,
                        const std::vector<model::WarpMarker>& markers,
                        double sampleRate)
{
    if (inputSamples <= 0 || ! validMarkers (markers)
        || ! std::isfinite (sampleRate) || sampleRate <= 0.0)
        return false;

    if (markers.empty())
        return minWarpInputSamples (ratio, sampleRate) <= inputSamples;

    std::int64_t prevSource = 0;
    std::int64_t prevContent = 0;

    for (const auto& marker : markers)
    {
        const auto sourceSpan = marker.source - prevSource;
        const auto contentSpan = marker.content - prevContent;

        if (sourceSpan <= 0 || contentSpan <= 0 || marker.source > inputSamples)
            return false;

        if (minWarpInputSamples ((double) contentSpan / (double) sourceSpan, sampleRate)
            > sourceSpan)
            return false;

        prevSource = marker.source;
        prevContent = marker.content;
    }

    const auto tailSource = inputSamples - prevSource;
    return tailSource <= 0
        || minWarpInputSamples (ratio, sampleRate) <= tailSource;
}

std::int64_t minWarpInputSamples (double ratio, double sampleRate)
{
    if (! std::isfinite (ratio) || ratio <= 0.0
        || ! std::isfinite (sampleRate) || sampleRate <= 0.0)
        return std::numeric_limits<std::int64_t>::max();

    signalsmith::stretch::SignalsmithStretch<float> stretch;
    stretch.presetDefault (2, (float) sampleRate);

    // `exact` derives its rate from the actual buffer lengths; this is the
    // same query at the nominal rate, plus two samples of slack for the
    // rounding of that rate.
    const auto seekLength = (double) stretch.outputSeekLength ((float) (1.0 / ratio));

    return (std::int64_t) std::ceil (seekLength) + 2;
}

} // namespace phree::m3
