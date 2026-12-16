#pragma once

#include <juce_core/juce_core.h>

namespace phree::m3
{

/**
    The user's own folder (ADR 0079): `<Documents>/PhreeDaw/User Library`.

    The app creates it on launch and never touches what is in it again. The
    factory sample pack is a separate download that people extract into it, so
    its location is per-machine and is read from here.
*/
[[nodiscard]] juce::File userLibraryFolder (const juce::File& projectDirectory);

/**
    Creates `library` and its `Samples` / `Kits` subfolders when they are
    missing. An existing folder or file is never replaced or deleted.

    False with `error` when a folder could not be created (a file in the way,
    a read-only profile); the app then carries on without a library.
*/
[[nodiscard]] bool ensureUserLibrary (const juce::File& library, juce::String& error);

/**
    Where the factory pack is read from: `bundled` (the install next to the
    executable) when it exists — existing installs and the projects that point
    at their files keep working — otherwise `<library>/Factory Samples`, the
    download's place. Empty when neither exists: the app then has no factory
    content and simply carries on.
*/
[[nodiscard]] juce::File factoryPackFolder (const juce::File& bundled,
                                            const juce::File& library);

} // namespace phree::m3
