# Third-Party Notices

PhreeDaw incorporates or interfaces with third-party software and assets. This document details each dependency, its version or pin, its license, and where its license text is located in the repository.

---

## Dependencies with License Texts in the Repository

Items 1–4 are vendored in this repository together with their license texts. Item 5 (the factory
sample pack) is an optional asset, not a dependency, and is not distributed in this repository.

### 1. signalsmith-stretch
- **Pin / Location**: `third_party/signalsmith-stretch/`
- **License**: MIT License
- **License Text**: [third_party/signalsmith-stretch/LICENSE.txt](third_party/signalsmith-stretch/LICENSE.txt)
- **Copyright**: Copyright (c) 2022 Geraint Luff / Signalsmith Audio Ltd.

### 2. signalsmith-linear
- **Pin / Location**: `third_party/signalsmith-linear/`
- **License**: MIT License
- **License Text**: [third_party/signalsmith-linear/LICENSE.txt](third_party/signalsmith-linear/LICENSE.txt)
- **Copyright**: Copyright (c) 2025 Signalsmith Audio

### 3. phly_core
- **Pin / Location**: `third_party/phly_core/`
- **License**: GNU Affero General Public License v3 (AGPLv3)
- **License Text**: [third_party/phly_core/LICENSE](third_party/phly_core/LICENSE)
- **Description**: Audio DSP effect cores and algorithms, plus the PhlySynth
  (`SynthEngine`, `SynthVoice`, `SynthArp`, `SynthRandomizer`; ADR 0070) and
  PhlyWave (`WaveEngine`, `WaveVoice`, `WaveTable`; ADR 0117) instruments, copied
  from the same author's PhlyAudio project.

### 4. Manrope Font
- **Pin / Location**: `apps/m3/assets/fonts/` (`ManropeRegular.ttf`, `ManropeBold.ttf`)
- **License**: SIL Open Font License, Version 1.1 (OFL-1.1)
- **License Text**: [apps/m3/assets/fonts/Manrope-OFL.txt](apps/m3/assets/fonts/Manrope-OFL.txt)
- **Copyright**: Copyright 2018 The Manrope Project Authors (https://github.com/googlefonts/manrope)

### 5. Factory Samples (not in this repository)
- **Status**: The factory sample pack is **not part of this source repository** and is not built or shipped with it. It is a separate, optional download that the user extracts to `Documents\PhreeDaw\User Library\Factory Samples`.
- **Contents**: One-shot WAV samples only (no loops, demos, covers or previews), 24-bit / 44.1 kHz, played back by the Drum Rack, Sampler and MultiSample devices when they are pointed at the library.
- **Origin**: AI-generated audio, produced for this project.
- **License**: CC0 1.0 Universal (Public Domain Dedication) — free to use, modify and redistribute, including in music and software, with no attribution required.
- **License Text**: Not stored in this repository, because the pack itself is not distributed here. The CC0 1.0 text is available from Creative Commons at <https://creativecommons.org/publicdomain/zero/1.0/>.

---

## Missing

The license texts for the following dependencies are not stored directly within the repository source tree:

### 1. JUCE
- **Version / Tag**: 8.0.9 (pinned via CMake `FetchContent` in root `CMakeLists.txt`)
- **Repository**: `https://github.com/juce-framework/JUCE.git`
- **License**: GNU Affero General Public License v3 (AGPLv3)
- **Status**: Fetched automatically by CMake at configure/build time into `.deps/`; no static copy of the license file is checked into git.

### 2. VST3 SDK (as used through JUCE)
- **Source**: Steinberg VST3 SDK, utilized through JUCE's hosting wrapper (`juce_audio_processors`) under JUCE's GPLv3-compatible path.
- **License**: Steinberg VST3 SDK License / GPLv3
- **Status**: Provided upstream through JUCE; no separate license text file is checked into this repository.
