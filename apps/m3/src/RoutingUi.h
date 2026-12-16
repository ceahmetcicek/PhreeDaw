#pragma once

#include <phree/model/Project.h>

#include "M3Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace phree::m3
{

/// Linear send gain under `x` in `row`: 0 at the left edge, maxSendGain at the
/// right, squared so small values keep most of the travel. Shared by the mixer
/// strips and the arrangement track headers (ADR 0047).
[[nodiscard]] double sendGainForX (const juce::Rectangle<int>& row, int x);

/// Bar fill for a linear send gain: the inverse of sendGainForX.
[[nodiscard]] double sendBarFraction (double gain);

/// "off" or "-12.7 dB" for a linear send gain.
[[nodiscard]] juce::String sendGainLabel (double gain);

} // namespace phree::m3
