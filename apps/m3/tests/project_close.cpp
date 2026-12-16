// Saving and closing: a project is unsaved only against the last *explicit*
// save, "Don't Save" puts that save back byte-for-byte, a failed restore keeps
// the autosaved file, and a never-saved untitled bundle is removed only when it
// holds nothing but the project file (ADR 0112).

#include "ProjectClose.h"
#include "ProjectMedia.h"

#include "Test.h"

#include <juce_core/juce_core.h>

using namespace phree;
using namespace phree::m3;

namespace
{
    juce::File makeScratchFolder()
    {
        // The build tree is writable from the test process; %TEMP% is not in
        // this checkout's sandbox. The other project tests use the same idea.
        auto root = juce::File::getCurrentWorkingDirectory()
                        .getNonexistentChildFile ("phree-project-close", "");

        const auto created = root.createDirectory();
        REQUIRE_MSG (created.wasOk(), created.getErrorMessage() + "  |  " + root.getFullPathName());
        return root;
    }
} // namespace

// LookAndFeel_V2::createAlertWindow gives three buttons the results 1, 2 and 0.
// Reading them as positions made Cancel save and Save discard the edits.
PHREE_TEST (close_prompt_results_mean_the_button_that_was_clicked)
{
    REQUIRE (closePromptChoice (1) == ClosePromptChoice::save);
    REQUIRE (closePromptChoice (2) == ClosePromptChoice::dontSave);
    REQUIRE (closePromptChoice (0) == ClosePromptChoice::cancel);
    REQUIRE (closePromptChoice (-1) == ClosePromptChoice::cancel);
}

PHREE_TEST (default_project_location_is_the_apps_own_folder)
{
    const auto documents = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    const auto phreedaw = documents.getChildFile ("PhreeDaw");

    // The launch bundle and the fallback session file: Save must ask first.
    REQUIRE (isDefaultProjectLocation (phreedaw.getChildFile ("Projects/Untitled/Untitled.phd"),
                                       phreedaw));
    REQUIRE (isDefaultProjectLocation (phreedaw.getChildFile ("M3/M3.phd"), phreedaw));

    // A project the user placed elsewhere, and no project at all.
    REQUIRE (! isDefaultProjectLocation (documents.getChildFile ("Songs/Song/Song.phd"), phreedaw));
    REQUIRE (! isDefaultProjectLocation (phreedaw, phreedaw));
    REQUIRE (! isDefaultProjectLocation (juce::File(), phreedaw));
}

PHREE_TEST (unsaved_changes_are_measured_against_the_saved_baseline)
{
    SaveBaseline neverSaved;

    // Nothing explicit was ever saved, even though autosave may have written
    // the file: the project counts as unsaved.
    REQUIRE (hasUnsavedChanges ("{}", neverSaved));

    SaveBaseline saved { "{\"v\":25}", true };
    REQUIRE (! hasUnsavedChanges ("{\"v\":25}", saved));

    // One byte is one edit.
    REQUIRE (hasUnsavedChanges ("{\"v\":26}", saved));
    REQUIRE (hasUnsavedChanges ("{\"v\":25} ", saved));
    REQUIRE (hasUnsavedChanges ("", saved));
}

PHREE_TEST (dont_save_restores_the_exact_saved_bytes_and_save_keeps_the_edits)
{
    const auto root = makeScratchFolder();
    const auto project = root.getChildFile ("Song").getChildFile ("Song.phd");
    REQUIRE (project.getParentDirectory().createDirectory());

    const auto savedText = juce::String ("{\"tracks\":[],\"tempo\":120}");
    const auto autosavedText = juce::String ("{\"tracks\":[{\"id\":1}],\"tempo\":120}");

    // Autosave already wrote the edit; the baseline is the last explicit save.
    REQUIRE (project.replaceWithText (autosavedText));

    juce::String error;
    REQUIRE_MSG (restoreSavedBaseline (project, savedText.toStdString(), error), error);
    REQUIRE_EQ (project.loadFileAsString(), savedText);

    // "Save" instead writes the edits and takes them as the new baseline: the
    // file and the dirty check agree afterwards.
    const auto edited = autosavedText;
    REQUIRE (project.replaceWithText (edited));

    const SaveBaseline saved { edited.toStdString(), true };
    REQUIRE (! hasUnsavedChanges (project.loadFileAsString().toStdString(), saved));

    root.deleteRecursively();
}

PHREE_TEST (a_failed_restore_says_so_and_keeps_the_autosaved_file)
{
    const auto root = makeScratchFolder();
    const auto project = root.getChildFile ("Song.phd");

    const auto autosavedText = juce::String ("{\"edits\":1}");
    REQUIRE (project.replaceWithText (autosavedText));

    // A read-only project is what a locked or protected file looks like: the
    // baseline cannot land, and the edits must not be lost either.
    REQUIRE (project.setReadOnly (true));

    juce::String error;
    const auto restored = restoreSavedBaseline (project, "{\"saved\":1}", error);

    REQUIRE (! restored);
    REQUIRE (error.isNotEmpty());
    REQUIRE (project.existsAsFile());
    REQUIRE_EQ (project.loadFileAsString(), autosavedText);

    REQUIRE (project.setReadOnly (false));
    root.deleteRecursively();
}

PHREE_TEST (untitled_bundle_is_removed_only_when_it_holds_nothing_else)
{
    const auto root = makeScratchFolder();
    const auto projects = root.getChildFile ("Projects");
    REQUIRE (projects.createDirectory());

    const auto bundle = [&projects] (const juce::String& name)
    {
        return projects.getChildFile (name).getChildFile (name + ".phd");
    };

    const SaveBaseline neverSaved;

    // A never-saved untitled bundle holding just the project file: removed.
    const auto untitled = bundle ("Untitled");
    REQUIRE (untitled.getParentDirectory().createDirectory());
    REQUIRE (untitled.replaceWithText ("{\"empty\":1}"));
    REQUIRE (untitledBundleIsRemovable (untitled, projects, neverSaved));

    juce::String error;
    REQUIRE_MSG (removeUntitledBundle (untitled, projects, neverSaved, error), error);
    REQUIRE (! untitled.getParentDirectory().exists());

    // A media copy is something to keep.
    const auto withMedia = bundle ("Take");
    REQUIRE (withMedia.getParentDirectory().getChildFile ("Take Media/Audio").createDirectory());
    REQUIRE (withMedia.replaceWithText ("{\"take\":1}"));

    REQUIRE (! untitledBundleIsRemovable (withMedia, projects, neverSaved));

    error.clear();
    REQUIRE (! removeUntitledBundle (withMedia, projects, neverSaved, error));
    REQUIRE (error.isNotEmpty());
    REQUIRE (withMedia.existsAsFile());
    REQUIRE_EQ (withMedia.loadFileAsString(), juce::String ("{\"take\":1}"));

    // A stray file next to the project counts too.
    const auto withNote = bundle ("Note");
    REQUIRE (withNote.getParentDirectory().createDirectory());
    REQUIRE (withNote.replaceWithText ("{}"));
    REQUIRE (withNote.getParentDirectory().getChildFile ("notes.txt").replaceWithText ("x"));
    REQUIRE (! untitledBundleIsRemovable (withNote, projects, neverSaved));

    // An explicitly saved project is a document, wherever it lives.
    const SaveBaseline saved { "{\"take\":1}", true };
    REQUIRE (! untitledBundleIsRemovable (withMedia, projects, saved));

    // So is a project outside the app's own Projects folder.
    const auto elsewhere = root.getChildFile ("Elsewhere/Elsewhere.phd");
    REQUIRE (elsewhere.getParentDirectory().createDirectory());
    REQUIRE (elsewhere.replaceWithText ("{}"));
    REQUIRE (! untitledBundleIsRemovable (elsewhere, projects, neverSaved));

    root.deleteRecursively();
}
