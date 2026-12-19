# Changelog

## Unreleased

### Added

- Master automation (ADR 0124, schema v29): right-click the MASTER header →
  Automation shows a lane for the master fader or any master device
  parameter on the MASTER row, edited like a track's lane (click to add,
  drag, right-click or double-click to delete, SHIFT+drag to draw). The
  volume lane follows its envelope sample by sample; device lanes use the
  same 64-sample steps as track device lanes. Lanes are saved inside the
  root `master` object; older files load unchanged.
- Right-click a knob on a device card to show that parameter's automation
  lane, on a track or on the master.
- Track freeze (ADR 0125, schema v30): right-click a track header (or Edit
  with tracks selected) → Freeze Track renders the track's instrument, MIDI
  effects, inserts and channel strip, before the fader, to a 32-bit float WAV in
  `<project> Media/Freeze/` on a background thread, and plays that file
  instead of the chain. Fader, pan, mute/solo, sends, output and volume/pan
  lanes stay live; device lanes are baked. The render is latency-compensated
  and runs on past the last clip until the tail is silent (30 s at most).
  While frozen, the track's clips, notes and devices are read-only (the
  status line says so) and the tempo cannot change. Unfreeze Track brings the
  chain back as it was; both are undoable. A failed render (a plugin that
  does not load or crashes) leaves the track unfrozen with a message; a
  missing freeze file opens the track unfrozen.

### Fixed

- A launch no longer leaves an empty `UntitledN` folder in
  `Documents\PhreeDaw\Projects`, in the window or in the headless modes
  (`--export-mix`, `--ui-snapshot`, `--render-*`). The write check at startup
  no longer creates the project folder, and an untouched new project is not
  autosaved; the folder appears with the first write (an edit's autosave,
  Save, Save As).
- File > Open Last Project offers the project that was open when PhreeDaw
  started, also after the new untitled project's first autosave. It used to
  be greyed out because that autosave made the open project "the last one".
- A new, untouched untitled project has no `*` in the title and closes, or
  gives way to Open and New, without a Save / Don't Save / Cancel prompt. Any
  edit makes it unsaved as before.

## 0.2.0 — 18 December 2026

The first public release: the source is on GitHub since 16 December 2026, as
a single squashed commit. What was verified, and what was not, is in
[docs/STATUS.md](docs/STATUS.md).

### Added

- A device chain on the master channel (ADR 0123, schema v28): click the
  MASTER row or the master strip in the mixer and Device view shows the
  master's inserts and its EQ/COMP strip. The chain processes the whole mix
  ahead of the master fader; a project with no master devices renders bit for
  bit as before.
- Headless `--export-mix <project.phd> <out>`: renders a project to
  WAV/AIFF/FLAC/MP3 (by extension) through the same path as File > Export,
  with no window, and writes its status line to `<out>.log`.
- Device groups and macros (ADR 0120, schema v27): CTRL+click several cards in
  an insert chain and CTRL+G groups them (CTRL+SHIFT+G ungroups). A group is
  serial, folds, bypasses its members together and has eight macro knobs;
  right-click a device knob to map it to a macro. One undo step each.

- Effects rest on silence (ADR 0119): Chorus, Comp, Delay, Drive, Eq3, Eq8,
  Flanger, Multiband, Phaser, Reverb and Tape stop computing once their input
  is silent and their tail has reached exact zero, and wake on the next sound
  or parameter change with the output they would have had. 64 tracks with five
  effects each, four of them playing: 13.3 ms -> 1.27 ms per block.

- The interface in Turkish and German (ADR 0118): Settings > Language, applied at
  the next start. 966 texts in each language; preset, device and brand names stay
  English. English is unchanged on screen (the pixel tests still pass).
- The window appears about six seconds sooner: the audio device opens after the
  first paint. Until it is up the status line says so, Play waits for it and
  Rec explains why it cannot start yet. The browser tree is built once at launch
  instead of six times.
- The arrangement keeps each clip's drawn waveform and blits it: a whole repaint
  takes about 11 ms instead of 90, a playback tick 0.8 ms instead of 1.9, the
  worst tick 3 ms instead of 35. The pixels are the same (pinned from the old code).
- The mixer's meter tick and the piano roll's playhead tick paint only what the
  damage can show: about five times less work per frame, the same pixels
  (pinned from the old code).
- Note scheduling continues from where the last block stopped instead of
  searching every pattern again; the notes and the sound are bit-identical
  (pinned from the old code).
- Change keyboard shortcuts in the F1 panel: "Your keys" lists your own keys
  with a remove button, "Add key" picks an action and records the next key
  press. A key already in use is refused. It works at once; shortcuts.txt stays
  the storage and "Open file..." still opens it.
- Four more factory presets on every stock effect, ten each: Delay Dotted Eighth
  and Dub Throw, Reverb Vocal Plate and Long Hall, Comp Kick Punch and Parallel
  Squash, EQ8 Vocal Presence and Air Lift, and so on. The existing six are unchanged.
- Factory presets for the Sampler: 24 sounds in One-Shot, Keys, Pad, Pluck, Bass
  and Lo-Fi, from the Preset chip on its card. A preset shapes envelope, filter,
  gate and loop; the track's start, end, root note and loop points stay.
- Pattern and MIDI clips on the timeline show their notes: where they sit, how high
  they are, and how they repeat, using the same rules as playback. An empty clip
  stays blank.
- Live MIDI effect devices (ADR 0113, schema v26): seven live MIDI effects —
  Chord, Pitch, Scale, Velocity, Note Length, Random, and Note Echo — run as a
  per-track chain wrapping the instrument, with the live arpeggiator as one of
  the chain's slots. Added from the browser with Ableton-style
  cards, live lock-free parameter knobs (`MidiFxControls`), bypass toggle, removal,
  and undo/redo support.
- Reorderable MIDI effect chain (ADR 0113 amendment): the chain cards move with
  the same left/right arrows as audio inserts, one `SetTrackMidiFx` per move (one
  undo step), and the arpeggiator can sit anywhere in the chain — an effect placed
  after it processes the notes it plays. The slot is stored as an `arp|0|` marker
  inside the existing `Track::midiFx` text (no schema bump); a chain without the
  marker puts the arpeggiator at the end of the chain, so existing projects load
  and render exactly as before, and MIDI effect cards cannot move past the
  instrument card.
- Live step sequencer (ADR 0122): an eighth live MIDI effect, **Step Sequencer**,
  with 16 note/on steps, Key and Free modes, 1/4–1/32 rate, 1–16 step length,
  gate and root. Steps land sample-accurately on the song grid; Key mode follows
  the lowest held note, Free mode runs with the transport and passes incoming
  notes through. The card carries its five settings plus all 32 step values on a
  second page behind the **STEPS** chip, eight factory patterns, bypass, removal,
  reordering and undo. The chain text grows to 37 values for this device only;
  knob devices still write five and the schema stays v27.
- Step Sequencer **Random** chip and preset arrows: the chip draws a seeded
  pattern (rate, length, gate, plus the note and switch of every step; the
  chosen mode and root stay) and the card arrows step through the eight
  factory patterns, with SHIFT+arrow still moving the card in the chain.
  Each is one undo step.
- MP3 export through Windows Media Foundation (ADR 0114): stereo MP3 encoding
  at 128, 192, 256, and 320 kbps under FILE → Export Format, with automatic
  sample rate resampling and clean error handling without third-party libraries.
- Synth and effect preset libraries & browser trees (ADR 0115): PhlySynth
  preset library including 32 bass and lead presets; 19 stock audio effects with
  6 factory presets each; expandable preset hierarchies in the browser panel with
  drag-and-drop or double-click loading as a single undo step; Preset selector chip on
  device cards.
- Saved baseline and close confirmation prompts (ADR 0116): session tracks dirty
  state against a saved baseline. Closing the window or opening/creating projects
  prompts `Save` / `Don't Save` / `Cancel` when unsaved changes exist.
- User Library and external factory samples (ADR 0116): standard User Library at
  `Documents\PhreeDaw\User Library\` with `Samples` and `Kits` directories,
  discoverable in the browser with **Open folder** and **Refresh**. Factory sample
  pack moves out of the git repository to a separate CC0 download extracted into
  `User Library\Factory Samples`.
- Folder project bundles (ADR 0112): a project is `<name>/<name>.phd` with its
  files in `<name> Media/`. Save As keeps the name dialog and creates that
  folder; Open accepts either the `.phd` or the folder. FILE → **Collect All
  and Save** copies everything the project references — the audio pool,
  `sample:` / `grain:` instruments, drum rack and multisample zones, CONVOLVE
  impulse responses — into the bundle and rewrites the paths relative. Factory
  samples stay absolute; a missing or uncopyable file keeps an absolute path
  and is reported instead of being dropped.
- The status line reports sample files that could not be found when a project
  opens.

- PhlySynth's card has an Arp/Seq page in place of the FX chip: the chip
  switches the body between the sound and the arpeggiator and step sequencer
  (Arp, Sequence, Rate, Mode, Octaves, Hold, Gate, Swing, Length and the 16
  steps, a note and a switch each). Both pages keep the card's width; every
  change is one undo step. Effects are still added from the chain's + button.

### Fixed

- The step sequencer's `<` `>` arrows stepped the factory pattern and moved the
  card in the chain at the same time: `juce::Button` runs the modifier callback
  and then the plain one, so the arrows now carry only the modifier path and
  SHIFT+arrow alone reorders the chain. Found in the running window; pinned by
  `sequencer_card_arrows_do_not_also_move_the_chain`.

- Pitch and Delay no longer read one sample past their delay line. A read
  position just below zero, wrapped by adding the line length, rounded to the
  length itself in float, so the next sample came from outside the buffer:
  an occasional click of whatever memory followed it. Found by the rest
  equivalence test (ADR 0119), which failed about one run in twelve.

- Drive and Tape fall back to exact silence after a sound. Their tone filter
  stalled near 1e-38 under flush-to-zero, so the effect and everything after it
  never output zero again; dust below 1e-30 (about -600 dBFS) is now cleared
  (ADR 0119). The golden render and the effect identity hashes are unchanged.

- PhlySynth's arpeggiator, step sequencer and tempo-locked LFO follow the
  project tempo and grid. They ran at a fixed 120 BPM because the player never
  gave the synth its transport. The arp also skipped every step that fell exactly
  on a block start, which at 60 BPM with 480-sample blocks was all of them.

- The Save / Don't Save / Cancel prompt did the wrong thing: Save discarded the
  edits, Don't Save did nothing, and Cancel saved.

### Changed

- The mixer sums tracks and runs its delay compensation in blocks instead of
  sample by sample, with the same output, bit for bit.
- The other twelve stock effects (Pitch, Delay, Gate, EQ8, Width, Multiband,
  Limiter, Transient, Filter, Comp, EQ3, DeEsser) also use less CPU with the
  same output, bit for bit, against the same pinned hashes.
- The sampler, Drum Rack and Multisample use less CPU with the same output, bit for
  bit; a silent sampler track costs almost nothing. Hashes pinned from the old
  code, over ragged blocks, live knob changes and a sample rate change.
- Chorus, Crush, Drive, Flanger, Phaser, Reverb and Tape use less CPU with the
  same output, bit for bit: hashes pinned from the old code, for every factory
  preset and under moving parameters, ragged blocks and a sample rate change.
- A new project works right away: Play and Space run on an empty project, the transport keeps going past the last clip until Stop, and a take is no longer cut off there.
- MIDI recording needs no clip first: arm a track and press Rec, and the transport starts. What you play becomes a new clip of whole bars, or goes into the selected clip when the playhead is inside it. One undo step.
- Messages read as words: `undo: move or trim clip` instead of `undo: SetPlacement`, and something more useful than `rejected`. Pattern clips show their track's name instead of `CLIP`, and an empty lane says how to fill it.
- New **Edit** menu, and File and Edit show their shortcuts. **F1** lists every shortcut on one page.
- New keys: Home, End, the arrows, `+` and `-` get around the arrangement, Tab switches to the mixer.
- The `4/4` in the transport opens a time signature menu, and mixer strips have level meters on the fader's scale.
- The user guide (`docs/KULLANIM.md`) is rewritten for musicians and starts with a five-minute first song.
- Editing notes, MIDI clips or audio clips while playing, and undoing those edits, no longer leaves a gap or cuts ringing sounds.
- Adding an effect or changing routing while playing is now a very short dip without a click, and reverb and delay tails keep ringing through it.
- Changing an effect, routing or track structure while playing no longer cuts
  held instrument notes: the track's sounding instrument, with its MIDI effects
  and arpeggiator, is handed to the new engine and keeps playing where it was.
  A note is only silenced if its instrument, MIDI chain or tempo changed with
  the edit; plugin instruments and a changed sample rate or block size stay out.
- Dragging a clip, hovering and extending a time selection repaint only what they touch, so they stay smooth on a busy project.
- Playback uses far less CPU on the interface: the arrangement, the piano roll and the mixer repaint only what moved instead of redrawing everything 30 times a second, and a silent mixer repaints nothing.
- Long MIDI clips no longer cost audio time just for being long: the player finds a block's notes by searching instead of scanning every note, with the same output bit for bit.
- Opening or rebuilding a large project is faster: the audio graph sorts itself once instead of on every connection.
- PhlySynth uses less CPU, with the same output bit for bit. Its filters run
  four stages to an SSE register: 12–34% less per voice.
- Chorus, Flanger, Reverb and Tape run 9–40% faster (no divisions in the
  Hermite delay read, vectorised reverb lines), and the sampler and gain
  loops are leaner: 64 sampler tracks 1.49 → 1.24 ms per block. Bit for bit
  the same output.
- PhlySynth plays a note on its exact sample even right after another note; JUCE's default moved it up to 31 samples early.

- Loading resolves relative media paths against the file being opened, not the
  previously open project. This was why an older project opened with its
  samples missing.
- New projects start in `Documents\PhreeDaw\Projects\Untitled\Untitled.phd`;
  the fallback session is `Documents\PhreeDaw\M3\M3.phd`. Autosave still writes
  the JSON only.
- A Save As that copies media into another folder clears the undo history,
  because the commands' stored paths would resolve inside the new bundle.
  Collecting in place keeps it.
- The golden render fixture is now the M3 demo project saved at schema v25, and
  the pinned hash is `b15e37645ee81929` (was `d3ba07cd1e41de87`). The old M1
  fixture carried no `patterns`, so M3's content bank could not resolve it
  (ADR 0111).

### Removed

- The M0, M1 and M2 milestone apps and the CLAP host in `plugins/` (ADR 0111).
  `apps/m3` is the only application; the content bank, denormal flush and render
  hash it still uses moved into `apps/m3/src`. The CLAP host was never wired
  into the app, which hosts VST3 only.
- The Session View, the clip launcher, scenes, launch quantize, legato, follow
  actions and session capture (ADR 0110). Older projects still open; their launch
  data is ignored. The mixer now plays the arrangement.
- The Pluck, WaveFM, PhlyWave and Granular instruments (ADR 0121). The built-in
  instruments are PhlySynth, Drum Rack and Multisample; dropping an audio file
  on a track still makes a Sampler. Older projects open: Pluck, WaveFM and
  PhlyWave tracks keep their clips with an empty instrument, Granular tracks
  become Sampler tracks on the same file.
- The factory sample pack is no longer in the repository; it is a separate,
  optional download (see README).

## 0.1.0 — 28 October 2026

The first internal build (not published): a working DAW, not a finished product. Windows 10/11
x64, AGPLv3. What was verified, and what was not, is in
[docs/STATUS.md](docs/STATUS.md); this file only says what is in the box.

### Engine

- One clip model: `Clip { contentRef, placement, loopStart/End }`.
- Sample-accurate scheduling: every process block is split at event boundaries.
- Plugin delay compensation through every summing point and the record path.
- Lock-free SPSC queues between the message and audio threads; no allocation,
  locks or I/O on the audio thread.
- Deterministic offline render, pinned by a golden hash.

### Arrangement

- Arrangement timeline: move, trim, split (`CTRL+E`), join (`CTRL+J`), cut,
  copy, paste, duplicate, cross-track moves, drag-in from Explorer.
- Unlimited normal tracks, groups (nested, collapsible) and returns; draggable
  track order; mixer strips with `OUT`, post-fader sends, live solo/mute and a
  master fader.
- Transport loop region and markers, both in the project.
- Automation for volume, pan, built-in devices, the sampler, VST3 effects and
  the track's VST3 instrument.

### Recording

- Multitrack audio takes: every armed track writes its own input, with record
  delay compensation.
- Input monitoring through the armed track's inserts, fader and sends.
- Punch in/out on the loop region, cut sample-accurately at both edges.
- Loop recording: one clip per turn, all in one undo step.
- Take comping: takes live inside the clip; switching one is a single undoable
  swap.
- Count-in before the record point (off / 1 bar / 2 bars), never written into
  the take.
- Live MIDI from a keyboard into the armed clip.

### Instruments and effects

- 22 built-in effects (EQ3/EQ8, compressor, limiter, gate, transient, reverb,
  convolution, delay, drive, tape, crush, chorus, flanger, phaser, filter,
  de-esser, width, meter, sidechain, multiband and more) as insert devices.
- Sampler with start/end, root, ADSR, gate, loop and filter; PhlySynth with
  three oscillators, two filters, LFO, mod matrix and factory presets; Pluck;
  Granular; WaveFM; MultiSample; Drum Rack.
- VST3 instruments and effects scanned and hosted in their own processes with
  crash isolation, PDC, editor, patch state in the project and parameter
  automation.

### Files, export and interface

- New / Open / Save As, atomic writes, a recovery copy when the project folder
  is not writable, templates, editable keyboard shortcuts.
- Project schema v26; every older file still opens.
- Export Audio (WAV/AIFF/FLAC/MP3, 16/24/32-bit float, TPDF dither at 16-bit),
  Export Loop Region and Export Stems (one file per normal track).
- 16 themes plus custom background/panel/accent colours, resizable panels and a
  layout that scales with the window.
