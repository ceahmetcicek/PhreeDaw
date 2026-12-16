#include "PitchCorrection.h"

#include <signalsmith-stretch/signalsmith-stretch.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace phree::m3
{

namespace
{
    constexpr long pitchSeed = 0x50495443;   // "PITC"
    constexpr int analysisSize = 2048;
    constexpr int analysisHop = 512;
    constexpr double twoPi = 6.283185307179586476925286766559;
    constexpr float minimumRms = 1.0e-4f;
    constexpr float minimumConfidence = 0.55f;
    constexpr double minimumSegmentSeconds = 0.05;
    constexpr double maximumCorrectionSemitones = 12.0;

    struct ScaleTable
    {
        const char* name;
        const char* label;
        int count;
        int intervals[7];
    };

    // Indexed by PitchScale minus one; chromatic is handled separately. The
    // unused slots stay zero so one fixed-size table can hold pentatonic and
    // seven-note scales without allocating.
    constexpr ScaleTable scaleTables[] = {
        { "major",           "Major",            7, { 0, 2, 4, 5, 7, 9, 11 } },
        { "natural minor",   "Natural minor",    7, { 0, 2, 3, 5, 7, 8, 10 } },
        { "harmonic minor",  "Harmonic minor",   7, { 0, 2, 3, 5, 7, 8, 11 } },
        { "melodic minor",   "Melodic minor",    7, { 0, 2, 3, 5, 7, 9, 11 } },
        { "pentatonic major", "Pentatonic major", 5, { 0, 2, 4, 7, 9, 0, 0 } },
        { "pentatonic minor", "Pentatonic minor", 5, { 0, 3, 5, 7, 10, 0, 0 } },
        { "dorian",          "Dorian",           7, { 0, 2, 3, 5, 7, 9, 10 } },
        { "phrygian",        "Phrygian",         7, { 0, 1, 3, 5, 7, 8, 10 } },
        { "lydian",          "Lydian",           7, { 0, 2, 4, 6, 7, 9, 11 } },
        { "mixolydian",      "Mixolydian",       7, { 0, 2, 4, 5, 7, 9, 10 } },
        { "locrian",         "Locrian",          7, { 0, 1, 3, 5, 6, 8, 10 } }
    };

    constexpr int scaleTableCount = (int) (sizeof (scaleTables) / sizeof (scaleTables[0]));

    struct Frame
    {
        std::int64_t start = 0;
        double midi = 0.0;
        bool voiced = false;
    };

    struct Segment
    {
        std::int64_t start = 0;
        std::int64_t end = 0;
        int target = 0;
        double offset = 0.0;
        bool corrected = false;
    };

    [[nodiscard]] double median (std::vector<double> values)
    {
        if (values.empty())
            return 0.0;

        const auto middle = values.size() / 2;
        std::nth_element (values.begin(), values.begin() + (std::ptrdiff_t) middle, values.end());
        const double upper = values[middle];

        if (values.size() % 2 != 0)
            return upper;

        const auto lowerIt = std::max_element (values.begin(),
                                              values.begin() + (std::ptrdiff_t) middle);
        return 0.5 * (*lowerIt + upper);
    }

    /// Normalised autocorrelation on one DC-free frame. The first strong peak
    /// is the period; taking the global maximum instead would pick the second
    /// period and report a note an octave down.
    [[nodiscard]] bool estimateFrame (const std::vector<float>& mono,
                                      std::int64_t start, double sampleRate,
                                      double& midi)
    {
        const auto length = (std::int64_t) mono.size();

        if (start < 0 || start + analysisSize > length || sampleRate <= 0.0)
            return false;

        std::array<float, analysisSize> frame {};
        double mean = 0.0;

        for (int i = 0; i < analysisSize; ++i)
            mean += (double) mono[(std::size_t) (start + i)];

        mean /= (double) analysisSize;

        double energy = 0.0;

        for (int i = 0; i < analysisSize; ++i)
        {
            // Rectangular, not Hann: a tapered window multiplies the
            // autocorrelation with its own falling triangular window and
            // biases the peak several cents sharp. The DC removal is what
            // keeps the zero-lag term from hiding the period.
            frame[(std::size_t) i] = (float) ((double) mono[(std::size_t) (start + i)] - mean);
            energy += (double) frame[(std::size_t) i] * frame[(std::size_t) i];
        }

        if (std::sqrt (energy / (double) analysisSize) < (double) minimumRms)
            return false;

        std::array<double, analysisSize + 1> prefix {};

        for (int i = 0; i < analysisSize; ++i)
            prefix[(std::size_t) (i + 1)] = prefix[(std::size_t) i]
                                          + (double) frame[(std::size_t) i] * frame[(std::size_t) i];

        const int minimumLag = std::max (16, (int) std::floor (sampleRate / 1500.0));
        const int maximumLag = std::min (analysisSize / 2 - 1,
                                         (int) std::ceil (sampleRate / 50.0));

        if (maximumLag <= minimumLag + 2)
            return false;

        std::vector<double> scores ((std::size_t) (maximumLag + 1), 0.0);
        double best = 0.0;
        int bestLag = 0;

        for (int lag = minimumLag; lag <= maximumLag; ++lag)
        {
            const auto count = analysisSize - lag;
            double correlation = 0.0;

            for (int i = 0; i < count; ++i)
                correlation += (double) frame[(std::size_t) i] * frame[(std::size_t) (i + lag)];

            const double first = prefix[(std::size_t) count];
            const double second = prefix[(std::size_t) analysisSize] - prefix[(std::size_t) lag];
            const double normaliser = std::sqrt (first * second);

            if (normaliser <= 1.0e-12)
                continue;

            const double score = correlation / normaliser;
            scores[(std::size_t) lag] = score;

            if (score > best)
            {
                best = score;
                bestLag = lag;
            }
        }

        if (best < (double) minimumConfidence || bestLag == 0)
            return false;

        // First local maximum that is close to the global one. The global one
        // is the fallback for a frame whose period peak is rounded away by the
        // integer lag grid.
        int chosen = 0;
        const double localThreshold = std::max ((double) minimumConfidence, best * 0.72);

        for (int lag = minimumLag + 1; lag < maximumLag; ++lag)
        {
            const double score = scores[(std::size_t) lag];

            if (score >= localThreshold
                && score >= scores[(std::size_t) (lag - 1)]
                && score >= scores[(std::size_t) (lag + 1)])
            {
                chosen = lag;
                break;
            }
        }

        if (chosen == 0)
            chosen = bestLag;

        double refined = (double) chosen;

        if (chosen > minimumLag && chosen < maximumLag)
        {
            const double previous = scores[(std::size_t) (chosen - 1)];
            const double current = scores[(std::size_t) chosen];
            const double next = scores[(std::size_t) (chosen + 1)];
            const double denominator = previous - 2.0 * current + next;

            if (std::abs (denominator) > 1.0e-12)
                refined += std::clamp (0.5 * (previous - next) / denominator, -0.5, 0.5);
        }

        const double frequency = sampleRate / refined;

        if (! std::isfinite (frequency) || frequency < 40.0 || frequency > 1500.0)
            return false;

        midi = 69.0 + 12.0 * std::log2 (frequency / 440.0);
        return std::isfinite (midi);
    }

    [[nodiscard]] const ScaleTable& scaleTableFor (PitchScale scale) noexcept
    {
        const int index = std::clamp ((int) scale - 1, 0, scaleTableCount - 1);
        return scaleTables[index];
    }

    [[nodiscard]] bool copyRange (const std::vector<float>& source,
                                  std::int64_t start, std::int64_t length,
                                  std::vector<float>& destination)
    {
        if (start < 0 || length <= 0
            || start + length > (std::int64_t) source.size())
            return false;

        destination.assign (source.begin() + (std::ptrdiff_t) start,
                            source.begin() + (std::ptrdiff_t) (start + length));
        return true;
    }
} // namespace

const char* pitchScaleName (PitchScale scale) noexcept
{
    return scale == PitchScale::chromatic ? "chromatic" : scaleTableFor (scale).name;
}

const char* pitchScaleLabel (PitchScale scale) noexcept
{
    return scale == PitchScale::chromatic ? "Chromatic" : scaleTableFor (scale).label;
}

int nearestPitchTarget (double midi, PitchScale scale, int root) noexcept
{
    if (scale == PitchScale::chromatic)
        return (int) std::llround (midi);

    root = ((root % 12) + 12) % 12;

    const auto& table = scaleTableFor (scale);
    const int base = (int) std::floor ((midi - (double) root) / 12.0) * 12 + root;
    int best = base;
    double bestDistance = std::numeric_limits<double>::max();

    for (int octave = -1; octave <= 1; ++octave)
    {
        for (int i = 0; i < table.count; ++i)
        {
            const int candidate = base + octave * 12 + table.intervals[i];
            const double distance = std::abs (midi - (double) candidate);

            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = candidate;
            }
        }
    }

    return best;
}

PitchCorrectionReport correctPitch (std::vector<float>& left, std::vector<float>& right,
                                    double sampleRate, std::int64_t from, std::int64_t to,
                                    PitchScale scale, int root, double strength)
{
    PitchCorrectionReport report;

    if (left.empty() || ! std::isfinite (sampleRate) || sampleRate <= 0.0
        || (! right.empty() && right.size() != left.size()))
    {
        report.why = "audio not loaded";
        return report;
    }

    if (! std::isfinite (strength))
        strength = 1.0;

    strength = std::clamp (strength, 0.0, 1.0);

    if (strength <= 0.0)
    {
        report.why = "strength is zero";
        return report;
    }

    const auto length = (std::int64_t) left.size();

    if (to <= from)
    {
        from = 0;
        to = length;
    }

    from = std::clamp<std::int64_t> (from, 0, length);
    to = std::clamp<std::int64_t> (to, from, length);

    if (to - from < (std::int64_t) analysisSize)
    {
        report.why = "select at least "
                     + std::to_string ((int) std::ceil (1000.0 * (double) analysisSize / sampleRate))
                     + " ms";
        return report;
    }

    // A mono source is analysed as one channel and rendered through the
    // stereo stretch API with a duplicated side; only `left` is kept.
    std::vector<float> mono ((std::size_t) (to - from), 0.0f);

    for (std::int64_t i = from; i < to; ++i)
    {
        const double value = right.empty()
            ? (double) left[(std::size_t) i]
            : 0.5 * ((double) left[(std::size_t) i] + (double) right[(std::size_t) i]);
        mono[(std::size_t) (i - from)] = (float) value;
    }

    std::vector<Frame> frames;
    const auto frameCount = 1 + (int) ((to - from - (std::int64_t) analysisSize)
                                       / (std::int64_t) analysisHop);

    frames.reserve ((std::size_t) frameCount);

    for (int i = 0; i < frameCount; ++i)
    {
        Frame frame;
        frame.start = from + (std::int64_t) i * (std::int64_t) analysisHop;

        if (estimateFrame (mono, frame.start - from, sampleRate, frame.midi))
            frame.voiced = true;

        frames.push_back (frame);
    }

    report.analysedFrames = (int) frames.size();

    if (frames.empty())
    {
        report.why = "not enough audio to analyse";
        return report;
    }

    // Smooth the measured pitch over five frames before quantising: vibrato
    // and one bad frame should not turn into a new target every 10 ms.
    std::vector<double> smoothed (frames.size(), 0.0);
    std::vector<bool> voiced (frames.size(), false);
    std::vector<int> targets (frames.size(), 0);

    for (std::size_t i = 0; i < frames.size(); ++i)
    {
        if (! frames[i].voiced)
            continue;

        std::vector<double> around;

        for (std::size_t j = (i >= 2 ? i - 2 : 0);
             j < std::min (frames.size(), i + 3); ++j)
        {
            if (frames[j].voiced)
                around.push_back (frames[j].midi);
        }

        if (around.empty())
            continue;

        const double value = median (std::move (around));
        const int target = nearestPitchTarget (value, scale, root);

        if (target < 24 || target > 96 || std::abs (value - (double) target) > 6.0)
            continue;

        smoothed[i] = value;
        targets[i] = target;
        voiced[i] = true;
    }

    // Split at every target change. A boundary starts at the frame whose
    // target differs, and the first/last edges are the selection edges.
    std::vector<Segment> segments;
    std::int64_t segmentStart = from;
    int currentTarget = voiced[0] ? targets[0] : 0;
    std::vector<double> segmentMidi;

    const auto closeSegment = [&] (std::int64_t end)
    {
        Segment segment;
        segment.start = segmentStart;
        segment.end = end;
        segment.target = currentTarget;

        if (currentTarget != 0 && ! segmentMidi.empty()
            && (double) (end - segmentStart) / sampleRate >= minimumSegmentSeconds)
        {
            const double measured = median (segmentMidi);
            const double difference = (double) currentTarget - measured;

            // A ten-cent deadband: an estimate a few cents off must not
            // rewrite a note that is already in tune. It is measured before
            // strength is applied, otherwise a half-strength correction would
            // silently drop deviations between 10 and 20 cents.
            segment.corrected = std::abs (difference) >= 0.10;
            segment.offset = std::clamp (difference * strength,
                                         -maximumCorrectionSemitones,
                                         maximumCorrectionSemitones);

            if (std::abs (segment.offset) < 0.005)
                segment.corrected = false;
        }

        segments.push_back (segment);
        segmentMidi.clear();
    };

    for (int i = 0; i < (int) frames.size(); ++i)
    {
        const int target = voiced[(std::size_t) i] ? targets[(std::size_t) i] : 0;

        if (i > 0 && target != currentTarget)
        {
            closeSegment (frames[(std::size_t) i].start);
            segmentStart = frames[(std::size_t) i].start;
            currentTarget = target;
        }

        if (target != 0)
            segmentMidi.push_back (frames[(std::size_t) i].midi);
    }

    closeSegment (to);

    report.segments = (int) segments.size();

    std::vector<double> cents;

    for (const auto& segment : segments)
    {
        if (! segment.corrected)
            continue;

        ++report.correctedSegments;
        cents.push_back (std::abs (segment.offset) * 100.0);
    }

    if (report.correctedSegments == 0)
    {
        report.why = "no steady pitch to correct";
        return report;
    }

    report.medianCents = median (std::move (cents));

    std::vector<float> monoRight;

    if (right.empty())
        monoRight = left;

    const auto& renderRight = right.empty() ? monoRight : right;

    // Each segment is rendered with `pad` of context on both sides; adjacent
    // windows overlap over 2 * pad and add up to one, so a boundary is a
    // crossfade rather than a click. Offline, so the extra allocations are
    // fine (the audio thread never sees this function).
    const auto pad = std::clamp<std::int64_t> (
        (std::int64_t) std::llround (sampleRate * 0.01), 64, 2048);

    std::vector<float> accumulatedLeft ((std::size_t) length, 0.0f);
    std::vector<float> accumulatedRight ((std::size_t) length, 0.0f);
    std::vector<float> weight ((std::size_t) length, 0.0f);

    for (const auto& segment : segments)
    {
        const auto renderStart = std::max (from, segment.start - pad);
        const auto renderEnd = std::min (to, segment.end + pad);
        const auto renderLength = renderEnd - renderStart;

        if (renderLength <= 0
            || renderLength > (std::int64_t) std::numeric_limits<int>::max())
            continue;

        std::vector<float> renderedLeft ((std::size_t) renderLength, 0.0f);
        std::vector<float> renderedRight ((std::size_t) renderLength, 0.0f);

        bool rendered = false;

        if (segment.corrected
            && renderStart + renderLength <= (std::int64_t) left.size()
            && renderStart + renderLength <= (std::int64_t) renderRight.size())
        {
            signalsmith::stretch::SignalsmithStretch<float> stretch (pitchSeed);
            stretch.presetDefault (2, (float) sampleRate);
            stretch.setTransposeSemitones ((float) segment.offset);

            const float* inputs[2] = { left.data() + (std::ptrdiff_t) renderStart,
                                       renderRight.data() + (std::ptrdiff_t) renderStart };
            float* outputs[2] = { renderedLeft.data(), renderedRight.data() };

            rendered = stretch.exact (inputs, (int) renderLength,
                                      outputs, (int) renderLength);
        }

        if (! rendered)
        {
            // An uncorrected segment is still part of the crossfade: without
            // it, a corrected neighbour would be divided by its fading weight
            // and cut to silence instead of blending back to the original.
            if (! copyRange (left, renderStart, renderLength, renderedLeft)
                || ! copyRange (renderRight, renderStart, renderLength, renderedRight))
                continue;
        }

        const auto fadeIn = segment.start > from;
        const auto fadeOut = segment.end < to;
        const auto fadeInStart = (double) (segment.start - pad);
        const auto fadeOutStart = (double) (segment.end - pad);

        for (std::int64_t i = 0; i < renderLength; ++i)
        {
            const auto position = renderStart + i;
            double gain = 1.0;

            if (fadeIn && position < segment.start + pad)
            {
                const double x = std::clamp ((double) position - fadeInStart,
                                             0.0, 2.0 * (double) pad);
                gain *= 0.5 - 0.5 * std::cos (twoPi * 0.5 * x / (double) (2 * pad));
            }

            if (fadeOut && position >= segment.end - pad)
            {
                const double x = std::clamp ((double) position - fadeOutStart,
                                             0.0, 2.0 * (double) pad);
                gain *= 0.5 + 0.5 * std::cos (twoPi * 0.5 * x / (double) (2 * pad));
            }

            const auto index = (std::size_t) position;
            accumulatedLeft[index] += renderedLeft[(std::size_t) i] * (float) gain;
            accumulatedRight[index] += renderedRight[(std::size_t) i] * (float) gain;
            weight[index] += (float) gain;
        }
    }

    for (auto i = from; i < to; ++i)
    {
        const auto index = (std::size_t) i;

        if (weight[index] <= 1.0e-5f)
            continue;

        left[index] = accumulatedLeft[index] / weight[index];

        if (! right.empty())
            right[index] = accumulatedRight[index] / weight[index];
    }

    for (auto i = from; i < to; ++i)
    {
        if (! std::isfinite (left[(std::size_t) i]))
            left[(std::size_t) i] = 0.0f;

        if (! right.empty() && ! std::isfinite (right[(std::size_t) i]))
            right[(std::size_t) i] = 0.0f;
    }

    report.applied = true;
    return report;
}

} // namespace phree::m3
