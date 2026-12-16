#include "AutomationDraw.h"

#include <algorithm>
#include <map>

namespace phree::m3
{

std::vector<model::AutomationPoint> replaceAutomationSpan (
    const std::vector<model::AutomationPoint>& points,
    std::int64_t start, std::int64_t end,
    const std::vector<model::AutomationPoint>& stroke)
{
    if (start > end)
        std::swap (start, end);

    // Aynı örneğe iki nokta düşerse model doğrulaması reddeder (samples
    // strictly increasing), bu yüzden örnek numarası anahtardır ve fırça
    // değeri eski noktanın üzerine yazar.
    std::map<std::int64_t, model::AutomationPoint> merged;

    for (const auto& point : points)
        if (point.sample < start || point.sample > end)
            merged[point.sample] = point;

    for (auto point : stroke)
    {
        point.sample = std::max<std::int64_t> (0, point.sample);
        merged[point.sample] = point;
    }

    std::vector<model::AutomationPoint> result;
    result.reserve (merged.size());

    for (auto& entry : merged)
        result.push_back (entry.second);

    return result;
}

} // namespace phree::m3
