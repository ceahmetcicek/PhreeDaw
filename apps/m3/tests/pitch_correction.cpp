// Offline pitch correction (ADR 0102): a flat monophonic note is pulled to
// the nearest semitone, a note already in tune is left byte-identical, and a
// selection too short to analyse is refused.

#include "PitchCorrection.h"

#include "Test.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace phree::m3;

namespace
{
    constexpr double rate = 48000.0;
    constexpr double twoPi = 6.283185307179586476925286766559;

    [[nodiscard]] std::vector<float> sine (std::size_t samples, double frequency, float level)
    {
        std::vector<float> data (samples);

        for (std::size_t i = 0; i < samples; ++i)
            data[i] = level * (float) std::sin (twoPi * frequency * (double) i / rate);

        return data;
    }

    /// Rising zero crossings in the middle of the buffer: robust enough for a
    /// pitch-shifted sine and independent of its level or phase.
    [[nodiscard]] double measuredFrequency (const std::vector<float>& data,
                                            std::size_t from, std::size_t to)
    {
        int crossings = 0;

        for (std::size_t i = from + 1; i < to; ++i)
        {
            if (data[i - 1] < 0.0f && data[i] >= 0.0f)
                ++crossings;
        }

        return (double) crossings * rate / (double) (to - from);
    }
} // namespace

PHREE_TEST (pitch_correction_pulls_a_flat_note_to_the_semitone)
{
    auto audio = sine ((std::size_t) (rate * 1.0), 230.0, 0.35f);
    std::vector<float> right;

    const auto report = correctPitch (audio, right, rate, 0, (std::int64_t) audio.size());

    REQUIRE_MSG (report.applied, "a steady 230 Hz note should be corrected");
    REQUIRE (report.correctedSegments >= 1);

    const auto frequency = measuredFrequency (audio, (std::size_t) (rate * 0.25),
                                              (std::size_t) (rate * 0.85));

    // 230 Hz is 23 cents flat of A#3 (233.08 Hz); the output should land on
    // the semitone, not merely move somewhere.
    REQUIRE_MSG (std::abs (frequency - 233.08) < 3.0,
                 "expected 233.08 Hz, measured " + std::to_string (frequency));

    for (const auto sample : audio)
        REQUIRE (std::isfinite (sample));
}

PHREE_TEST (pitch_correction_leaves_an_in_tune_note_alone)
{
    auto audio = sine ((std::size_t) (rate * 1.0), 220.0, 0.35f);
    const auto before = audio;
    std::vector<float> right;

    const auto report = correctPitch (audio, right, rate, 0, (std::int64_t) audio.size());

    REQUIRE (! report.applied);
    REQUIRE (audio == before);
}

PHREE_TEST (pitch_correction_corrects_both_stereo_sides)
{
    auto left = sine ((std::size_t) (rate * 0.75), 230.0, 0.3f);
    auto right = left;

    const auto report = correctPitch (left, right, rate, 0, (std::int64_t) left.size());

    REQUIRE (report.applied);
    REQUIRE_EQ (left.size(), right.size());

    const auto frequency = measuredFrequency (left, (std::size_t) (rate * 0.2),
                                             (std::size_t) (rate * 0.6));
    REQUIRE_MSG (std::abs (frequency - 233.08) < 3.0,
                 "left channel did not reach the semitone: " + std::to_string (frequency));

    float maximumDifference = 0.0f;

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        REQUIRE (std::isfinite (left[i]));
        REQUIRE (std::isfinite (right[i]));
        maximumDifference = std::max (maximumDifference, std::abs (left[i] - right[i]));
    }

    // The two sides go through the same stretch instance but are not required
    // to stay bit-identical; anything below -60 dB is inaudible.
    REQUIRE_MSG (maximumDifference < 1.0e-3f,
                 "identical sides should stay close after correction, max diff "
                     + std::to_string (maximumDifference));
}

PHREE_TEST (pitch_correction_tracks_a_note_change)
{
    const auto half = (std::size_t) (rate * 0.6);
    auto audio = sine ((std::size_t) (rate * 1.2), 230.0, 0.35f);
    const auto second = sine (half, 290.0, 0.35f);

    for (std::size_t i = 0; i < half; ++i)
        audio[half + i] = second[i];

    std::vector<float> right;
    const auto report = correctPitch (audio, right, rate, 0, (std::int64_t) audio.size());

    REQUIRE (report.applied);
    REQUIRE_MSG (report.correctedSegments >= 2,
                 "two different notes should make two corrected segments, got "
                     + std::to_string (report.correctedSegments));

    const auto firstFrequency = measuredFrequency (audio, (std::size_t) (rate * 0.15),
                                                  (std::size_t) (rate * 0.45));
    const auto secondFrequency = measuredFrequency (audio, (std::size_t) (rate * 0.75),
                                                   (std::size_t) (rate * 1.05));

    REQUIRE_MSG (std::abs (firstFrequency - 233.08) < 3.0,
                 "first note: " + std::to_string (firstFrequency));
    REQUIRE_MSG (std::abs (secondFrequency - 293.66) < 3.0,
                 "second note: " + std::to_string (secondFrequency));
}

PHREE_TEST (pitch_correction_snaps_to_a_major_scale)
{
    auto audio = sine ((std::size_t) (rate * 1.0), 235.0, 0.35f);
    std::vector<float> right;

    const auto report = correctPitch (audio, right, rate, 0, (std::int64_t) audio.size(),
                                      PitchScale::major, 0);

    REQUIRE (report.applied);

    const auto frequency = measuredFrequency (audio, (std::size_t) (rate * 0.25),
                                              (std::size_t) (rate * 0.85));

    // 235 Hz is between A#3 and B3; B3 is in C major (246.94 Hz), A#3 is not.
    REQUIRE_MSG (std::abs (frequency - 246.94) < 3.0,
                 "expected C major B3, measured " + std::to_string (frequency));
}

PHREE_TEST (pitch_correction_honours_the_selected_root)
{
    // 260 Hz sits just under C4. C major would keep it on C; D major has no C,
    // so the nearest allowed note is B3 (246.94 Hz).
    auto audio = sine ((std::size_t) (rate * 1.0), 260.0, 0.35f);
    std::vector<float> right;

    const auto report = correctPitch (audio, right, rate, 0, (std::int64_t) audio.size(),
                                      PitchScale::major, 2);

    REQUIRE (report.applied);

    const auto frequency = measuredFrequency (audio, (std::size_t) (rate * 0.25),
                                              (std::size_t) (rate * 0.85));

    REQUIRE_MSG (std::abs (frequency - 246.94) < 3.0,
                 "expected D major B3, measured " + std::to_string (frequency));
}

PHREE_TEST (pitch_correction_scale_targets_match_the_mode)
{
    // C root. The test notes are the ones that distinguish each table from a
    // plain major / natural-minor scale; ties resolve to the lower candidate,
    // which is why B4 goes to Bb in natural minor and to B in harmonic minor.
    REQUIRE_EQ (nearestPitchTarget (71.0, PitchScale::harmonicMinor, 0), 71);
    REQUIRE_EQ (nearestPitchTarget (71.0, PitchScale::naturalMinor, 0), 70);
    REQUIRE_EQ (nearestPitchTarget (69.0, PitchScale::melodicMinor, 0), 69);
    REQUIRE_EQ (nearestPitchTarget (69.0, PitchScale::naturalMinor, 0), 68);
    REQUIRE_EQ (nearestPitchTarget (65.0, PitchScale::pentatonicMajor, 0), 64);
    REQUIRE_EQ (nearestPitchTarget (64.0, PitchScale::pentatonicMinor, 0), 63);
    REQUIRE_EQ (nearestPitchTarget (64.0, PitchScale::dorian, 0), 63);
    REQUIRE_EQ (nearestPitchTarget (62.0, PitchScale::phrygian, 0), 61);
    REQUIRE_EQ (nearestPitchTarget (65.0, PitchScale::lydian, 0), 64);
    REQUIRE_EQ (nearestPitchTarget (71.0, PitchScale::mixolydian, 0), 70);
    REQUIRE_EQ (nearestPitchTarget (62.0, PitchScale::locrian, 0), 61);

    REQUIRE (std::string (pitchScaleName (PitchScale::harmonicMinor)) == "harmonic minor");
    REQUIRE (std::string (pitchScaleLabel (PitchScale::pentatonicMinor)) == "Pentatonic minor");
}

PHREE_TEST (pitch_correction_snaps_to_harmonic_minor)
{
    // 500 Hz is 21 cents sharp of B4. B4 is in C harmonic minor; C natural
    // minor would pull the note to Bb4 or C5 instead.
    auto audio = sine ((std::size_t) (rate * 1.0), 500.0, 0.35f);
    std::vector<float> right;

    const auto report = correctPitch (audio, right, rate, 0, (std::int64_t) audio.size(),
                                      PitchScale::harmonicMinor, 0);

    REQUIRE (report.applied);

    const auto frequency = measuredFrequency (audio, (std::size_t) (rate * 0.25),
                                              (std::size_t) (rate * 0.85));

    REQUIRE_MSG (std::abs (frequency - 493.88) < 3.0,
                 "expected harmonic-minor B4, measured " + std::to_string (frequency));
}

PHREE_TEST (pitch_correction_half_strength_moves_halfway)
{
    // 230 Hz is 23 cents flat of A#3; at 50% the note should land halfway,
    // around 231.5 Hz rather than on 233.08 Hz.
    auto audio = sine ((std::size_t) (rate * 1.0), 230.0, 0.35f);
    std::vector<float> right;

    const auto report = correctPitch (audio, right, rate, 0, (std::int64_t) audio.size(),
                                      PitchScale::chromatic, 0, 0.5);

    REQUIRE (report.applied);

    const auto frequency = measuredFrequency (audio, (std::size_t) (rate * 0.25),
                                              (std::size_t) (rate * 0.85));

    REQUIRE_MSG (std::abs (frequency - 231.53) < 2.0,
                 "expected half-way 231.53 Hz, measured " + std::to_string (frequency));
}

PHREE_TEST (pitch_correction_zero_strength_leaves_the_clip_alone)
{
    auto audio = sine ((std::size_t) (rate * 1.0), 230.0, 0.35f);
    const auto before = audio;
    std::vector<float> right;

    const auto report = correctPitch (audio, right, rate, 0, (std::int64_t) audio.size(),
                                      PitchScale::chromatic, 0, 0.0);

    REQUIRE (! report.applied);
    REQUIRE (report.why == "strength is zero");
    REQUIRE (audio == before);
}

PHREE_TEST (pitch_correction_refuses_a_selection_too_short_to_analyse)
{
    auto audio = sine ((std::size_t) (rate * 0.5), 230.0, 0.3f);
    const auto before = audio;
    std::vector<float> right;

    const auto report = correctPitch (audio, right, rate, 0, 1000);

    REQUIRE (! report.applied);
    REQUIRE (audio == before);
    REQUIRE (! report.why.empty());
}
