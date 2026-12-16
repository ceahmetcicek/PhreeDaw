// The User Library (ADR 0079): the app creates Documents\PhreeDaw\User Library
// with Samples and Kits on launch and never touches what is in it again. The
// factory pack is a separate download read from the install or from that
// library, and only the install's copy stays absolute inside a project.

#include "ProjectMedia.h"
#include "UserLibrary.h"

#include "Test.h"

#include <juce_core/juce_core.h>

#include <phree/model/Commands.h>
#include <phree/model/UndoStack.h>

#include <memory>

using namespace phree;
using namespace phree::m3;

namespace
{
    juce::File makeScratchFolder()
    {
        // The build tree is writable from the test process; %TEMP% is not in
        // this checkout's sandbox. The other project tests do the same.
        auto root = juce::File::getCurrentWorkingDirectory()
                        .getNonexistentChildFile ("phree-user-library", "");

        const auto created = root.createDirectory();
        REQUIRE_MSG (created.wasOk(), created.getErrorMessage() + "  |  " + root.getFullPathName());
        return root;
    }
} // namespace

PHREE_TEST (user_library_is_created_without_touching_what_is_there)
{
    const auto root = makeScratchFolder();
    const auto library = userLibraryFolder (root);

    juce::String error;
    REQUIRE_MSG (ensureUserLibrary (library, error), error);
    REQUIRE (library.getChildFile ("Samples").isDirectory());
    REQUIRE (library.getChildFile ("Kits").isDirectory());

    // The user's own material: a second run must leave every byte alone.
    const auto mine = library.getChildFile ("Samples/my loop.wav");
    REQUIRE (mine.replaceWithText ("mine"));
    REQUIRE (library.getChildFile ("Kits/my kit.txt").replaceWithText ("kit"));

    error.clear();
    REQUIRE_MSG (ensureUserLibrary (library, error), error);
    REQUIRE_EQ (mine.loadFileAsString(), juce::String ("mine"));
    REQUIRE_EQ (library.getChildFile ("Kits/my kit.txt").loadFileAsString(),
                juce::String ("kit"));

    root.deleteRecursively();
}

PHREE_TEST (a_user_library_that_cannot_be_created_is_reported)
{
    const auto root = makeScratchFolder();

    // A file where the folder has to go: creation cannot succeed, and the
    // failure is reported instead of being swallowed.
    const auto blocked = root.getChildFile ("blocked");
    REQUIRE (blocked.replaceWithText ("not a folder"));

    juce::String error;
    REQUIRE (! ensureUserLibrary (blocked.getChildFile ("User Library"), error));
    REQUIRE (error.isNotEmpty());
    REQUIRE_EQ (blocked.loadFileAsString(), juce::String ("not a folder"));

    root.deleteRecursively();
}

PHREE_TEST (factory_pack_is_read_from_the_install_then_the_user_library)
{
    const auto root = makeScratchFolder();
    const auto bundled = root.getChildFile ("Factory Samples");
    const auto library = userLibraryFolder (root);
    const auto downloaded = library.getChildFile ("Factory Samples");

    // Neither there: no factory content, and nothing to fail over.
    REQUIRE (factoryPackFolder (bundled, library).getFullPathName().isEmpty());

    REQUIRE (downloaded.createDirectory());
    REQUIRE_EQ (factoryPackFolder (bundled, library).getFullPathName(),
                downloaded.getFullPathName());

    // The install wins while it is there: existing projects point at its files.
    REQUIRE (bundled.createDirectory());
    REQUIRE_EQ (factoryPackFolder (bundled, library).getFullPathName(),
                bundled.getFullPathName());

    root.deleteRecursively();
}

PHREE_TEST (user_library_pack_files_are_collected_into_the_project)
{
    const auto root = makeScratchFolder();
    const auto bundled = root.getChildFile ("Factory Samples");
    REQUIRE (bundled.createDirectory());

    const auto inInstall = bundled.getChildFile ("House/kick.wav");
    REQUIRE (inInstall.getParentDirectory().createDirectory());
    REQUIRE (inInstall.replaceWithText ("factory"));

    const auto library = userLibraryFolder (root);
    const auto downloaded = library.getChildFile ("Factory Samples");
    const auto inLibrary = downloaded.getChildFile ("Techno/rim.wav");
    REQUIRE (inLibrary.getParentDirectory().createDirectory());
    REQUIRE (inLibrary.replaceWithText ("downloaded"));

    const auto projectFile = root.getChildFile ("Song/Song.phd");
    REQUIRE (projectFile.getParentDirectory().createDirectory());

    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::AddAudioFile> (
                      model::AudioFile { 1, inLibrary.getFullPathName().toStdString(),
                                         100, 48000.0, 1 }),
                  project);
    undo.execute (std::make_unique<model::AddAudioFile> (
                      model::AudioFile { 2, inInstall.getFullPathName().toStdString(),
                                         100, 48000.0, 1 }),
                  project);
    REQUIRE_EQ (project.audioFiles().size(), std::size_t { 2 });

    // Only the install's pack stays absolute (ADR 0112): the library copy is
    // per-machine, so a project that used it has to carry its own.
    const auto collected = collectAllProjectMedia (project, projectFile, projectFile, bundled);
    REQUIRE_EQ (collected.report.files, 1);
    REQUIRE (collected.report.missing.isEmpty());
    REQUIRE (collected.report.failed.isEmpty());

    const auto& files = collected.project.audioFiles();
    REQUIRE_EQ (files.size(), std::size_t { 2 });

    const auto storedLibrary = juce::String::fromUTF8 (files[0].path.c_str());
    REQUIRE_MSG (! juce::File::isAbsolutePath (storedLibrary), storedLibrary.toStdString());
    REQUIRE_EQ (root.getChildFile ("Song").getChildFile (storedLibrary).loadFileAsString(),
                juce::String ("downloaded"));

    REQUIRE_EQ (juce::String::fromUTF8 (files[1].path.c_str()), inInstall.getFullPathName());

    root.deleteRecursively();
}
