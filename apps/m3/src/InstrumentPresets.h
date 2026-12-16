#pragma once

#include "SampleInstrument.h"

#include <optional>
#include <string>
#include <vector>

namespace phree::m3
{

/**
    Factory presets for the sample player (ADR 0055).

    A preset is a name and the settings struct the instrument stores, so loading
    one is the same text a knob move writes. Values are always set through
    setSamplerValue, which clamps them into the knob ranges: a bank entry cannot
    be out of range.
*/

/// A sampler preset shapes how the loaded file plays. It never moves where the
/// file plays from: start, end, root and the loop window stay at their
/// defaults, so a preset can be loaded over any file.
struct SamplerPreset
{
    std::string name;
    std::string category;   // One-Shot, Keys, Pad, Pluck, Bass, Lo-Fi
    SamplerSettings settings;
};

/// The Sampler bank, grouped by category in this order: One-Shot, Keys, Pad,
/// Pluck, Bass, Lo-Fi (four sounds each).
[[nodiscard]] const std::vector<SamplerPreset>& samplerPresets();

/// The settings a preset name stands for, or nothing when the bank has no such
/// name. Presets are resolved by name, never by index, so a reordered bank
/// cannot load the wrong sound from a saved drag description.
[[nodiscard]] std::optional<SamplerSettings> samplerPresetNamed (const std::string& name);

} // namespace phree::m3
