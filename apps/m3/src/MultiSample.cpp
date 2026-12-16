#include "MultiSample.h"

#include "DenormalFlush.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace phree::m3
{

bool isMultiSampleInstrumentKey (const std::string& key) noexcept
{
    return key == multiSampleInstrumentKey;
}

float zoneValue (const SampleZone& zone, ZoneParam param) noexcept
{
    switch (param)
    {
        case ZoneParam::root:    return zone.root;
        case ZoneParam::level:   return zone.levelDb;
        case ZoneParam::release: return zone.releaseMs;
        case ZoneParam::count:   break;
    }

    return 0.0f;
}

void setZoneValue (SampleZone& zone, ZoneParam param, float value) noexcept
{
    if (! std::isfinite (value))
        return;

    switch (param)
    {
        case ZoneParam::root:    zone.root = std::round (std::clamp (value, 0.0f, 127.0f)); break;
        case ZoneParam::level:   zone.levelDb = std::clamp (value, -48.0f, 12.0f); break;
        case ZoneParam::release: zone.releaseMs = std::clamp (value, 5.0f, 3000.0f); break;
        case ZoneParam::count:   break;
    }
}

const char* zoneParamId (ZoneParam param) noexcept
{
    switch (param)
    {
        case ZoneParam::root:    return "root";
        case ZoneParam::level:   return "level";
        case ZoneParam::release: return "release";
        case ZoneParam::count:   break;
    }

    return "";
}

std::string encodeZones (const ZoneMap& zones)
{
    std::ostringstream out;

    for (int i = 0; i < multiZoneCount; ++i)
    {
        const auto& zone = zones[(std::size_t) i];

        if (zone.path.empty())
            continue;

        out << "zone" << i << ".path=" << zone.path << "\n";

        for (int p = 0; p < (int) ZoneParam::count; ++p)
            out << "zone" << i << "." << zoneParamId ((ZoneParam) p) << "="
                << zoneValue (zone, (ZoneParam) p) << "\n";
    }

    return out.str();
}

ZoneMap decodeZones (const std::string& text)
{
    ZoneMap zones;
    std::istringstream in (text);
    std::string line;

    while (std::getline (in, line))
    {
        if (! line.empty() && line.back() == '\r')
            line.pop_back();

        const auto dot = line.find ('.');
        const auto eq = line.find ('=');

        if (line.rfind ("zone", 0) != 0 || dot == std::string::npos || eq == std::string::npos || eq < dot)
            continue;

        const int index = std::atoi (line.c_str() + 4);

        if (index < 0 || index >= multiZoneCount)
            continue;

        auto& zone = zones[(std::size_t) index];
        const auto id = line.substr (dot + 1, eq - dot - 1);

        if (id == "path")
            zone.path = line.substr (eq + 1);

        for (int p = 0; p < (int) ZoneParam::count; ++p)
            if (id == zoneParamId ((ZoneParam) p))
                setZoneValue (zone, (ZoneParam) p, std::strtof (line.c_str() + eq + 1, nullptr));
    }

    return zones;
}

int rootFromFileName (const std::string& stem) noexcept
{
    constexpr int semitones[] = { 9, 11, 0, 2, 4, 5, 7 };   // A..G
    int found = -1;

    for (std::size_t i = 0; i < stem.size(); ++i)
    {
        const char c = (char) std::toupper ((unsigned char) stem[i]);

        if (c < 'A' || c > 'G' || (i > 0 && std::isalnum ((unsigned char) stem[i - 1])))
            continue;

        auto at = i + 1;
        int value = semitones[c - 'A'];

        if (at < stem.size() && (stem[at] == '#' || stem[at] == 'b'))
            value += stem[at++] == '#' ? 1 : -1;

        const bool negative = at < stem.size() && stem[at] == '-';

        if (negative)
            ++at;

        if (at >= stem.size() || ! std::isdigit ((unsigned char) stem[at]))
            continue;

        const int octave = stem[at++] - '0';

        if (at < stem.size() && std::isalnum ((unsigned char) stem[at]))
            continue;

        // C3 = 60, the convention the sampler already uses.
        const int note = value + (((negative ? -octave : octave) + 2) * 12);

        if (note >= 0 && note <= 127)
            found = note;
    }

    return found;
}

int nearestZone (const ZoneMap& zones, int note) noexcept
{
    int best = -1;
    int bestDistance = 0;

    for (int i = 0; i < multiZoneCount; ++i)
    {
        const auto& zone = zones[(std::size_t) i];

        if (zone.path.empty())
            continue;

        const int distance = std::abs ((int) zone.root - note);

        if (best < 0 || distance < bestDistance
            || (distance == bestDistance && zone.root < zones[(std::size_t) best].root))
        {
            best = i;
            bestDistance = distance;
        }
    }

    return best;
}

void MultiSampleControls::store (const ZoneMap& zones) noexcept
{
    for (int zone = 0; zone < multiZoneCount; ++zone)
        for (int p = 0; p < (int) ZoneParam::count; ++p)
            values_[(std::size_t) zone * (std::size_t) ZoneParam::count + (std::size_t) p].store (
                zoneValue (zones[(std::size_t) zone], (ZoneParam) p), std::memory_order_relaxed);
}

// ------------------------------------------------------------- MultiSampleNode

MultiSampleNode::MultiSampleNode (Samples samples, const MultiSampleControls& controls)
    : samples_ (std::move (samples)), controls_ (controls)
{
}

void MultiSampleNode::prepare (double sampleRate, int)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    reset();
}

void MultiSampleNode::reset() noexcept
{
    for (auto& voice : voices_)
        voice.active = false;

    eventCount_ = 0;
}

void MultiSampleNode::allNotesOff() noexcept
{
    reset();
}

void MultiSampleNode::setPosition (std::int64_t sample) noexcept
{
    position_ = sample;
    eventCount_ = 0;
}

void MultiSampleNode::noteOn (std::int64_t sample, int pitch, float velocity) noexcept
{
    if (eventCount_ >= maxEvents)
        return;   // full: drop rather than allocate (NoteInstrument contract)

    int at = eventCount_;

    while (at > 0 && events_[(std::size_t) at - 1].sample > sample)
    {
        events_[(std::size_t) at] = events_[(std::size_t) at - 1];
        --at;
    }

    events_[(std::size_t) at] = { sample, pitch, velocity, true };
    ++eventCount_;
}

void MultiSampleNode::noteOff (std::int64_t sample, int pitch) noexcept
{
    if (eventCount_ >= maxEvents)
        return;

    int at = eventCount_;

    while (at > 0 && events_[(std::size_t) at - 1].sample >= sample)
    {
        events_[(std::size_t) at] = events_[(std::size_t) at - 1];
        --at;
    }

    events_[(std::size_t) at] = { sample, pitch, 0.0f, false };
    ++eventCount_;
}

int MultiSampleNode::zoneFor (int pitch) const noexcept
{
    int best = -1;
    float bestDistance = 0.0f;

    // nearestZone() on the live atomics: only zones with a buffer can play.
    for (int i = 0; i < multiZoneCount; ++i)
    {
        if (samples_[(std::size_t) i] == nullptr)
            continue;

        const float root = controls_.get (i, ZoneParam::root);
        const float distance = std::abs (root - (float) pitch);

        if (best < 0 || distance < bestDistance
            || (distance == bestDistance && root < controls_.get (best, ZoneParam::root)))
        {
            best = i;
            bestDistance = distance;
        }
    }

    return best;
}

void MultiSampleNode::start (int pitch, float velocity) noexcept
{
    const int zone = zoneFor (pitch);

    if (zone < 0)
        return;

    const auto& sample = *samples_[(std::size_t) zone];

    if (sample.numSamples() < 1)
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

    const double semitones = (double) pitch - (double) controls_.get (zone, ZoneParam::root);
    const double rate = sample.sampleRate > 0.0 ? sample.sampleRate / sampleRate_ : 1.0;

    target->active = true;
    target->releasing = false;
    target->pitch = pitch;
    target->zone = zone;
    target->position = 0.0;
    target->increment = rate * std::exp2 (semitones / 12.0);
    target->gain = std::pow (10.0f, controls_.get (zone, ZoneParam::level) / 20.0f)
                   * std::clamp (velocity, 0.0f, 1.0f);
    target->envelope = 1.0f;
    target->startOrder = nextOrder_++;
}

void MultiSampleNode::release (int pitch) noexcept
{
    for (auto& voice : voices_)
        if (voice.active && ! voice.releasing && voice.pitch == pitch)
        {
            const float ms = controls_.get (voice.zone, ZoneParam::release);
            voice.releaseCoeff = std::exp (-1.0f / (std::max (ms, 1.0f) * 0.001f * (float) sampleRate_));
            voice.releasing = true;
        }
}

void MultiSampleNode::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr || numChannels < 1 || numSamples <= 0)
        return;

    phree::m3::enableDenormalFlush();   // AGENTS.md rule 7

    auto* left = channels[0];
    auto* right = numChannels > 1 ? channels[1] : nullptr;

    // Same shape as the drum rack: cache each sounding voice's buffer, length
    // and channel layout when it starts, and walk only the sounding voices in
    // pool order so the summed float order is unchanged.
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

            const auto& sample = *samples_[(std::size_t) voices_[(std::size_t) v].zone];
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

            if (event.on)
                start (event.pitch, event.velocity);
            else
                release (event.pitch);

            refreshActive();
        }

        // Render to the next event (or the end of the block) in one run; an
        // event still lands on its own sample.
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

                const float gain = voice.gain * voice.envelope;
                outLeft += valueLeft * gain;
                outRight += valueRight * gain;
                voice.position += voice.increment;

                if (voice.releasing)
                {
                    voice.envelope *= voice.releaseCoeff;

                    if (voice.envelope < 1.0e-4f)
                        voice.active = false;
                }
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
