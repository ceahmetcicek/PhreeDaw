# PhreeDaw

PhreeDaw is an open-source, Windows-only Digital Audio Workstation (DAW) built around an arrangement timeline and a mixer over a single unified clip model. It features MIDI tracks, audio tracks, nested group and return tracks, and a master channel with no fixed track or insert limits.

## Project Status

PhreeDaw is an early-stage open source project under active development. While it has an extensive suite of automated unit tests covering engine DSP, scheduling, graph routing, undo transactions, and plugin hosting, manual testing across varied hardware and real-world studio sessions remains limited.

Pre-built Windows installers are published on the [Releases](https://github.com/ceahmetcicek/PhreeDaw/releases) page.

For an honest accounting of verified functionality, automated test suites, and known limitations, refer to [docs/STATUS.md](docs/STATUS.md). Detailed version history can be found in [CHANGELOG.md](CHANGELOG.md), and future plans in [ROADMAP.md](ROADMAP.md).

---

## Features

- **Single Clip Model**: Every view (arrangement timeline, piano roll, mixer) reads the exact same `Clip { contentRef, placement, loop }` structure.
- **Arrangement Timeline**:
  - Linear timeline with sample-accurate placement, clip move, trim, split (`Ctrl+E`), join (`Ctrl+J`), duplicate (`Ctrl+D`), and cross-track moves.
  - Ableton-style click routing: track headers select tracks/devices, clip name bands select clips, empty lanes or clip bodies select time ranges, and only the ruler moves the playhead.
  - Transport loop region, project markers, and lane-specific range edits.
  - Unlimited tracks, nested collapsible groups, post-fader send/return buses, and a dedicated master channel strip with stereo peak metering and its own device chain (inserts, EQ and compressor ahead of the master fader).
- **Piano Roll & MIDI Editing**:
  - Full note editing (move, resize, multi-select, pitch shift with arrow keys, velocity lane).
  - Quantize (`Ctrl+U`), humanize, chord generation, arpeggiation, and legato tools.
  - Non-destructive note transformations: Key/Scale Snap, Note Repeat, Delay, Join, and Split at grid.
  - Piano roll 4×16 step grid (`STEPS`) and algorithmic generators for melodies, rhythms, and chords.
  - Screen keyboard (`KEYS`, toggle with `M`, octave shift with `Z`/`X`).
- **Live MIDI Effect Chain**:
  - Per-track real-time MIDI effect chain (`MidiFx`): **Chord**, **Pitch**, **Scale**, **Velocity**, **Note Length**, **Random**, **Note Echo**, and **Step Sequencer**, in a chain the live arpeggiator is part of.
  - **Step Sequencer**: 16 note/on steps with Key and Free modes, 1/4–1/32 rate, 1–16 steps, gate and root. Steps land sample-accurately on the song grid; the card switches between its five settings and the 16 step columns with the **STEPS** chip, and eight factory patterns are included.
  - Reorderable chain: the same left/right arrows as audio inserts move a card one slot (one undo step each), so an effect after the arpeggiator processes the notes it plays. MIDI effects stay ahead of the instrument card; a chain without the arpeggiator marker keeps it last, so existing projects sound the same.
  - Device cards with live parameter tweaking via lock-free controls, bypass toggles, and undo/redo support.
- **Instruments & Synthesis**:
  - **PhlySynth**: Multi-oscillator analog-modeling synth with dual filters, mod matrix, LFOs, and a 232-preset factory library (including 36 bass and 37 lead presets).
  - **Sampler & MultiSample**: Single-sample chromatic sampler and 16-zone multisampler with root note detection from filenames.
  - **Drum Rack**: 16-pad drum sampler with per-pad tuning, level, pan, and factory kits.
- **Stock Audio Effects**:
  - 22 built-in audio effects: EQ8 (with interactive curve window), EQ3, Compressor, Limiter, Multiband compressor, Sidechain compressor, Gate, Convolve (with custom impulse response loading), Reverb, Delay, Drive, Tape, Crush, Chorus, Flanger, Phaser, Filter, De-Esser, Transient, Width, and Meter.
  - Stock effect presets discoverable in browser trees and switchable via the **Preset** chip on device cards.
  - Dedicated **Vocal chain** insert macro (De-Esser → Comp → EQ).
- **VST3 Hosting & Crash Isolation**:
  - Hosts VST3 instruments and effects in isolated child processes with shared-memory audio bridges.
  - Plugin delay compensation (PDC) throughout the audio graph.
  - If a plugin crashes, the host process isolates the fault; the DAW stays running, the track is silenced, and the instrument can be restarted.
- **Audio Editing & Warping**:
  - In-app sample editor with zoom, trim, loop, and offline pitch shift.
  - Audio time-stretching (**WARP**) using Signalsmith Stretch, featuring transient anchor detection and 4 ms segment boundary crossfades.
  - Sample slicing (manual or transient detection) and **To MIDI** conversion.
  - Offline audio repair: **Denoise** (spectral subtraction) and **Declick**.
  - Monophonic **Pitch** correction snapping to musical scales with variable strength.
- **Recording**:
  - Multitrack audio recording with record delay compensation.
  - Input monitoring through the armed track's channel strip and inserts.
  - Punch-in / punch-out on loop regions and take management within clips.
  - Live MIDI recording from keyboards and controllers.
- **Projects & Library**:
  - Folder project bundles (`<name>/<name>.phd` and `<name> Media/`).
  - **Collect All and Save**: Copies referenced external audio, sampler files, drum samples, and impulse responses into the project bundle.
  - Dirty state tracking against a saved baseline, prompting `Save` / `Don't Save` / `Cancel` when closing or switching projects.
  - **User Library** at `Documents\PhreeDaw\User Library` (`Samples` and `Kits` folders) with browser integration.
- **Export**:
  - Offline mixdown to 24-bit WAV, AIFF, FLAC, and stereo MP3 (128, 192, 256, 320 kbps) via Windows Media Foundation.
  - Sample rate conversion supporting 44.1, 48, 88.2, 96, and 192 kHz.
  - Stem export (one WAV per track).
- **Interface**:
  - English, Turkish and German interface (Settings → Language).
  - Carbon & Ember design language with embedded Manrope typography.
  - 16 color themes plus custom background/panel/accent palette pickers.
  - Proportional window scaling and resizable panels.

---

## System Requirements

- Windows 10 or Windows 11 (64-bit x64)
- Visual Studio 2022 or newer with the "Desktop development with C++" workload
- CMake ≥ 3.28
- Git (JUCE 8.0.9 is fetched automatically via CMake `FetchContent`)

---

## Building from Source

Clone the repository and build using CMake:

```powershell
# Configure the build (MSVC 2022/2026, x64)
cmake -S . -B build -G "Visual Studio 18 2026" -A x64

# Compile the Release build
cmake --build build --config Release
```

*(If you are using Visual Studio 2022, specify `-G "Visual Studio 17 2022"` instead.)*

The CMake build automatically fetches JUCE 8.0.9 into a local dependency cache. No manual installation of JUCE or local SDK paths is required.

---

## Running Tests

Execute the automated test suite with `ctest`:

```powershell
ctest --test-dir build -C Release --output-on-failure
```

Tests include audio graph verification, DSP node tests, clip and model persistence tests, and a deterministic golden render test (`golden.phd`).

---

## Running PhreeDaw

The Release build includes a post-build step that copies the executable to:
```
%LOCALAPPDATA%\Programs\PhreeDaw\PhreeDaw M3.exe
```
and points the desktop shortcut `PhreeDaw.lnk` to that location. Always launch PhreeDaw from the installed location (or via the desktop shortcut). Running directly from inside the source build folder may run under restricted integrity tokens that prevent saving projects.

### Factory sample pack (optional, separate download)

The factory sample pack is **not** part of this repository and is not built or
installed with it. It is an optional, separate download; extract it to:

```
Documents\PhreeDaw\User Library\Factory Samples
```

Then launch PhreeDaw (it creates `Documents\PhreeDaw\User Library` on first
run) or use **User Library → Refresh** in the browser. With no pack installed,
the browser shows an empty **User Library** and the drum kit menus report that
the pack is not installed; everything else works. No download URL is given here
yet — the link does not exist.

Render a whole project to an audio file without opening a window (WAV, AIFF, FLAC or MP3, chosen by the extension). Render a copy, not your original project:
```powershell
& "%LOCALAPPDATA%\Programs\PhreeDaw\PhreeDaw M3.exe" --export-mix <project.phd> <out.wav>
```

Headless command-line plugin verification tools:
```powershell
& "%LOCALAPPDATA%\Programs\PhreeDaw\PhreeDaw M3.exe" --render-plugin <path-to-plugin.vst3>
& "%LOCALAPPDATA%\Programs\PhreeDaw\PhreeDaw M3.exe" --render-effect <path-to-effect.vst3>
& "%LOCALAPPDATA%\Programs\PhreeDaw\PhreeDaw M3.exe" --render-plugin-crash <path-to-plugin.vst3>
& "%LOCALAPPDATA%\Programs\PhreeDaw\PhreeDaw M3.exe" --plugin-matrix <path-to-plugins.xml>
```

---

## Repository Structure

```
engine/        Real-time audio core: transport, scheduler, and node contracts (no JUCE dependency)
graph/         Audio processing graph, node pools, and plugin delay compensation (PDC)
dsp/           Gain, pan, and sampler DSP nodes
model/         Unified clip model, pattern storage, commands/undo, and JSON persistence
apps/m3/       Main PhreeDaw DAW application: timeline, mixer, synth, devices, browser, hosting
third_party/   Signalsmith Stretch, Signalsmith Linear, and PhlyAudio DSP cores
tests/         Unit test suites and golden render verification fixtures
docs/          Architectural Decision Records (ADRs), status reports, and user guides
```

---

## Contributing and Architectural Rules

Please read [CONTRIBUTING.md](CONTRIBUTING.md) before submitting changes. Strict real-time safety invariants apply to all code running on the audio thread:
- No heap allocations, locks, mutexes, file I/O, or system calls on the audio thread.
- Thread communication strictly through lock-free SPSC queues.
- Sample-accurate event scheduling.
- Full plugin delay compensation (PDC).
- Every model mutation must go through an undoable command.

Any significant architectural decisions must be documented in an Architectural Decision Record in `docs/adr/`.

---

## Documentation

- [docs/STATUS.md](docs/STATUS.md) — Current verified state, test results, and known limits.
- [docs/CHECKLIST.md](docs/CHECKLIST.md) — Feature status checklist.
- [docs/TEST-LISTESI.md](docs/TEST-LISTESI.md) — Manual testing checklist.
- [docs/KULLANIM.md](docs/KULLANIM.md) — Turkish user manual and keyboard reference.
- [docs/adr/](docs/adr/) — Architectural Decision Records (ADRs 0001–0123).
- [CHANGELOG.md](CHANGELOG.md) — Release notes and changelog.
- [ROADMAP.md](ROADMAP.md) — Architecture, scope boundaries, and milestones.
- [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) — Third-party licenses and credits.

---

## License

PhreeDaw is licensed under the **GNU Affero General Public License v3** (AGPLv3) — see [LICENSE](LICENSE).

Steinberg's ASIO SDK is not included in the main build because its license is incompatible with the AGPLv3. Low-latency audio on Windows is provided natively via **WASAPI Exclusive Mode**.

For details on third-party libraries and assets, see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
