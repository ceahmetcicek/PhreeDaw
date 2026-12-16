#pragma once

#include <juce_core/juce_core.h>
#include <utility>
#include <vector>

namespace phree::m3
{
    /// Applies the interface language by code ("en", "de", "tr").
    /// "en" clears the mappings; unknown codes default to English.
    void applyInterfaceLanguage (const juce::String& code);

    /// Returns the available interface languages as (code, native name) pairs:
    /// { { "en", "English" }, { "de", "Deutsch" }, { "tr", "Türkçe" } }.
    std::vector<std::pair<juce::String, juce::String>> interfaceLanguages();
}
