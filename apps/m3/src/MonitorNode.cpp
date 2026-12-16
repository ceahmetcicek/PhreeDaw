#include "MonitorNode.h"

#include <algorithm>

namespace phree::m3
{

void MonitorNode::setInput (const float* left, const float* right, int samples) noexcept
{
    if (left == nullptr || samples <= 0)
    {
        left_ = nullptr;
        right_ = nullptr;
        samples_ = 0;
        return;
    }

    left_ = left;
    right_ = right != nullptr ? right : left;
    samples_ = std::min (samples, maxBlockSize_);
}

void MonitorNode::prepare (double, int maxBlockSize)
{
    maxBlockSize_ = maxBlockSize;
    reset();
}

void MonitorNode::reset() noexcept
{
    left_ = nullptr;
    right_ = nullptr;
    samples_ = 0;
}

void MonitorNode::process (float* const* channels,
                           int numChannels,
                           int numSamples) noexcept
{
    // Consume whatever was handed in, even when this block cannot be written:
    // the input pointers are only valid for the block that set them.
    const float* inLeft = left_;
    const float* inRight = right_;
    const int count = inLeft != nullptr ? std::min (numSamples, samples_) : 0;

    reset();

    if (count <= 0 || channels == nullptr || numChannels < 2)
        return;

    float* outLeft = channels[0];
    float* outRight = channels[1];

    if (outLeft == nullptr || outRight == nullptr)
        return;

    for (int i = 0; i < count; ++i)
    {
        outLeft[i] += inLeft[i];
        outRight[i] += inRight[i];
    }
}

} // namespace phree::m3
