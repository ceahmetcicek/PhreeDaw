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

} // namespace phree::m3
