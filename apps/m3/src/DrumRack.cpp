#include "DrumRack.h"

#include "DenormalFlush.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace phree::m3
{

bool isDrumRackInstrumentKey (const std::string& key) noexcept
{
    return key == drumRackInstrumentKey;
}

int drumPadForNote (int note) noexcept
{
    const int pad = note - drumFirstNote;
    return pad >= 0 && pad < drumPadCount ? pad : -1;
}

float drumPadValue (const DrumPad& pad, DrumPadParam param) noexcept
{
    switch (param)
    {
        case DrumPadParam::level: return pad.levelDb;
        case DrumPadParam::tune:  return pad.tune;
        case DrumPadParam::pan:   return pad.pan;
        case DrumPadParam::count: break;
    }

    return 0.0f;
}

void setDrumPadValue (DrumPad& pad, DrumPadParam param, float value) noexcept
{
    if (! std::isfinite (value))
        return;

    switch (param)
    {
        case DrumPadParam::level: pad.levelDb = std::clamp (value, -48.0f, 12.0f); break;
        case DrumPadParam::tune:  pad.tune = std::clamp (value, -24.0f, 24.0f); break;
        case DrumPadParam::pan:   pad.pan = std::clamp (value, -1.0f, 1.0f); break;
        case DrumPadParam::count: break;
    }
}

const char* drumPadParamId (DrumPadParam param) noexcept
{
    switch (param)
    {
        case DrumPadParam::level: return "level";
        case DrumPadParam::tune:  return "tune";
        case DrumPadParam::pan:   return "pan";
        case DrumPadParam::count: break;
    }

    return "";
}

std::string encodeDrumKit (const DrumKit& kit)
{
    std::ostringstream out;
    const DrumPad defaults;

    for (int i = 0; i < drumPadCount; ++i)
    {
        const auto& pad = kit[(std::size_t) i];

        if (! pad.path.empty())
            out << "pad" << i << ".path=" << pad.path << "\n";

        for (int p = 0; p < (int) DrumPadParam::count; ++p)
            if (drumPadValue (pad, (DrumPadParam) p) != drumPadValue (defaults, (DrumPadParam) p))
                out << "pad" << i << "." << drumPadParamId ((DrumPadParam) p) << "="
                    << drumPadValue (pad, (DrumPadParam) p) << "\n";
    }

    return out.str();
}

DrumKit decodeDrumKit (const std::string& text)
{
    DrumKit kit;
    std::istringstream in (text);
    std::string line;

    while (std::getline (in, line))
    {
        if (! line.empty() && line.back() == '\r')
            line.pop_back();

        const auto dot = line.find ('.');
        const auto eq = line.find ('=');

        if (line.rfind ("pad", 0) != 0 || dot == std::string::npos || eq == std::string::npos || eq < dot)
            continue;

        const int index = std::atoi (line.c_str() + 3);

        if (index < 0 || index >= drumPadCount)
            continue;

        auto& pad = kit[(std::size_t) index];
        const auto id = line.substr (dot + 1, eq - dot - 1);

        if (id == "path")
            pad.path = line.substr (eq + 1);

        for (int p = 0; p < (int) DrumPadParam::count; ++p)
            if (id == drumPadParamId ((DrumPadParam) p))
                setDrumPadValue (pad, (DrumPadParam) p, std::strtof (line.c_str() + eq + 1, nullptr));
    }

    return kit;
}

void DrumRackControls::store (const DrumKit& kit) noexcept
{
    for (int pad = 0; pad < drumPadCount; ++pad)
        for (int p = 0; p < (int) DrumPadParam::count; ++p)
            values_[index (pad, (DrumPadParam) p)].store (
                drumPadValue (kit[(std::size_t) pad], (DrumPadParam) p), std::memory_order_relaxed);
}

// ---------------------------------------------------------------- DrumRackNode

DrumRackNode::DrumRackNode (Samples samples, const DrumRackControls& controls)
    : samples_ (std::move (samples)), controls_ (controls)
{
}

void DrumRackNode::prepare (double sampleRate, int)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    reset();
}

void DrumRackNode::reset() noexcept
{
    for (auto& voice : voices_)
        voice.active = false;

    eventCount_ = 0;
}

void DrumRackNode::allNotesOff() noexcept
{
    reset();
}

void DrumRackNode::setPosition (std::int64_t sample) noexcept
{
    position_ = sample;
    eventCount_ = 0;
}

void DrumRackNode::noteOn (std::int64_t sample, int pitch, float velocity) noexcept
{
    const int pad = drumPadForNote (pitch);

    if (pad < 0 || eventCount_ >= maxEvents)
        return;   // full: drop rather than allocate (NoteInstrument contract)

    int at = eventCount_;

    while (at > 0 && events_[(std::size_t) at - 1].sample > sample)
    {
        events_[(std::size_t) at] = events_[(std::size_t) at - 1];
        --at;
    }

    events_[(std::size_t) at] = { sample, pad, velocity };
    ++eventCount_;
}

void DrumRackNode::start (int pad, float velocity) noexcept
{
    const auto* sample = samples_[(std::size_t) pad].get();

    if (sample == nullptr || sample->numSamples() < 1)
        return;

    Voice* target = nullptr;

    for (auto& voice : voices_)
        if (! voice.active)
        {
            target = &voice;
            break;
        }

    if (target == nullptr)
    {
        target = &voices_[0];

        for (auto& voice : voices_)
            if (voice.startOrder < target->startOrder)
                target = &voice;
    }

    const float gain = std::pow (10.0f, controls_.get (pad, DrumPadParam::level) / 20.0f)
                       * std::clamp (velocity, 0.0f, 1.0f);
    const float angle = (controls_.get (pad, DrumPadParam::pan) + 1.0f) * 0.25f
                        * 3.14159265358979323846f;
    // Equal power, normalised so a centred pad plays the file at unity.
    constexpr float centre = 1.41421356237f;
    const double rate = sample->sampleRate > 0.0 ? sample->sampleRate / sampleRate_ : 1.0;

    target->active = true;
    target->pad = pad;
    target->position = 0.0;
    target->increment = rate * std::exp2 ((double) controls_.get (pad, DrumPadParam::tune) / 12.0);
    target->gainLeft = gain * std::cos (angle) * centre;
    target->gainRight = gain * std::sin (angle) * centre;
    target->startOrder = nextOrder_++;
}

void DrumRackNode::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr || numChannels < 1 || numSamples <= 0)
        return;

    phree::m3::enableDenormalFlush();   // AGENTS.md rule 7

    auto* left = channels[0];
    auto* right = numChannels > 1 ? channels[1] : nullptr;

    // Per-voice read state, rebuilt when a voice starts. The buffers and the
    // pool are fixed, so a hit's sample, length and channel layout are known
    // once it starts: the per-sample loop then only walks the voices that
    // sound, in pool order (which keeps the summed float order unchanged).
    struct Read
    {
        const float* left;
        const float* right;
        std::int64_t length;
        bool stereo;
    };

    Read reads[maxVoices];
    int active[maxVoices];
    int activeCount = 0;

    const auto refreshActive = [&] {
        activeCount = 0;

        for (int v = 0; v < maxVoices; ++v)
        {
            if (! voices_[(std::size_t) v].active)
                continue;

            const auto& sample = *samples_[(std::size_t) voices_[(std::size_t) v].pad];
            const bool stereo = sample.right.size() == sample.left.size();

            reads[v] = { sample.left.data(), stereo ? sample.right.data() : nullptr,
                         sample.numSamples(), stereo };
            active[activeCount++] = v;
        }
    };

    refreshActive();

    if (eventCount_ == 0 && activeCount == 0)
    {
        std::fill (left, left + numSamples, 0.0f);

        if (right != nullptr)
            std::fill (right, right + numSamples, 0.0f);

        position_ += numSamples;
        return;
    }

    int next = 0;

    for (int i = 0; i < numSamples; )
    {
        const auto now = position_ + i;

        while (next < eventCount_ && events_[(std::size_t) next].sample <= now)
        {
            const auto& event = events_[(std::size_t) next++];
            start (event.pad, event.velocity);
            refreshActive();
        }

        // Render to the next hit (or the end of the block) in one run; a hit
        // still lands on its own sample.
        int runEnd = numSamples;

        if (next < eventCount_)
        {
            const auto until = events_[(std::size_t) next].sample - position_;

            if (until > (std::int64_t) i && until < (std::int64_t) numSamples)
                runEnd = (int) until;
        }

        for (; i < runEnd; ++i)
        {
            float outLeft = 0.0f;
            float outRight = 0.0f;

            for (int a = 0; a < activeCount; ++a)
            {
                auto& voice = voices_[(std::size_t) active[a]];

                if (! voice.active)
                    continue;

                const auto& read = reads[(std::size_t) active[a]];
                const auto index = (std::int64_t) voice.position;

                if (index >= read.length)
                {
                    voice.active = false;
                    continue;
                }

                const auto frac = (float) (voice.position - (double) index);
                const auto at = (std::size_t) index;
                const float baseLeft = read.left[at];
                const float followingLeft = index + 1 < read.length ? read.left[at + 1] : 0.0f;
                const float valueLeft = baseLeft + frac * (followingLeft - baseLeft);
                float valueRight = valueLeft;

                if (read.stereo)
                {
                    const float baseRight = read.right[at];
                    const float followingRight = index + 1 < read.length ? read.right[at + 1] : 0.0f;
                    valueRight = baseRight + frac * (followingRight - baseRight);
                }

                outLeft += valueLeft * voice.gainLeft;
                outRight += valueRight * voice.gainRight;
                voice.position += voice.increment;
            }

            left[i] = outLeft;

            if (right != nullptr)
                right[i] = outRight;
        }
    }

    position_ += numSamples;

    for (int i = next; i < eventCount_; ++i)
        events_[(std::size_t) (i - next)] = events_[(std::size_t) i];

    eventCount_ -= next;
}

} // namespace phree::m3
