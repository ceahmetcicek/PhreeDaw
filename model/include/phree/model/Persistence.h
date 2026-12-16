#pragma once

#include <optional>
#include <string>

namespace phree::model
{

class Project;

/**
    JSON persistence, `"schemaVersion": 22` (v22 adds the clip warp `stretch`
    and `markers`, ADR 0094; v19 adds the fixed per-track
    `strip` — EQ and dynamics, ADR 0082;
    v18 adds the optional per-clip `takes` array of inactive takes, ADR 0077;
    v17 adds the root `masterGainDb`;
    v16 adds per-clip transpose; v15 adds per-track routing (`kind`, `output`,
    `sends`); v14 adds the per-clip `warp`; v13 added the root `loop`; v12
    added per-track `inserts`; v11 added the project `sampleRate`; v10 adds
    per-track `automation`;
    v9 added the per-clip `mix`;
    v8 added the root `audioFiles` pool and the placement `offset`; v7 added
    the optional per-track `pluginState`, base64 of the chunk a hosted plugin
    wrote; v6 adds the root `patterns` array and per-track `instrument`; v5
    added the `markers` array; v4 added `followAction` and `followAfterBeats`
    to launch props; v3 added per-track `gainDb`, `pan`, `mute` and `solo`; v2
    added `timeSignature`; v1 files are still read and default to 4/4, v1/v2
    tracks default to a unity, centre, unmuted mix, v1-v3 clips default to no
    follow action, v1-v4 files default to no markers, v1-v5 files to no
    patterns and no track instruments, v1-v6 files to no plugin state, v1-v7
    files to an empty audio pool and offset 0, v1-v8 clips to a neutral mix,
    v1-v13 clips to no warp, v1-v14 tracks to normal routing (master output,
    no sends), v1-v16 projects to a unity master gain, and v1-v18 tracks to a
    channel strip with both devices off).

    - serialise() is deterministic: the same project always produces the same
      bytes, so tests compare strings to prove byte-identical undo/redo state.
    - deserialise() validates everything — syntax, schemaVersion, field
      types/ranges, unique ids and the non-overlap invariant. Any problem
      yields std::nullopt plus a human-readable `error`; never a partially
      loaded project, never a crash on malformed input.
    - A newer, missing or otherwise unexpected schemaVersion is rejected,
      never silently accepted or guessed at. Supported: 1 to 19.

    Message-thread only; may allocate. Includes no audio headers.
*/
[[nodiscard]] std::string serialise (const Project&);

[[nodiscard]] std::optional<Project> deserialise (const std::string& document,
                                                  std::string& error);

} // namespace phree::model
