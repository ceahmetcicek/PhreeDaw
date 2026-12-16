#include "ArrangementRender.h"

#include "ArrangementPlayer.h"

#include <algorithm>
#include <cstddef>

namespace phree::m3
{

bool renderOffline (ArrangementPlayer& player, std::int64_t start, std::int64_t frames,
                    int blockSize, std::vector<float>& left, std::vector<float>& right,
                    const std::function<bool()>& afterBlock)
{
    left.clear();
    right.clear();

    if (! player.isBuilt() || start < 0 || frames <= 0 || blockSize <= 0)
        return false;

    // The graph output lags the timeline by its latency (PDC): render that
    // much extra and drop it from the front so sample 0 of the file is the
    // timeline at `start`. Past the last clip the graph keeps running.
    const std::int64_t latency = std::max (0, player.latencySamples());
    const std::int64_t total = frames + latency;

    left.assign ((std::size_t) total, 0.0f);
    right.assign ((std::size_t) total, 0.0f);

    player.setStopAtEnd (false);
    player.setPositionImmediately (start);
    player.setPlaying (true);

    for (std::int64_t done = 0; done < total;)
    {
        const int n = (int) std::min<std::int64_t> (blockSize, total - done);
        player.process (left.data() + done, right.data() + done, n);
        done += n;

        if (afterBlock && ! afterBlock())
        {
            player.setPlaying (false);
            player.setStopAtEnd (true);
            left.clear();
            right.clear();
            return false;
        }
    }

    left.erase (left.begin(), left.begin() + latency);
    right.erase (right.begin(), right.begin() + latency);
    player.setStopAtEnd (true);
    player.setPlaying (false);
    return true;
}

void applyTpdfDither (std::vector<float>& samples, int bits, unsigned seed)
{
    if (bits <= 0 || bits >= 32)
        return;

    const float lsb = 1.0f / (float) (1u << (bits - 1));
    unsigned state = seed == 0 ? 0x9e3779b9u : seed;
    const auto uniform = [&state]
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (float) (state & 0xffffff) / (float) 0xffffff - 0.5f;   // -0.5..0.5
    };

    for (auto& sample : samples)
        sample += (uniform() + uniform()) * lsb;
}

} // namespace phree::m3
