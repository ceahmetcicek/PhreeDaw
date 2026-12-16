#pragma once

#include <phree/model/Project.h>

#include <juce_core/juce_core.h>

namespace phree::m3
{

/// `<project folder>/<project stem> Media` (ADR 0103): where a project keeps
/// files it owns, so they travel with it. Created on demand.
[[nodiscard]] juce::File projectMediaDirectory (const juce::File& projectFile);

/// The bundle a Save As target implies (ADR 0112): `<parent>/<stem>/<stem>.phd`.
/// A file already inside a folder with its own stem is returned unchanged, so
/// saving an opened bundle does not nest it.
[[nodiscard]] juce::File projectFileForSave (const juce::File& chosen);

/// The `.phd` inside a chosen project folder: `<folder>/<folder>.phd`, or the
/// only `.phd` directly inside it. Empty when there is none or more than one.
[[nodiscard]] juce::File projectFileInFolder (const juce::File& folder);

/// Resolves a model path against the project's folder. Absolute paths pass
/// through unchanged, so a project written before media collection still
/// loads; a relative path is a child of the project's folder.
[[nodiscard]] juce::File resolveProjectPath (const juce::File& projectFile,
                                             const juce::String& storedPath);

/// True when `projectFile` still sits inside the app's own folder (the
/// Documents PhreeDaw folder: an Untitled bundle or the fallback M3.phd).
/// A save there has no name the user chose yet, so it must ask where the
/// project should live instead of writing into that folder (ADR 0112).
[[nodiscard]] bool isDefaultProjectLocation (const juce::File& projectFile,
                                             const juce::File& projectFolder);

/// Copies `source` into the project's media folder, under `subfolder`, and
/// returns the path to store in the model: relative to the project folder and
/// always with '/'. A file already inside the media folder is not copied
/// again. An existing same-named file is reused only when its bytes match;
/// otherwise " (2)", " (3)"... is appended. Empty with `error` on failure.
[[nodiscard]] juce::String collectProjectMedia (const juce::File& projectFile,
                                                const juce::File& source,
                                                const juce::String& subfolder,
                                                juce::String& error);

/// What a collect pass did, for the status line and tests.
struct MediaCollectReport
{
    int files = 0;                 // distinct files copied or already in place
    juce::StringArray missing;     // referenced files that do not exist
    juce::StringArray failed;      // "path: reason" for copy failures
};

struct CollectedProject
{
    model::Project project;        // paths rewritten relative to the target
    MediaCollectReport report;
};

/// Copies every file the project references into `targetFile`'s media folder
/// and rewrites the model to project-relative paths (ADR 0112): the audio
/// pool, `sample:` instrument keys, drum rack / multisample
/// `.path=` lines and CONVOLVE `ir=` lines. `sourceFile` is where the current
/// model's relative paths resolve; it differs from `targetFile` on Save As.
/// Files under `keepAbsolute` (the installed factory samples) stay absolute.
/// A missing or uncopyable file keeps an absolute path and is reported, so a
/// save never silently drops a reference.
[[nodiscard]] CollectedProject collectAllProjectMedia (
    const model::Project& project,
    const juce::File& sourceFile,
    const juce::File& targetFile,
    const juce::File& keepAbsolute = {});

/// A copy of `project` whose relative media paths (pool, `sample:` keys,
/// CONVOLVE `ir=` lines) are absolute. A template lives in another folder
/// than the project it came from, so its relative paths would resolve nowhere.
[[nodiscard]] model::Project projectWithAbsoluteMedia (const model::Project& project,
                                                       const juce::File& projectFile);

} // namespace phree::m3
