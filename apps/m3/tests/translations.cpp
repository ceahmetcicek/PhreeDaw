#include "Test.h"
#include "Translations.h"
#include "PhreeM3Assets.h"

#include <juce_core/juce_core.h>

#include <iostream>
#include <regex>
#include <set>
#include <string>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{

std::set<std::string> extractPlaceholders (const std::string& str)
{
    std::set<std::string> tokens;
    std::size_t pos = 0;
    while ((pos = str.find ('{', pos)) != std::string::npos)
    {
        const auto end = str.find ('}', pos);
        if (end == std::string::npos)
            break;
        tokens.insert (str.substr (pos, end - pos + 1));
        pos = end + 1;
    }
    return tokens;
}

struct LangEntry
{
    std::string rawKey;
    std::string rawValue;
};

std::vector<LangEntry> parseLangFile (const juce::File& file)
{
    std::vector<LangEntry> entries;
    const auto content = file.loadFileAsString();
    const auto lines = juce::StringArray::fromLines (content);
    for (const auto& line : lines)
    {
        auto trimmed = line.trim();
        if (trimmed.startsWithChar ('"'))
        {
            const auto firstQuote = trimmed.indexOfChar ('"');
            int secondQuote = -1;
            juce::juce_wchar lastChar = 0;
            for (int i = firstQuote + 1; i < trimmed.length(); ++i)
            {
                if (trimmed[i] == '"' && lastChar != '\\')
                {
                    secondQuote = i;
                    break;
                }
                lastChar = trimmed[i];
            }
            if (secondQuote < 0)
                continue;

            const auto equals = trimmed.indexOfChar (secondQuote, '=');
            if (equals < 0)
                continue;

            const auto thirdQuote = trimmed.indexOfChar (equals, '"');
            if (thirdQuote < 0)
                continue;

            int fourthQuote = -1;
            lastChar = 0;
            for (int i = thirdQuote + 1; i < trimmed.length(); ++i)
            {
                if (trimmed[i] == '"' && lastChar != '\\')
                {
                    fourthQuote = i;
                    break;
                }
                lastChar = trimmed[i];
            }
            if (fourthQuote < 0)
                continue;

            entries.push_back ({
                trimmed.substring (firstQuote + 1, secondQuote).toStdString(),
                trimmed.substring (thirdQuote + 1, fourthQuote).toStdString()
            });
        }
    }
    return entries;
}

} // namespace

PHREE_TEST (translations_mechanism_and_completeness)
{
    // Verify interface languages list
    const auto langs = interfaceLanguages();
    REQUIRE_EQ ((int) langs.size(), 3);
    REQUIRE_EQ (langs[0].first, juce::String ("en"));
    REQUIRE_EQ (langs[0].second, juce::String ("English"));
    REQUIRE_EQ (langs[1].first, juce::String ("de"));
    REQUIRE_EQ (langs[1].second, juce::String ("Deutsch"));
    REQUIRE_EQ (langs[2].first, juce::String ("tr"));
    REQUIRE_EQ (langs[2].second, juce::String ("Türkçe"));

    // Verify embedded binary assets
    REQUIRE (PhreeM3Assets::tr_txt != nullptr);
    REQUIRE (PhreeM3Assets::tr_txtSize > 0);
    REQUIRE (PhreeM3Assets::de_txt != nullptr);
    REQUIRE (PhreeM3Assets::de_txtSize > 0);

    juce::LocalisedStrings binTr (juce::String::fromUTF8 (PhreeM3Assets::tr_txt, PhreeM3Assets::tr_txtSize), false);
    REQUIRE_EQ (binTr.getLanguageName(), juce::String ("Turkish"));
    juce::LocalisedStrings binDe (juce::String::fromUTF8 (PhreeM3Assets::de_txt, PhreeM3Assets::de_txtSize), false);
    REQUIRE_EQ (binDe.getLanguageName(), juce::String ("German"));

    // Collect all TRANS literals across all *.cpp and *.h in apps/m3/src
    juce::File srcDir (PHREE_M3_SRC_DIR);
    REQUIRE (srcDir.isDirectory());

    auto files = srcDir.findChildFiles (juce::File::findFiles, true, "*.cpp;*.h");
    REQUIRE (! files.isEmpty());

    std::regex transRegex (R"regex(TRANS\s*\(\s*"((?:[^"\\]|\\.)*)"(?:_u)?\s*\))regex");

    std::set<std::string> sourceRawKeys;
    for (const auto& file : files)
    {
        const auto content = file.loadFileAsString().toStdString();
        for (std::sregex_iterator it (content.begin(), content.end(), transRegex), end; it != end; ++it)
        {
            sourceRawKeys.insert ((*it)[1].str());
        }
    }
    REQUIRE (! sourceRawKeys.empty());

    // Check language files
    for (const auto& langCode : { "tr", "de" })
    {
        juce::File langFile = srcDir.getParentDirectory().getChildFile ("assets/lang").getChildFile (juce::String (langCode) + ".txt");
        REQUIRE (langFile.existsAsFile());

        const auto langContent = langFile.loadFileAsString();
        REQUIRE (! langContent.isEmpty());

        // File parses with juce::LocalisedStrings
        juce::LocalisedStrings localised (langContent, false);
        REQUIRE (localised.getLanguageName().isNotEmpty());
        REQUIRE (! localised.getCountryCodes().isEmpty());

        const auto entries = parseLangFile (langFile);
        std::set<std::string> fileRawKeys;

        for (const auto& entry : entries)
        {
            fileRawKeys.insert (entry.rawKey);

            // Placeholder check: every value contains exactly the {placeholders} of its key
            const auto keyTokens = extractPlaceholders (entry.rawKey);
            const auto valTokens = extractPlaceholders (entry.rawValue);
            REQUIRE (keyTokens == valTokens);
        }

        // Every key in source is present in the file
        for (const auto& key : sourceRawKeys)
        {
            const bool found = fileRawKeys.find (key) != fileRawKeys.end();
            if (! found)
                std::cout << "Missing key in " << langCode << ".txt: " << key << std::endl;
            REQUIRE (found);
        }

        // No key in the file is missing from the source
        for (const auto& key : fileRawKeys)
        {
            const bool found = sourceRawKeys.find (key) != sourceRawKeys.end();
            if (! found)
                std::cout << "Stray key in " << langCode << ".txt not in source: " << key << std::endl;
            REQUIRE (found);
        }
    }

    // Runtime switching and translation
    applyInterfaceLanguage ("tr");
    REQUIRE_EQ (TRANS ("Trim"), juce::String (juce::CharPointer_UTF8 ("K\xc4\xb1rp")));

    applyInterfaceLanguage ("de");
    REQUIRE_EQ (TRANS ("Trim"), juce::String ("Trimmen"));

    applyInterfaceLanguage ("en");
    REQUIRE_EQ (TRANS ("Trim"), juce::String ("Trim"));
}
