# 0112 — Folder project bundles and Collect All and Save

- Status: accepted
- Date: 2026-10-31
- Supersedes: nothing; extends ADR 0103 (project media) and ADR 0104
  (project-local audio). Schema stays v25: this is a file layout, not a format
  change.

## Context

A project was one `.phd` file plus a sibling `<project stem> Media/` folder,
and the model stored media paths relative to the `.phd` (ADR 0103, 0104).
Nothing tied the two together: copying or moving the `.phd` alone lost every
user sample, and Save As copied the media folder under the *old* name while
the new project file moved elsewhere.

Two concrete failures:

- A project opened from another folder resolved its `sample:` instruments
  against `sessionFile()` — the project that happened to be open before —
  instead of the file being opened. A project that was fine on disk reported
  missing samples.
- The default project lived at `Documents\PhreeDaw\M3.phd`, so every project
  the user created by Save As sat directly in one folder, next to unrelated
  `.phd` files and their media folders.

## Decision

A project is a folder ("bundle"):

```
<parent>/<name>/<name>.phd
<parent>/<name>/<name> Media/Audio/...
<parent>/<name>/<name> Media/Impulse Responses/...
```

- **Save As** keeps the familiar Windows name dialog. The chosen name becomes
  the folder: `C:\Songs\Song.phd` saves to `C:\Songs\Song\Song.phd`. A file
  already inside a folder with the same stem (`...\Song\Song.phd`) is used as
  is, so saving an opened bundle never nests it. This is
  `projectFileForSave`.
- **Open** accepts a `.phd` file or a project folder. A folder resolves to
  `<folder>/<folder>.phd`, or to its only direct `.phd`; a folder with two
  candidates is refused instead of guessed (`projectFileInFolder`).
- **The first launch** starts an untitled bundle under
  `Documents\PhreeDaw\Projects\Untitled\Untitled.phd`; the fallback session
  file is `Documents\PhreeDaw\M3\M3.phd`. **New** asks for a name and creates
  that bundle; from a template it also copies the template's media, which
  templates store by absolute path (`projectWithAbsoluteMedia`).
- **Autosave** still writes only the JSON; imported media is already in the
  bundle because every import goes through `projectAudioPath` (ADR 0104).
- **Collect All and Save** (`FILE` menu) and **Save As** run
  `collectAllProjectMedia`: every file the model references is copied into the
  target bundle's media folder and the model is rewritten to project-relative
  paths with `/`. Covered references:
  - the audio pool (`AudioFile::path`),
  - `sample:` and `grain:` instrument keys,
  - drum rack `padN.path=` and multisample `zoneN.path=` lines in
    `Track::pluginState`,
  - CONVOLVE `ir=` lines in insert state (including snapshots, which
    `withRewrittenMedia` also visits).

  A file already inside the target media folder is not copied again; a
  same-named file is reused only when its bytes match, otherwise ` (2)`,
  ` (3)`… is appended.
- **Factory content** under the installed `Factory Samples` folder stays
  absolute; copying the pack into every project would only duplicate it.
- **Missing or uncopyable** files keep an absolute path (or get one when the
  stored path was relative) and are reported in the status line and in a
  dialog. No reference is silently dropped.
- **Loading** resolves media against the file being opened, not
  `sessionFile()`, and reports the names that are missing.
- A save that only produced a recovery copy counts as a failure for the
  requested bundle target. `SessionSave.h` already treats it as "saved
  elsewhere"; a bundle has no media beside that recovery file.
- A Save As that relocates the project and rewrote at least one media path
  clears the undo history: commands store the path text they replaced, and an
  old relative path would resolve inside the *new* bundle. Collecting in place
  keeps every old path valid, so history stays.

## Consequences

- The `.phd` and `<name> Media/` travel as one folder. The UI still shows and
  accepts a project name; the folder is the document.
- Collecting runs on the message thread and costs one read and one write per
  copied file. Large sample sets take as long as the copy; there is no progress
  dialog yet.
- A project saved before this ADR is still a single file and opens unchanged.
  Its first Save As or Collect All and Save turns it into a bundle; until then
  the file and its media folder must be copied together, as before.
- Undo history is lost on a Save As that copied media. That is deliberate; the
  alternative was an undo step that silently points at a file in the old
  folder.
- The `.phd` JSON schema is unchanged (v25). Older builds can open a bundle's
  file, but they will not resolve the bundle's relative paths if the file is
  moved without its folder.
