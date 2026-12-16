// Audio repair (ADR 0099): the noise print is subtracted from the whole
// buffer while a steady tone survives, and isolated spikes are rebuilt
// without touching a clean waveform.

#include "AudioRepair.h"

#include "Test.h"

#include <cmath>
#include <cstdint>
#include <vector>

using namespace phree::m3;

namespace
{
    constexpr double rate = 48000.0;
    constexpr double twoPi = 6.283185307179586476925286766559;

    struct Noise
    {
        std::uint32_t state = 0x12345678u;

        float next()
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return (float) ((double) state / 2147483648.0 - 1.0);
        }
    };

    [[nodiscard]] std::vector<float> toneWithNoise (std::size_t samples,
                                                   std::int64_t toneFrom,
                                                   std::int64_t toneTo,
                                                   double frequency,
                                                   float toneLevel,
                                                   float noiseLevel)
    {
        std::vector<float> data (samples);
        Noise noise;

        for (std::size_t i = 0; i < samples; ++i)
        {
            const auto index = (std::int64_t) i;
            const float tone = index >= toneFrom && index < toneTo
                                   ? toneLevel * (float) std::sin (twoPi * frequency
                                                                   * (double) index / rate)
                                   : 0.0f;
            data[i] = tone + noise.next() * noiseLevel;
        }

        return data;
    }

    [[nodiscard]] double rms (const std::vector<float>& data, std::size_t from, std::size_t to)
    {
        double sum = 0.0;

        for (auto i = from; i < to; ++i)
            sum += (double) data[i] * data[i];

        return std::sqrt (sum / (double) (to - from));
    }

    [[nodiscard]] std::vector<float> sine (std::size_t samples, double frequency, float level)
    {
        std::vector<float> data (samples);

        for (std::size_t i = 0; i < samples; ++i)
            data[i] = level * (float) std::sin (twoPi * frequency * (double) i / rate);

        return data;
    }
} // namespace

PHREE_TEST (audio_repair_denoise_removes_the_print_and_keeps_the_tone)
{
    constexpr std::size_t samples = 96000;   // 2 s
    const auto printEnd = (std::int64_t) (rate * 0.25);
    const auto toneStart = (std::int64_t) (rate * 0.5);
    const auto toneEnd = (std::int64_t) (rate * 1.5);

    auto audio = toneWithNoise (samples, toneStart, toneEnd, 440.0, 0.3f, 0.03f);
    const auto beforeNoise = rms (audio, 0, (std::size_t) printEnd);
    const auto beforeTone = rms (audio, 30000, 60000);
    std::vector<float> right;

    const auto report = denoiseWithNoisePrint (audio, right, rate, 0, printEnd, 1.0f);

    REQUIRE_MSG (report.applied, "a 0.25 s noise print should apply");
    REQUIRE_EQ (report.noisePrintSamples, (std::size_t) printEnd);

    const auto afterNoise = rms (audio, 0, (std::size_t) printEnd);
    const auto afterTone = rms (audio, 30000, 60000);

    REQUIRE_MSG (afterNoise < beforeNoise * 0.5,
                 "noise floor should drop at least 6 dB, before "
                     + std::to_string (beforeNoise) + " after " + std::to_string (afterNoise));
    REQUIRE_MSG (afterTone > beforeTone * 0.8 && afterTone < beforeTone * 1.2,
                 "the tone should stay within 2 dB, before "
                     + std::to_string (beforeTone) + " after " + std::to_string (afterTone));

    for (const auto sample : audio)
        REQUIRE (std::isfinite (sample));
}

PHREE_TEST (audio_repair_denoise_refuses_a_short_print)
{
    auto audio = toneWithNoise (4800, 0, 4800, 440.0, 0.3f, 0.03f);
    const auto before = audio;
    std::vector<float> right;

    const auto report = denoiseWithNoisePrint (audio, right, rate, 0, 200, 1.0f);

    REQUIRE (! report.applied);
    REQUIRE (audio == before);
}

PHREE_TEST (audio_repair_declick_rebuilds_isolated_spikes)
{
    auto audio = sine (16000, 220.0, 0.3f);
    const std::vector<std::size_t> clicks { 1000, 5000, 9000, 12000 };

    for (const auto index : clicks)
        audio[index] += 0.8f;

    std::vector<float> right;
    const auto report = declickSpikes (audio, right, 0, (std::int64_t) audio.size());

    REQUIRE_MSG (report.repairedRuns >= clicks.size(),
                 "expected at least one repaired run per click");
    REQUIRE (report.repairedSamples >= clicks.size());

    for (const auto index : clicks)
    {
        const auto expected = 0.3f * (float) std::sin (twoPi * 220.0 * (double) index / rate);
        REQUIRE_MSG (std::abs (audio[index] - expected) < 0.08f,
                     "click " + std::to_string (index) + " was not rebuilt");
    }
}

PHREE_TEST (audio_repair_declick_leaves_a_clean_sine_alone)
{
    auto audio = sine (16000, 220.0, 0.3f);
    const auto before = audio;
    std::vector<float> right;

    const auto report = declickSpikes (audio, right, 0, (std::int64_t) audio.size());

    REQUIRE_EQ (report.repairedRuns, std::size_t { 0 });
    REQUIRE (audio == before);
}

PHREE_TEST (audio_repair_declick_keeps_a_real_transient)
{
    auto audio = std::vector<float> (8000, 0.0f);

    // A short burst: much longer than the four-sample click limit.
    for (std::size_t i = 1000; i < 1060; ++i)
        audio[i] = 0.9f * (float) std::sin (twoPi * 900.0 * (double) i / rate);

    const auto before = audio;
    std::vector<float> right;
    const auto report = declickSpikes (audio, right, 0, (std::int64_t) audio.size());

    REQUIRE_EQ (report.repairedSamples, std::size_t { 0 });
    REQUIRE (audio == before);
}
