#include "MidiFx.h"

#include "GenerateEdit.h"
#include "MidiArp.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <map>
#include <sstream>

namespace phree::m3
{

namespace
{
    struct ParamInfo
    {
        float lo = 0.0f;
        float hi = 0.0f;
        float step = 1.0f;
        float def = 0.0f;
    };

    // Parameter ranges, per kind, in card order. Unused slots repeat the last
    // one so the table stays rectangular.
    constexpr ParamInfo kChord[] { { -24.0f, 24.0f, 1.0f, 4.0f },
                                   { -24.0f, 24.0f, 1.0f, 7.0f },
                                   { -24.0f, 24.0f, 1.0f, 0.0f },
                                   { -24.0f, 24.0f, 1.0f, 0.0f },
                                   { -24.0f, 24.0f, 1.0f, 0.0f } };
    constexpr ParamInfo kPitch[] { { -48.0f, 48.0f, 1.0f, 0.0f },
                                   { -48.0f, 48.0f, 1.0f, 0.0f },
                                   { -48.0f, 48.0f, 1.0f, 0.0f },
                                   { -48.0f, 48.0f, 1.0f, 0.0f },
                                   { -48.0f, 48.0f, 1.0f, 0.0f } };
    constexpr ParamInfo kScale[] { { 0.0f, 11.0f, 1.0f, 0.0f },
                                   { 0.0f, 2.0f, 1.0f, 0.0f },
                                   { 0.0f, 2.0f, 1.0f, 0.0f },
                                   { 0.0f, 2.0f, 1.0f, 0.0f },
                                   { 0.0f, 2.0f, 1.0f, 0.0f } };
    constexpr ParamInfo kVelocity[] { { 0.0f, 200.0f, 1.0f, 100.0f },
                                      { -100.0f, 100.0f, 1.0f, 0.0f },
                                      { 0.0f, 100.0f, 1.0f, 0.0f },
                                      { 1.0f, 100.0f, 1.0f, 1.0f },
                                      { 1.0f, 100.0f, 1.0f, 100.0f } };
    constexpr ParamInfo kLength[] { { 0.0f, 6.0f, 1.0f, 2.0f },
                                    { 10.0f, 200.0f, 1.0f, 100.0f },
                                    { 10.0f, 200.0f, 1.0f, 100.0f },
                                    { 10.0f, 200.0f, 1.0f, 100.0f },
                                    { 10.0f, 200.0f, 1.0f, 100.0f } };
    constexpr ParamInfo kRandom[] { { 0.0f, 100.0f, 1.0f, 50.0f },
                                    { 1.0f, 24.0f, 1.0f, 12.0f },
                                    { 0.0f, 2.0f, 1.0f, 2.0f },
                                    { 0.0f, 2.0f, 1.0f, 2.0f },
                                    { 0.0f, 2.0f, 1.0f, 2.0f } };
    constexpr ParamInfo kEcho[] { { 0.0f, 5.0f, 1.0f, 2.0f },
                                  { 1.0f, 8.0f, 1.0f, 3.0f },
                                  { 0.0f, 100.0f, 1.0f, 70.0f },
                                  { -12.0f, 12.0f, 1.0f, 0.0f },
                                  { -12.0f, 12.0f, 1.0f, 0.0f } };

    // Sequencer: mode (0 key, 1 free), rate (1/4, 1/8, 1/16, 1/32), steps,
    // gate %, the free mode's root note; then per step a semitone offset and
    // an on switch.
    constexpr std::array<ParamInfo, midiFxParamCount> makeSeqTable()
    {
        std::array<ParamInfo, midiFxParamCount> table {};
        table[0] = { 0.0f, 1.0f, 1.0f, 0.0f };
        table[1] = { 0.0f, 3.0f, 1.0f, 2.0f };
        table[2] = { 1.0f, 16.0f, 1.0f, 16.0f };
        table[3] = { 5.0f, 100.0f, 1.0f, 50.0f };
        table[4] = { 24.0f, 96.0f, 1.0f, 60.0f };

        for (int step = 0; step < midiFxSeqSteps; ++step)
        {
            table[(std::size_t) seqNoteParam (step)] = { -24.0f, 24.0f, 1.0f, 0.0f };
            table[(std::size_t) seqOnParam (step)] = { 0.0f, 1.0f, 1.0f, 1.0f };
        }

        return table;
    }

    constexpr auto kSequencer = makeSeqTable();

    /// The kind's row of the table and how many entries it has; a param past
    /// the end reads the last entry ("unused slots repeat the last one").
    const ParamInfo& infoFor (MidiFxKind kind, int param) noexcept
    {
        const ParamInfo* table = kChord;
        int size = midiFxKnobCount;

        switch (kind)
        {
            case MidiFxKind::chord:     table = kChord; break;
            case MidiFxKind::pitch:     table = kPitch; break;
            case MidiFxKind::scale:     table = kScale; break;
            case MidiFxKind::velocity:  table = kVelocity; break;
            case MidiFxKind::length:    table = kLength; break;
            case MidiFxKind::random:    table = kRandom; break;
            case MidiFxKind::echo:      table = kEcho; break;
            case MidiFxKind::sequencer: table = kSequencer.data(); size = midiFxParamCount; break;
        }

        return table[std::clamp (param, 0, size - 1)];
    }

    /// Values a device writes to text: five for a knob device (the text it
    /// always wrote), every one for the sequencer.
    int storedValues (MidiFxKind kind) noexcept
    {
        return kind == MidiFxKind::sequencer ? midiFxParamCount : midiFxKnobCount;
    }

    // The arpeggiator's slot in the chain text: a line of its own, so its place
    // is its position in the text and not a device (v26, no schema change).
    constexpr const char* kArpMarker = "arp|0|";

    /// True for a line that decodes as a device (the same rules decodeMidiFx uses).
    bool lineIsDevice (std::string_view line) noexcept
    {
        const auto first = line.find ('|');

        if (first == std::string_view::npos)
            return false;

        const auto second = line.find ('|', first + 1);

        if (second == std::string_view::npos)
            return false;

        if (! midiFxKindFromId (line.substr (0, first)).has_value())
            return false;

        const auto flag = line.substr (first + 1, second - first - 1);
        return flag == "0" || flag == "1";
    }

    // Length list in quarter-note beats (1/32 .. 2 bars); index is the knob.
    constexpr double kLengthBeats[] { 0.125, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0 };

    // Echo delay list in beats (1/32 .. 1/2, the dotted 1/8 included).
    constexpr double kEchoBeats[] { 0.125, 0.25, 0.5, 0.75, 1.0, 2.0 };

    /// A knob index, always inside its list.
    int indexOf (float value, int count) noexcept
    {
        const int whole = (int) std::lround (value);
        return whole < 0 ? 0 : (whole >= count ? count - 1 : whole);
    }

    // ---------------------------------------------------------- note engine
    // Fixed capacities: a block's events plus the delayed notes they schedule.
    constexpr int kMaxEvents = 512;
    constexpr int kReservedOffs = 64;   // note-offs always have room

    /**
        Shared plumbing: time-sorted input and output queues, the pitch mapping
        that makes a note-off release exactly what its note-on played, and one
        reference count per output pitch so two inputs on one pitch only release
        it when the last one ends. All bodies are allocation-free.
    */
    class MidiFxNode : public NoteInstrument
    {
    public:
        MidiFxNode (std::unique_ptr<NoteInstrument> inner, const MidiFxControls& controls, double bpm)
            : inner_ (std::move (inner)), controls_ (controls), bpm_ (bpm > 0.0 ? bpm : 120.0)
        {
        }

        void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override
        {
            push (inputs_, inputCount_, { sample, pitch, velocity, true });
        }

        void noteOff (std::int64_t sample, int pitch) noexcept override
        {
            push (inputs_, inputCount_, { sample, pitch, 0.0f, false });
        }

        void allNotesOff() noexcept override
        {
            clearEvents();
            inner_->allNotesOff();
        }

        void setPosition (std::int64_t sample) noexcept override
        {
            clearEvents();
            position_ = sample;
            inner_->setPosition (sample);
        }

        void setTransport (double samplesPerBeat, bool playing) noexcept override
        {
            inner_->setTransport (samplesPerBeat, playing);
        }

        void prepare (double sampleRate, int maxBlockSize) override
        {
            sampleRate_ = sampleRate;
            samplesPerBeat_ = 60.0 / bpm_ * sampleRate;
            values_ = controls_.load();
            inner_->prepare (sampleRate, maxBlockSize);
            clearEvents();
        }

        void reset() noexcept override
        {
            clearEvents();
            inner_->reset();
        }

        void process (float* const* channels, int numChannels, int numSamples) noexcept override
        {
            values_ = controls_.load();

            const auto end = position_ + std::max (0, numSamples);
            int consumed = 0;

            // Every notification below lands before the inner node renders the
            // block, so the wrapped node still splits on the exact samples.
            while (consumed < inputCount_ && inputs_[(std::size_t) consumed].sample < end)
            {
                translate (inputs_[(std::size_t) consumed]);
                ++consumed;
            }

            int emitted = 0;

            while (emitted < outputCount_ && outputs_[(std::size_t) emitted].sample < end)
            {
                const auto& event = outputs_[(std::size_t) emitted];
                deliver (event, std::max (event.sample, position_));
                ++emitted;
            }

            compact (inputs_, inputCount_, consumed);
            compact (outputs_, outputCount_, emitted);

            inner_->process (channels, numChannels, numSamples);
            position_ = end;
        }

        int latencySamples() const noexcept override { return inner_->latencySamples(); }
        const char* name() const noexcept override { return "MidiFxNode"; }

    protected:
        struct Event
        {
            std::int64_t sample = 0;
            int pitch = 0;
            float velocity = 0.0f;
            bool on = false;
        };

        static constexpr int kMaxOuts = midiFxKnobCount;   // the chord's note + four

        struct Record
        {
            int count = 0;
            std::array<int, kMaxOuts> outs {};
        };

        /// Turns one queued input event into output events.
        virtual void translate (const Event&) noexcept = 0;

        /// Drops the derived class's own pending state (seek, reset).
        virtual void onClear() noexcept {}

        /// Drops the queued note-off this node scheduled for `pitch` at `sample`.
        void dropQueuedOff (int pitch, std::int64_t sample) noexcept
        {
            for (int i = 0; i < outputCount_; ++i)
            {
                const auto& event = outputs_[(std::size_t) i];

                if (! event.on && event.pitch == pitch && event.sample == sample)
                {
                    for (int j = i + 1; j < outputCount_; ++j)
                        outputs_[(std::size_t) j - 1] = outputs_[(std::size_t) j];

                    --outputCount_;
                    return;
                }
            }
        }

        void emit (std::int64_t sample, int pitch, float velocity, bool on) noexcept
        {
            // Outputs outside the MIDI range are dropped and recorded nowhere,
            // so they can never leave a stuck note behind.
            if (pitch < 0 || pitch > 127)
                return;

            if (on)
            {
                if (outputCount_ >= kMaxEvents - kReservedOffs)
                    return;   // room for note-offs stays reserved
            }
            else if (outputCount_ >= kMaxEvents)
            {
                return;
            }

            const Event event { sample, pitch, on ? std::max (velocity, 1.0f / 127.0f) : 0.0f, on };
            push (outputs_, outputCount_, event);
        }

        [[nodiscard]] bool roomFor (int count) const noexcept
        {
            return outputCount_ + count <= kMaxEvents - kReservedOffs;
        }

        void release (Record& record, std::int64_t at) noexcept
        {
            for (int i = 0; i < record.count; ++i)
                emit (at, record.outs[(std::size_t) i], 0.0f, false);

            record.count = 0;
        }

        void push (std::array<Event, kMaxEvents>& queue, int& count, const Event& event) noexcept
        {
            if (count >= kMaxEvents)
                return;   // full: drop rather than allocate

            int at = count;

            // Note-offs go before note-ons of the same sample, in arrival order
            // otherwise (the NoteInstrument contract).
            while (at > 0 && (queue[(std::size_t) at - 1].sample > event.sample
                              || (! event.on && queue[(std::size_t) at - 1].on
                                  && queue[(std::size_t) at - 1].sample == event.sample)))
            {
                queue[(std::size_t) at] = queue[(std::size_t) at - 1];
                --at;
            }

            queue[(std::size_t) at] = event;
            ++count;
        }

        void clearEvents() noexcept
        {
            inputCount_ = 0;
            outputCount_ = 0;
            records_ = {};
            refs_.fill (0);
            onClear();
        }

        std::array<Event, kMaxEvents> inputs_ {};
        std::array<Event, kMaxEvents> outputs_ {};
        int inputCount_ = 0;
        int outputCount_ = 0;
        std::array<Record, 128> records_ {};
        std::array<int, 128> refs_ {};
        std::unique_ptr<NoteInstrument> inner_;
        const MidiFxControls& controls_;
        std::array<float, midiFxParamCount> values_ {};
        double bpm_;
        double sampleRate_ = 48000.0;
        double samplesPerBeat_ = 24000.0;
        std::int64_t position_ = 0;

    private:
        void deliver (const Event& event, std::int64_t at) noexcept
        {
            const auto pitch = (std::size_t) event.pitch;

            if (event.on)
            {
                if (refs_[pitch]++ == 0)
                    inner_->noteOn (at, event.pitch, event.velocity);
            }
            else if (refs_[pitch] > 0 && --refs_[pitch] == 0)
            {
                inner_->noteOff (at, event.pitch);
            }
        }

        template <typename Queue>
        static void compact (Queue& queue, int& count, int consumed) noexcept
        {
            if (consumed <= 0)
                return;

            for (int i = consumed; i < count; ++i)
                queue[(std::size_t) (i - consumed)] = queue[(std::size_t) i];

            count -= consumed;
        }
    };

    /**
        The pitch-mapping devices (chord, pitch, scale, velocity, random): one
        input note becomes one or more output notes, and the note-off replays
        the mapping recorded for its pitch, not the knob's current value.
    */
    class MappedFx : public MidiFxNode
    {
    public:
        using MidiFxNode::MidiFxNode;

    protected:
        /// Fills `outs` (at most itself) and returns how many were written.
        virtual int mapPitches (const Event&, int* outs) noexcept = 0;

        virtual float mapVelocity (const Event& in) noexcept { return in.velocity; }

        void translate (const Event& in) noexcept override
        {
            if (in.pitch < 0 || in.pitch > 127)
                return;

            auto& record = records_[(std::size_t) in.pitch];

            if (! in.on)
            {
                release (record, in.sample);
                return;
            }

            // A retrigger of a held pitch releases what it played first.
            release (record, in.sample);

            const auto velocity = mapVelocity (in);
            std::array<int, kMaxOuts> outs {};
            const int count = mapPitches (in, outs.data());

            record.count = 0;

            for (int i = 0; i < count && record.count < kMaxOuts; ++i)
            {
                record.outs[(std::size_t) record.count++] = outs[(std::size_t) i];
                emit (in.sample, outs[(std::size_t) i], velocity, true);
            }
        }
    };

    class ChordFx final : public MappedFx
    {
    public:
        using MappedFx::MappedFx;

    private:
        int mapPitches (const Event& in, int* outs) noexcept override
        {
            int count = 0;
            outs[count++] = in.pitch;   // the played note always sounds

            for (int i = 0; i < 4; ++i)
            {
                const int shift = (int) std::lround (values_[(std::size_t) i]);

                if (shift == 0)
                    continue;

                const int pitch = in.pitch + shift;

                if (pitch < 0 || pitch > 127)
                    continue;

                outs[count++] = pitch;
            }

            return count;
        }
    };

    class PitchFx final : public MappedFx
    {
    public:
        using MappedFx::MappedFx;

    private:
        int mapPitches (const Event& in, int* outs) noexcept override
        {
            const int pitch = in.pitch + (int) std::lround (values_[0]);

            if (pitch < 0 || pitch > 127)
                return 0;   // dropped: no record, so nothing is left hanging

            outs[0] = pitch;
            return 1;
        }
    };

    class ScaleFx final : public MappedFx
    {
    public:
        using MappedFx::MappedFx;

    private:
        int mapPitches (const Event& in, int* outs) noexcept override
        {
            const int root = indexOf (values_[0], 12);
            const auto scale = (MelodyScale) indexOf (values_[1], 3);

            // The existing table lookup: no allocation, same rule as ADR 0090.
            outs[0] = snapPitchToScale (in.pitch, root, scale);
            return 1;
        }
    };

    class VelocityFx final : public MappedFx
    {
    public:
        using MappedFx::MappedFx;

    private:
        int mapPitches (const Event& in, int* outs) noexcept override
        {
            outs[0] = in.pitch;
            return 1;
        }

        float mapVelocity (const Event& in) noexcept override
        {
            const float gain = values_[0] * 0.01f;
            const float offset = values_[1] * 0.01f;
            const float spread = values_[2] * 0.01f;
            float velocity = in.velocity * gain + offset;

            if (spread > 0.0f)
                velocity += spread * (2.0f * nextUnit() - 1.0f);   // centred: both ways

            // A minimum above the maximum means the same thing as a swapped
            // pair: the audible window is still min..max.
            const float low = std::min (values_[3], values_[4]) * 0.01f;
            const float high = std::max (values_[3], values_[4]) * 0.01f;
            velocity = std::clamp (velocity, low, high);

            // Zero reads as a note-off at the instrument: never emit it.
            return std::max (velocity, 1.0f / 127.0f);
        }

        float nextUnit() noexcept
        {
            seed_ ^= seed_ << 13;
            seed_ ^= seed_ >> 17;
            seed_ ^= seed_ << 5;
            return (float) (seed_ & 0xffffu) / 65536.0f;
        }

        std::uint32_t seed_ = 0x9e3779b9u;
    };

    class RandomFx final : public MappedFx
    {
    public:
        using MappedFx::MappedFx;

    private:
        int mapPitches (const Event& in, int* outs) noexcept override
        {
            outs[0] = in.pitch;

            const int chance = (int) std::lround (values_[0]);
            const int range = std::max (1, (int) std::lround (values_[1]));
            const int direction = indexOf (values_[2], 3);   // Up, Down, Both

            if (next() % 100 >= chance)
                return 1;

            const int amount = 1 + (int) (next() % (std::uint32_t) range);
            int up = direction != 1;

            if (direction == 2)
                up = (next() & 1u) == 0u;

            const int pitch = in.pitch + (up ? amount : -amount);

            if (pitch < 0 || pitch > 127)
                return 1;   // the range is clamped by the keyboard, not wrapped

            outs[0] = pitch;
            return 1;
        }

        std::uint32_t next() noexcept
        {
            seed_ ^= seed_ << 13;
            seed_ ^= seed_ >> 17;
            seed_ ^= seed_ << 5;
            return seed_;
        }

        // Fixed seed, like ArpInstrument: an export is deterministic.
        std::uint32_t seed_ = 0x2545f491u;
    };

    /**
        Fixes each note's length: the off is scheduled when the note starts, so
        the incoming note-off is ignored and a retrigger closes the old note
        before it opens the new one.
    */
    class LengthFx final : public MidiFxNode
    {
    public:
        LengthFx (std::unique_ptr<NoteInstrument> inner, const MidiFxControls& controls, double bpm)
            : MidiFxNode (std::move (inner), controls, bpm)
        {
            pending_.fill (-1);
        }

    private:
        void translate (const Event& in) noexcept override
        {
            if (! in.on || in.pitch < 0 || in.pitch > 127)
                return;   // incoming note-offs are ignored: the gate decides

            const auto sample = in.sample;
            auto& pending = pending_[(std::size_t) in.pitch];

            if (pending >= 0)
            {
                dropQueuedOff (in.pitch, pending);
                emit (sample, in.pitch, 0.0f, false);
                pending = -1;
            }

            const double beats = kLengthBeats[indexOf (values_[0], 7)];
            const double gate = std::clamp ((double) values_[1], 10.0, 200.0) * 0.01;
            const auto span = std::max<std::int64_t> (1, std::llround (beats * gate * samplesPerBeat_));

            emit (sample, in.pitch, in.velocity, true);
            emit (sample + span, in.pitch, 0.0f, false);
            pending = sample + span;
        }

        void onClear() noexcept override
        {
            pending_.fill (-1);
        }

        std::array<std::int64_t, 128> pending_ {};
    };

    /**
        Repeats each note: the original keeps its real length, then `repeats`
        echoes follow at the chosen delay, each 50 % of the delay long, quieter
        by the decay and shifted by the pitch knob per repeat. The original
        ends at its own note-off, or at the first repeat's start if it is still
        held then, whichever comes first.
    */
    class EchoFx final : public MidiFxNode
    {
    public:
        EchoFx (std::unique_ptr<NoteInstrument> inner, const MidiFxControls& controls, double bpm)
            : MidiFxNode (std::move (inner), controls, bpm)
        {
            originalEnd_.fill (-1);
        }

    private:
        void translate (const Event& in) noexcept override
        {
            if (in.pitch < 0 || in.pitch > 127)
                return;

            auto& originalEnd = originalEnd_[(std::size_t) in.pitch];

            if (! in.on)
            {
                // The original keeps its real length: the first off ends it and
                // takes the off scheduled for the first repeat's start with it.
                // Any later off belongs to an original that is already gone, so
                // it must not release one of the repeats.
                if (originalEnd >= 0 && in.sample <= originalEnd)
                {
                    dropQueuedOff (in.pitch, originalEnd);
                    emit (in.sample, in.pitch, 0.0f, false);
                    originalEnd = -1;
                }

                return;
            }

            // The knob value is the repeat count: the original plus exactly N.
            const int repeats = indexOf (values_[1] - 1.0f, 8) + 1;
            const float decay = std::clamp (values_[2], 0.0f, 100.0f) * 0.01f;
            const int shift = (int) std::lround (values_[3]);
            const double delayBeats = kEchoBeats[indexOf (values_[0], 6)];
            const auto delay = std::max<std::int64_t> (1, std::llround (delayBeats * samplesPerBeat_));
            const auto tail = std::max<std::int64_t> (1, delay / 2);

            // A group is accepted or rejected as a whole: a half-written echo
            // chain would be worse than a dropped one. The check covers the
            // original, every repeat and all of their offs.
            if (! roomFor (2 * (repeats + 1)))
                return;

            // A retrigger ends the original this pitch still holds first.
            if (originalEnd >= 0 && in.sample < originalEnd)
            {
                dropQueuedOff (in.pitch, originalEnd);
                emit (in.sample, in.pitch, 0.0f, false);
            }

            const auto start = in.sample;
            const auto firstRepeat = start + delay;

            emit (start, in.pitch, in.velocity, true);

            for (int repeat = 1; repeat <= repeats; ++repeat)
            {
                const int pitch = in.pitch + shift * repeat;

                if (pitch < 0 || pitch > 127)
                    continue;   // no on, so no off: a skipped repeat strands nothing

                const auto at = start + delay * (std::int64_t) repeat;
                const float velocity = in.velocity * std::pow (decay, (float) repeat);

                emit (at, pitch, velocity, true);
                emit (at + tail, pitch, 0.0f, false);
            }

            // Held past the first repeat, the original stops where it starts; a
            // note-off arriving earlier replaces this off with its own.
            emit (firstRepeat, in.pitch, 0.0f, false);
            originalEnd = firstRepeat;
        }

        void onClear() noexcept override
        {
            originalEnd_.fill (-1);
        }

        /// Per input pitch: the sample of the scheduled off, or -1 when no
        /// original is still owed one.
        std::array<std::int64_t, 128> originalEnd_ {};
    };

    // Sequencer step lengths in beats (1/4 … 1/32); index is the rate knob.
    constexpr double kSeqRateBeats[] { 1.0, 0.5, 0.25, 0.125 };

    /**
        16-step sequencer (ADR 0122). Steps sit on the song grid, counted from
        the timeline's zero, so a loop or an export replays the same notes;
        each step lands on its exact sample (AGENTS.md rule 3).

        KEY mode: while notes are held, the pattern plays from the lowest held
        note with that note's velocity, starting at step 1 on the first grid
        step after the first key goes down. Releasing every key stops it.
        FREE mode: while the transport runs, the pattern plays from the root
        knob at velocity 100, the step being the grid step modulo the length
        (so it lines up with the bars). Incoming notes pass through untouched.

        One step sounds at a time; its note ends after `gate` % of the step.
        Fixed-size state only: nothing allocates, locks or blocks.
    */
    class SequencerFx final : public NoteInstrument
    {
    public:
        SequencerFx (std::unique_ptr<NoteInstrument> inner, const MidiFxControls& controls, double bpm)
            : inner_ (std::move (inner)), controls_ (controls), bpm_ (bpm > 0.0 ? bpm : 120.0)
        {
        }

        void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override
        {
            push ({ sample, pitch, velocity, true });
        }

        void noteOff (std::int64_t sample, int pitch) noexcept override
        {
            push ({ sample, pitch, 0.0f, false });
        }

        void allNotesOff() noexcept override
        {
            inner_->allNotesOff();
            clear();
        }

        void setPosition (std::int64_t sample) noexcept override
        {
            inner_->setPosition (sample);
            position_ = sample;
            eventCount_ = 0;
            seekGrid (sample);
        }

        void setTransport (double samplesPerBeat, bool playing) noexcept override
        {
            playing_ = playing;
            inner_->setTransport (samplesPerBeat, playing);
        }

        void prepare (double sampleRate, int maxBlockSize) override
        {
            sampleRate_ = sampleRate;
            values_ = controls_.load();
            free_ = freeMode();
            rate_ = rateIndex();
            stepSamples_ = stepLength();
            inner_->prepare (sampleRate, maxBlockSize);
            clear();
            seekGrid (position_);
        }

        void reset() noexcept override
        {
            inner_->reset();
            clear();
        }

        void process (float* const* channels, int numChannels, int numSamples) noexcept override
        {
            const auto end = position_ + std::max (0, numSamples);
            values_ = controls_.load();

            // A mode switch is a new source. Release what the old one played
            // and forget its keys: a note passed through in Free mode must not
            // stay sounding, and a key held through a switch must not make the
            // Key pattern start from stale state.
            if (const bool free = freeMode(); free != free_)
            {
                free_ = free;
                inner_->allNotesOff();
                clear();
            }

            // A new rate moves the grid; the pattern position follows it.
            if (const int rate = rateIndex(); rate != rate_)
            {
                rate_ = rate;
                stepSamples_ = stepLength();
                seekGrid (position_);
            }

            int next = 0;

            for (;;)
            {
                constexpr auto never = std::numeric_limits<std::int64_t>::max();
                const auto eventAt = next < eventCount_
                                         ? std::max (events_[(std::size_t) next].sample, position_) : never;
                const auto releaseAt = sounding_ >= 0 ? std::max (releaseAt_, position_) : never;
                const auto stepAt = stepSample (nextStep_);
                const auto at = std::min ({ eventAt, releaseAt, stepAt });

                if (at >= end)
                    break;

                // Release, then events, then the step: a note-off on a step's
                // sample is heard before the step decides what to play.
                if (releaseAt == at)
                {
                    releaseSounding (at);
                }
                else if (eventAt == at)
                {
                    handle (events_[(std::size_t) next++], at);
                }
                else
                {
                    playStep (at, nextStep_);
                    ++nextStep_;
                }
            }

            inner_->process (channels, numChannels, numSamples);
            position_ = end;

            for (int i = next; i < eventCount_; ++i)
                events_[(std::size_t) (i - next)] = events_[(std::size_t) i];

            eventCount_ -= next;
        }

        int latencySamples() const noexcept override { return inner_->latencySamples(); }
        const char* name() const noexcept override { return "SequencerFx"; }

    private:
        struct Event
        {
            std::int64_t sample = 0;
            int pitch = 0;
            float velocity = 0.0f;
            bool on = false;
        };

        static constexpr int maxEvents = 256;

        [[nodiscard]] bool freeMode() const noexcept { return values_[(std::size_t) SeqParam::mode] >= 0.5f; }

        [[nodiscard]] int rateIndex() const noexcept
        {
            return indexOf (values_[(std::size_t) SeqParam::rate], 4);
        }

        [[nodiscard]] double stepLength() const noexcept
        {
            return std::max (1.0, kSeqRateBeats[rate_] * 60.0 / bpm_ * sampleRate_);
        }

        [[nodiscard]] std::int64_t stepSample (std::int64_t step) const noexcept
        {
            // From the step number, not by adding: a fractional step cannot drift.
            return std::llround ((double) step * stepSamples_);
        }

        void seekGrid (std::int64_t sample) noexcept
        {
            auto step = (std::int64_t) std::floor ((double) sample / stepSamples_);

            while (stepSample (step) < sample)
                ++step;

            nextStep_ = step;
        }

        void push (const Event& event) noexcept
        {
            if (eventCount_ >= maxEvents)
                return;   // full: drop rather than allocate

            int at = eventCount_;

            while (at > 0 && events_[(std::size_t) at - 1].sample > event.sample)
            {
                events_[(std::size_t) at] = events_[(std::size_t) at - 1];
                --at;
            }

            events_[(std::size_t) at] = event;
            ++eventCount_;
        }

        void handle (const Event& event, std::int64_t at) noexcept
        {
            if (event.pitch < 0 || event.pitch > 127)
                return;

            // FREE mode is its own source: what comes in goes straight on.
            if (freeMode())
            {
                if (event.on)
                    inner_->noteOn (at, event.pitch, event.velocity);
                else
                    inner_->noteOff (at, event.pitch);

                return;
            }

            auto& held = held_[(std::size_t) event.pitch];

            if (event.on)
            {
                if (heldCount_ == 0)
                {
                    // The first key starts the pattern on the next step.
                    auto first = (std::int64_t) std::floor ((double) at / stepSamples_);

                    while (stepSample (first) < at)
                        ++first;

                    firstStep_ = first;
                }

                if (held <= 0.0f)
                    ++heldCount_;

                held = std::max (event.velocity, 1.0f / 127.0f);
            }
            else if (held > 0.0f)
            {
                held = 0.0f;
                --heldCount_;
            }
        }

        void releaseSounding (std::int64_t at) noexcept
        {
            if (sounding_ >= 0)
            {
                inner_->noteOff (at, sounding_);
                sounding_ = -1;
            }
        }

        void playStep (std::int64_t at, std::int64_t step) noexcept
        {
            const int length = std::clamp ((int) std::lround (values_[(std::size_t) SeqParam::length]),
                                           1, midiFxSeqSteps);
            int base = 0;
            float velocity = 0.8f;
            std::int64_t index = 0;

            if (freeMode())
            {
                if (! playing_)
                    return;

                base = (int) std::lround (values_[(std::size_t) SeqParam::root]);
                index = step;
            }
            else
            {
                if (heldCount_ == 0)
                    return;

                for (int pitch = 0; pitch < 128; ++pitch)
                    if (held_[(std::size_t) pitch] > 0.0f)
                    {
                        base = pitch;
                        velocity = held_[(std::size_t) pitch];
                        break;
                    }

                index = step - firstStep_;
            }

            const auto slot = (int) (((index % length) + length) % length);

            if (values_[(std::size_t) seqOnParam (slot)] < 0.5f)
                return;

            const int pitch = base + (int) std::lround (values_[(std::size_t) seqNoteParam (slot)]);

            if (pitch < 0 || pitch > 127)
                return;

            releaseSounding (at);   // a gate of 100 % ends exactly here

            const double gate = std::clamp ((double) values_[(std::size_t) SeqParam::gate], 5.0, 100.0) * 0.01;
            inner_->noteOn (at, pitch, velocity);
            sounding_ = pitch;
            releaseAt_ = at + std::max<std::int64_t> (1, std::llround (gate * stepSamples_));
        }

        void clear() noexcept
        {
            eventCount_ = 0;
            held_.fill (0.0f);
            heldCount_ = 0;
            sounding_ = -1;
        }

        std::unique_ptr<NoteInstrument> inner_;
        const MidiFxControls& controls_;
        std::array<float, midiFxParamCount> values_ {};
        double bpm_;
        double sampleRate_ = 48000.0;
        double stepSamples_ = 12000.0;
        int rate_ = 2;
        bool playing_ = false;
        bool free_ = false;
        std::array<Event, maxEvents> events_ {};
        int eventCount_ = 0;
        std::array<float, 128> held_ {};   // velocity per held pitch, 0 = up
        int heldCount_ = 0;
        std::int64_t position_ = 0;
        std::int64_t nextStep_ = 0;
        std::int64_t firstStep_ = 0;
        int sounding_ = -1;
        std::int64_t releaseAt_ = 0;
    };
} // namespace

const char* midiFxKindId (MidiFxKind kind) noexcept
{
    switch (kind)
    {
        case MidiFxKind::chord:    return "chord";
        case MidiFxKind::pitch:    return "pitch";
        case MidiFxKind::scale:    return "scale";
        case MidiFxKind::velocity: return "velocity";
        case MidiFxKind::length:   return "length";
        case MidiFxKind::random:   return "random";
        case MidiFxKind::echo:     return "echo";
        case MidiFxKind::sequencer: return "seq";
    }

    return "chord";
}

std::optional<MidiFxKind> midiFxKindFromId (std::string_view id) noexcept
{
    for (auto kind : { MidiFxKind::chord, MidiFxKind::pitch, MidiFxKind::scale,
                       MidiFxKind::velocity, MidiFxKind::length, MidiFxKind::random,
                       MidiFxKind::echo, MidiFxKind::sequencer })
        if (id == midiFxKindId (kind))
            return kind;

    return std::nullopt;
}

int midiFxParamsFor (MidiFxKind kind) noexcept
{
    switch (kind)
    {
        case MidiFxKind::chord:    return 4;
        case MidiFxKind::pitch:    return 1;
        case MidiFxKind::scale:    return 2;
        case MidiFxKind::velocity: return 5;
        case MidiFxKind::length:   return 2;
        case MidiFxKind::random:   return 3;
        case MidiFxKind::echo:     return 4;
        case MidiFxKind::sequencer: return midiFxParamCount;
    }

    return 1;
}

float midiFxParamMin (MidiFxKind kind, int param) noexcept
{
    return infoFor (kind, param).lo;
}

float midiFxParamMax (MidiFxKind kind, int param) noexcept
{
    return infoFor (kind, param).hi;
}

float midiFxParamStep (MidiFxKind kind, int param) noexcept
{
    return infoFor (kind, param).step;
}

float midiFxParamDefault (MidiFxKind kind, int param) noexcept
{
    return infoFor (kind, param).def;
}

float clampMidiFxValue (MidiFxKind kind, int param, float value) noexcept
{
    const auto& info = infoFor (kind, param);

    if (! std::isfinite (value))
        value = info.def;

    value = std::clamp (value, info.lo, info.hi);

    if (info.step > 0.0f)
        value = std::round (value / info.step) * info.step;

    return value;
}

MidiFxDevice defaultMidiFxDevice (MidiFxKind kind) noexcept
{
    MidiFxDevice device;
    device.kind = kind;
    device.enabled = true;

    for (int param = 0; param < midiFxParamCount; ++param)
        device.values[(std::size_t) param] = midiFxParamDefault (kind, param);

    return device;
}

MidiFxDevice randomSequencerPattern (const MidiFxDevice& base, std::uint32_t seed)
{
    if (base.kind != MidiFxKind::sequencer)
        return base;

    // xorshift32: the seed alone decides the pattern, so a test can pin one and
    // the audio thread never touches a global generator.
    std::uint32_t state = seed != 0u ? seed : 0x9e3779b9u;

    const auto next = [&state]() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    };

    const auto range = [&next] (int lo, int hi) noexcept
    {
        return lo + (int) (next() % (std::uint32_t) (hi - lo + 1));
    };

    MidiFxDevice device = base;

    // Mode and root are how the user drives the device; only the pattern and
    // its timing are drawn.
    device.values[(std::size_t) SeqParam::rate] = (float) range (1, 2);   // 1/8 or 1/16
    device.values[(std::size_t) SeqParam::length] = range (0, 1) == 0 ? 8.0f : 16.0f;
    device.values[(std::size_t) SeqParam::gate] = (float) range (25, 75);

    // A minor pentatonic around the played note: random, still musical.
    constexpr int scale[] { 0, 3, 5, 7, 10, 12, -12 };
    constexpr int scaleCount = (int) (sizeof (scale) / sizeof (scale[0]));

    for (int step = 0; step < midiFxSeqSteps; ++step)
    {
        // The first step always plays, so pressing a key is heard at once.
        const bool on = step == 0 || range (0, 3) != 0;
        device.values[(std::size_t) seqOnParam (step)] = on ? 1.0f : 0.0f;
        device.values[(std::size_t) seqNoteParam (step)] = (float) scale[range (0, scaleCount - 1)];
    }

    return device;
}

std::string encodeMidiFx (const std::vector<MidiFxDevice>& devices, int arpSlot)
{
    std::ostringstream out;
    const int count = (int) std::min (devices.size(), (std::size_t) midiFxMaxDevices);

    // Last (or no arpeggiator) writes no marker: a text that never had one must
    // stay byte-identical, and "last" is what a missing marker means.
    const int markerAt = arpSlot >= 0 && arpSlot < count ? arpSlot : -1;

    for (int i = 0; i < count; ++i)
    {
        if (i == markerAt)
            out << kArpMarker << '\n';

        const auto& device = devices[(std::size_t) i];

        out << midiFxKindId (device.kind) << '|' << (device.enabled ? '0' : '1') << '|';

        for (int param = 0; param < storedValues (device.kind); ++param)
        {
            if (param > 0)
                out << ',';

            out << device.values[(std::size_t) param];
        }

        out << '\n';
    }

    return out.str();
}

std::vector<MidiFxDevice> decodeMidiFx (const std::string& text)
{
    std::vector<MidiFxDevice> devices;

    if (text.empty())
        return devices;

    std::istringstream in (text);
    std::string line;

    while (devices.size() < (std::size_t) midiFxMaxDevices && std::getline (in, line))
    {
        if (! line.empty() && line.back() == '\r')
            line.pop_back();

        const auto first = line.find ('|');
        const auto second = first == std::string::npos ? std::string::npos : line.find ('|', first + 1);

        if (second == std::string::npos)
            continue;   // a line without a type or a bypass flag is not a device

        const auto kind = midiFxKindFromId (std::string_view (line).substr (0, first));

        if (! kind.has_value())
            continue;

        const auto bypass = line.substr (first + 1, second - first - 1);

        if (bypass != "0" && bypass != "1")
            continue;

        MidiFxDevice device = defaultMidiFxDevice (*kind);
        device.enabled = bypass == "0";

        std::istringstream values (line.substr (second + 1));
        std::string token;
        int param = 0;

        while (param < midiFxParamCount && std::getline (values, token, ','))
        {
            if (! token.empty())
            {
                char* end = nullptr;
                const float value = std::strtof (token.c_str(), &end);

                if (end != nullptr && end != token.c_str() && std::isfinite (value))
                    device.values[(std::size_t) param] = clampMidiFxValue (*kind, param, value);
            }

            ++param;
        }

        devices.push_back (device);
    }

    return devices;
}

int midiFxArpSlot (const std::string& text) noexcept
{
    int devices = 0;
    std::size_t start = 0;

    while (start <= text.size())
    {
        const auto end = text.find ('\n', start);
        const auto length = (end == std::string::npos ? text.size() : end) - start;
        const std::string_view line (text.data() + start, length);   // no allocation

        if (line.size() == 6 && line == kArpMarker)
            return devices;

        if (lineIsDevice (line) && devices < midiFxMaxDevices)
            ++devices;

        if (end == std::string::npos)
            break;

        start = end + 1;
    }

    return devices;
}

std::string midiFxStructureKey (const std::vector<MidiFxDevice>& devices, int arpSlot)
{
    std::string key;
    const int count = (int) std::min (devices.size(), (std::size_t) midiFxMaxDevices);
    const int markerAt = arpSlot >= 0 && arpSlot < count ? arpSlot : -1;

    for (int i = 0; i < count; ++i)
    {
        if (i == markerAt)
            key += "arp:,";

        key += midiFxKindId (devices[(std::size_t) i].kind);
        key += devices[(std::size_t) i].enabled ? ":0," : ":1,";
    }

    return key;
}

std::string midiFxStructureKey (const std::string& text)
{
    return midiFxStructureKey (decodeMidiFx (text), midiFxArpSlot (text));
}

MidiFxControls::MidiFxControls() noexcept
{
    for (auto& value : values_)
        value.store (0.0f, std::memory_order_relaxed);
}

void MidiFxControls::store (const MidiFxDevice& device) noexcept
{
    for (int param = 0; param < midiFxParamCount; ++param)
        values_[(std::size_t) param].store (device.values[(std::size_t) param],
                                            std::memory_order_relaxed);
}

std::array<float, midiFxParamCount> MidiFxControls::load() const noexcept
{
    std::array<float, midiFxParamCount> values {};

    for (int param = 0; param < midiFxParamCount; ++param)
        values[(std::size_t) param] = values_[(std::size_t) param].load (std::memory_order_relaxed);

    return values;
}

std::unique_ptr<NoteInstrument> makeMidiFx (MidiFxKind kind,
                                            std::unique_ptr<NoteInstrument> inner,
                                            const MidiFxControls& controls,
                                            double bpm)
{
    switch (kind)
    {
        case MidiFxKind::chord:
            return std::make_unique<ChordFx> (std::move (inner), controls, bpm);
        case MidiFxKind::pitch:
            return std::make_unique<PitchFx> (std::move (inner), controls, bpm);
        case MidiFxKind::scale:
            return std::make_unique<ScaleFx> (std::move (inner), controls, bpm);
        case MidiFxKind::velocity:
            return std::make_unique<VelocityFx> (std::move (inner), controls, bpm);
        case MidiFxKind::length:
            return std::make_unique<LengthFx> (std::move (inner), controls, bpm);
        case MidiFxKind::random:
            return std::make_unique<RandomFx> (std::move (inner), controls, bpm);
        case MidiFxKind::echo:
            return std::make_unique<EchoFx> (std::move (inner), controls, bpm);
        case MidiFxKind::sequencer:
            return std::make_unique<SequencerFx> (std::move (inner), controls, bpm);
    }

    return std::move (inner);
}

std::unique_ptr<NoteInstrument> buildMidiFxChain (
    std::unique_ptr<NoteInstrument> instrument,
    const std::string& midiFxText,
    const std::array<MidiFxControls, midiFxMaxDevices>& controls,
    const std::string& arpText,
    const ArpControls& arpControls,
    double bpm)
{
    const auto devices = decodeMidiFx (midiFxText);
    const bool hasArp = ! arpText.empty();
    const bool arpOn = hasArp && decodeArp (arpText).enabled;
    const int arpSlot = hasArp
        ? std::clamp (midiFxArpSlot (midiFxText), 0, (int) devices.size())
        : -1;

    bool anyDevice = false;

    for (const auto& device : devices)
        anyDevice = anyDevice || device.enabled;

    if (! anyDevice && ! arpOn)
        return instrument;

    // The chain in display order: -1 is the arpeggiator, anything else a device
    // slot. Walking it backwards makes entry 0 the outermost wrapper, so an
    // effect stored after the arpeggiator sees (and changes) its notes.
    std::vector<int> order;
    order.reserve (devices.size() + 1);

    for (int i = 0; i < (int) devices.size(); ++i)
    {
        if (hasArp && i == arpSlot)
            order.push_back (-1);

        order.push_back (i);
    }

    if (hasArp && arpSlot >= (int) devices.size())
        order.push_back (-1);

    for (auto it = order.rbegin(); it != order.rend(); ++it)
    {
        if (*it < 0)
        {
            if (arpOn)
                instrument = std::make_unique<ArpInstrument> (std::move (instrument),
                                                              arpControls, bpm);

            continue;
        }

        const auto& device = devices[(std::size_t) *it];

        if (device.enabled)
            instrument = makeMidiFx (device.kind, std::move (instrument),
                                     controls[(std::size_t) *it], bpm);
    }

    return instrument;
}

namespace
{
    /// A preset built on the kind's defaults, so a knob the kind does not use
    /// keeps its default value instead of a zero that may be out of range.
    MidiFxPreset presetOf (MidiFxKind kind, const char* name, std::initializer_list<float> values)
    {
        MidiFxPreset preset;
        preset.name = name;
        preset.values = defaultMidiFxDevice (kind).values;

        int param = 0;

        for (const float value : values)
        {
            if (param >= midiFxParamCount)
                break;

            preset.values[(std::size_t) param] = clampMidiFxValue (kind, param, value);
            ++param;
        }

        return preset;
    }

    std::map<MidiFxKind, std::vector<MidiFxPreset>> buildMidiFxBanks()
    {
        using Kind = MidiFxKind;
        std::map<MidiFxKind, std::vector<MidiFxPreset>> banks;

        // Chord: the intervals added to the played note, which always sounds.
        banks[Kind::chord] = { presetOf (Kind::chord, "Major", { 4.0f, 7.0f }),
                               presetOf (Kind::chord, "Minor", { 3.0f, 7.0f }),
                               presetOf (Kind::chord, "Sus2", { 2.0f, 7.0f }),
                               presetOf (Kind::chord, "Sus4", { 5.0f, 7.0f }),
                               presetOf (Kind::chord, "Maj7", { 4.0f, 7.0f, 11.0f }),
                               presetOf (Kind::chord, "Min7", { 3.0f, 7.0f, 10.0f }),
                               presetOf (Kind::chord, "Dom7", { 4.0f, 7.0f, 10.0f }),
                               presetOf (Kind::chord, "Add9", { 4.0f, 7.0f, 14.0f }),
                               presetOf (Kind::chord, "Power", { 7.0f }),
                               presetOf (Kind::chord, "Octave", { 12.0f }),
                               presetOf (Kind::chord, "Fifth Stack", { 7.0f, 12.0f }) };

        banks[Kind::pitch] = { presetOf (Kind::pitch, "Octave Up", { 12.0f }),
                               presetOf (Kind::pitch, "Octave Down", { -12.0f }),
                               presetOf (Kind::pitch, "Fifth Up", { 7.0f }),
                               presetOf (Kind::pitch, "Fourth Down", { -5.0f }) };

        // One per scale the knob has, rooted in C and in A.
        banks[Kind::scale] = { presetOf (Kind::scale, "C Major", { 0.0f, 0.0f }),
                               presetOf (Kind::scale, "C Minor", { 0.0f, 1.0f }),
                               presetOf (Kind::scale, "C Pentatonic", { 0.0f, 2.0f }),
                               presetOf (Kind::scale, "A Major", { 9.0f, 0.0f }),
                               presetOf (Kind::scale, "A Minor", { 9.0f, 1.0f }),
                               presetOf (Kind::scale, "A Pentatonic", { 9.0f, 2.0f }) };

        banks[Kind::velocity] = { presetOf (Kind::velocity, "Soft", { 60.0f, 0.0f, 0.0f, 1.0f, 100.0f }),
                                  presetOf (Kind::velocity, "Hard", { 140.0f, 0.0f, 0.0f, 1.0f, 100.0f }),
                                  presetOf (Kind::velocity, "Compress", { 100.0f, 0.0f, 0.0f, 60.0f, 90.0f }),
                                  presetOf (Kind::velocity, "Humanize", { 100.0f, 0.0f, 25.0f, 1.0f, 100.0f }),
                                  presetOf (Kind::velocity, "Accent Random", { 100.0f, 0.0f, 50.0f, 60.0f, 100.0f }) };

        // Length is a knob index into 1/32 … 2 bars, gate a percentage.
        banks[Kind::length] = { presetOf (Kind::length, "Staccato", { 0.0f, 50.0f }),
                                presetOf (Kind::length, "Short 1/16", { 1.0f, 100.0f }),
                                presetOf (Kind::length, "Eighth", { 2.0f, 100.0f }),
                                presetOf (Kind::length, "Legato Quarter", { 3.0f, 120.0f }),
                                presetOf (Kind::length, "Half Note", { 4.0f, 100.0f }) };

        // Direction is the knob's own order: 0 up, 1 down, 2 both.
        banks[Kind::random] = { presetOf (Kind::random, "Subtle", { 25.0f, 2.0f, 2.0f }),
                                presetOf (Kind::random, "Wide", { 75.0f, 12.0f, 2.0f }),
                                presetOf (Kind::random, "Octaves Only", { 50.0f, 12.0f, 2.0f }),
                                presetOf (Kind::random, "Up Only", { 50.0f, 12.0f, 0.0f }),
                                presetOf (Kind::random, "Down Only", { 50.0f, 12.0f, 1.0f }) };

        // Delay is a knob index into 1/32 … 1/2 (the dotted 1/8 included).
        banks[Kind::echo] = { presetOf (Kind::echo, "Eighth Fade", { 2.0f, 3.0f, 50.0f, 0.0f }),
                              presetOf (Kind::echo, "Dotted Eighth", { 3.0f, 3.0f, 60.0f, 0.0f }),
                              presetOf (Kind::echo, "Quarter Three", { 4.0f, 3.0f, 40.0f, 0.0f }),
                              presetOf (Kind::echo, "Rising Fifth", { 2.0f, 3.0f, 50.0f, 7.0f }),
                              presetOf (Kind::echo, "Falling Octave", { 2.0f, 3.0f, 50.0f, -12.0f }) };

        // Sequencer: the five settings, then note / on per step. Key mode
        // patterns follow the played note, the free ones start on C3.
        const auto seq = [] (const char* name, float mode, float rate, float length, float gate,
                             std::initializer_list<int> notes, std::initializer_list<int> ons = {})
        {
            std::vector<float> values { mode, rate, length, gate, 60.0f };
            const std::vector<int> n (notes), o (ons);

            for (int step = 0; step < midiFxSeqSteps; ++step)
            {
                values.push_back (step < (int) n.size() ? (float) n[(std::size_t) step] : 0.0f);
                values.push_back (step < (int) o.size() ? (float) o[(std::size_t) step] : 1.0f);
            }

            MidiFxPreset preset;
            preset.name = name;
            preset.values = defaultMidiFxDevice (MidiFxKind::sequencer).values;

            for (int param = 0; param < (int) values.size() && param < midiFxParamCount; ++param)
                preset.values[(std::size_t) param] = clampMidiFxValue (MidiFxKind::sequencer, param,
                                                                       values[(std::size_t) param]);
            return preset;
        };

        banks[Kind::sequencer] = {
            seq ("Straight 16ths", 0, 2, 16, 50, { 0 }),
            seq ("Octave Bounce", 0, 2, 16, 40, { 0, 12, 0, 12, 0, 12, 0, 12, 0, 12, 0, 12, 0, 12, 0, 12 }),
            seq ("Minor Run", 0, 2, 8, 60, { 0, 3, 7, 10, 12, 10, 7, 3 }),
            seq ("Major Arp", 0, 2, 8, 60, { 0, 4, 7, 12, 16, 12, 7, 4 }),
            seq ("Pulse Bass", 0, 2, 16, 35, { 0, 0, 12, 0, 0, 7, 0, 10, 0, 0, 12, 0, 0, 7, 3, 5 },
                 { 1, 0, 1, 1, 1, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1, 1 }),
            seq ("Offbeat Stabs", 0, 1, 8, 30, { 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 1, 0, 1, 0, 1, 0, 1 }),
            seq ("Free Groove", 1, 2, 16, 45, { 0, 0, 12, 0, 7, 0, 3, 10, 0, 0, 12, 0, 7, 5, 3, -2 },
                 { 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 0, 1, 1, 1, 1 }),
            seq ("Free Pulse", 1, 2, 16, 25, { 0 })
        };

        return banks;
    }
} // namespace

const std::vector<MidiFxPreset>& midiFxPresets (MidiFxKind kind)
{
    static const std::map<MidiFxKind, std::vector<MidiFxPreset>> banks = buildMidiFxBanks();
    static const std::vector<MidiFxPreset> none;

    const auto found = banks.find (kind);
    return found == banks.end() ? none : found->second;
}

} // namespace phree::m3
