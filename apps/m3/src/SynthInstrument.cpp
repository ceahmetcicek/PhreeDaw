#include "SynthInstrument.h"
#include "SynthPresets.h"

#include <SynthEngine.h>
#include <SynthRandomizer.h>

#include <algorithm>
#include <cmath>

namespace phree::m3
{

bool isSynthInstrumentKey (const std::string& key) noexcept
{
    return key == synthInstrumentKey;
}

const phly::core::ModuleType& synthParamType()
{
    return phly::core::SynthEngine::getParamType();
}

namespace
{
    // Column by column, two knobs high: every oscillator is laid out the same
    // way (on and wave, then level and tune), then the sections in signal order.
    constexpr const char* kCardIds[] = {
        "osc1On", "osc1Wave", "osc1Level", "osc1Tune",
        "osc2On", "osc2Wave", "osc2Level", "osc2Tune",
        "osc3On", "osc3Wave", "osc3Level", "osc3Tune",
        "subLevel", "noiseLevel",
        "cutoff", "resonance", "filterMode", "filterEnvAmount", "filterDrive", "filterKeyTrack",
        "filterAttack", "filterDecay", "filterSustain", "filterRelease",
        "ampAttack", "ampDecay", "ampSustain", "ampRelease",
        "unisonCount", "unisonDetune", "glide", "output",

        // ARP/SEQ page (synthCardArpFrom): settings, then the 16 steps as
        // note / on pairs so each step is one column on the card.
        "arpOn", "seqOn", "arpRate", "arpMode", "arpOctaves", "arpHold",
        "arpGate", "arpSwing", "seqLength",
        "seqNote1", "seqStepOn1", "seqNote2", "seqStepOn2", "seqNote3", "seqStepOn3",
        "seqNote4", "seqStepOn4", "seqNote5", "seqStepOn5", "seqNote6", "seqStepOn6",
        "seqNote7", "seqStepOn7", "seqNote8", "seqStepOn8", "seqNote9", "seqStepOn9",
        "seqNote10", "seqStepOn10", "seqNote11", "seqStepOn11", "seqNote12", "seqStepOn12",
        "seqNote13", "seqStepOn13", "seqNote14", "seqStepOn14", "seqNote15", "seqStepOn15",
        "seqNote16", "seqStepOn16"
    };
}

const phly::core::ModuleType& synthCardType()
{
    static const phly::core::ModuleType type = []
    {
        const auto& full = synthParamType();
        phly::core::ModuleType t;
        t.typeId = "phlysynth";
        t.displayName = "PhlySynth";
        t.cardColumns = 4;

        for (const auto* id : kCardIds)
            if (const int i = full.indexOf (id); i >= 0)
            {
                auto desc = full.params[(std::size_t) i];

                // A wave is a knob on this card, not a menu: it can be turned
                // while the note plays. The value stays the wave's index.
                if (juce::String (id).endsWith ("Wave"))
                {
                    desc.kind = phly::core::ParamKind::Knob;
                    desc.range = juce::NormalisableRange<float> (0.0f, 3.0f, 1.0f);
                    desc.textFromValue = [] (float v)
                    {
                        static const char* const names[] = { "Sine", "Tri", "Saw", "Pulse" };
                        return juce::String (names[juce::jlimit (0, 3, juce::roundToInt (v))]);
                    };
                }

                t.params.push_back (std::move (desc));
            }

        return t;
    }();

    return type;
}

int synthCardParam (int cardIndex) noexcept
{
    const auto& card = synthCardType();

    if (cardIndex < 0 || cardIndex >= (int) card.params.size())
        return -1;

    return synthParamType().indexOf (card.params[(std::size_t) cardIndex].id);
}

std::vector<float> decodeSynth (const std::string& state)
{
    const auto& type = synthParamType();
    std::vector<float> values;

    for (const auto& p : type.params)
        values.push_back (p.defaultValue);

    for (const auto& line : juce::StringArray::fromLines (juce::String::fromUTF8 (state.c_str())))
    {
        const int eq = line.indexOfChar ('=');
        const int index = eq > 0 ? type.indexOf (line.substring (0, eq).trim()) : -1;

        if (index >= 0)
            values[(std::size_t) index] = type.params[(std::size_t) index].range.snapToLegalValue (
                line.substring (eq + 1).getFloatValue());
    }

    return values;
}

std::string encodeSynth (const std::vector<float>& values)
{
    // Only what differs from the default: a patch stays short in the project.
    const auto& type = synthParamType();
    std::string out;

    for (std::size_t i = 0; i < type.params.size() && i < values.size(); ++i)
        if (std::abs (values[i] - type.params[i].defaultValue) > 1.0e-6f)
            out += type.params[i].id.toStdString() + "=" + juce::String (values[i], 6).toStdString() + "\n";

    return out;
}

std::string synthRandomState (const std::string& current, bool vary, float amount, juce::int64 seed)
{
    const auto& type = synthParamType();
    auto values = decodeSynth (current);
    std::map<juce::String, float> now;

    for (std::size_t i = 0; i < type.params.size(); ++i)
        now[type.params[i].id] = values[i];

    juce::Random random (seed);
    const auto changed = phly::core::SynthRandomizer::generate (
        type, now,
        vary ? phly::core::SynthRandomizer::Mode::vary : phly::core::SynthRandomizer::Mode::randomize,
        std::clamp (amount, 0.05f, 1.0f), random);

    for (const auto& [id, value] : changed)
        if (const int i = type.indexOf (id); i >= 0 && id != "output")
            values[(std::size_t) i] = type.params[(std::size_t) i].range.snapToLegalValue (value);

    return encodeSynth (values);
}

std::string synthPresetState (int index)
{
    const auto& presets = synthPresets();

    if (index < 0 || index >= (int) presets.size())
        return {};

    std::string out;

    for (const auto& [id, value] : presets[(std::size_t) index].values)
        out += id.toStdString() + "=" + juce::String (value, 6).toStdString() + "\n";

    // Round trip through the decoder: clamps and drops unknown ids.
    return encodeSynth (decodeSynth (out));
}

// ------------------------------------------------------------------ controls

SynthControls::SynthControls()
    : count_ ((int) synthParamType().params.size())
{
    values_ = std::make_unique<std::atomic<float>[]> ((std::size_t) count_);
    store (decodeSynth ({}));
}

void SynthControls::store (const std::vector<float>& values) noexcept
{
    for (int i = 0; i < count_ && i < (int) values.size(); ++i)
        values_[(std::size_t) i].store (values[(std::size_t) i], std::memory_order_relaxed);
}

void SynthControls::set (int param, float value) noexcept
{
    if (param >= 0 && param < count_)
        values_[(std::size_t) param].store (value, std::memory_order_relaxed);
}

float SynthControls::get (int param) const noexcept
{
    return param >= 0 && param < count_ ? values_[(std::size_t) param].load (std::memory_order_relaxed) : 0.0f;
}

int SynthControls::size() const noexcept
{
    return count_;
}

// ---------------------------------------------------------------------- node

SynthInstrumentNode::SynthInstrumentNode (const SynthControls& controls)
    : controls_ (controls),
      engine_ (std::make_unique<phly::core::SynthEngine>()),
      applied_ ((std::size_t) controls.size(), std::numeric_limits<float>::quiet_NaN())
{
}

SynthInstrumentNode::~SynthInstrumentNode() = default;

void SynthInstrumentNode::prepare (double sampleRate, int maxBlockSize)
{
    midi_.ensureSize ((std::size_t) maxEvents * 8);

    // The patch goes in before prepare so the output gain starts right.
    for (int i = 0; i < controls_.size(); ++i)
    {
        applied_[(std::size_t) i] = controls_.get (i);
        engine_->setParam (i, applied_[(std::size_t) i]);
    }

    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    engine_->prepare (sampleRate_, std::max (1, maxBlockSize));
    eventCount_ = 0;
}

void SynthInstrumentNode::reset() noexcept
{
    eventCount_ = 0;
    panic_ = true;
}

void SynthInstrumentNode::setPosition (std::int64_t sample) noexcept
{
    position_ = sample;
    eventCount_ = 0;
}

void SynthInstrumentNode::allNotesOff() noexcept
{
    eventCount_ = 0;
    panic_ = true;
}

void SynthInstrumentNode::push (const Event& e) noexcept
{
    if (eventCount_ >= maxEvents)
        return;   // full: drop rather than allocate (NoteInstrument contract)

    // Sorted by sample; at equal samples an off stays before a later on.
    int at = eventCount_;

    while (at > 0 && (events_[(std::size_t) at - 1].sample > e.sample
                      || (! e.on && events_[(std::size_t) at - 1].sample == e.sample)))
    {
        events_[(std::size_t) at] = events_[(std::size_t) at - 1];
        --at;
    }

    events_[(std::size_t) at] = e;
    ++eventCount_;
}

void SynthInstrumentNode::noteOn (std::int64_t sample, int pitch, float velocity) noexcept
{
    push ({ sample, pitch, velocity, true });
}

void SynthInstrumentNode::noteOff (std::int64_t sample, int pitch) noexcept
{
    push ({ sample, pitch, 0.0f, false });
}

void SynthInstrumentNode::setTransport (double samplesPerBeat, bool playing) noexcept
{
    samplesPerBeat_ = samplesPerBeat;
    playing_ = playing;
}

void SynthInstrumentNode::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr || numChannels < 1 || numSamples <= 0)
        return;

    juce::ScopedNoDenormals noDenormals;   // AGENTS.md rule 7

    // Live patch: only changed values reach the engine (its own atomics).
    for (int i = 0; i < controls_.size(); ++i)
        if (const float v = controls_.get (i); v != applied_[(std::size_t) i])
        {
            applied_[(std::size_t) i] = v;
            engine_->setParam (i, v);
        }

    // MidiBuffer::addEvent stays inside the space reserved in prepare().
    midi_.clear();

    if (panic_)
    {
        midi_.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        panic_ = false;
    }

    int next = 0;

    for (; next < eventCount_; ++next)
    {
        const auto& e = events_[(std::size_t) next];

        if (e.sample >= position_ + numSamples)
            break;

        const int offset = (int) std::clamp<std::int64_t> (e.sample - position_, 0, numSamples - 1);
        const int pitch = std::clamp (e.pitch, 0, 127);

        if (e.on)
            midi_.addEvent (juce::MidiMessage::noteOn (1, pitch, std::clamp (e.velocity, 0.0f, 1.0f)), offset);
        else
            midi_.addEvent (juce::MidiMessage::noteOff (1, pitch), offset);
    }

    const int remaining = eventCount_ - next;

    for (int i = 0; i < remaining; ++i)
        events_[(std::size_t) i] = events_[(std::size_t) (next + i)];

    eventCount_ = remaining;

    // Arp and sequencer step on the project grid: tempo and the beat this
    // block starts on, from the absolute sample (beat 0 = sample 0).
    if (samplesPerBeat_ > 0.0 && std::isfinite (samplesPerBeat_))
    {
        engine_->setTransport (60.0 * sampleRate_ / samplesPerBeat_,
                                   (double) position_ / samplesPerBeat_, playing_);
    }

    // Wraps the graph's channels; no allocation for an existing pointer set.
    juce::AudioBuffer<float> out (channels, std::min (numChannels, 2), numSamples);
    engine_->render (out, midi_, numSamples);

    if (numChannels > 2)
        for (int c = 2; c < numChannels; ++c)
            std::fill (channels[c], channels[c] + numSamples, 0.0f);

    position_ += numSamples;
}

} // namespace phree::m3
