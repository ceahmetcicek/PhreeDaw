#include "ExportFormat.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace phree::m3
{

namespace
{
    constexpr int kHalfTaps = 16;             // 16 sağ + 16 sol tap
    constexpr int kTaps = kHalfTaps * 2;
    constexpr double kPi = std::numbers::pi;

    double sinc (double x) noexcept
    {
        if (std::abs (x) < 1e-12)
            return 1.0;

        const double scaled = kPi * x;
        return std::sin (scaled) / scaled;
    }

    float sampleAt (const std::vector<float>& samples, std::int64_t index) noexcept
    {
        if (index < 0 || index >= (std::int64_t) samples.size())
            return 0.0f;   // girişin dışı sıfır

        return samples[(std::size_t) index];
    }

    void resampleChannel (const std::vector<float>& in, double fromRate,
                          double toRate, std::vector<float>& out)
    {
        const auto frames = (std::size_t) std::llround ((double) in.size() * toRate / fromRate);
        out.assign (frames, 0.0f);

        const double step = fromRate / toRate;
        const double cutoff = 0.5 * std::min (1.0, toRate / fromRate);
        std::array<double, kTaps> weights {};

        for (std::size_t n = 0; n < frames; ++n)
        {
            const double position = (double) n * step;
            const auto base = (std::int64_t) std::floor (position);
            const double fraction = position - (double) base;

            double sum = 0.0;

            for (int i = 0; i < kTaps; ++i)
            {
                const int tap = i - kHalfTaps + 1;   // -15 .. 16
                const double distance = (double) tap - fraction;

                // Blackman penceresi ±16 örnek desteğiyle; uçlarda sıfıra iner.
                const double window = 0.42
                                    + 0.5 * std::cos (kPi * distance / kHalfTaps)
                                    + 0.08 * std::cos (2.0 * kPi * distance / kHalfTaps);

                weights[(std::size_t) i] = cutoff * sinc (cutoff * distance) * window;
                sum += weights[(std::size_t) i];
            }

            double value = 0.0;

            for (int i = 0; i < kTaps; ++i)
                value += weights[(std::size_t) i]
                       * (double) sampleAt (in, base + i - kHalfTaps + 1);

            // DC kazancını 1'de tut: pencere sinc'in toplamı tam 1 değildir.
            if (sum != 0.0)
                value /= sum;

            out[n] = (float) value;
        }
    }
} // namespace

int exportRateHz (ExportRate rate, int deviceRate) noexcept
{
    switch (rate)
    {
        case ExportRate::hz44100:  return 44100;
        case ExportRate::hz48000:  return 48000;
        case ExportRate::hz88200:  return 88200;
        case ExportRate::hz96000:  return 96000;
        case ExportRate::hz192000: return 192000;
        case ExportRate::device:   break;
    }

    return deviceRate;
}

ExportRate exportRateFromHz (int hz) noexcept
{
    switch (hz)
    {
        case 44100:  return ExportRate::hz44100;
        case 48000:  return ExportRate::hz48000;
        case 88200:  return ExportRate::hz88200;
        case 96000:  return ExportRate::hz96000;
        case 192000: return ExportRate::hz192000;
        default:     break;
    }

    return ExportRate::device;
}

void resampleStereo (const std::vector<float>& left,
                     const std::vector<float>& right,
                     double fromRate, double toRate,
                     std::vector<float>& outLeft,
                     std::vector<float>& outRight)
{
    outLeft.clear();
    outRight.clear();

    if (left.empty() || ! std::isfinite (fromRate) || ! std::isfinite (toRate)
        || fromRate <= 0.0 || toRate <= 0.0)
        return;

    // Cihaz oranı seçiliyken dosya bayt-birebir aynı kalmalı: hiç dokunma.
    if (fromRate == toRate)
    {
        outLeft = left;
        outRight = right;
        return;
    }

    resampleChannel (left, fromRate, toRate, outLeft);

    if (! right.empty())
        resampleChannel (right, fromRate, toRate, outRight);
}

} // namespace phree::m3
