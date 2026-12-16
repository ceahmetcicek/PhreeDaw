#pragma once

#include <cstdint>
#include <cstring>

namespace phree::m3
{

/**
    FNV-1a over the raw IEEE-754 bits of a stereo render.

    Shared by the app and the tests so the golden hash means the same thing in
    both places. Bit-exact by design: the golden render protocol compares
    hashes, not approximate audio.
*/
constexpr std::uint64_t kHashOffset = 1469598103934665603ull;
constexpr std::uint64_t kHashPrime = 1099511628211ull;

inline std::uint64_t hashSample (std::uint64_t hash, float sample) noexcept
{
    std::uint32_t bits = 0;
    std::memcpy (&bits, &sample, sizeof (bits));
    hash ^= bits;
    hash *= kHashPrime;
    return hash;
}

inline std::uint64_t hashBuffer (std::uint64_t hash, const float* data,
                                 int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
        hash = hashSample (hash, data[i]);

    return hash;
}

inline std::uint64_t hashStereo (const float* left, const float* right,
                                 int numSamples) noexcept
{
    return hashBuffer (hashBuffer (kHashOffset, left, numSamples), right, numSamples);
}

} // namespace phree::m3
