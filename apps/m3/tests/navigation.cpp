// Moving the playhead with the arrow keys.

#include "RangeEdit.h"
#include "Test.h"

#include <cmath>
#include <cstdint>

using namespace phree::m3;

PHREE_TEST (arrow_keys_step_from_line_to_line)
{
    REQUIRE_EQ (stepOnGrid (0, 100.0, 1), (std::int64_t) 100);
    REQUIRE_EQ (stepOnGrid (100, 100.0, 1), (std::int64_t) 200);
    REQUIRE_EQ (stepOnGrid (200, 100.0, -1), (std::int64_t) 100);
}

PHREE_TEST (from_between_two_lines_the_step_lands_on_the_next_line)
{
    REQUIRE_EQ (stepOnGrid (150, 100.0, 1), (std::int64_t) 200);
    REQUIRE_EQ (stepOnGrid (150, 100.0, -1), (std::int64_t) 100);
}

PHREE_TEST (a_step_never_goes_before_the_start)
{
    REQUIRE_EQ (stepOnGrid (0, 100.0, -1), (std::int64_t) 0);
    REQUIRE_EQ (stepOnGrid (40, 100.0, -1), (std::int64_t) 0);
}

// A beat of 23414.634 samples never lands on a whole sample: the rounding left by
// the last press must not count as "between lines", or a press moves half as far.
PHREE_TEST (a_fractional_grid_does_not_stall_on_rounding)
{
    const double step = 23414.634146341;
    std::int64_t position = 0;

    for (int press = 1; press <= 1000; ++press)
    {
        position = stepOnGrid (position, step, 1);
        REQUIRE_EQ (position, (std::int64_t) std::llround ((double) press * step));
    }

    for (int press = 999; press >= 0; --press)
    {
        position = stepOnGrid (position, step, -1);
        REQUIRE_EQ (position, (std::int64_t) std::llround ((double) press * step));
    }
}

PHREE_TEST (a_step_of_nothing_leaves_the_playhead_alone)
{
    REQUIRE_EQ (stepOnGrid (500, 0.0, 1), (std::int64_t) 500);
    REQUIRE_EQ (stepOnGrid (500, -1.0, -1), (std::int64_t) 500);
}
