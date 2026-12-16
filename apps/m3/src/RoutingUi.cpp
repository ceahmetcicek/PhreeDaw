#include "RoutingUi.h"

#include <algorithm>
#include <cmath>

namespace phree::m3
{

double sendGainForX (const juce::Rectangle<int>& row, int x)
{
    const double w = (double) std::max (1, row.getWidth());
    const double t = juce::jlimit (0.0, 1.0, (double) (x - row.getX()) / w);
    return model::maxSendGain * t * t;
}

double sendBarFraction (double gain)
{
    return std::sqrt (juce::jlimit (0.0, 1.0, gain / model::maxSendGain));
}

juce::String sendGainLabel (double gain)
{
    if (gain <= 0.0001)
        return "off"_u;

    const double db = 20.0 * std::log10 (gain);
    return (db > 0.0 ? "+" : "") + juce::String (db, 1) + " dB"_u;
}

} // namespace phree::m3
