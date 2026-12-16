#pragma once

#include <phree/model/Clip.h>

#include <algorithm>
#include <cmath>

namespace phree::m3
{

/**
    The slice of a clip's content that actually repeats.

    model::Loop stores sample positions at the project sample rate; content is
    in beats. The engine converts it once, in build() (tempo is fixed for the
    lifetime of an engine).

    Inactive or invalid loops (empty, inverted, outside the content) fall back
    to the whole content cycle, which is the behaviour of every clip before
    loop support existed.
*/
struct LoopWindow
{
    double startBeat = 0.0;
    double endBeat = 0.0;
    bool active = false;

    friend bool operator== (const LoopWindow&, const LoopWindow&) = default;
};

[[nodiscard]] inline LoopWindow loopWindowFor (const model::Loop& loop,
                                               double lengthBeats,
                                               double samplesPerBeat) noexcept
{
    LoopWindow window { 0.0, lengthBeats, false };

    if (! loop.enabled || ! (samplesPerBeat > 0.0)
        || ! std::isfinite (lengthBeats) || ! (lengthBeats > 0.0))
        return window;

    const double start = std::clamp ((double) loop.start / samplesPerBeat,
                                     0.0, lengthBeats);
    const double end = std::clamp ((double) loop.end / samplesPerBeat,
                                   0.0, lengthBeats);

    // Require an audible slice; a denormal-sized loop is treated as invalid.
    if (end - start <= 1.0e-9)
        return window;

    window.startBeat = start;
    window.endBeat = end;
    window.active = true;
    return window;
}

} // namespace phree::m3
