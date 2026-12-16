#include "SessionSave.h"

#include <utility>

namespace phree::m3
{

namespace
{
    bool writeThroughTempFile (const juce::File& target, const juce::String& json)
    {
        if (! target.getParentDirectory().createDirectory())
            return false;

        // Write a sibling temp file, then swap it in, so a crash mid-write
        // never leaves a truncated project. Explicit "\n" keeps the JSON
        // stable.
        juce::TemporaryFile temp (target);

        return temp.getFile().replaceWithText (json, false, false, "\n")
            && temp.overwriteTargetFileWithTemporary();
    }
} // namespace

std::vector<juce::File> recoveryCandidates (const juce::File& target)
{
    std::vector<juce::File> candidates;

    if (target == juce::File())
        return candidates;

    candidates.push_back (juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("PhreeDaw")
                              .getChildFile (target.getFileName()));

    candidates.push_back (target.getSiblingFile (target.getFileNameWithoutExtension()
                                                 + ".recovery"
                                                 + target.getFileExtension()));

    return candidates;
}

SaveOutcome saveProjectJson (const juce::File& target, const juce::String& json)
{
    if (writeThroughTempFile (target, json))
        return { target, false };

    for (auto candidate : recoveryCandidates (target))
    {
        if (candidate == target)
            continue;

        if (writeThroughTempFile (candidate, json))
            return { std::move (candidate), true };
    }

    return {};
}

} // namespace phree::m3
