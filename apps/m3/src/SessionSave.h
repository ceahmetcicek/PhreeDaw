#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace phree::m3
{

/// Where a project save actually landed. The project directory is not
/// writable on every machine (read-only or roaming profile that is offline,
/// a sandboxed or low-integrity process), so a save falls back to a recovery
/// copy instead of failing silently.
struct SaveOutcome
{
    /// The file that holds the project now; empty when nothing was written.
    juce::File written;

    /// True when the target was unwritable and a recovery copy was used.
    bool recovery = false;

    bool succeeded() const { return written != juce::File(); }
};

/// Where a recovery copy may go, best first: the per-user temp directory,
/// then next to the project itself (for a read-only or locked project file
/// whose folder is still writable). Files that cannot be written are skipped.
std::vector<juce::File> recoveryCandidates (const juce::File& target);

/// Writes `json` to `target` through a sibling temp file. If the target
/// cannot be written at all, the same JSON goes to the first usable recovery
/// candidate instead. Never throws; the caller reports the outcome.
SaveOutcome saveProjectJson (const juce::File& target, const juce::String& json);

/// Can this process write into `folder`? Asks by writing a one-byte probe and
/// deleting it: juce::File::hasWriteAccess only reads the DACL, and a
/// low-integrity process is told "yes" and then every write fails. A folder
/// that does not exist yet is answered by its nearest existing parent, the
/// one a save would create it in. Creates no folder and leaves nothing behind,
/// so asking about a new untitled bundle does not make an empty one.
bool canWriteInto (const juce::File& folder);

/// What FILE > Open Last Project opens: the project that was last open when
/// this session started (`atLaunch`, read once from last-project.txt), as long
/// as it still exists and is not the one on screen; otherwise the file
/// last-project.txt names now (`recorded`). The first autosave of a new
/// untitled project rewrites last-project.txt, so reading only that would
/// point the menu at the project already open. Empty when there is nothing
/// else to go back to.
juce::File openLastProjectTarget (const juce::File& atLaunch, const juce::File& recorded,
                                  const juce::File& current);

} // namespace phree::m3
