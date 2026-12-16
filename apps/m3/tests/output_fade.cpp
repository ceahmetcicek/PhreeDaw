// The dip while the engine is replaced: no step big enough to click, silence
// reported only once it is real, and no effect at all on normal playback.

#include "OutputFade.h"
#include "Test.h"

#include <cmath>
#include <vector>

using namespace phree::m3;

PHREE_TEST (an_open_fade_leaves_the_output_untouched)
{
    OutputFade fade;
    std::vector<float> left (512, 0.73f), right (512, -0.21f);

    fade.process (left.data(), right.data(), 512);

    for (int i = 0; i < 512; ++i)
    {
        REQUIRE (left[(std::size_t) i] == 0.73f);
        REQUIRE (right[(std::size_t) i] == -0.21f);
    }
}

PHREE_TEST (a_fade_out_ramps_without_a_step_and_then_reports_silence)
{
    OutputFade fade;
    fade.fadeOut();
    REQUIRE (! fade.isSilent());

    std::vector<float> left (OutputFade::rampSamples / 2, 1.0f), right (left);
    fade.process (left.data(), right.data(), (int) left.size());

    // Half way down: not silent yet, however the blocks fall.
    REQUIRE (! fade.isSilent());

    float previous = 1.0f;

    for (const auto sample : left)
    {
        REQUIRE (std::abs (sample - previous) < 2.0f / (float) OutputFade::rampSamples);
        previous = sample;
    }

    std::vector<float> rest (OutputFade::rampSamples, 1.0f), restRight (rest);
    fade.process (rest.data(), restRight.data(), (int) rest.size());

    REQUIRE (fade.isSilent());
    REQUIRE (rest.back() == 0.0f);
}

PHREE_TEST (a_fade_in_comes_back_to_exactly_the_signal)
{
    OutputFade fade;
    fade.fadeOut();

    std::vector<float> block (OutputFade::rampSamples + 16, 1.0f);
    fade.process (block.data(), nullptr, (int) block.size());
    REQUIRE (fade.isSilent());

    fade.fadeIn();

    std::vector<float> up (OutputFade::rampSamples + 16, 0.5f);
    fade.process (up.data(), nullptr, (int) up.size());

    REQUIRE (up.front() < 0.01f);
    REQUIRE (up.back() == 0.5f);

    // Open again: back to the untouched path.
    std::vector<float> after (64, 0.31f);
    fade.process (after.data(), nullptr, 64);
    REQUIRE (after[0] == 0.31f);
    REQUIRE (after[63] == 0.31f);
}

PHREE_TEST (a_second_fade_out_waits_for_its_own_silence)
{
    OutputFade fade;
    std::vector<float> block (OutputFade::rampSamples + 16, 1.0f);

    fade.fadeOut();
    fade.process (block.data(), nullptr, (int) block.size());
    REQUIRE (fade.isSilent());

    fade.fadeIn();
    fade.process (block.data(), nullptr, (int) block.size());

    // The answer from the last fade must not count for this one.
    fade.fadeOut();
    REQUIRE (! fade.isSilent());
}
