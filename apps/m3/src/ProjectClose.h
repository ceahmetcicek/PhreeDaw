#pragma once

#include <juce_core/juce_core.h>

#include <string>

namespace phree::m3
{

/**
    The project as of the last explicit save (New, Open, Save, Save As, Collect
    All and Save).

    Autosave keeps writing the project file after every edit — that is crash
    protection, not a save — so the file on disk is normally *ahead* of the
    baseline. "Unsaved changes" is exactly "differs from the baseline", and
    "Don't Save" is "write the baseline back".
*/
struct SaveBaseline
{
    std::string bytes;
    bool valid = false;   // false: nothing was ever explicitly saved

    /// While nothing was explicitly saved: the project exactly as a fresh
    /// start created it, or empty. A project still equal to it is untouched,
    /// so it has nothing to save; any edit makes it unsaved as before.
    std::string fresh;
};

enum class ClosePromptChoice { save, dontSave, cancel };

/// What a Save / Don't Save / Cancel alert's result means. JUCE reports those
/// three buttons as 1, 2 and 0, not by position; anything else, like dismissing
/// the window, is a cancel.
[[nodiscard]] ClosePromptChoice closePromptChoice (int alertResult) noexcept;

/// True when `current` (the serialised project, after capturing plugin states)
/// differs from the baseline. Never explicitly saved counts as unsaved, unless
/// `current` is still the untouched fresh project. Pure, so the title asterisk and the close prompt
/// cannot disagree about the same project.
[[nodiscard]] bool hasUnsavedChanges (const std::string& current,
                                      const SaveBaseline& baseline);

/// True when nothing was explicitly saved and `current` is still the fresh
/// project a new start made. Such a project is not autosaved: it has nothing
/// to protect, and writing it would only leave an UntitledN folder behind.
[[nodiscard]] bool isUntouchedFreshProject (const std::string& current,
                                            const SaveBaseline& baseline);

/**
    Writes the baseline bytes back over `projectFile`, which is what "Don't
    Save" means once autosave has already written the edits.

    The autosaved text is read first and put back if the restore cannot be
    written, so a failed restore never costs the edits it was asked to discard.
    False with `error`; the file then still holds the autosaved project.
*/
[[nodiscard]] bool restoreSavedBaseline (const juce::File& projectFile,
                                         const std::string& baselineBytes,
                                         juce::String& error);

/**
    True when an untitled bundle may be removed on "Don't Save": no explicit
    save ever made it a document, it is `<projects>/<name>/<name>.phd`, and its
    folder holds nothing but that file — no media copy, no note, nothing the
    user put there.
*/
[[nodiscard]] bool untitledBundleIsRemovable (const juce::File& projectFile,
                                             const juce::File& projectsFolder,
                                             const SaveBaseline& baseline);

/// Removes that folder. False with `error` when the rule says keep it, or when
/// the delete failed; nothing is removed in either case.
[[nodiscard]] bool removeUntitledBundle (const juce::File& projectFile,
                                         const juce::File& projectsFolder,
                                         const SaveBaseline& baseline,
                                         juce::String& error);

} // namespace phree::m3
