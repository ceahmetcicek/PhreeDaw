# 0113 — Live MIDI effect chain (schema v26)

- Status: accepted and implemented (1 November 2026)
- Schema: v26 (`Track::midiFx`)

## Context

Prior to this change, MIDI transformations (ADR 0090: Key/Scale Snap, Note Repeat, Delay) operated destructively on pattern notes in the piano roll, and the only real-time processor was the single live arpeggiator (ADR 0106). There was no real-time, non-destructive MIDI processing chain for live playing or clip playback.

## Decision

- Seven live MIDI effect devices are implemented (`apps/m3/src/MidiFx.h/.cpp`):
  1. **Chord**: adds up to four parallel intervals (−24..+24 semitones) to incoming notes.
  2. **Pitch**: transposes incoming notes (−48..+48 semitones).
  3. **Scale**: snaps note pitch to root (C..B) and scale (Major, Minor, Pentatonic).
  4. **Velocity**: gain (0–200%), offset (−100..+100), spread (0–100%), and min/max limits.
  5. **Note Length**: fixes note durations (1/32 to 2 bars) with gate (10–200%).
  6. **Random**: adds pitch randomisation (chance 0–100%, interval 1–24 semitones, direction up/down/both).
  7. **Note Echo**: repeats notes with delay (1/32 to 1/2), repeats (1–8), velocity decay (0–100%), and pitch offset (−12..+12).
- **Signal path**: Devices run as a per-track chain wrapping the track's `NoteInstrument`. The chain is ordered and the live arpeggiator is one of its slots: entry 0 is the outermost wrapper, so a device stored after the arpeggiator processes the notes the arpeggiator plays, and one stored before it only changes what the arpeggiator receives:
  ```
  Incoming Note Events -> [chain entry 1 -> ... -> chain entry N] -> NoteInstrument
                          (MIDI FX devices and the arpeggiator, in chain order)
  ```
- **Real-time safety**:
  - Sample-accurate event scheduling (AGENTS.md rule 3).
  - Parameter changes are communicated via lock-free atomic controls (`MidiFxControls`), allowing knob movements without rebuilding the audio graph.
  - Graph rebuild occurs only on structural changes (device add, remove, bypass, reorder) via `midiFxStructureKey()`.
  - Zero processing latency reported; PDC is untouched.
- **Persistence**:
  - Encoded as pipe/comma-separated strings in `Track::midiFx` (schema v26). The arpeggiator's slot is an `arp|0|` marker line whose position is its place in the chain: it is not a device and does not count toward `midiFxMaxDevices`. A text without the marker puts the arpeggiator at the end of the chain, so every text written before the marker existed still means what it did.
  - Command: `SetTrackMidiFx` with full undo/redo support.
- **UI**:
  - Ableton-style device cards in the bottom detail strip, draggable from browser, with bypass toggle, parameter knobs, and remove button.
  - Cards appear in chain order with the arpeggiator among them. A card's left/right arrows move it one slot, the same interaction the audio insert cards use, and every move is one `SetTrackMidiFx` command (one undo step). A card cannot move past the instrument card, so MIDI effects always stay before the instrument; bypass, remove and the knobs follow the device, not the slot.

## Limitations

- Device chain capacity is capped at 8 devices per track (`midiFxMaxDevices = 8`).
- Each device supports up to 5 parameters (`midiFxParamCount = 5`).
- The arpeggiator is moved one slot at a time with the cards' arrows; there is no drag-and-drop way to grab a card and drop it somewhere else.
- A move is a chain reorder and rebuilds the graph, so it is not sample-accurate against a transport jump like a knob is.
- Tempo (BPM) is read at graph build time (identical to the arpeggiator in ADR 0106); tempo changes trigger a graph rebuild to update time-based devices.

## Amendment (1 November 2026) — the arpeggiator is a movable chain slot

The chain is reorderable, and the arpeggiator is part of it rather than a fixed
last stage. The decision above still holds except where this amendment replaces it.

- **Model**: the arpeggiator's slot is an `arp|0|` marker line in the existing
  `Track::midiFx` text; its position among the device lines is its place in the
  chain, and its settings stay in `Track::arp`. `encodeMidiFx()` takes the slot,
  `midiFxArpSlot()` reads it back, and the marker is not a device (it does not
  count toward `midiFxMaxDevices`). No marker means last, so projects saved before
  this change load and render exactly as they did; an empty `Track::arp` means
  there is no arpeggiator and any marker is ignored.
- **Engine**: `buildMidiFxChain()` wraps the instrument in the stored order, so an
  effect after the arpeggiator (Velocity, say) processes the notes it plays, while
  an effect before it only changes what the arpeggiator receives.
  `midiFxStructureKey()` covers the order and the marker, so a move rebuilds the
  graph and a knob still does not.
- **UI**: one card per chain entry, in signal order, with the arpeggiator among
  them. The left/right arrows move a card one slot (one `SetTrackMidiFx` per move,
  one undo step) and the MIDI effect cards cannot move past the instrument card.
- **Schema**: unchanged (v26). The marker lives inside the existing text, so there
  is no new key and no version bump.

Next ADR number: 0114.
