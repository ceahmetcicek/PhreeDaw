#include "MidiArp.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <sstream>

namespace phree::m3
{

namespace
{
    constexpr const char* kModes[] = { "up", "down", "updown", "random" };
}

std::string encodeArp (const ArpSettings& settings)
{
    std::ostringstream out;

    if (! settings.enabled)
        out << "bypass=1\n";

    out << "mode=" << kModes[(int) settings.mode] << "\n"
        << "rate=" << settings.rateBeats << "\n"
        << "octaves=" << settings.octaves << "\n"
        << "gate=" << settings.gate << "\n";
    return out.str();
}

ArpSettings decodeArp (const std::string& text)
{
    ArpSettings settings;

    if (text.empty())
        return settings;

    settings.enabled = true;
    std::istringstream in (text);
    std::string line;

    while (std::getline (in, line))
    {
        const auto eq = line.find ('=');

        if (eq == std::string::npos)
            continue;

        const auto id = line.substr (0, eq);
        const auto value = line.substr (eq + 1);

        if (id == "bypass")
        {
            settings.enabled = value != "1";
        }
        else if (id == "mode")
        {
            for (int i = 0; i < 4; ++i)
                if (value == kModes[i])
                    settings.mode = (ArpMode) i;
        }
        else if (id == "rate")
        {
            const double rate = std::strtod (value.c_str(), nullptr);

            if (std::isfinite (rate))
                settings.rateBeats = std::clamp (rate, 1.0 / 32.0, 4.0);
        }
        else if (id == "octaves")
        {
            settings.octaves = std::clamp (std::atoi (value.c_str()), 1, 4);
        }
        else if (id == "gate")
        {
            const double gate = std::strtod (value.c_str(), nullptr);

            if (std::isfinite (gate))
                settings.gate = std::clamp (gate, 0.05, 1.0);
        }
    }

    return settings;
}

float arpCardValue (const ArpSettings& settings, int param) noexcept
{
    switch (param)
    {
        case 0: return (float) settings.mode;
        case 1: return (float) std::clamp ((int) std::lround (-std::log2 (settings.rateBeats)), 0, 3);
        case 2: return (float) settings.octaves;
        case 3: return (float) (settings.gate * 100.0);
        default: return 0.0f;
    }
}

void setArpCardValue (ArpSettings& settings, int param, float value) noexcept
{
    const int whole = (int) std::lround (value);

    switch (param)
    {
        case 0: settings.mode = (ArpMode) std::clamp (whole, 0, 3); break;
        case 1: settings.rateBeats = 1.0 / (double) (1 << std::clamp (whole, 0, 3)); break;
        case 2: settings.octaves = std::clamp (whole, 1, 4); break;
        case 3: settings.gate = std::clamp ((double) value * 0.01, 0.05, 1.0); break;
        default: break;
    }
}

void ArpControls::store (const ArpSettings& settings) noexcept
{
    mode_.store ((int) settings.mode, std::memory_order_relaxed);
    rateBeats_.store (settings.rateBeats, std::memory_order_relaxed);
    octaves_.store (settings.octaves, std::memory_order_relaxed);
    gate_.store (settings.gate, std::memory_order_relaxed);
}

ArpSettings ArpControls::load() const noexcept
{
    ArpSettings settings;
    settings.enabled = true;
    settings.mode = (ArpMode) mode_.load (std::memory_order_relaxed);
    settings.rateBeats = rateBeats_.load (std::memory_order_relaxed);
    settings.octaves = octaves_.load (std::memory_order_relaxed);
    settings.gate = gate_.load (std::memory_order_relaxed);
    return settings;
}

ArpInstrument::ArpInstrument (std::unique_ptr<NoteInstrument> inner,
                              const ArpControls& controls, double bpm)
    : inner_ (std::move (inner)), controls_ (controls), settings_ (controls.load()),
      bpm_ (bpm > 0.0 ? bpm : 120.0)
{
}

void ArpInstrument::prepare (double sampleRate, int maxBlockSize)
{
    sampleRate_ = sampleRate;
    settings_ = controls_.load();
    stepSamples_ = std::max (1.0, settings_.rateBeats * 60.0 / bpm_ * sampleRate_);
    inner_->prepare (sampleRate, maxBlockSize);
    clear();
    seekGrid (position_);
}

void ArpInstrument::reset() noexcept
{
    inner_->reset();
    clear();
}

void ArpInstrument::clear() noexcept
{
    eventCount_ = 0;
    heldCount_ = 0;
    counter_ = 0;
    soundingPitch_ = -1;
}

void ArpInstrument::allNotesOff() noexcept
{
    inner_->allNotesOff();
    clear();
}

void ArpInstrument::setPosition (std::int64_t sample) noexcept
{
    inner_->setPosition (sample);
    position_ = sample;
    eventCount_ = 0;
    seekGrid (sample);
}

std::int64_t ArpInstrument::stepSample (std::int64_t step) const noexcept
{
    // From the step number, not by adding: a fractional step length cannot drift.
    return std::llround ((double) step * stepSamples_);
}

void ArpInstrument::seekGrid (std::int64_t sample) noexcept
{
    auto step = (std::int64_t) std::floor ((double) sample / stepSamples_);

    while (stepSample (step) < sample)
        ++step;

    nextStep_ = step;
}

void ArpInstrument::push (const Event& event) noexcept
{
    if (eventCount_ >= maxEvents)
        return;   // full: drop rather than allocate (NoteInstrument contract)

    int at = eventCount_;

    // Note-offs go before note-ons of the same sample, in arrival order otherwise.
    while (at > 0 && (events_[(std::size_t) at - 1].sample > event.sample
                      || (! event.on && events_[(std::size_t) at - 1].on
                          && events_[(std::size_t) at - 1].sample == event.sample)))
    {
        events_[(std::size_t) at] = events_[(std::size_t) at - 1];
        --at;
    }

    events_[(std::size_t) at] = event;
    ++eventCount_;
}

void ArpInstrument::noteOn (std::int64_t sample, int pitch, float velocity) noexcept
{
    push ({ sample, pitch, velocity, true });
}

void ArpInstrument::noteOff (std::int64_t sample, int pitch) noexcept
{
    push ({ sample, pitch, 0.0f, false });
}

void ArpInstrument::hold (int pitch, float velocity) noexcept
{
    int at = 0;

    while (at < heldCount_ && held_[(std::size_t) at].pitch < pitch)
        ++at;

    if (at < heldCount_ && held_[(std::size_t) at].pitch == pitch)
    {
        held_[(std::size_t) at].velocity = velocity;
        return;
    }

    if (heldCount_ >= maxHeld)
        return;

    for (int i = heldCount_; i > at; --i)
        held_[(std::size_t) i] = held_[(std::size_t) i - 1];

    held_[(std::size_t) at] = { pitch, velocity };
    ++heldCount_;
}

void ArpInstrument::unhold (int pitch) noexcept
{
    for (int i = 0; i < heldCount_; ++i)
        if (held_[(std::size_t) i].pitch == pitch)
        {
            for (int j = i + 1; j < heldCount_; ++j)
                held_[(std::size_t) j - 1] = held_[(std::size_t) j];

            --heldCount_;
            break;
        }

    if (heldCount_ == 0)
        counter_ = 0;   // the next chord starts the pattern again
}

void ArpInstrument::releaseSounding (std::int64_t at) noexcept
{
    if (soundingPitch_ >= 0)
    {
        inner_->noteOff (at, soundingPitch_);
        soundingPitch_ = -1;
    }
}

void ArpInstrument::playStep (std::int64_t at) noexcept
{
    if (heldCount_ == 0)
        return;

    const auto total = (std::uint64_t) heldCount_ * (std::uint64_t) settings_.octaves;
    std::uint64_t index = 0;

    switch (settings_.mode)
    {
        case ArpMode::up:
            index = counter_ % total;
            break;

        case ArpMode::down:
            index = total - 1 - counter_ % total;
            break;

        case ArpMode::upDown:
        {
            const auto period = total > 1 ? total * 2 - 2 : 1;
            const auto phase = counter_ % period;
            index = phase < total ? phase : period - phase;
            break;
        }

        case ArpMode::random:
            seed_ ^= seed_ << 13;
            seed_ ^= seed_ >> 17;
            seed_ ^= seed_ << 5;
            index = seed_ % total;
            break;
    }

    ++counter_;

    const auto& held = held_[(std::size_t) (index % (std::uint64_t) heldCount_)];
    const int pitch = held.pitch + 12 * (int) (index / (std::uint64_t) heldCount_);

    if (pitch > 127)
        return;

    releaseSounding (at);
    inner_->noteOn (at, pitch, held.velocity);
    soundingPitch_ = pitch;
    releaseAt_ = at + std::max<std::int64_t> (1, std::llround (settings_.gate * stepSamples_));
}

void ArpInstrument::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    const auto end = position_ + std::max (0, numSamples);
    int next = 0;

    // A knob moved: the grid is recomputed from the new step length.
    const auto wanted = controls_.load();

    if (wanted.rateBeats != settings_.rateBeats)
    {
        stepSamples_ = std::max (1.0, wanted.rateBeats * 60.0 / bpm_ * sampleRate_);
        seekGrid (position_);
    }

    settings_ = wanted;

    // Every notification below is inside this block, before the instrument
    // renders it, so the wrapped node still splits on the exact samples.
    for (;;)
    {
        constexpr auto never = std::numeric_limits<std::int64_t>::max();
        const auto eventAt = next < eventCount_
                                 ? std::max (events_[(std::size_t) next].sample, position_) : never;
        const auto releaseAt = soundingPitch_ >= 0 ? std::max (releaseAt_, position_) : never;
        const auto stepAt = stepSample (nextStep_);
        const auto at = std::min ({ eventAt, releaseAt, stepAt });

        if (at >= end)
            break;

        if (releaseAt == at)
        {
            releaseSounding (at);
        }
        else if (eventAt == at)
        {
            const auto& event = events_[(std::size_t) next++];

            if (event.on)
                hold (event.pitch, event.velocity);
            else
                unhold (event.pitch);
        }
        else
        {
            playStep (at);
            ++nextStep_;
        }
    }

    inner_->process (channels, numChannels, numSamples);
    position_ = end;

    for (int i = next; i < eventCount_; ++i)
        events_[(std::size_t) (i - next)] = events_[(std::size_t) i];

    eventCount_ -= next;
}

} // namespace phree::m3
