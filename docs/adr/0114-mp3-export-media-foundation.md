# 0114 — MP3 export through Windows Media Foundation

- Status: accepted and implemented (1 November 2026)
- Supersedes: partial limitation in ADR 0012, 0063, and 0091

## Context

JUCE provides native audio format writers for WAV, AIFF, and FLAC, but lacks a built-in MP3 writer. Bundling third-party MP3 encoder binaries or libraries (such as LAME) introduces licensing friction, build complexity, and potential LGPL/GPL incompatibilities. Checklist item 10 called for MP3 export on Windows.

## Decision

- Stereo MP3 export is implemented through Windows Media Foundation (`apps/m3/src/Mp3Writer.h/.cpp`).
- Uses `IMFSinkWriter` fed with 16-bit PCM audio, outputting MPEG-1 Layer III audio.
- **Bitrates**: 128, 192, 256, and 320 kbps selectable in FILE → Export Format; any other value defaults to 320 kbps (`mp3Bitrate()`).
- **Sample rate handling**:
  - Media Foundation accepts 44.1 kHz and 48 kHz.
  - Multiples of 44.1 kHz (including 88.2 and 176.4 kHz) map to 44.1 kHz; other rates (48, 96, 192 kHz) map to 48 kHz (`mp3SampleRate()`).
  - Resampling is performed on the audio buffer before encoding using the windowed sinc resampler (ADR 0091).
- **Thread safety**:
  - MP3 encoding runs exclusively on the message thread. It initializes COM and Media Foundation, allocates memory, and performs file I/O. It never touches the real-time audio thread.
- **Failure handling**:
  - Encodes to a `juce::TemporaryFile` and swaps upon completion.
  - On failure (e.g. Windows N editions lacking the Media Feature Pack, or disk errors), cleans up any temporary output and returns a human-readable error string.

## Consequences

- No external third-party encoding libraries are bundled; the AGPLv3 license boundary remains clean.
- Only supported on Windows systems where Media Foundation and the MP3 codec are present.
- Windows N editions require the Windows Media Feature Pack to encode MP3s.

Next ADR number: 0115.
