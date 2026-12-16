#pragma once

#include <juce_core/juce_core.h>

#include <string>
#include <vector>

namespace phree::m3
{

/// One factory preset of a stock audio effect. `state` is the "id=value\n"
/// text an insert stores; parameters left out keep their default.
struct EffectPreset
{
    juce::String name;
    std::string state;
};

/// Factory presets for module type `typeId` ("comp", "eq8", "reverb" ...).
/// Empty when the type has no presets.
[[nodiscard]] const std::vector<EffectPreset>& effectPresets (const std::string& typeId);

} // namespace phree::m3
