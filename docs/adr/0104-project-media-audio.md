# 0104 — Project-local audio media and relative paths

- Status: accepted
- Date: 2026-10-30
- Supersedes: nothing; extends ADR 0031 (audio pool) and ADR 0103 (project media).

## Context

The audio pool stored an absolute path for every file (`AudioFile::path`). A
project moved to another folder or machine lost its audio clips, sampled
instruments, reversed copies and repaired copies. ADR 0103 already collects
CONVOLVE impulse responses into a project media folder and stores a relative
path; audio was the remaining user-file case.

## Decision

User audio lives under `<project folder>/<project stem> Media/Audio/`, next to
the impulse responses, and the model stores the path relative to the project
folder with `/` separators. Absolute paths from older projects keep loading.

- `MainComponent::projectAudioPath(file)` copies a chosen file into that
  folder and returns the stored path. It is the single entry point for
  imported clips, sampler drops (`sample:` / `grain:` instruments), reversed
  and repaired copies, and recorded takes.
- A file already inside the project media folder is used in place (reversed
  and repaired copies are written beside their source), so it is not copied
  twice. A same-named file with identical bytes is reused; different bytes get
  `name (2).ext`. The comparison streams 64 KiB blocks, so a multi-hundred-
  megabyte WAV never has to be loaded into memory to check it.
- Factory samples stay where the installer put them: `projectAudioPath`
  returns their absolute path instead of copying the installed pack into every
  project. A project that uses them depends on that installation.
- `AudioPool::sync` resolves each relative entry against the project file's
  folder before decoding. Tests and offline callers can omit the project file;
  absolute paths then behave as before.
- Sampler instrument keys (`sample:<path>`) store the same path;
  `syncSampleInstruments` resolves it before decoding, and `sampleToMidi`
  checks the resolved file. Older keys with absolute paths still work.
- If the copy fails (read-only project folder, locked file), the import keeps
  the absolute path and still plays on this machine instead of being refused.
  The status line does not currently call this fallback out.
- Save As still uses ADR 0103's media-folder copy, which now carries the audio
  subfolder as well.
- A recorded take is copied into the media folder; the original under
  `<project stem> Recordings` is left in place as the recording folder's own
  copy rather than deleted.

## Consequences

- A `.phd` and its `<stem> Media` folder are a portable project: audio clips,
  sampler sources, reversed/repair outputs, recordings and impulse responses
  all resolve after the pair is copied together.
- The media folder can grow to the size of the project's audio. Copies happen
  on the message thread while importing; a large file may briefly block the UI.
  Moving the copy to a background task is future work, not part of this ADR.
- No schema version bump: `AudioFile::path` already was a path string, and its
  consumers now resolve relative values. An older build does not resolve
  them, so a project that stores relative audio paths should be opened with
  this build or newer.
- Audio files referenced by absolute path still load unchanged; the pool's
  missing-file report keeps naming whatever could not be opened.
