#include "Translations.h"
#include "PhreeM3Assets.h"

namespace phree::m3
{
    void applyInterfaceLanguage (const juce::String& code)
    {
        if (code == "tr")
        {
            auto strings = std::make_unique<juce::LocalisedStrings> (
                juce::String::createStringFromData (PhreeM3Assets::tr_txt, PhreeM3Assets::tr_txtSize),
                false);
            juce::LocalisedStrings::setCurrentMappings (strings.release());
        }
        else if (code == "de")
        {
            auto strings = std::make_unique<juce::LocalisedStrings> (
                juce::String::createStringFromData (PhreeM3Assets::de_txt, PhreeM3Assets::de_txtSize),
                false);
            juce::LocalisedStrings::setCurrentMappings (strings.release());
        }
        else
        {
            juce::LocalisedStrings::setCurrentMappings (nullptr);
        }
    }

    std::vector<std::pair<juce::String, juce::String>> interfaceLanguages()
    {
        return {
            { "en", "English" },
            { "de", "Deutsch" },
            { "tr", "Türkçe" }
        };
    }
}
