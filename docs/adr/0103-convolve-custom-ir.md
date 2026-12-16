# 0103 — Convolve: custom impulse response as insert state

- Status: accepted
- Date: 2026-10-30
- Revised: 2026-10-30 — project-local IR copy and relative paths.
- Revised: 2026-10-30 — IR changes reach the audio thread through atomic pointers; no lock and no free in process(). The load call stays on the audio thread because juce::dsp::Convolution does not allow it to interleave with process().
- Supersedes: nothing; extends ADR 0043.

## Context

`phly:convolve` only ran the built-in "Studio Room" IR in the app, even though
`ConvolveModule` already had `loadCustomIr` / `clearCustomIr`. A user impulse
response is a file reference, not a numeric parameter, so it has no entry in
the device's parameter table and `"id=value"` state alone could not carry it.

## Decision

An insert's state may contain one additional line:

```
ir=Song Media/Impulse Responses/room.wav
```

An absolute path is still accepted, so projects written before the copy
step keep loading.

- `encodePhlyState` appends it only when the module has a custom IR; an empty
  state therefore still means the built-in IR.
- `applyPhlyState` reads the line, passes the file to `loadCustomIr` when the
  path differs from the loaded one, and calls `clearCustomIr` when the line is
  absent while a custom IR is loaded. Because an insert change always rebuilds
  the players, the module is `prepare()`d before audio resumes; `prepare()`
  loads the file on the message thread and drops any pending load request, so
  the audio thread never touches file I/O.
- The insert menu and the CONVOLVE device card both offer **Load IR...** and
  **Clear IR**. They call the same two commands and go through
  `SetTrackInserts`, so either is one undo step and the project saves the
  reference with everything else. The card's title carries the file name and
  its tooltip the full path, so the loaded IR is visible without opening the
  menu. The file dialog rejects a file that no registered audio format can
  read; a project whose IR has since moved is reported in the status bar and
  marked `(missing)` on the card, and the device plays the built-in room.
- **Project-local copy.** Choosing a file copies it to
  `<project stem> Media/Impulse Responses/` beside the project and stores a
  path relative to the project folder, with `/` separators. The copy is
  reused when the bytes are identical; a different file with the same name
  becomes `name (2).ext`, so one insert never overwrites the IR another insert
  references. A file already inside the media folder is used where it is.
- `PhlyRack` carries the project folder. `applyPhlyState` resolves a relative
  `ir=` path against it before `loadCustomIr`; absolute paths pass through
  unchanged. `encodePhlyState` reports the module's absolute path, so a knob
  gesture rewrites the line with the path the project already had instead of
  leaking the absolute one (the new `stateWithIrPath` step).
- Save As copies the media folder into the new project's folder, replacing
  files with the same relative names and leaving unrelated files alone;
  saving inside the same folder is a no-op. The relative paths are not
  rewritten: the copied folder keeps its name.
- A moved or deleted IR still falls back to the built-in room on load, and is
  reported in the status bar and marked `(missing)` on the card.

## Consequences

- The IR travels with the project and survives undo, save/load and a device
  rebuild; a knob edit resends the same path and is a no-op.
- The path is portable as long as the `.phd` and its `<stem> Media` folder are
  copied together. A project that references a missing IR still loads, falls
  back to the built-in room and says which file is missing.
- Audio clips in the pool follow ADR 0104, which reuses the same project media
  folder and relative-path rule; this ADR remains IR-specific.
- `ConvolveModule` stays usable standalone in PhlyAudio; the state extension
  exists only in PhreeDaw's device layer, not in the module's parameters. The
  only upstream change is a const `getIrPath()` accessor (ADR 0043 note), which
  must be kept when the PhlyAudio files are copied again.
