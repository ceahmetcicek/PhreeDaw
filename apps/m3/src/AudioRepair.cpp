#include "AudioRepair.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <limits>

namespace phree::m3
{

namespace
{
    constexpr int fftSize = 1024;
    constexpr int hopSize = 256;
    constexpr float minimumGain = 0.02f;   // about -34 dB of residual noise
    constexpr double twoPi = 6.283185307179586476925286766559;

    using Complex = std::complex<float>;

    /// In-place radix-2 Cooley-Tukey FFT. `inverse` includes the 1/N scale.
    void fft (std::vector<Complex>& values, bool inverse)
    {
        const auto n = (int) values.size();

        for (int i = 1, j = 0; i < n; ++i)
        {
            int bit = n >> 1;

            for (; (j & bit) != 0; bit >>= 1)
                j ^= bit;

            j ^= bit;

            if (i < j)
                std::swap (values[(std::size_t) i], values[(std::size_t) j]);
        }

        for (int length = 2; length <= n; length <<= 1)
        {
            const double angle = twoPi / (double) length * (inverse ? 1.0 : -1.0);
            const Complex step ((float) std::cos (angle), (float) std::sin (angle));

            for (int start = 0; start < n; start += length)
            {
                Complex weight (1.0f, 0.0f);

                for (int k = 0; k < length / 2; ++k)
                {
                    const auto even = values[(std::size_t) (start + k)];
                    const auto odd = values[(std::size_t) (start + k + length / 2)] * weight;
                    values[(std::size_t) (start + k)] = even + odd;
                    values[(std::size_t) (start + k + length / 2)] = even - odd;
                    weight *= step;
                }
            }
        }

        if (inverse)
            for (auto& value : values)
                value /= (float) n;
    }

    [[nodiscard]] std::vector<float> makeWindow()
    {
        std::vector<float> window ((std::size_t) fftSize);

        for (int i = 0; i < fftSize; ++i)
            window[(std::size_t) i] = (float) (0.5 - 0.5 * std::cos (twoPi * (double) i
                                                                   / (double) (fftSize - 1)));

        return window;
    }

    void analyseFrame (const std::vector<float>& data, std::int64_t start,
                       const std::vector<float>& window, std::vector<Complex>& spectrum)
    {
        const auto length = (std::int64_t) data.size();

        for (int i = 0; i < fftSize; ++i)
        {
            const auto index = start + i;
            const float sample = index >= 0 && index < length
                                     ? data[(std::size_t) index] : 0.0f;
            spectrum[(std::size_t) i] = Complex (sample * window[(std::size_t) i], 0.0f);
        }

        fft (spectrum, false);
    }

    [[nodiscard]] bool makeNoiseProfile (const std::vector<float>& data,
                                         std::int64_t start, std::int64_t end,
                                         const std::vector<float>& window,
                                         std::vector<float>& profile)
    {
        profile.assign ((std::size_t) (fftSize / 2 + 1), 0.0f);

        if (start < 0 || end > (std::int64_t) data.size() || end - start < fftSize)
            return false;

        int frames = 0;
        std::vector<Complex> spectrum ((std::size_t) fftSize);

        for (std::int64_t frame = start; frame + fftSize <= end; frame += hopSize)
        {
            analyseFrame (data, frame, window, spectrum);

            for (int k = 0; k <= fftSize / 2; ++k)
                profile[(std::size_t) k] += std::abs (spectrum[(std::size_t) k]);

            ++frames;
        }

        if (frames == 0)
            return false;

        const float scale = 1.0f / (float) frames;

        for (auto& value : profile)
            value *= scale;

        // A little smoothing keeps the subtraction from producing isolated
        // holes at single bins; it is the same profile for every frame.
        std::vector<float> smoothed = profile;

        for (int k = 0; k <= fftSize / 2; ++k)
        {
            const float previous = profile[(std::size_t) std::max (0, k - 1)];
            const float current = profile[(std::size_t) k];
            const float next = profile[(std::size_t) std::min (fftSize / 2, k + 1)];
            smoothed[(std::size_t) k] = (previous + 2.0f * current + next) * 0.25f;
        }

        profile = std::move (smoothed);
        return true;
    }

    [[nodiscard]] float rmsDb (const std::vector<float>& data, std::int64_t start,
                               std::int64_t end)
    {
        start = std::clamp<std::int64_t> (start, 0, (std::int64_t) data.size());
        end = std::clamp<std::int64_t> (end, start, (std::int64_t) data.size());

        if (end <= start)
            return -120.0f;

        double sum = 0.0;

        for (auto i = start; i < end; ++i)
            sum += (double) data[(std::size_t) i] * data[(std::size_t) i];

        const double rms = std::sqrt (sum / (double) (end - start));
        return (float) std::max (-120.0, 20.0 * std::log10 (std::max (rms, 1.0e-6)));
    }

    void processChannel (std::vector<float>& data,
                                       const std::vector<float>& noiseProfile,
                                       const std::vector<float>& window,
                                       float strength)
    {
        const auto length = (std::int64_t) data.size();
        std::vector<float> output ((std::size_t) length, 0.0f);
        std::vector<float> norm ((std::size_t) length, 0.0f);
        std::vector<Complex> spectrum ((std::size_t) fftSize);
        std::vector<float> gains ((std::size_t) (fftSize / 2 + 1));
        const auto frameCount = (length + hopSize - 1) / hopSize;

        for (std::int64_t frame = 0; frame < frameCount; ++frame)
        {
            const auto start = frame * hopSize;
            analyseFrame (data, start, window, spectrum);

            for (int k = 0; k <= fftSize / 2; ++k)
            {
                const float magnitude = std::abs (spectrum[(std::size_t) k]);
                const float noise = noiseProfile[(std::size_t) k] * strength;
                float gain = 1.0f;

                if (noise > 0.0f && magnitude > 0.0f)
                    gain = std::max (minimumGain, (magnitude - noise) / magnitude);

                gains[(std::size_t) k] = gain;
            }

            // Frequency smoothing on the gains themselves: a narrow notch at
            // one bin is audible as a whistle, a small neighbourhood is not.
            std::vector<float> smoothed = gains;

            for (int k = 0; k <= fftSize / 2; ++k)
            {
                const float previous = gains[(std::size_t) std::max (0, k - 1)];
                const float current = gains[(std::size_t) k];
                const float next = gains[(std::size_t) std::min (fftSize / 2, k + 1)];
                smoothed[(std::size_t) k] = previous * 0.25f + current * 0.5f + next * 0.25f;
            }

            gains = std::move (smoothed);

            for (int k = 0; k <= fftSize / 2; ++k)
            {
                const float gain = gains[(std::size_t) k];
                spectrum[(std::size_t) k] *= gain;

                if (k > 0 && k < fftSize / 2)
                    spectrum[(std::size_t) (fftSize - k)] *= gain;
            }

            fft (spectrum, true);

            for (int i = 0; i < fftSize; ++i)
            {
                const auto index = start + i;

                if (index < 0 || index >= length)
                    continue;

                const float windowValue = window[(std::size_t) i];
                output[(std::size_t) index] += spectrum[(std::size_t) i].real() * windowValue;
                norm[(std::size_t) index] += windowValue * windowValue;
            }
        }

        for (std::int64_t i = 0; i < length; ++i)
        {
            if (norm[(std::size_t) i] > 1.0e-4f)
                data[(std::size_t) i] = output[(std::size_t) i] / norm[(std::size_t) i];

            if (! std::isfinite (data[(std::size_t) i]))
                data[(std::size_t) i] = 0.0f;
        }

    }

    [[nodiscard]] float medianOfFive (std::array<float, 5> values)
    {
        std::sort (values.begin(), values.end());
        return values[2];
    }

    [[nodiscard]] std::size_t repairChannel (std::vector<float>& data,
                                             std::int64_t from, std::int64_t to,
                                             std::size_t& runs)
    {
        const auto length = (std::int64_t) data.size();

        if (length < 8)
            return 0;

        const auto first = std::max<std::int64_t> (2, from);
        const auto last = std::min<std::int64_t> (length - 2, to);

        if (last <= first)
            return 0;

        std::vector<float> residual ((std::size_t) length, 0.0f);

        for (auto i = first; i < last; ++i)
        {
            std::array<float, 5> window {
                data[(std::size_t) (i - 2)], data[(std::size_t) (i - 1)],
                data[(std::size_t) i], data[(std::size_t) (i + 1)],
                data[(std::size_t) (i + 2)]
            };

            residual[(std::size_t) i] = data[(std::size_t) i] - medianOfFive (window);
        }

        double sum = 0.0;

        for (auto i = first; i < last; ++i)
            sum += (double) std::abs (residual[(std::size_t) i]);

        const auto mean = (float) (sum / (double) (last - first));
        const float threshold = std::max (0.02f, 8.0f * mean);
        std::size_t repaired = 0;

        for (auto i = first; i < last;)
        {
            if (std::abs (residual[(std::size_t) i]) <= threshold)
            {
                ++i;
                continue;
            }

            auto end = i + 1;

            while (end < last && std::abs (residual[(std::size_t) end]) > threshold)
                ++end;

            const auto runLength = end - i;

            // A longer run is a transient (a hit, a consonant) rather than a
            // click; rebuilding it would smear the attack. A short run whose
            // two outside neighbours are far apart is a transient edge too:
            // a click sits on a locally smooth curve, while an attack does not.
            float peak = 0.0f;

            for (auto sample = i; sample < end; ++sample)
                peak = std::max (peak, std::abs (residual[(std::size_t) sample]));

            const float before = i > 0 ? data[(std::size_t) (i - 1)] : 0.0f;
            const float after = end < length ? data[(std::size_t) end] : before;
            const bool isolated = std::abs (after - before) <= peak * 0.1f;

            if (runLength <= 4 && isolated)
            {
                for (auto sample = i; sample < end; ++sample)
                {
                    const auto position = (float) (sample - i + 1) / (float) (runLength + 1);
                    data[(std::size_t) sample] = before + (after - before) * position;
                }

                repaired += (std::size_t) runLength;
                ++runs;
            }

            i = end;
        }

        return repaired;
    }
} // namespace

DenoiseReport denoiseWithNoisePrint (std::vector<float>& left, std::vector<float>& right,
                                     double sampleRate, std::int64_t noiseStart,
                                     std::int64_t noiseEnd, float strength)
{
    DenoiseReport report;

    if (left.empty() || sampleRate <= 0.0 || (! right.empty() && right.size() != left.size()))
        return report;

    const auto minimumNoise = std::max<std::int64_t> (
        fftSize, (std::int64_t) std::llround (sampleRate * 0.02));

    if (noiseEnd - noiseStart < minimumNoise)
        return report;

    strength = std::clamp (strength, 0.0f, 1.0f);

    if (! (strength > 0.0f))
        return report;

    const auto window = makeWindow();
    std::vector<float> leftProfile, rightProfile;

    if (! makeNoiseProfile (left, noiseStart, noiseEnd, window, leftProfile))
        return report;

    if (! right.empty() && ! makeNoiseProfile (right, noiseStart, noiseEnd, window, rightProfile))
        return report;

    report.noiseBeforeDb = rmsDb (left, noiseStart, noiseEnd);

    processChannel (left, leftProfile, window, strength);

    if (! right.empty())
        processChannel (right, rightProfile, window, strength);

    report.noiseAfterDb = rmsDb (left, noiseStart, noiseEnd);
    report.noisePrintSamples = noiseEnd - noiseStart;
    report.applied = true;
    return report;
}

DeclickReport declickSpikes (std::vector<float>& left, std::vector<float>& right,
                             std::int64_t from, std::int64_t to)
{
    DeclickReport report;

    if (left.empty() || (! right.empty() && right.size() != left.size()))
        return report;

    from = std::clamp<std::int64_t> (from, 0, (std::int64_t) left.size());
    to = std::clamp<std::int64_t> (to, from, (std::int64_t) left.size());

    if (to <= from)
        return report;

    report.repairedSamples = repairChannel (left, from, to, report.repairedRuns);

    if (! right.empty())
    {
        std::size_t rightRuns = 0;
        report.repairedSamples += repairChannel (right, from, to, rightRuns);
        report.repairedRuns += rightRuns;
    }

    return report;
}

} // namespace phree::m3
