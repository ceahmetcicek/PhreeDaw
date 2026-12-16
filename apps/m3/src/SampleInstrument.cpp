#include "SampleInstrument.h"

#include "DenormalFlush.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace phree::m3
{

namespace
{
    constexpr const char* kIds[] = { "start", "end", "root", "attack", "decay",
                                     "sustain", "release", "gate", "gain",
                                     "loop", "loopStart", "loopEnd", "filter", "cutoff", "resonance" };
}

float samplerValue (const SamplerSettings& s, SamplerParam p) noexcept
{
    switch (p)
    {
        case SamplerParam::start:   return s.start;
        case SamplerParam::end:     return s.end;
        case SamplerParam::root:    return (float) s.root;
        case SamplerParam::attack:  return s.attackMs;
        case SamplerParam::decay:   return s.decayMs;
        case SamplerParam::sustain: return s.sustain;
        case SamplerParam::release: return s.releaseMs;
        case SamplerParam::gate:    return s.gate ? 1.0f : 0.0f;
        case SamplerParam::gain:    return s.gainDb;
        case SamplerParam::loop:      return s.loop ? 1.0f : 0.0f;
        case SamplerParam::loopStart: return s.loopStart;
        case SamplerParam::loopEnd:   return s.loopEnd;
        case SamplerParam::filter:    return (float) s.filter;
        case SamplerParam::cutoff:    return s.cutoffHz;
        case SamplerParam::resonance: return s.resonance;
        case SamplerParam::count:   break;
    }

    return 0.0f;
}

void setSamplerValue (SamplerSettings& s, SamplerParam p, float v) noexcept
{
    if (! std::isfinite (v))
        return;

    switch (p)
    {
        case SamplerParam::start:   s.start = std::clamp (v, 0.0f, std::max (0.0f, s.end - 0.001f)); break;
        case SamplerParam::end:     s.end = std::clamp (v, std::min (1.0f, s.start + 0.001f), 1.0f); break;
        case SamplerParam::root:    s.root = std::clamp ((int) std::lround (v), 0, 127); break;
        case SamplerParam::attack:  s.attackMs = std::clamp (v, 0.0f, 5000.0f); break;
        case SamplerParam::decay:   s.decayMs = std::clamp (v, 1.0f, 10000.0f); break;
        case SamplerParam::sustain: s.sustain = std::clamp (v, 0.0f, 1.0f); break;
        case SamplerParam::release: s.releaseMs = std::clamp (v, 1.0f, 10000.0f); break;
        case SamplerParam::gate:    s.gate = v >= 0.5f; break;
        case SamplerParam::gain:    s.gainDb = std::clamp (v, -48.0f, 12.0f); break;
        case SamplerParam::loop:      s.loop = v >= 0.5f; break;
        case SamplerParam::loopStart: s.loopStart = std::clamp (v, 0.0f, std::max (0.0f, s.loopEnd - 0.001f)); break;
        case SamplerParam::loopEnd:   s.loopEnd = std::clamp (v, std::min (1.0f, s.loopStart + 0.001f), 1.0f); break;
        case SamplerParam::filter:    s.filter = std::clamp ((int) std::lround (v), 0, 3); break;
        case SamplerParam::cutoff:    s.cutoffHz = std::clamp (v, 20.0f, 20000.0f); break;
        case SamplerParam::resonance: s.resonance = std::clamp (v, 0.0f, 1.0f); break;
        case SamplerParam::count:   break;
    }
}

const char* samplerParamId (SamplerParam p) noexcept
{
    return p == SamplerParam::count ? "" : kIds[(int) p];
}

std::string encodeSampler (const SamplerSettings& s)
{
    std::ostringstream out;

    for (int i = 0; i < (int) SamplerParam::count; ++i)
        out << kIds[i] << "=" << samplerValue (s, (SamplerParam) i) << "\n";

    return out.str();
}

SamplerSettings decodeSampler (const std::string& text)
{
    SamplerSettings s;
    std::istringstream in (text);
    std::string line;

    // Two passes: end before start, so a start past the default end clamps right.
    for (int pass = 0; pass < 2; ++pass)
    {
        in.clear();
        in.seekg (0);

        while (std::getline (in, line))
        {
            const auto eq = line.find ('=');

            if (eq == std::string::npos)
                continue;

            const auto id = line.substr (0, eq);
            const float value = std::strtof (line.c_str() + eq + 1, nullptr);

            for (int i = 0; i < (int) SamplerParam::count; ++i)
                if (id == kIds[i] && ((pass == 0) == (i == (int) SamplerParam::end
                                                      || i == (int) SamplerParam::loopEnd)))
                    setSamplerValue (s, (SamplerParam) i, value);
        }
    }

    return s;
}

void SamplerControls::store (const SamplerSettings& s) noexcept
{
    for (int i = 0; i < (int) SamplerParam::count; ++i)
        values_[(std::size_t) i].store (samplerValue (s, (SamplerParam) i), std::memory_order_relaxed);
}

SamplerSettings SamplerControls::load() const noexcept
{
    SamplerSettings s;
    s.end = values_[(std::size_t) SamplerParam::end].load (std::memory_order_relaxed);
    s.loopEnd = values_[(std::size_t) SamplerParam::loopEnd].load (std::memory_order_relaxed);

    for (int i = 0; i < (int) SamplerParam::count; ++i)
        if (i != (int) SamplerParam::end && i != (int) SamplerParam::loopEnd)
            setSamplerValue (s, (SamplerParam) i, values_[(std::size_t) i].load (std::memory_order_relaxed));

    return s;
}

// ---------------------------------------------------------- SampleInstrumentNode

SampleInstrumentNode::SampleInstrumentNode (std::shared_ptr<const dsp::SampleBuffer> sample,
                                            const SamplerControls& controls) noexcept
    : sample_ (std::move (sample)), controls_ (controls)
{
}

void SampleInstrumentNode::prepare (double sampleRate, int)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    rateRatio_ = sample_ != nullptr && sample_->sampleRate > 0.0 ? sample_->sampleRate / sampleRate_ : 1.0;
    reset();
}

void SampleInstrumentNode::reset() noexcept
{
    for (auto& voice : voices_)
        voice.active = false;

    eventCount_ = 0;
}

void SampleInstrumentNode::setPosition (std::int64_t sample) noexcept
{
    position_ = sample;
    eventCount_ = 0;
}

void SampleInstrumentNode::allNotesOff() noexcept
{
    reset();
}

void SampleInstrumentNode::noteOn (std::int64_t sample, int pitch, float velocity) noexcept
{
    if (eventCount_ >= maxEvents)
        return;   // full: drop rather than allocate (NoteInstrument contract)

    // Keep the queue sorted by sample; at equal samples offs stay first.
    int at = eventCount_;

    while (at > 0 && events_[(std::size_t) at - 1].sample > sample)
    {
        events_[(std::size_t) at] = events_[(std::size_t) at - 1];
        --at;
    }

    events_[(std::size_t) at] = { sample, pitch, velocity, true };
    ++eventCount_;
}

void SampleInstrumentNode::noteOff (std::int64_t sample, int pitch) noexcept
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

void SampleInstrumentNode::start (int pitch, float velocity) noexcept
{
    // A free voice, else steal the quietest.
    Voice* target = nullptr;

    for (auto& voice : voices_)
        if (! voice.active) { target = &voice; break; }

    if (target == nullptr)
    {
        target = &voices_[0];

        for (auto& voice : voices_)
            if (voice.level < target->level)
                target = &voice;
    }

    const auto length = sample_ != nullptr ? (double) sample_->numSamples() : 0.0;
    target->active = length > 0.0;
    target->pitch = pitch;
    target->position = (double) settings_.start * length;
    target->ratio = std::pow (2.0, (double) (pitch - settings_.root) / 12.0) * rateRatio_;
    target->velocity = std::clamp (velocity, 0.0f, 1.0f);
    target->stage = 0;
    target->level = 0.0f;

    for (int c = 0; c < 2; ++c)
        target->ic1[c] = target->ic2[c] = 0.0f;
}

void SampleInstrumentNode::release (int pitch) noexcept
{
    if (! settings_.gate && ! settings_.loop)
        return;   // one-shot: the sample plays to its end (a loop would never end)

    for (auto& voice : voices_)
        if (voice.active && voice.pitch == pitch && voice.stage < 3)
            voice.stage = 3;
}

void SampleInstrumentNode::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr || numChannels < 1 || numSamples <= 0)
        return;

    phree::m3::enableDenormalFlush();   // AGENTS.md rule 7
    settings_ = controls_.load();       // atomics: knobs act live

    auto* left = channels[0];
    auto* right = numChannels > 1 ? channels[1] : nullptr;
    std::fill (left, left + numSamples, 0.0f);

    if (right != nullptr)
        std::fill (right, right + numSamples, 0.0f);

    // Which voices sound only changes at a note event, so the block collects
    // them once (and again after any event). A sparse pool walks the short
    // list; a nearly full one walks the pool itself, which avoids the
    // indirection. Both visit voices in pool order, so the summed float order -
    // and every bit of the output - is unchanged either way.
    Voice* active[maxVoices];
    int activeCount = 0;

    const auto refreshActive = [&] {
        activeCount = 0;

        for (int v = 0; v < maxVoices; ++v)
            if (voices_[(std::size_t) v].active)
                active[activeCount++] = &voices_[(std::size_t) v];
    };

    refreshActive();

    // Nothing queued and nothing sounding: the block is the silence filled
    // above, with no per-sample work at all. Most sampler tracks are in this
    // state most of the time.
    if (eventCount_ == 0 && activeCount == 0)
    {
        position_ += numSamples;
        return;
    }

    const auto* srcL = sample_ != nullptr ? sample_->left.data() : nullptr;
    const auto* srcR = sample_ != nullptr && sample_->right.size() == sample_->left.size()
                           ? sample_->right.data() : srcL;
    const bool mono = srcR == srcL;
    const double length = sample_ != nullptr ? (double) sample_->numSamples() : 0.0;
    const double endPos = (double) settings_.end * length;

    const float sr = (float) sampleRate_;
    const float sustain = settings_.sustain;
    const float attackStep = settings_.attackMs <= 0.0f ? 1.0f : 1000.0f / (settings_.attackMs * sr);
    const float decayStep = (1.0f - sustain) * 1000.0f / (settings_.decayMs * sr);
    const float releaseStep = 1000.0f / (settings_.releaseMs * sr);
    const float gain = std::pow (10.0f, settings_.gainDb / 20.0f);

    // Loop window, kept inside the play window.
    const double loopA = std::clamp ((double) settings_.loopStart * length, (double) settings_.start * length, endPos);
    const double loopB = std::clamp ((double) settings_.loopEnd * length, loopA, endPos);
    const bool looping = settings_.loop && loopB - loopA > 2.0;

    // TPT state-variable filter (Zavalishin), coefficients once per block.
    const int filterType = settings_.filter;
    const float cutoff = std::min (settings_.cutoffHz, 0.49f * sr);
    const float g = std::tan (3.14159265f * cutoff / sr);
    const float k = 2.0f - 1.95f * settings_.resonance;   // 2 = no peak
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;

    // One voice, one sample. A voice that ends simply stops contributing; its
    // slot leaves the active list when the list is rebuilt at the next event.
    const auto renderVoice = [&] (Voice& v, float& outL, float& outR) {
        if (! v.active)
            return;

        if (looping && v.position >= loopB - 1.0)
            v.position -= (loopB - loopA);

        if (v.position >= endPos - 1.0)
        {
            v.active = false;
            return;
        }

        switch (v.stage)
        {
            case 0: v.level += attackStep; if (v.level >= 1.0f) { v.level = 1.0f; v.stage = 1; } break;
            case 1: v.level -= decayStep; if (v.level <= sustain) { v.level = sustain; v.stage = 2; } break;
            case 2: v.level = sustain; break;
            default: v.level -= releaseStep; if (v.level <= 0.0f) { v.active = false; return; } break;
        }

        const auto index = (std::size_t) v.position;
        const float frac = (float) (v.position - (double) index);
        const float a = v.level * v.velocity * gain;
        const auto following = index + 1;
        const float baseL = srcL[index];
        float sl = baseL + frac * (srcL[following] - baseL);
        float sr2 = sl;

        if (! mono)
        {
            const float baseR = srcR[index];
            sr2 = baseR + frac * (srcR[following] - baseR);
        }

        if (filterType != 0)
        {
            // The same Zavalishin step per channel, without the pointer
            // indirection the two-channel loop needed.
            {
                const float x = sl;
                const float v3 = x - v.ic2[0];
                const float v1 = a1 * v.ic1[0] + a2 * v3;
                const float v2 = v.ic2[0] + a2 * v.ic1[0] + a3 * v3;
                v.ic1[0] = 2.0f * v1 - v.ic1[0];
                v.ic2[0] = 2.0f * v2 - v.ic2[0];
                sl = filterType == 1 ? v2 : filterType == 2 ? x - k * v1 - v2 : v1;
            }

            {
                const float x = sr2;
                const float v3 = x - v.ic2[1];
                const float v1 = a1 * v.ic1[1] + a2 * v3;
                const float v2 = v.ic2[1] + a2 * v.ic1[1] + a3 * v3;
                v.ic1[1] = 2.0f * v1 - v.ic1[1];
                v.ic2[1] = 2.0f * v2 - v.ic2[1];
                sr2 = filterType == 1 ? v2 : filterType == 2 ? x - k * v1 - v2 : v1;
            }
        }

        outL += a * sl;
        outR += a * sr2;
        v.position += v.ratio;
    };

    int next = 0;

    for (int i = 0; i < numSamples; )
    {
        const auto now = position_ + i;

        // Events land on their exact sample; late ones (past) play now.
        while (next < eventCount_ && events_[(std::size_t) next].sample <= now)
        {
            const auto& e = events_[(std::size_t) next++];

            if (e.on)
                start (e.pitch, e.velocity);
            else
                release (e.pitch);

            refreshActive();
        }

        // Render up to the next event in one go, so the sample loop has no
        // event test of its own. The boundary is exact: the event is applied
        // on its own sample by the next pass of the outer loop.
        int runEnd = numSamples;

        if (next < eventCount_)
        {
            const auto until = events_[(std::size_t) next].sample - position_;

            if (until > (std::int64_t) i && until < (std::int64_t) numSamples)
                runEnd = (int) until;
        }

        const bool sparse = activeCount <= maxVoices / 2;

        for (; i < runEnd; ++i)
        {
            float outL = 0.0f, outR = 0.0f;

            if (sparse)
            {
                for (int slot = 0; slot < activeCount; ++slot)
                    renderVoice (*active[slot], outL, outR);
            }
            else
            {
                for (auto& v : voices_)
                    renderVoice (v, outL, outR);
            }

            left[i] = outL;

            if (right != nullptr)
                right[i] = outR;
        }
    }

    // Keep events that belong to later blocks.
    const int remaining = eventCount_ - next;

    for (int i = 0; i < remaining; ++i)
        events_[(std::size_t) i] = events_[(std::size_t) (next + i)];

    eventCount_ = remaining;
    position_ += numSamples;
}

} // namespace phree::m3
