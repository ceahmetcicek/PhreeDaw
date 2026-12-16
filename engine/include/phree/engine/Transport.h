#pragma once

#include <algorithm>
#include <cstdint>

namespace phree::engine
{

/**
    Transport clock.

    M0 scope: constant tempo, no tempo map, no time signature changes.
    Position is an absolute sample counter so that every downstream component
    can be sample-accurate without accumulating floating point error.
*/
class Transport
{
public:
    void prepare (double sampleRate) noexcept
    {
        sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
        updateBeatLength();
    }

    void setTempo (double bpm) noexcept
    {
        bpm_ = std::clamp (bpm, 20.0, 999.0);
        updateBeatLength();
    }

    double tempo() const noexcept        { return bpm_; }
    double sampleRate() const noexcept   { return sampleRate_; }
    double samplesPerBeat() const noexcept { return samplesPerBeat_; }

    void start() noexcept { playing_ = true; }
    void stop() noexcept  { playing_ = false; }
    bool isPlaying() const noexcept { return playing_; }

    void setPosition (int64_t samples) noexcept { position_ = samples; }
    int64_t position() const noexcept { return position_; }

    void advance (int numSamples) noexcept { position_ += numSamples; }

    double ppqAt (int64_t sample) const noexcept
    {
        return (double) sample / samplesPerBeat_;
    }

private:
    void updateBeatLength() noexcept
    {
        samplesPerBeat_ = sampleRate_ * 60.0 / bpm_;
    }

    double sampleRate_ = 48000.0;
    double bpm_ = 120.0;
    double samplesPerBeat_ = 24000.0;
    int64_t position_ = 0;
    bool playing_ = false;
};

} // namespace phree::engine
