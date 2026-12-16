// Otomasyon çizimi (ADR 0092): serbest fırça, çizdiği aralıktaki eski
// noktaları değiştirir; aralık dışına dokunmaz ve sonuç model için geçerli
// kalır.

#include "AutomationDraw.h"

#include "Test.h"

#include <algorithm>
#include <cstdint>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    model::AutomationPoint pointAt (std::int64_t sample, double value)
    {
        model::AutomationPoint point;
        point.sample = sample;
        point.value = value;
        return point;
    }

    void requireSamples (const std::vector<model::AutomationPoint>& points,
                         const std::vector<std::int64_t>& expected)
    {
        REQUIRE_EQ (points.size(), expected.size());

        for (std::size_t i = 0; i < expected.size(); ++i)
            REQUIRE_EQ (points[i].sample, expected[i]);
    }
}

PHREE_TEST (automation_draw_replaces_the_span_and_keeps_the_rest)
{
    const std::vector<model::AutomationPoint> points { pointAt (0, -6.0),
                                                       pointAt (100, -12.0),
                                                       pointAt (200, -3.0) };
    const std::vector<model::AutomationPoint> stroke { pointAt (50, -20.0),
                                                       pointAt (75, -18.0),
                                                       pointAt (150, -9.0) };

    const auto drawn = replaceAutomationSpan (points, 50, 150, stroke);

    requireSamples (drawn, { 0, 50, 75, 150, 200 });
    REQUIRE_EQ (drawn[0].value, -6.0);
    REQUIRE_EQ (drawn[1].value, -20.0);
    REQUIRE_EQ (drawn[2].value, -18.0);
    REQUIRE_EQ (drawn[3].value, -9.0);
    REQUIRE_EQ (drawn[4].value, -3.0);
}

PHREE_TEST (automation_draw_normalises_a_reversed_span)
{
    const std::vector<model::AutomationPoint> points { pointAt (0, 0.0),
                                                       pointAt (100, 0.5),
                                                       pointAt (300, 0.9) };
    const std::vector<model::AutomationPoint> stroke { pointAt (100, 0.25),
                                                       pointAt (200, 0.75) };

    const auto drawn = replaceAutomationSpan (points, 200, 50, stroke);

    requireSamples (drawn, { 0, 100, 200, 300 });
    REQUIRE_EQ (drawn[1].value, 0.25);
    REQUIRE_EQ (drawn[2].value, 0.75);
}

PHREE_TEST (automation_draw_keeps_one_point_per_sample)
{
    // Fırça geri dönerse aynı örneğe iki nokta düşer; son değer kazanır.
    const std::vector<model::AutomationPoint> points { pointAt (10, 0.1),
                                                       pointAt (20, 0.2) };
    const std::vector<model::AutomationPoint> stroke { pointAt (20, 0.4),
                                                       pointAt (20, 0.6) };

    const auto drawn = replaceAutomationSpan (points, 20, 20, stroke);

    REQUIRE_EQ (drawn.size(), (std::size_t) 2);
    REQUIRE_EQ (drawn[1].sample, (std::int64_t) 20);
    REQUIRE_EQ (drawn[1].value, 0.6);
}

PHREE_TEST (automation_draw_with_empty_stroke_clears_the_span)
{
    const std::vector<model::AutomationPoint> points { pointAt (0, 0.0),
                                                       pointAt (100, 0.5),
                                                       pointAt (200, 1.0) };

    const auto drawn = replaceAutomationSpan (points, 50, 150, {});

    requireSamples (drawn, { 0, 200 });
}

PHREE_TEST (automation_draw_clamps_negative_samples_and_stays_valid)
{
    const std::vector<model::AutomationPoint> stroke { pointAt (-25, 0.25),
                                                        pointAt (0, 0.5) };

    const auto drawn = replaceAutomationSpan ({}, -25, 0, stroke);

    REQUIRE_EQ (drawn.size(), (std::size_t) 1);
    REQUIRE_EQ (drawn[0].sample, (std::int64_t) 0);
    REQUIRE_EQ (drawn[0].value, 0.5);

    const model::AutomationLane lane { 1, "volume", drawn };
    REQUIRE (model::isValid (lane));
}
