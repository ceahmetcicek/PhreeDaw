#include "phree/engine/Engine.h"

#include <algorithm>

namespace phree::engine
{

void Engine::prepare (double sampleRate, int /*maxBlockSize*/) noexcept
{
    transport_.prepare (sampleRate);
    click_.prepare (sampleRate);
}

void Engine::process (float* left, float* right, int numSamples) noexcept
{
    std::fill (left, left + numSamples, 0.0f);
    std::fill (right, right + numSamples, 0.0f);

    const int64_t start = transport_.position();

    click_.render (left, right, numSamples, start, transport_);

    transport_.advance (numSamples);
}

} // namespace phree::engine
