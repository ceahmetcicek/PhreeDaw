# 0117 — PhlyWave as a native instrument

> **Kaldırıldı (9 Kasım 2026):** bu enstrüman ADR 0121 ile silindi; aşağısı tarihçedir.


- Status: accepted and implemented (1 November 2026)
- Schema: unchanged (v26; the patch lives in `Track::pluginState`)

## Context

PhreeDaw already ships PhlySynth (ADR 0070) as a native instrument: the engine is
vendored from the same author's PhlyAudio project, wrapped in a `NoteInstrument`,
and its patch is `id=value` text in the track's `pluginState`. PhlyWave, the
wavetable instrument from the same project, was the one sound source of the brand
that PhreeDaw could not play. The existing Wave/FM instrument (ADR 0108) is a
different, simpler thing (two-operator FM over four tables) and stays exactly as
it is: PhlyWave has no FM and a different wavetable set.

## Decision

- **Vendored engine**: `WaveEngine`, `WaveVoice` and `WaveTable` are copied into
  `third_party/phly_core/` from PhlyAudio `modules/phly_core` (AGPLv3, same
  author). The repo's `AnalogEnvelope.h`, `PhlyFilterDsp.h`, `PhlyModule.h` and
  `SpectrumTap.h` are already byte-identical to PhlyAudio's apart from line
  endings, so nothing shared was touched. The only edits to the copied files are
  a provenance header and the removal of the UI-only `SpectrumTap` (the engine no
  longer writes a scope FIFO on the audio thread). The DSP is unchanged.
- **Instrument** (`apps/m3/src/WaveSynthInstrument.{h,cpp}`): key `phlywave`,
  `PhlyWaveControls` (one atomic per parameter, the `SynthControls` contract) and
  `PhlyWaveNode`, which queues note events with their sample and hands them to the
  engine as a `MidiBuffer` at that offset (AGENTS.md rule 3). The engine's 35
  parameters are the device card, in the engine's own order, which is the
  plugin's panel order (OSC 1 / OSC 2 / MIX / FILTER / FILTER ENV / AMP ENV /
  LFO / VOICE / OUT).
- **Persistence**: the patch is `id=value` text in `Track::pluginState`, nine
  decimals so a knob value round-trips exactly. No new key, no schema bump;
  `SetTrackPluginState` is the one command, so every edit and every preset load
  is one undo step.
- **Presets** (`apps/m3/src/WavePresets.{h,cpp}`): the plugin's 24 factory presets
  ported verbatim, plus 36 new ones — six each in Pad, Keys, Bass, Lead, Pluck and
  FX — for 60 in total. The browser row opens into them grouped by category, a
  drag or double-click loads the instrument and the preset as one undo step, and
  the card carries the Preset chip and the `<` `>` arrows. Rows carry the name,
  never an index.
- **Real-time safety**: `process()` allocates nothing, locks nothing and touches
  no file; the `MidiBuffer` is reserved in `prepare()` and the wavetable bank is
  built there (message thread). Parameter changes reach the engine through its own
  atomics, so a knob or a preset never rebuilds the graph. Output is
  `tanh`-limited by the engine, so `|x| <= 1`.

## Limitations

- The plugin's editor (scope, on-screen keyboard, randomiser bar) is not ported:
  the device card is the whole UI, as it is for PhlySynth.
- PhlyWave has no randomiser, so the card shows the preset chip and the arrows
  without PhlySynth's Random / FX chips.
- The wavetable bank is ~0.7 MB per process, built once on first `prepare()`.
- Nothing about this instrument is automated in the arrangement (PhlySynth's
  parameters are not automation targets either).
