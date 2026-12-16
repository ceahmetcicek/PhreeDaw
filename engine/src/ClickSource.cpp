#include "phree/engine/ClickSource.h"

#include <algorithm>
#include <cmath>

namespace phree::engine
{

namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;
constexpr int maxScheduledPerBlock = 512;
}

void ClickSource::prepare (double sampleRate) noexcept
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    voiceLength_ = (int64_t) std::llround (sampleRate_ * tailSeconds);

    for (auto& v : voices_)
        v.active = false;

    nextVoice_ = 0;
}

void ClickSource::trigger (int64_t sample, bool accent) noexcept
{
    auto& v = voices_[nextVoice_];
    nextVoice_ = (nextVoice_ + 1) % maxVoices;

    v.startSample = sample;
    v.lengthSamples = voiceLength_;
    v.frequency = accent ? 1500.0 : 1000.0;
    v.gain = accent ? 0.80 : 0.45;
    v.active = true;
}

void ClickSource::render (float* left, float* right, int numSamples,
                          int64_t startSample, const Transport& transport) noexcept
{
    if (numSamples <= 0)
        return;

    const int64_t blockEnd = startSample + numSamples;

    // 1. Schedule beat events that fall inside this block. No quantization to
    //    block boundaries: a beat lands on its exact sample.
    if (transport.isPlaying())
    {
        const double spb = transport.samplesPerBeat();

        if (spb > 0.0)
        {
            int64_t beat = (int64_t) std::ceil ((double) startSample / spb);
            int guard = 0;

            for (;;)
            {
                int64_t when = (int64_t) std::llround ((double) beat * spb);

                if (when < startSample)
                    when = startSample;

                if (when >= blockEnd)
                    break;

                trigger (when, (beat % beatsPerBar) == 0);
                ++beat;

                if (++guard >= maxScheduledPerBlock)
                    break;
            }
        }
    }

    // 2. Render active voices, clipped to the block.
    for (auto& v : voices_)
    {
        if (!v.active)
            continue;

        const int64_t voiceEnd = v.startSample + v.lengthSamples;
        const int64_t from = std::max (startSample, v.startSample);
        const int64_t to = std::min (blockEnd, voiceEnd);

        for (int64_t s = from; s < to; ++s)
        {
            const double t = (double) (s - v.startSample) / sampleRate_;
            const double env = std::exp (-t / decayTau);
            const double value = std::sin (twoPi * v.frequency * t) * env * v.gain;
            const int i = (int) (s - startSample);

            left[i] += (float) value;
            right[i] += (float) value;
        }

        if (voiceEnd <= blockEnd)
            v.active = false;
    }
}

} // namespace phree::engine
