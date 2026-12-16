#pragma once

#include <phree/dsp/SamplerNode.h>
#include <phree/model/AudioFile.h>
#include <phree/model/Clip.h>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace phree::m3
{

/**
    Offline tempo warp (ADR 0046). The rendered content of a warped audio clip
    is the file stretched by `originalBpm / projectTempo`, so a 120 BPM loop
    plays in time at the project tempo without changing pitch. All content
    positions (placement offset, loop, fades) are in the *rendered* buffer's
    samples; the model command that turns warp on rescales them.

    Threading: rendering happens on the message thread (AudioPool::sync);
    the audio thread only ever sees the immutable result through WarpBank.
*/
struct WarpKey
{
    model::AudioFileId file = 0;
    std::int32_t milliBpm = 0;      // clip's originalBpm * 1000, rounded
    std::int32_t milliTempo = 0;    // project tempo * 1000, rounded
    std::int32_t centsTranspose = 0;   // clip transpose * 100 (ADR 0065)
    std::int32_t milliStretch = 1000;  // clip stretch * 1000 (ADR 0094)
    std::uint64_t markersHash = 0;     // anchors (ADR 0094)

    friend auto operator<=> (const WarpKey&, const WarpKey&) = default;
};

/// One rendered content buffer plus its peak overview (same resolution for
/// every entry; the editor maps positions by ratio, so the spacing itself
/// does not matter).
struct WarpEntry
{
    std::shared_ptr<const dsp::SampleBuffer> buffer;
    std::vector<float> peaks;       // combined, for thumbnails
    std::vector<float> leftPeaks;
    std::vector<float> rightPeaks;  // empty when the source file is mono
};

using WarpBank = std::map<WarpKey, WarpEntry>;

/// The bank key a clip needs, or nullopt when the clip is not audio, or
/// plays the plain buffer exactly (no warp ratio and no transpose).
[[nodiscard]] std::optional<WarpKey> warpKeyFor (const model::Clip&, double projectTempo);

/// Content length multiplier for a warped clip:
/// `originalBpm / projectTempo * stretch` (ADR 0046, 0094).
[[nodiscard]] double warpRatio (const model::Clip&, double projectTempo) noexcept;

/// Content sample a source sample plays at, through the clip's anchors
/// (piecewise linear; before the first anchor and after the last one the
/// base `ratio` applies). Used by the editor to place and move anchors.
[[nodiscard]] std::int64_t warpContentForSource (std::int64_t source, double ratio,
                                                 const std::vector<model::WarpMarker>& markers) noexcept;

/// Inverse of `warpContentForSource`.
[[nodiscard]] std::int64_t warpSourceForContent (std::int64_t content, double ratio,
                                                 const std::vector<model::WarpMarker>& markers) noexcept;

/// Rendered content length in samples: the last anchor's content plus the
/// tail at `ratio`, or `round(inputSamples * ratio)` without anchors.
[[nodiscard]] std::int64_t warpedContentLength (std::int64_t inputSamples, double ratio,
                                                const std::vector<model::WarpMarker>& markers) noexcept;

/// Renders `input` at `ratio` samples per source sample (piecewise between
/// `markers`), pitch preserved. Message thread only; allocates. Returns null
/// when the input, a segment or the ratio is unusable (the stretcher needs a
/// fraction of a second per segment) — callers then fall back to the plain
/// buffer.
///
/// `crossfadeSamples` is the join overlap (ADR 0096); -1 picks the default
/// 4 ms at `sampleRate` and 0 disables the overlap. Only the offline renderer
/// uses anything but the default; the measurement test varies it to size the
/// default.
[[nodiscard]] std::shared_ptr<dsp::SampleBuffer> warpBuffer (const dsp::SampleBuffer& input,
                                                            double ratio,
                                                            double sampleRate,
                                                            double transposeSemitones = 0.0,
                                                            const std::vector<model::WarpMarker>& markers = {},
                                                            std::int64_t crossfadeSamples = -1);

/// Turns detected transients (content samples) into anchors snapped to
/// `gridSamples` (ADR 0095): the content side becomes the nearest grid line,
/// the source side is the inverse map of the detected position under the
/// current stretch. Positions that collapse onto the same grid cell, land at
/// 0 or move backwards are dropped; at most `maxAnchors` are kept. The result
/// replaces the clip's anchors rather than merging with them.
[[nodiscard]] std::vector<model::WarpMarker> anchorsFromTransients (
    const std::vector<std::int64_t>& contentPositions, double ratio,
    const std::vector<model::WarpMarker>& current, std::int64_t gridSamples,
    std::size_t maxAnchors = model::maxWarpMarkers);

/// True when every anchored segment is long enough for the stretcher, so an
/// anchor edit can be refused before the model is rescaled (ADR 0094).
[[nodiscard]] bool markersRenderable (std::int64_t inputSamples, double ratio,
                                      const std::vector<model::WarpMarker>& markers,
                                      double sampleRate);

/// Shortest input `warpBuffer` can render at `ratio`. The stretcher primes
/// itself from the input's last analysis window, so a shorter file has no
/// render at all. Enabling warp on such a clip would rescale the model while
/// playback fell back to the plain buffer, so the editor refuses it.
/// Message thread only; allocates the stretcher's working set.
[[nodiscard]] std::int64_t minWarpInputSamples (double ratio, double sampleRate);

} // namespace phree::m3
