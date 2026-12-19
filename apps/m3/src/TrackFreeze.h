#pragma once

#include <phree/model/Project.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace phree::m3
{

class ArrangementPlayer;

/// Why a track cannot be frozen (ADR 0125).
enum class FreezeRefusal
{
    none,
    noTrack,         // unknown id, or the master
    notNormal,       // a group or a return: nothing of its own to render
    alreadyFrozen,
    noClips,         // nothing would play
    sidechain        // a sidechain compressor listens to another track
};

[[nodiscard]] FreezeRefusal freezeRefusal (const model::Project& project, model::TrackId track);

/**
    The project a freeze renders (ADR 0125): a copy that holds only `track`,
    routed straight to a master with no devices, no lanes and the fader at
    0 dB, and with the track's own fader at 0 dB, centred, unmuted and
    unsoloed, without sends and without volume/pan lanes. Its instrument,
    MIDI effects, inserts, strip and device lanes are untouched, so the mix
    of that copy is exactly the track's pre-fader signal: GainNode is
    bit-exact unity at 0 dB and centre pan.

    Empty when freezeRefusal() is not none or a step could not be applied.
    Message thread; allocates.
*/
[[nodiscard]] std::optional<model::Project> makeFreezeRenderProject (const model::Project& project,
                                                                     model::TrackId track);

/// A rendered freeze: the signal from timeline sample `start` on. Leading
/// and trailing exact zeros are cut, nothing else, so the samples kept are
/// exactly what the live chain produced there.
struct FreezeRender
{
    std::vector<float> left, right;
    std::int64_t start = 0;
};

/// Where the tail ends: after the last clip, the render runs until the signal
/// has stayed below `threshold` for `quietSeconds`, or for `capSeconds` at most.
struct FreezeTail
{
    double quietSeconds = 0.25;
    double capSeconds = 30.0;
    float threshold = 1.0e-6f;
};

/**
    Renders a built player (normally over makeFreezeRenderProject()) from
    timeline 0 to its last clip plus the tail. The graph's latency is rendered
    extra and dropped from the front, as renderOffline() does, so sample i of
    the result lines up with timeline sample start + i (PDC).

    `afterBlock (done, expected)` runs after every block: `expected` is the
    length up to the last clip (the tail is open-ended), and returning false
    aborts. Any thread that is not an audio thread, with the player attached
    to no callback; allocates. False on abort or an empty player. A silent
    track gives true with an empty result.
*/
bool renderFreeze (ArrangementPlayer& player, double sampleRate, int blockSize, FreezeRender& out,
                   const std::function<bool (std::int64_t, std::int64_t)>& afterBlock = {},
                   FreezeTail tail = {});

} // namespace phree::m3
