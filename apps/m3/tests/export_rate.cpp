// Export örnekleme oranı (ADR 0091): saf resample ve menü eşlemesi testleri.

#include "ExportFormat.h"

#include "Test.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <vector>

using namespace phree::m3;

namespace
{
    std::vector<float> constant (std::size_t frames, float value)
    {
        return std::vector<float> (frames, value);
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
} // namespace

PHREE_TEST (export_rate_identity_is_bit_identical)
{
    std::vector<float> left (1000), right (1000);

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        left[i] = std::sin ((float) i * 0.031f) * 0.7f;
        right[i] = std::cos ((float) i * 0.017f) * 0.3f;
    }

    std::vector<float> outLeft, outRight;
    resampleStereo (left, right, 48000.0, 48000.0, outLeft, outRight);

    REQUIRE (outLeft.size() == left.size());
    REQUIRE (outRight.size() == right.size());
    REQUIRE (std::memcmp (outLeft.data(), left.data(),
                          left.size() * sizeof (float)) == 0);
    REQUIRE (std::memcmp (outRight.data(), right.data(),
                          right.size() * sizeof (float)) == 0);
}

PHREE_TEST (export_rate_doubles_frames_from_48k_to_96k)
{
    const auto left = constant (1000, 0.5f);
    const auto right = constant (1000, -0.25f);
    std::vector<float> outLeft, outRight;

    resampleStereo (left, right, 48000.0, 96000.0, outLeft, outRight);

    REQUIRE (outLeft.size() == 2000);
    REQUIRE (outRight.size() == 2000);

    for (std::size_t i = 32; i + 32 < outLeft.size(); ++i)
    {
        REQUIRE_MSG (std::abs (outLeft[i] - 0.5f) <= 1e-3f,
                     "DC 0.5 bozuldu: " << outLeft[i]);
        REQUIRE_MSG (std::abs (outRight[i] + 0.25f) <= 1e-3f,
                     "DC -0.25 bozuldu: " << outRight[i]);
    }
}

PHREE_TEST (export_rate_44100_from_48000_keeps_duration)
{
    const auto left = constant (48000, 0.25f);
    const auto right = constant (48000, 0.25f);
    std::vector<float> outLeft, outRight;

    resampleStereo (left, right, 48000.0, 44100.0, outLeft, outRight);

    // 1.0 s: 48000 kare 48 kHz'de, 44100 kare 44.1 kHz'de.
    REQUIRE (outLeft.size() == 44100);
    REQUIRE (outRight.size() == 44100);
}

PHREE_TEST (export_rate_keeps_sine_frequency_and_amplitude)
{
    constexpr double fromRate = 48000.0;
    std::vector<float> left (4800), right (4800);

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        left[i] = (float) std::sin (2.0 * std::numbers::pi * 1000.0
                                    * (double) i / fromRate);
        right[i] = left[i];
    }

    std::vector<float> outLeft, outRight;
    resampleStereo (left, right, fromRate, 96000.0, outLeft, outRight);

    REQUIRE (outLeft.size() == 9600);
    REQUIRE (outRight.size() == 9600);

    // 1 kHz, 0.1 s: 100 tam tur, 200 sıfır geçişi.
    const int crossings = zeroCrossings (outLeft);
    REQUIRE_MSG (std::abs (crossings - 200) <= 2,
                 "sıfır geçişi " << crossings << ", beklenen 200");

    float peak = 0.0f;

    for (std::size_t i = 32; i + 32 < outLeft.size(); ++i)
        peak = std::max (peak, std::abs (outLeft[i]));

    REQUIRE_MSG (std::abs (peak - 1.0f) <= 0.02f, "tepe genlik " << peak);
}

PHREE_TEST (export_rate_silence_stays_silent)
{
    const auto left = constant (512, 0.0f);
    const auto right = constant (512, 0.0f);
    std::vector<float> outLeft, outRight;

    resampleStereo (left, right, 48000.0, 96000.0, outLeft, outRight);

    REQUIRE (outLeft.size() == 1024);
    REQUIRE (outRight.size() == 1024);

    for (const float sample : outLeft)
        REQUIRE (sample == 0.0f);

    for (const float sample : outRight)
        REQUIRE (sample == 0.0f);
}

PHREE_TEST (export_rate_empty_or_bad_arguments_return_empty)
{
    const std::vector<float> empty;
    const auto left = constant (16, 0.5f);
    std::vector<float> outLeft, outRight;

    resampleStereo (empty, empty, 48000.0, 96000.0, outLeft, outRight);
    REQUIRE (outLeft.empty());
    REQUIRE (outRight.empty());

    resampleStereo (left, left, 0.0, 96000.0, outLeft, outRight);
    REQUIRE (outLeft.empty());
    REQUIRE (outRight.empty());

    resampleStereo (left, left, 48000.0, 0.0, outLeft, outRight);
    REQUIRE (outLeft.empty());
    REQUIRE (outRight.empty());

    resampleStereo (left, left, -48000.0, 96000.0, outLeft, outRight);
    REQUIRE (outLeft.empty());
    REQUIRE (outRight.empty());

    resampleStereo (left, left, 48000.0, -96000.0, outLeft, outRight);
    REQUIRE (outLeft.empty());
    REQUIRE (outRight.empty());

    resampleStereo (left, left, std::numeric_limits<double>::quiet_NaN(),
                    96000.0, outLeft, outRight);
    REQUIRE (outLeft.empty());
    REQUIRE (outRight.empty());

    resampleStereo (left, left, 48000.0,
                    std::numeric_limits<double>::quiet_NaN(), outLeft, outRight);
    REQUIRE (outLeft.empty());
    REQUIRE (outRight.empty());
}

PHREE_TEST (export_rate_maps_menu_values)
{
    REQUIRE (exportRateHz (ExportRate::device, 44100) == 44100);
    REQUIRE (exportRateHz (ExportRate::device, 96000) == 96000);
    REQUIRE (exportRateHz (ExportRate::hz44100, 48000) == 44100);
    REQUIRE (exportRateHz (ExportRate::hz48000, 44100) == 48000);
    REQUIRE (exportRateHz (ExportRate::hz88200, 48000) == 88200);
    REQUIRE (exportRateHz (ExportRate::hz96000, 48000) == 96000);
    REQUIRE (exportRateHz (ExportRate::hz192000, 48000) == 192000);

    REQUIRE (exportRateFromHz (0) == ExportRate::device);
    REQUIRE (exportRateFromHz (-1) == ExportRate::device);
    REQUIRE (exportRateFromHz (12345) == ExportRate::device);
    REQUIRE (exportRateFromHz (44100) == ExportRate::hz44100);
    REQUIRE (exportRateFromHz (48000) == ExportRate::hz48000);
    REQUIRE (exportRateFromHz (88200) == ExportRate::hz88200);
    REQUIRE (exportRateFromHz (96000) == ExportRate::hz96000);
    REQUIRE (exportRateFromHz (192000) == ExportRate::hz192000);

    // Gidiş-dönüş yalnız açık oranlarda tanımlıdır (device cihaz oranına bağlı).
    for (const auto rate : { ExportRate::hz44100, ExportRate::hz48000,
                             ExportRate::hz88200, ExportRate::hz96000,
                             ExportRate::hz192000 })
        REQUIRE (exportRateFromHz (exportRateHz (rate, 48000)) == rate);
}
