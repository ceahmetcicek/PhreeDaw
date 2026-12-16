#pragma once

#include <juce_core/juce_core.h>

#include <map>
#include <vector>

namespace phree::m3
{

/// One PhlySynth factory preset: values that differ from the defaults.
struct SynthPreset
{
    juce::String name;
    juce::String category;   // empty = the "Classics" group
    std::map<juce::String, float> values;
};

/// PhlySynth's factory list in its own order; the first is "Init".
[[nodiscard]] const std::vector<SynthPreset>& synthPresets();

/// Preset indices in the order the menu lists them: group by group. The arrows
/// step through this, so the next preset is the next one the user can see.
[[nodiscard]] std::vector<int> synthPresetMenuOrder();

} // namespace phree::m3
