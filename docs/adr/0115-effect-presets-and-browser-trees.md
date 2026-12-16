# 0115 — Effect presets and browser preset trees

- Status: accepted and implemented (1 November 2026)
- Extends: ADR 0032 (browser), ADR 0043 (device cards), ADR 0070 (PhlySynth)

## Context

While PhlySynth and built-in effects had core sound generation and processing, factory presets were limited or buried in context menus. Users needed easily discoverable presets organized into logical categories in the browser, quick loading onto tracks, and direct selection from device cards.

## Decision

- **Preset Data**:
  - **PhlySynth**: Includes 32 dedicated bass and lead presets (`apps/m3/src/SynthPresets.cpp`) alongside Analog Core, Classics, Pad, Keys, Pluck, Brass, FX, Sequence, and seeded "Surprise Me" categories.
  - **Stock Effects**: 19 stock audio effects provide 6 factory presets each (`apps/m3/src/EffectPresets.cpp`), serialized as clean `id=value\n` text chunks.
- **Browser Preset Trees**:
  - `BrowserPanel` exposes expandable tree hierarchies under INSTRUMENTS (PhlySynth categories and presets) and AUDIO EFFECTS (presets nested beneath each effect device).
  - Drag descriptions support `"synthpreset:<name>"` and `"effectpreset:<key>|<name>"`.
  - Double-clicking or dragging a preset onto a track loads or inserts the device with the chosen preset in a single undo step.
- **Device Card Integration**:
  - Device cards include a **Preset** chip displaying the active preset and offering quick preset switching directly from the card.
- **Command & Undo**:
  - Loading a preset modifies model state strictly through undoable commands (`SetTrackInstrument`, `SetTrackInserts`), ensuring one undo step returns to the prior configuration.

## Consequences

- Discoverability of factory sounds and effect patches matches Ableton-style workflow.
- Preset parameters remain pure string-serialized values without binary opaque blobs.

Next ADR number: 0116.
