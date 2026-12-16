#include "SliceEdit.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace phree::m3
{

namespace
{
    /// -80 dBFS RMS. Anything quieter is silence, so a noise floor or a faded
    /// tail never produces markers.
    constexpr float silenceRms = 1.0e-4f;

    /// Flux below this is numerical noise even when the whole buffer is quiet.
    constexpr float minFlux = 1.0e-5f;
}

std::vector<std::int64_t> detectTransients (const float* mono, std::int64_t numSamples,
                                            double sampleRate, float sensitivity)
{
    std::vector<std::int64_t> onsets;

    if (mono == nullptr || numSamples <= 0 || ! std::isfinite (sampleRate) || sampleRate <= 0.0)
        return onsets;

    // One analysis frame per millisecond: the smallest gap the detector can
    // resolve, and short enough that a transient stays inside one frame.
    const auto frame = std::max<std::int64_t> (1, (std::int64_t) std::llround (sampleRate / 1000.0));
    const auto frameCount = (numSamples + frame - 1) / frame;

    std::vector<float> energy ((std::size_t) frameCount, 0.0f);

    for (std::int64_t f = 0; f < frameCount; ++f)
    {
        const auto from = f * frame;
        const auto to = std::min (numSamples, from + frame);
        double sum = 0.0;

        for (auto i = from; i < to; ++i)
        {
            const auto sample = (double) mono[(std::size_t) i];
            sum += sample * sample;
        }

        energy[(std::size_t) f] = (float) std::sqrt (sum / (double) (to - from));
    }

    // Positive flux: how much louder this frame is than the one before. A
    // second without signal forgets the previous level, so a quiet hit after
    // a long rest is still a full step.
    std::vector<float> flux ((std::size_t) frameCount, 0.0f);
    float peak = 0.0f;
    float previous = 0.0f;
    std::int64_t silentFrames = 0;
    bool longSilence = false;
    const auto silenceResetFrames = std::max<std::int64_t> (
        1, (std::int64_t) std::llround (sampleRate));

    for (std::int64_t f = 0; f < frameCount; ++f)
    {
        const auto level = energy[(std::size_t) f];

        if (level < silenceRms)
        {
            ++silentFrames;
            longSilence = longSilence || silentFrames >= silenceResetFrames;
        }
        else
        {
            if (longSilence)
                previous = 0.0f;

            longSilence = false;
            silentFrames = 0;
        }

        flux[(std::size_t) f] = std::max (0.0f, level - previous);
        peak = std::max (peak, flux[(std::size_t) f]);
        previous = level;
    }

    const auto amount = std::clamp (sensitivity, 0.0f, 1.0f);
    const auto threshold = std::max (minFlux, peak * (0.05f + 0.45f * (1.0f - amount)));

    // A marker is the local maximum of the flux, not every frame of an attack
    // ramp, and the frame itself must carry signal.
    std::int64_t lastOnset = std::numeric_limits<std::int64_t>::min();
    float lastFlux = 0.0f;

    for (std::int64_t f = 0; f < frameCount; ++f)
    {
        const auto value = flux[(std::size_t) f];

        if (energy[(std::size_t) f] < silenceRms || value < threshold)
            continue;

        const bool rises = f == 0 || value >= flux[(std::size_t) (f - 1)];
        const bool falls = f + 1 >= frameCount || value > flux[(std::size_t) (f + 1)];

        if (! rises || ! falls)
            continue;

        const auto at = f * frame;

        if (! onsets.empty() && at - lastOnset < frame)
        {
            if (value > lastFlux)
            {
                onsets.back() = at;
                lastOnset = at;
                lastFlux = value;
            }

            continue;
        }

        onsets.push_back (at);
        lastOnset = at;
        lastFlux = value;
    }

    return onsets;
}

std::vector<SliceSegment> planSlices (std::int64_t clipStart, std::int64_t clipOffset,
                                      std::int64_t clipLength,
                                      const std::vector<std::int64_t>& markers)
{
    std::vector<SliceSegment> segments;

    if (clipStart < 0 || clipOffset < 0 || clipLength <= 0)
        return segments;

    const auto clipEnd = clipStart + clipLength;
    const auto contentEnd = clipOffset + clipLength;

    std::vector<std::int64_t> points;
    points.reserve (markers.size());

    for (const auto marker : markers)
        if (marker > clipOffset && marker < contentEnd)
            points.push_back (marker);

    if (points.empty())
        return segments;

    std::sort (points.begin(), points.end());
    points.erase (std::unique (points.begin(), points.end()), points.end());

    auto cursorStart = clipStart;
    auto cursorOffset = clipOffset;

    for (const auto marker : points)
    {
        const auto at = clipStart + (marker - clipOffset);
        const auto length = at - cursorStart;

        if (length <= 0)
            continue;

        segments.push_back ({ cursorStart, length, cursorOffset });
        cursorStart = at;
        cursorOffset = marker;
    }

    if (clipEnd > cursorStart)
        segments.push_back ({ cursorStart, clipEnd - cursorStart, cursorOffset });

    if (segments.size() < 2)
        segments.clear();

    return segments;
}

} // namespace phree::m3
