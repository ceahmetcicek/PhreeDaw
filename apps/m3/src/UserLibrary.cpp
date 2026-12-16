#include "UserLibrary.h"

namespace phree::m3
{

juce::File userLibraryFolder (const juce::File& projectDirectory)
{
    return projectDirectory.getChildFile ("User Library");
}

bool ensureUserLibrary (const juce::File& library, juce::String& error)
{
    error.clear();

    if (library == juce::File())
    {
        error = "no User Library folder to create";
        return false;
    }

    for (const auto* name : { "Samples", "Kits" })
    {
        const auto folder = library.getChildFile (name);

        if (folder.isDirectory())
            continue;   // never touched: the user's material lives here

        // A file with that name is the user's too: say so instead of replacing
        // it, and leave everything else in place.
        if (folder.existsAsFile())
        {
            error = folder.getFullPathName() + " is a file, not a folder";
            return false;
        }

        const auto created = folder.createDirectory();

        if (! created.wasOk())
        {
            error = "could not create " + folder.getFullPathName();

            if (created.getErrorMessage().isNotEmpty())
                error += "  ·  " + created.getErrorMessage();

            return false;
        }
    }

    return true;
}

juce::File factoryPackFolder (const juce::File& bundled, const juce::File& library)
{
    // The install first: it belongs to the machine's PhreeDaw, and projects
    // saved against it point at its files.
    if (bundled != juce::File() && bundled.isDirectory())
        return bundled;

    if (library == juce::File())
        return {};

    const auto downloaded = library.getChildFile ("Factory Samples");
    return downloaded.isDirectory() ? downloaded : juce::File();
}

} // namespace phree::m3
