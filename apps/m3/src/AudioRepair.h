#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace phree::m3
{

/**
    Offline audio repair for a decoded clip buffer (ADR 0099).

    Both functions work on the buffer the clip currently plays, on the message
    thread, and allocate freely. Nothing here touches the audio thread.

    Denoise is spectral subtraction against a noise print: the caller selects
    a noise-only range, this measures its magnitude spectrum and attenuates
    every frame by that profile. Declick finds short, isolated spikes that a
    five-sample median cannot predict and interpolates them from the samples
    around them. Neither changes the buffer length or the sample rate.
*/

struct DenoiseReport
{
    bool applied = false;
    std::size_t noisePrintSamples = 0;
    float noiseBeforeDb = -120.0f;
    float noiseAfterDb = -120.0f;
};

/// `noiseStart .. noiseEnd` must name a range that is only noise; it becomes
/// the profile removed from the whole buffer. `strength` scales the profile
/// (1 = full subtraction, 0.5 = gentler). A mono buffer has an empty `right`.
[[nodiscard]] DenoiseReport denoiseWithNoisePrint (std::vector<float>& left,
                                                   std::vector<float>& right,
                                                   double sampleRate,
                                                   std::int64_t noiseStart,
                                                   std::int64_t noiseEnd,
                                                   float strength = 1.0f);

struct DeclickReport
{
    std::size_t repairedSamples = 0;
    std::size_t repairedRuns = 0;
};

/// Repairs isolated spikes in `from .. to` (whole buffer when empty). Longer
/// runs are left alone: they are transients, not clicks.
[[nodiscard]] DeclickReport declickSpikes (std::vector<float>& left,
                                           std::vector<float>& right,
                                           std::int64_t from,
                                           std::int64_t to);

} // namespace phree::m3
