#include "ProjectClose.h"

namespace phree::m3
{

ClosePromptChoice closePromptChoice (int alertResult) noexcept
{
    switch (alertResult)
    {
        case 1:  return ClosePromptChoice::save;
        case 2:  return ClosePromptChoice::dontSave;
        default: return ClosePromptChoice::cancel;
    }
}

bool hasUnsavedChanges (const std::string& current, const SaveBaseline& baseline)
{
    // No explicit save yet: whatever autosave wrote is not a document the user
    // asked to keep, so the project counts as unsaved, unless it is still the
    // fresh project nobody touched.
    if (! baseline.valid)
        return ! isUntouchedFreshProject (current, baseline);

    return current != baseline.bytes;
}

bool isUntouchedFreshProject (const std::string& current, const SaveBaseline& baseline)
{
    return ! baseline.valid && ! baseline.fresh.empty() && current == baseline.fresh;
}

bool restoreSavedBaseline (const juce::File& projectFile, const std::string& baselineBytes,
                           juce::String& error)
{
    error.clear();

    if (baselineBytes.empty())
    {
        error = "no saved version to go back to";
        return false;
    }

    if (projectFile == juce::File() || ! projectFile.existsAsFile())
    {
        error = "no project file at " + projectFile.getFullPathName();
        return false;
    }

    // What autosave left behind, kept so a failed write cannot lose it.
    const auto autosaved = projectFile.loadFileAsString();

    if (projectFile.replaceWithText (juce::String::fromUTF8 (baselineBytes.c_str())))
        return true;

    if (projectFile.loadFileAsString() != autosaved)
        (void) projectFile.replaceWithText (autosaved);

    error = "could not write " + projectFile.getFullPathName();
    return false;
}

bool untitledBundleIsRemovable (const juce::File& projectFile, const juce::File& projectsFolder,
                                const SaveBaseline& baseline)
{
    if (baseline.valid)
        return false;   // an explicit save made it a document

    if (projectFile == juce::File() || projectsFolder == juce::File())
        return false;

    const auto folder = projectFile.getParentDirectory();

    // Only `<projects>/<name>/<name>.phd`: a file anywhere else is the user's
    // choice of location and is never ours to delete.
    if (! projectFile.isAChildOf (projectsFolder)
        || folder.getParentDirectory() != projectsFolder)
        return false;

    if (! folder.isDirectory())
        return true;   // nothing was ever written: nothing to keep

    for (const auto& file : folder.findChildFiles (juce::File::findFiles, true, "*"))
        if (file != projectFile)
            return false;

    // An empty subfolder is still something the user made: a bundle that
    // holds one is not "nothing but the project file".
    if (! folder.findChildFiles (juce::File::findDirectories, true, "*").isEmpty())
        return false;

    return true;
}

bool removeUntitledBundle (const juce::File& projectFile, const juce::File& projectsFolder,
                           const SaveBaseline& baseline, juce::String& error)
{
    error.clear();

    if (! untitledBundleIsRemovable (projectFile, projectsFolder, baseline))
    {
        if (baseline.valid)
            return false;   // a saved project: nothing to remove

        if (projectFile != juce::File() && projectFile.isAChildOf (projectsFolder))
            error = "kept " + projectFile.getParentDirectory().getFullPathName()
                  + ": it holds more than the project file";

        return false;
    }

    const auto folder = projectFile.getParentDirectory();

    if (! folder.isDirectory())
        return true;

    if (! folder.deleteRecursively())
    {
        error = "could not remove " + folder.getFullPathName();
        return false;
    }

    return true;
}

} // namespace phree::m3
