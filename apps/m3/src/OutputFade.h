#pragma once

#include <atomic>

namespace phree::m3
{

/**
    A short fade on the device output, for the moments the engine has to be
    replaced while it plays. Cutting a running signal to silence and starting it
    again each make a click; a few milliseconds of ramp make it a brief dip.

    The message thread asks with fadeOut() and waits for isSilent(); fadeIn()
    lets the sound back in. process() runs on the audio thread: atomics and
    multiplication only, and with the fade open it touches nothing, so normal
    playback stays bit-identical.
*/
class OutputFade
{
public:
    static constexpr int rampSamples = 240;

    void fadeOut() noexcept
    {
        silent_.store (false, std::memory_order_relaxed);
        target_.store (0.0f, std::memory_order_release);
    }

    void fadeIn() noexcept { target_.store (1.0f, std::memory_order_release); }

    [[nodiscard]] bool isSilent() const noexcept { return silent_.load (std::memory_order_acquire); }

    /// Audio thread. `right` may be null for a mono output.
    void process (float* left, float* right, int numSamples) noexcept
    {
        const float target = target_.load (std::memory_order_acquire);

        if (gain_ == 1.0f && target == 1.0f)
            return;

        const float step = 1.0f / (float) rampSamples;

        for (int i = 0; i < numSamples; ++i)
        {
            if (gain_ < target)
                gain_ = gain_ + step < target ? gain_ + step : target;
            else if (gain_ > target)
                gain_ = gain_ - step > target ? gain_ - step : target;

            left[i] *= gain_;

            if (right != nullptr)
                right[i] *= gain_;
        }

        if (gain_ == 0.0f && target == 0.0f)
            silent_.store (true, std::memory_order_release);
    }

private:
    std::atomic<float> target_ { 1.0f };
    std::atomic<bool> silent_ { false };
    float gain_ = 1.0f;   // audio thread, or while the callback is detached
};

} // namespace phree::m3
