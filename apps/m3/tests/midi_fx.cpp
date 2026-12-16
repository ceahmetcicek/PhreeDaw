// Live MIDI effects (v26): knob values, note mapping, timing and the
// note-off accounting that keeps a chain from leaving a note stuck.

#include "MidiFx.h"

#include "MidiArp.h"

#include "Test.h"

#include <phree/model/Commands.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

using namespace phree::m3;

namespace
{
    struct Call
    {
        bool on = false;
        std::int64_t sample = 0;
        int pitch = 0;
        float velocity = 0.0f;
    };

    class Recorder final : public NoteInstrument
    {
    public:
        explicit Recorder (std::vector<Call>& calls) : calls_ (calls) {}

        void noteOn (std::int64_t s, int p, float v) noexcept override
        {
            calls_.push_back ({ true, s, p, v });
        }

        void noteOff (std::int64_t s, int p) noexcept override
        {
            calls_.push_back ({ false, s, p, 0.0f });
        }

        void allNotesOff() noexcept override { ++allOffs; }
        void setPosition (std::int64_t) noexcept override {}
        void prepare (double, int) override {}
        void reset() noexcept override {}
        void process (float* const*, int, int) noexcept override {}
        int latencySamples() const noexcept override { return 77; }

        int allOffs = 0;

    private:
        std::vector<Call>& calls_;
    };

    /// Controls outlive their node, exactly like the app's per-track blocks.
    [[nodiscard]] MidiFxControls& controlsFor (const MidiFxDevice& device)
    {
        static std::vector<std::unique_ptr<MidiFxControls>> pool;
        pool.push_back (std::make_unique<MidiFxControls>());
        pool.back()->store (device);
        return *pool.back();
    }

    [[nodiscard]] MidiFxDevice deviceOf (MidiFxKind kind, std::initializer_list<float> values)
    {
        auto device = defaultMidiFxDevice (kind);
        int param = 0;

        for (const float value : values)
            if (param < midiFxParamCount)
                device.values[(std::size_t) param++] = value;

        return device;
    }

    // 120 BPM at 48 kHz: a beat is 24000 samples, so 1/8 is 12000.
    [[nodiscard]] std::unique_ptr<NoteInstrument> makeFx (MidiFxKind kind, std::vector<Call>& calls,
                                                          const MidiFxDevice& device)
    {
        auto node = makeMidiFx (kind, std::make_unique<Recorder> (calls), controlsFor (device), 120.0);
        node->prepare (48000.0, 512);
        node->setPosition (0);
        return node;
    }

    void run (NoteInstrument& node, int samples)
    {
        float left[512] {}, right[512] {};
        float* channels[] { left, right };

        for (int done = 0; done < samples; done += 512)
            node.process (channels, 2, 512);
    }

    [[nodiscard]] int countOns (const std::vector<Call>& calls, int pitch)
    {
        int count = 0;

        for (const auto& call : calls)
            if (call.on && call.pitch == pitch)
                ++count;

        return count;
    }

    [[nodiscard]] int countOffs (const std::vector<Call>& calls, int pitch)
    {
        int count = 0;

        for (const auto& call : calls)
            if (! call.on && call.pitch == pitch)
                ++count;

        return count;
    }

    [[nodiscard]] std::vector<int> onsOf (const std::vector<Call>& calls)
    {
        std::vector<int> pitches;

        for (const auto& call : calls)
            if (call.on)
                pitches.push_back (call.pitch);

        return pitches;
    }

    [[nodiscard]] std::vector<std::int64_t> offSamplesOf (const std::vector<Call>& calls, int pitch)
    {
        std::vector<std::int64_t> samples;

        for (const auto& call : calls)
            if (! call.on && call.pitch == pitch)
                samples.push_back (call.sample);

        return samples;
    }

    /// On samples in the order they were played.
    [[nodiscard]] std::vector<std::int64_t> onSamplesOf (const std::vector<Call>& calls)
    {
        std::vector<std::int64_t> samples;

        for (const auto& call : calls)
            if (call.on)
                samples.push_back (call.sample);

        return samples;
    }

    /// A sequencer device: the five settings, then the steps left at their
    /// defaults unless the lists name them. Root stays at the default 60.
    [[nodiscard]] MidiFxDevice seqDevice (float mode, float rate, int length, float gate,
                                          std::initializer_list<int> notes = {},
                                          std::initializer_list<int> ons = {})
    {
        auto device = defaultMidiFxDevice (MidiFxKind::sequencer);
        device.values[(std::size_t) SeqParam::mode] = mode;
        device.values[(std::size_t) SeqParam::rate] = rate;
        device.values[(std::size_t) SeqParam::length] = (float) length;
        device.values[(std::size_t) SeqParam::gate] = gate;

        const std::vector<int> n (notes), o (ons);

        for (int step = 0; step < midiFxSeqSteps; ++step)
        {
            if (step < (int) n.size())
                device.values[(std::size_t) seqNoteParam (step)] = (float) n[(std::size_t) step];

            if (step < (int) o.size())
                device.values[(std::size_t) seqOnParam (step)] = (float) o[(std::size_t) step];
        }

        return device;
    }
}

PHREE_TEST (midi_fx_text_round_trips_and_keeps_eight_devices)
{
    std::vector<MidiFxDevice> devices;
    devices.push_back (defaultMidiFxDevice (MidiFxKind::chord));
    devices.push_back (deviceOf (MidiFxKind::echo, { 3.0f, 5.0f, 20.0f, -2.0f }));
    devices[1].enabled = false;

    REQUIRE (! encodeMidiFx (devices).empty());
    REQUIRE (decodeMidiFx (encodeMidiFx (devices)) == devices);
    REQUIRE (encodeMidiFx ({}) == "");
    REQUIRE (decodeMidiFx ("").empty());

    // Unknown types and lines without a type or a bypass flag are dropped.
    REQUIRE (decodeMidiFx ("nonsense\n|||\npoly|0|1\nchord0|4\n").empty());

    // Values are clamped to the knob and missing ones fall back to defaults.
    const auto clamped = decodeMidiFx ("pitch|0|99\nlength|1|7,400\n");
    REQUIRE_EQ ((int) clamped.size(), 2);
    REQUIRE_EQ (clamped[0].values[0], 48.0f);
    REQUIRE_EQ (clamped[1].values[0], 6.0f);
    REQUIRE_EQ (clamped[1].values[1], 200.0f);
    REQUIRE (! clamped[1].enabled);

    std::string many;

    for (int i = 0; i < 12; ++i)
        many += "pitch|0|1\n";

    REQUIRE_EQ ((int) decodeMidiFx (many).size(), midiFxMaxDevices);

    // The structure key ignores knob values but sees kinds and bypass flags.
    REQUIRE_EQ (midiFxStructureKey (devices), midiFxStructureKey (encodeMidiFx (devices)));

    auto changed = devices;
    changed[0].values[0] = -12.0f;
    REQUIRE_EQ (midiFxStructureKey (changed), midiFxStructureKey (devices));
    changed[0].enabled = false;
    REQUIRE (midiFxStructureKey (changed) != midiFxStructureKey (devices));
}

PHREE_TEST (midi_fx_chord_plays_the_note_and_its_voices)
{
    std::vector<Call> calls;
    auto chord = makeFx (MidiFxKind::chord, calls, deviceOf (MidiFxKind::chord, { 4.0f, 7.0f, 0.0f, 0.0f }));

    chord->noteOn (0, 60, 1.0f);
    run (*chord, 512);

    REQUIRE (onsOf (calls) == (std::vector<int> { 60, 64, 67 }));

    calls.clear();
    chord->noteOff (512, 60);
    run (*chord, 512);

    REQUIRE_EQ ((int) calls.size(), 3);
    REQUIRE (! calls[0].on && calls[0].sample == 512 && calls[0].pitch == 60);
    REQUIRE (! calls[1].on && calls[1].pitch == 64);
    REQUIRE (! calls[2].on && calls[2].pitch == 67);
}

PHREE_TEST (midi_fx_chord_offs_follow_the_mapping_after_a_knob_move)
{
    std::vector<Call> calls;
    auto device = deviceOf (MidiFxKind::chord, { 4.0f, 7.0f, 0.0f, 0.0f });
    auto& controls = controlsFor (device);
    auto chord = makeMidiFx (MidiFxKind::chord, std::make_unique<Recorder> (calls), controls, 120.0);
    chord->prepare (48000.0, 512);
    chord->setPosition (0);

    chord->noteOn (0, 60, 1.0f);
    run (*chord, 512);

    // The knob moves while the note is held: the off must still release what
    // the note-on played, not what the knob says now.
    controls.store (deviceOf (MidiFxKind::chord, { 12.0f, 1.0f, 0.0f, 0.0f }));
    calls.clear();
    chord->noteOff (1000, 60);
    run (*chord, 512);

    REQUIRE_EQ ((int) calls.size(), 3);
    REQUIRE_EQ (countOffs (calls, 64), 1);
    REQUIRE_EQ (countOffs (calls, 67), 1);
    REQUIRE_EQ (countOffs (calls, 72), 0);
}

PHREE_TEST (midi_fx_chord_shares_one_output_between_two_inputs)
{
    std::vector<Call> calls;
    auto chord = makeFx (MidiFxKind::chord, calls, deviceOf (MidiFxKind::chord, { 4.0f, 0.0f, 0.0f, 0.0f }));

    // 60 -> {60, 64} and 64 -> {64, 68}: pitch 64 belongs to both.
    chord->noteOn (0, 60, 1.0f);
    chord->noteOn (0, 64, 1.0f);
    run (*chord, 512);

    REQUIRE (onsOf (calls) == (std::vector<int> { 60, 64, 68 }));
    REQUIRE_EQ (countOns (calls, 64), 1);

    chord->noteOff (512, 60);
    run (*chord, 512);

    REQUIRE_EQ (countOffs (calls, 60), 1);
    REQUIRE_EQ (countOffs (calls, 64), 0);   // 64 is still held by the second input

    chord->noteOff (1024, 64);
    run (*chord, 512);

    REQUIRE_EQ (countOffs (calls, 64), 1);
    REQUIRE_EQ (countOffs (calls, 68), 1);
    REQUIRE (offSamplesOf (calls, 64) == (std::vector<std::int64_t> { 1024 }));
}

PHREE_TEST (midi_fx_pitch_drops_out_of_range_notes_without_a_stuck_record)
{
    std::vector<Call> calls;
    auto pitch = makeFx (MidiFxKind::pitch, calls, deviceOf (MidiFxKind::pitch, { 36.0f }));

    pitch->noteOn (0, 100, 1.0f);   // 136: dropped
    pitch->noteOn (0, 60, 1.0f);    // 96: played
    run (*pitch, 512);

    REQUIRE (onsOf (calls) == (std::vector<int> { 96 }));

    calls.clear();
    pitch->noteOff (100, 100);
    run (*pitch, 512);
    REQUIRE (calls.empty());   // nothing was recorded for the dropped note

    pitch->noteOff (200, 60);
    run (*pitch, 512);
    REQUIRE_EQ ((int) calls.size(), 1);
    REQUIRE (! calls[0].on && calls[0].pitch == 96);
}

PHREE_TEST (midi_fx_scale_snaps_to_the_chosen_scale)
{
    std::vector<Call> calls;
    auto scale = makeFx (MidiFxKind::scale, calls, deviceOf (MidiFxKind::scale, { 0.0f, 0.0f }));

    scale->noteOn (0, 61, 1.0f);   // C# in C major -> C
    scale->noteOn (0, 66, 1.0f);   // F# -> F
    scale->noteOn (0, 62, 1.0f);   // D stays
    run (*scale, 512);

    REQUIRE (onsOf (calls) == (std::vector<int> { 60, 65, 62 }));
}

PHREE_TEST (midi_fx_velocity_applies_gain_offset_and_clamps)
{
    std::vector<Call> calls;
    auto velocity = makeFx (MidiFxKind::velocity, calls,
                            deviceOf (MidiFxKind::velocity, { 200.0f, 0.0f, 0.0f, 1.0f, 100.0f }));

    velocity->noteOn (0, 60, 0.3f);
    run (*velocity, 512);
    REQUIRE (std::abs (calls[0].velocity - 0.6f) < 1.0e-5f);

    // Clamped at the top, and a zero result never leaves a note-off in its place.
    velocity->noteOn (0, 62, 1.0f);
    run (*velocity, 512);
    REQUIRE (std::abs (calls.back().velocity - 1.0f) < 1.0e-5f);

    calls.clear();
    auto quiet = makeFx (MidiFxKind::velocity, calls,
                         deviceOf (MidiFxKind::velocity, { 0.0f, 0.0f, 0.0f, 1.0f, 100.0f }));
    quiet->noteOn (0, 64, 0.5f);
    run (*quiet, 512);

    REQUIRE_EQ ((int) calls.size(), 1);
    REQUIRE (calls[0].on);
    REQUIRE (calls[0].velocity > 0.0f);
    REQUIRE (calls[0].velocity <= 0.01f + 1.0e-6f);
}

PHREE_TEST (midi_fx_velocity_random_spreads_both_ways)
{
    std::vector<Call> calls;
    auto velocity = makeFx (MidiFxKind::velocity, calls,
                            deviceOf (MidiFxKind::velocity, { 100.0f, 0.0f, 50.0f, 1.0f, 100.0f }));

    for (int pitch = 30; pitch < 94; ++pitch)
        velocity->noteOn (0, pitch, 0.5f);   // unrandomised: 0.5

    run (*velocity, 512);

    int below = 0, above = 0;

    for (const auto& call : calls)
    {
        if (! call.on)
            continue;

        if (call.velocity < 0.5f)
            ++below;
        else if (call.velocity > 0.5f)
            ++above;
    }

    REQUIRE (below > 0);    // the spread reaches under the plain value
    REQUIRE (above > 0);    // and over it
}

PHREE_TEST (midi_fx_random_is_deterministic_and_releases_what_it_plays)
{
    const auto play = []
    {
        std::vector<Call> calls;
        auto random = makeFx (MidiFxKind::random, calls,
                              deviceOf (MidiFxKind::random, { 100.0f, 12.0f, 2.0f }));

        for (int i = 0; i < 8; ++i)
            random->noteOn (0, 60 + i, 1.0f);

        run (*random, 512);

        for (int i = 0; i < 8; ++i)
            random->noteOff (100, 60 + i);

        run (*random, 512);

        std::vector<Call> ons;

        for (const auto& call : calls)
            if (call.on)
                ons.push_back (call);

        return ons;
    };

    const auto first = play();
    const auto second = play();

    REQUIRE_EQ (first.size(), second.size());
    REQUIRE (! first.empty());

    // Two inputs that land on one pitch share one sounding note.
    REQUIRE (first.size() <= (std::size_t) 8);

    for (std::size_t i = 0; i < first.size() && i < second.size(); ++i)
        REQUIRE_EQ (first[i].pitch, second[i].pitch);

    // Every note that was moved still ends where its own note-off says.
    std::vector<Call> calls;
    auto random = makeFx (MidiFxKind::random, calls,
                          deviceOf (MidiFxKind::random, { 100.0f, 12.0f, 2.0f }));
    random->noteOn (0, 60, 1.0f);
    run (*random, 512);
    random->noteOff (100, 60);
    run (*random, 512);

    REQUIRE_EQ ((int) calls.size(), 2);
    REQUIRE (calls[0].on);
    REQUIRE (! calls[1].on);
    REQUIRE_EQ (calls[0].pitch, calls[1].pitch);
}

PHREE_TEST (midi_fx_length_ends_the_note_on_its_exact_sample)
{
    std::vector<Call> calls;
    auto length = makeFx (MidiFxKind::length, calls,
                          deviceOf (MidiFxKind::length, { 2.0f, 100.0f }));   // 1/8

    length->noteOn (0, 60, 1.0f);
    run (*length, 13312);   // blocks of 512: the off crosses a block boundary

    REQUIRE_EQ ((int) calls.size(), 2);
    REQUIRE (calls[0].on && calls[0].sample == 0);
    REQUIRE (! calls[1].on && calls[1].sample == 12000);
    REQUIRE_EQ (calls[1].pitch, 60);
}

PHREE_TEST (midi_fx_length_gate_and_retrigger)
{
    std::vector<Call> calls;
    auto length = makeFx (MidiFxKind::length, calls,
                          deviceOf (MidiFxKind::length, { 2.0f, 50.0f }));   // 1/8 at 50 %

    length->noteOn (0, 60, 1.0f);
    run (*length, 13000);

    REQUIRE_EQ (countOffs (calls, 60), 1);
    REQUIRE (offSamplesOf (calls, 60) == (std::vector<std::int64_t> { 6000 }));

    // A retrigger closes the old note first and moves the pending off.
    calls.clear();
    auto again = makeFx (MidiFxKind::length, calls,
                         deviceOf (MidiFxKind::length, { 2.0f, 100.0f }));

    again->noteOn (0, 60, 1.0f);
    again->noteOn (1000, 60, 0.8f);
    run (*again, 26000);

    REQUIRE (offSamplesOf (calls, 60) == (std::vector<std::int64_t> { 1000, 13000 }));
}

PHREE_TEST (midi_fx_echo_repeats_on_the_grid_with_decay)
{
    std::vector<Call> calls;
    auto echo = makeFx (MidiFxKind::echo, calls,
                        deviceOf (MidiFxKind::echo, { 2.0f, 3.0f, 50.0f, 0.0f }));   // 1/8, 3 repeats

    echo->noteOn (0, 60, 1.0f);
    run (*echo, 43000);

    REQUIRE_EQ (countOns (calls, 60), 4);   // the original plus exactly three repeats

    const std::vector<std::int64_t> expectedOns { 0, 12000, 24000, 36000 };
    std::vector<std::int64_t> ons;

    for (const auto& call : calls)
        if (call.on)
            ons.push_back (call.sample);

    REQUIRE (ons == expectedOns);

    // The original lasts until the first repeat starts (no off ever arrived),
    // and every repeat lasts half the delay.
    REQUIRE (offSamplesOf (calls, 60)
                 == (std::vector<std::int64_t> { 12000, 18000, 30000, 42000 }));

    // Each repeat is quieter by the decay; half of 1.0, then 0.25, 0.125.
    std::vector<float> velocities;

    for (const auto& call : calls)
        if (call.on)
            velocities.push_back (call.velocity);

    REQUIRE (std::abs (velocities[0] - 1.0f) < 1.0e-5f);
    REQUIRE (std::abs (velocities[1] - 0.5f) < 1.0e-5f);
    REQUIRE (std::abs (velocities[2] - 0.25f) < 1.0e-5f);
    REQUIRE (std::abs (velocities[3] - 0.125f) < 1.0e-5f);
}

PHREE_TEST (midi_fx_echo_held_original_ends_where_the_first_repeat_starts)
{
    std::vector<Call> calls;
    auto echo = makeFx (MidiFxKind::echo, calls,
                        deviceOf (MidiFxKind::echo, { 2.0f, 2.0f, 100.0f, 0.0f }));   // 1/8, 2 repeats

    echo->noteOn (0, 60, 1.0f);   // held: the off for it never arrives
    run (*echo, 37000);

    REQUIRE_EQ (countOns (calls, 60), 3);
    REQUIRE_EQ (countOffs (calls, 60), 3);
    REQUIRE (offSamplesOf (calls, 60) == (std::vector<std::int64_t> { 12000, 18000, 30000 }));

    // The original's off lands on the first repeat's sample, before its on.
    int offAtRepeat = -1, onAtRepeat = -1;

    for (int i = 0; i < (int) calls.size(); ++i)
    {
        if (calls[(std::size_t) i].sample != 12000)
            continue;

        if (! calls[(std::size_t) i].on && offAtRepeat < 0)
            offAtRepeat = i;
        else if (calls[(std::size_t) i].on && onAtRepeat < 0)
            onAtRepeat = i;
    }

    REQUIRE (offAtRepeat >= 0);
    REQUIRE (onAtRepeat >= 0);
    REQUIRE (offAtRepeat < onAtRepeat);
}

PHREE_TEST (midi_fx_echo_short_original_keeps_its_own_length)
{
    std::vector<Call> calls;
    auto echo = makeFx (MidiFxKind::echo, calls,
                        deviceOf (MidiFxKind::echo, { 2.0f, 2.0f, 100.0f, 0.0f }));   // 1/8, 2 repeats

    echo->noteOn (0, 60, 1.0f);
    run (*echo, 512);
    echo->noteOff (3000, 60);   // shorter than the delay
    run (*echo, 37000);

    // The original ends at its own off and the off scheduled for the first
    // repeat's start is gone; the repeats keep their own ends.
    REQUIRE_EQ (countOns (calls, 60), 3);
    REQUIRE (offSamplesOf (calls, 60) == (std::vector<std::int64_t> { 3000, 18000, 30000 }));
}

PHREE_TEST (midi_fx_echo_repeat_knob_is_the_repeat_count)
{
    // The knob value N means the original plus exactly N repeats.
    std::vector<Call> one;
    auto first = makeFx (MidiFxKind::echo, one,
                         deviceOf (MidiFxKind::echo, { 2.0f, 1.0f, 100.0f, 0.0f }));   // 1/8, 1 repeat

    first->noteOn (0, 60, 1.0f);
    run (*first, 20000);

    REQUIRE_EQ (countOns (one, 60), 2);
    REQUIRE (offSamplesOf (one, 60) == (std::vector<std::int64_t> { 12000, 18000 }));

    std::vector<Call> many;
    auto top = makeFx (MidiFxKind::echo, many,
                       deviceOf (MidiFxKind::echo, { 2.0f, 8.0f, 100.0f, 0.0f }));   // 1/8, 8 repeats

    top->noteOn (0, 60, 1.0f);
    run (*top, 103000);

    REQUIRE_EQ (countOns (many, 60), 9);

    const auto offs = offSamplesOf (many, 60);

    REQUIRE_EQ ((int) offs.size(), 9);
    REQUIRE_EQ (offs.front(), (std::int64_t) 12000);
    REQUIRE_EQ (offs.back(), (std::int64_t) 102000);   // the last repeat's tail
}

PHREE_TEST (midi_fx_echo_late_off_does_not_cut_a_repeat)
{
    std::vector<Call> calls;
    auto echo = makeFx (MidiFxKind::echo, calls,
                        deviceOf (MidiFxKind::echo, { 2.0f, 4.0f, 100.0f, 0.0f }));   // 1/8, 4 repeats

    echo->noteOn (0, 60, 1.0f);
    run (*echo, 10240);          // the original already ended at the delay
    echo->noteOff (13000, 60);   // late: the first repeat is sounding right now
    run (*echo, 60000);

    REQUIRE_EQ (countOns (calls, 60), 5);
    REQUIRE (offSamplesOf (calls, 60)
                 == (std::vector<std::int64_t> { 12000, 18000, 30000, 42000, 54000 }));
}

PHREE_TEST (midi_fx_echo_shifts_pitch_per_repeat)
{
    std::vector<Call> calls;
    auto echo = makeFx (MidiFxKind::echo, calls,
                        deviceOf (MidiFxKind::echo, { 0.0f, 2.0f, 100.0f, 2.0f }));   // 1/32, 2 repeats

    echo->noteOn (0, 60, 1.0f);
    run (*echo, 12000);

    REQUIRE (onsOf (calls) == (std::vector<int> { 60, 62, 64 }));

    // Each repeat ends half a delay after its own shifted start.
    REQUIRE (offSamplesOf (calls, 60) == (std::vector<std::int64_t> { 3000 }));
    REQUIRE (offSamplesOf (calls, 62) == (std::vector<std::int64_t> { 4500 }));
    REQUIRE (offSamplesOf (calls, 64) == (std::vector<std::int64_t> { 7500 }));
}

PHREE_TEST (midi_fx_echo_never_leaves_a_note_stuck_when_the_queue_fills)
{
    std::vector<Call> calls;
    auto echo = makeFx (MidiFxKind::echo, calls,
                        deviceOf (MidiFxKind::echo, { 0.0f, 8.0f, 100.0f, 0.0f }));

    for (int i = 0; i < 4000; ++i)
        echo->noteOn (0, 40 + i % 40, 1.0f);

    run (*echo, 40000);

    int ons = 0, offs = 0;

    for (const auto& call : calls)
        if (call.on)
            ++ons;
        else
            ++offs;

    REQUIRE (ons > 0);
    REQUIRE_EQ (ons, offs);

    // A rejected group leaves nothing behind either.
    std::vector<Call> late;
    auto fresh = makeFx (MidiFxKind::echo, late,
                         deviceOf (MidiFxKind::echo, { 0.0f, 4.0f, 100.0f, 0.0f }));
    fresh->noteOn (0, 60, 1.0f);
    run (*fresh, 40000);

    REQUIRE_EQ (countOns (late, 60), 5);
    REQUIRE_EQ (countOffs (late, 60), 5);
}

PHREE_TEST (midi_fx_all_notes_off_and_seek_clear_pending_events)
{
    std::vector<Call> calls;
    auto length = makeFx (MidiFxKind::length, calls,
                          deviceOf (MidiFxKind::length, { 6.0f, 100.0f }));   // 2 bars

    length->noteOn (0, 60, 1.0f);
    run (*length, 512);
    REQUIRE_EQ ((int) calls.size(), 1);

    length->setPosition (0);
    run (*length, 200000);
    REQUIRE_EQ ((int) calls.size(), 1);   // the scheduled off is gone

    auto echo = makeFx (MidiFxKind::echo, calls,
                        deviceOf (MidiFxKind::echo, { 5.0f, 4.0f, 100.0f, 0.0f }));   // 1/2
    echo->noteOn (0, 62, 1.0f);
    run (*echo, 512);
    const auto before = calls.size();
    echo->allNotesOff();
    run (*echo, 300000);
    REQUIRE_EQ (calls.size(), before);
}

PHREE_TEST (midi_fx_chord_into_echo_keeps_the_chain_in_order)
{
    std::vector<Call> calls;
    auto chordDevice = deviceOf (MidiFxKind::chord, { 4.0f, 7.0f, 0.0f, 0.0f });
    auto echoDevice = deviceOf (MidiFxKind::echo, { 2.0f, 1.0f, 100.0f, 0.0f });

    auto inner = makeMidiFx (MidiFxKind::chord, std::make_unique<Recorder> (calls),
                             controlsFor (chordDevice), 120.0);
    auto outer = makeMidiFx (MidiFxKind::echo, std::move (inner),
                             controlsFor (echoDevice), 120.0);
    outer->prepare (48000.0, 512);
    outer->setPosition (0);

    outer->noteOn (0, 60, 1.0f);
    run (*outer, 26000);

    // Three chord voices, each with the note and one echo.
    REQUIRE_EQ (countOns (calls, 60), 2);
    REQUIRE_EQ (countOns (calls, 64), 2);
    REQUIRE_EQ (countOns (calls, 67), 2);
    REQUIRE_EQ (countOffs (calls, 60), 2);
    REQUIRE_EQ (countOffs (calls, 64), 2);
    REQUIRE_EQ (countOffs (calls, 67), 2);
}

PHREE_TEST (midi_fx_keeps_the_instrument_latency)
{
    std::vector<Call> calls;
    auto node = makeFx (MidiFxKind::echo, calls, defaultMidiFxDevice (MidiFxKind::echo));
    REQUIRE_EQ (node->latencySamples(), 77);

    auto pitch = makeFx (MidiFxKind::pitch, calls, defaultMidiFxDevice (MidiFxKind::pitch));
    REQUIRE_EQ (pitch->latencySamples(), 77);

    auto seq = makeFx (MidiFxKind::sequencer, calls, defaultMidiFxDevice (MidiFxKind::sequencer));
    REQUIRE_EQ (seq->latencySamples(), 77);
}

// A full chain (eight devices and the arpeggiator, the way the app wraps a
// track's instrument) still reports the instrument's own latency, so PDC does
// not change when a device is added. Every note the chain plays is released.
PHREE_TEST (midi_fx_full_chain_keeps_the_instrument_latency)
{
    std::vector<Call> calls;
    std::unique_ptr<NoteInstrument> node = std::make_unique<Recorder> (calls);
    std::vector<std::unique_ptr<MidiFxControls>> pool;   // controls outlive their nodes

    for (const auto kind : { MidiFxKind::chord, MidiFxKind::pitch, MidiFxKind::scale,
                             MidiFxKind::velocity, MidiFxKind::length, MidiFxKind::random,
                             MidiFxKind::echo, MidiFxKind::chord })
    {
        pool.push_back (std::make_unique<MidiFxControls>());
        pool.back()->store (defaultMidiFxDevice (kind));
        node = makeMidiFx (kind, std::move (node), *pool.back(), 120.0);
    }

    ArpControls arpControls;
    ArpSettings settings;
    settings.enabled = true;
    arpControls.store (settings);

    auto full = std::make_unique<ArpInstrument> (std::move (node), arpControls, 120.0);
    full->prepare (48000.0, 512);
    full->setPosition (0);

    REQUIRE_EQ ((int) pool.size(), midiFxMaxDevices);
    REQUIRE_EQ (full->latencySamples(), 77);

    full->noteOn (0, 60, 1.0f);
    run (*full, 48000);
    full->noteOff (48000, 60);
    run (*full, 200000);   // past the longest default delay and its repeats

    int ons = 0, offs = 0;

    for (const auto& call : calls)
        if (call.on)
            ++ons;
        else
            ++offs;

    REQUIRE (ons > 0);
    REQUIRE_MSG (ons == offs, ons << " notes on, " << offs << " off: a note is stuck");
}

// The arpeggiator's slot is a marker line in the chain text: its position is
// its place, it is not a device, and a text without one keeps the arpeggiator
// last, so every project written before the marker still means what it did.
PHREE_TEST (midi_fx_arp_marker_round_trips_and_marks_its_slot)
{
    std::vector<MidiFxDevice> devices;
    devices.push_back (deviceOf (MidiFxKind::chord, { 4.0f, 7.0f, 0.0f, 0.0f }));
    devices.push_back (deviceOf (MidiFxKind::velocity, { 200.0f }));
    devices.push_back (defaultMidiFxDevice (MidiFxKind::echo));

    // A marker in the middle: the line's position is the slot.
    const auto middle = encodeMidiFx (devices, 1);
    REQUIRE_EQ (midiFxArpSlot (middle), 1);
    REQUIRE_EQ ((int) decodeMidiFx (middle).size(), 3);   // the marker is not a device
    REQUIRE_EQ ((int) std::count (middle.begin(), middle.end(), '\n'), 4);
    REQUIRE (middle.find ("arp|0|") != std::string::npos);
    REQUIRE_EQ (encodeMidiFx (decodeMidiFx (middle), midiFxArpSlot (middle)), middle);

    const auto front = encodeMidiFx (devices, 0);
    REQUIRE_EQ (midiFxArpSlot (front), 0);
    REQUIRE (front.find ("arp|0|") < front.find ("chord"));

    // Last (or absent) writes no marker: existing projects keep their text.
    const auto last = encodeMidiFx (devices, 3);
    REQUIRE_EQ (last, encodeMidiFx (devices));
    REQUIRE (last.find ("arp|0|") == std::string::npos);
    REQUIRE_EQ (midiFxArpSlot (last), 3);
    REQUIRE_EQ (midiFxArpSlot (""), 0);
    REQUIRE_EQ (midiFxArpSlot ("arp|0|\n"), 0);

    // The marker does not count toward the eight devices.
    std::string many = "arp|0|\npitch|0|1\n";

    for (int i = 0; i < 12; ++i)
        many += "pitch|0|1\n";

    REQUIRE_EQ ((int) decodeMidiFx (many).size(), midiFxMaxDevices);
    REQUIRE_EQ (midiFxArpSlot (many), 0);

    // A second marker is ignored, and lines that are not devices do not move it.
    REQUIRE_EQ (midiFxArpSlot ("pitch|0|1\narp|0|\narp|0|\necho|0|1\n"), 1);
    REQUIRE_EQ (midiFxArpSlot ("nonsense\narp|0|\n|||\n"), 0);
}

// A reorder must rebuild the engine (order and the arp's slot are build input)
// while a knob or a value edit must not.
PHREE_TEST (midi_fx_structure_key_covers_order_and_the_arp_slot)
{
    const std::vector<MidiFxDevice> devices { defaultMidiFxDevice (MidiFxKind::chord),
                                              defaultMidiFxDevice (MidiFxKind::echo) };
    const auto forward = midiFxStructureKey (devices, 0);

    REQUIRE_EQ (midiFxStructureKey (encodeMidiFx (devices, 0)), forward);
    REQUIRE (midiFxStructureKey (devices, 1) != forward);
    REQUIRE (midiFxStructureKey (devices, -1) != forward);

    std::vector<MidiFxDevice> swapped { devices[1], devices[0] };
    REQUIRE (midiFxStructureKey (swapped, 0) != forward);
    REQUIRE (midiFxStructureKey (encodeMidiFx (swapped, 0))
             != midiFxStructureKey (encodeMidiFx (devices, 0)));

    auto touched = devices;
    touched[0].values[0] = -12.0f;
    REQUIRE_EQ (midiFxStructureKey (touched, 0), forward);

    auto bypassed = devices;
    bypassed[0].enabled = false;
    REQUIRE (midiFxStructureKey (bypassed, 0) != forward);
}

// After a move the cards keep their own knobs: slot n's control block drives
// the device that is now at slot n, and the values travelled with the device.
PHREE_TEST (midi_fx_moved_slots_keep_their_own_knob_values)
{
    std::vector<MidiFxDevice> devices { deviceOf (MidiFxKind::pitch, { 7.0f }),
                                        deviceOf (MidiFxKind::pitch, { 12.0f }) };
    std::swap (devices[0], devices[1]);

    const auto decoded = decodeMidiFx (encodeMidiFx (devices, -1));
    REQUIRE_EQ ((int) decoded.size(), 2);
    REQUIRE_EQ (decoded[0].values[0], 12.0f);
    REQUIRE_EQ (decoded[1].values[0], 7.0f);

    std::vector<std::unique_ptr<MidiFxControls>> blocks;

    for (const auto& device : decoded)
    {
        blocks.push_back (std::make_unique<MidiFxControls>());
        blocks.back()->store (device);
    }

    std::vector<Call> calls;
    std::unique_ptr<NoteInstrument> node = std::make_unique<Recorder> (calls);

    for (int slot = (int) decoded.size() - 1; slot >= 0; --slot)
        node = makeMidiFx (decoded[(std::size_t) slot].kind, std::move (node),
                           *blocks[(std::size_t) slot], 120.0);

    node->prepare (48000.0, 512);
    node->setPosition (0);
    node->noteOn (0, 60, 1.0f);
    run (*node, 512);

    // Slot 0 (+12) wraps slot 1 (+7): 60 -> 72 -> 79. A slot driven by the
    // wrong block would land on a different pitch.
    REQUIRE_EQ ((int) onsOf (calls).size(), 1);
    REQUIRE_EQ (onsOf (calls)[0], 79);
}

PHREE_TEST (midi_fx_reorder_is_one_undo_step_and_restores_the_order)
{
    phree::model::Project project;
    phree::model::UndoStack undo;
    phree::model::Track track;
    track.id = 1;
    track.name = "chain";
    undo.execute (std::make_unique<phree::model::AddTrack> (std::move (track)), project);

    std::vector<MidiFxDevice> devices { defaultMidiFxDevice (MidiFxKind::chord),
                                        defaultMidiFxDevice (MidiFxKind::echo) };

    const auto before = encodeMidiFx (devices, 1);   // the arp between the two
    undo.execute (std::make_unique<phree::model::SetTrackMidiFx> (1, before), project);
    REQUIRE_EQ (project.findTrack (1)->midiFx, before);

    const auto depth = undo.depth();
    std::swap (devices[0], devices[1]);
    const auto after = encodeMidiFx (devices, 1);
    undo.execute (std::make_unique<phree::model::SetTrackMidiFx> (1, after), project);

    REQUIRE_EQ (undo.depth(), depth + 1);
    REQUIRE_EQ (project.findTrack (1)->midiFx, after);
    REQUIRE_EQ (midiFxArpSlot (project.findTrack (1)->midiFx), 1);

    REQUIRE (undo.undo (project));
    REQUIRE_EQ (project.findTrack (1)->midiFx, before);
    REQUIRE_EQ ((int) decodeMidiFx (project.findTrack (1)->midiFx).size(), 2);
    REQUIRE_EQ (midiFxArpSlot (project.findTrack (1)->midiFx), 1);

    REQUIRE (undo.redo (project));
    REQUIRE_EQ (project.findTrack (1)->midiFx, after);
}

// Factory presets (MidiFx.h): names unique per kind, every value a knob can
// hold, and a preset is a legal device — it survives the chain text unchanged.
PHREE_TEST (midi_fx_presets_stay_inside_their_knobs)
{
    for (const auto kind : { MidiFxKind::chord, MidiFxKind::pitch, MidiFxKind::scale,
                             MidiFxKind::velocity, MidiFxKind::length, MidiFxKind::random,
                             MidiFxKind::echo, MidiFxKind::sequencer })
    {
        const auto& bank = midiFxPresets (kind);
        REQUIRE (! bank.empty());

        std::vector<std::string> names;

        for (const auto& preset : bank)
        {
            REQUIRE (! preset.name.empty());
            REQUIRE (std::find (names.begin(), names.end(), preset.name) == names.end());
            names.push_back (preset.name);

            for (int param = 0; param < midiFxParamCount; ++param)
            {
                const float value = preset.values[(std::size_t) param];

                REQUIRE (value >= midiFxParamMin (kind, param));
                REQUIRE (value <= midiFxParamMax (kind, param));

                // A knob the kind does not use keeps its default.
                if (param >= midiFxParamsFor (kind))
                    REQUIRE_EQ (value, midiFxParamDefault (kind, param));
            }

            const std::vector<MidiFxDevice> one { MidiFxDevice { kind, true, preset.values } };
            REQUIRE (decodeMidiFx (encodeMidiFx (one)) == one);
        }
    }
}

// The Chord device's Major preset is the root, the third and the fifth.
PHREE_TEST (midi_fx_presets_play_a_major_triad)
{
    const auto& bank = midiFxPresets (MidiFxKind::chord);
    const auto major = std::find_if (bank.begin(), bank.end(),
                                     [] (const MidiFxPreset& preset)
                                     { return preset.name == "Major"; });
    REQUIRE (major != bank.end());

    std::vector<Call> calls;
    auto chord = makeFx (MidiFxKind::chord, calls,
                         MidiFxDevice { MidiFxKind::chord, true, major->values });

    chord->noteOn (0, 60, 1.0f);
    run (*chord, 512);

    REQUIRE (onsOf (calls) == (std::vector<int> { 60, 64, 67 }));
}

// --- Step sequencer (ADR 0122) ---------------------------------------------
// 120 BPM at 48 kHz: 1/16 is 6000 samples. Steps sit on the song grid from the
// timeline's zero, so these samples are exact.

PHREE_TEST (midi_fx_sequencer_plays_its_steps_on_the_song_grid)
{
    std::vector<Call> calls;
    auto seq = makeFx (MidiFxKind::sequencer, calls,
                       seqDevice (0.0f, 2.0f, 4, 50.0f, { 0, 4, 7, 12 }));

    seq->noteOn (0, 60, 1.0f);
    run (*seq, 19200);   // four steps, stopping before the next one at 24000

    REQUIRE (onsOf (calls) == (std::vector<int> { 60, 64, 67, 72 }));
    REQUIRE (onSamplesOf (calls) == (std::vector<std::int64_t> { 0, 6000, 12000, 18000 }));
    REQUIRE_EQ (countOffs (calls, 60), 1);
    REQUIRE (offSamplesOf (calls, 60) == (std::vector<std::int64_t> { 3000 }));

    // Releasing the key stops the pattern; the sounding step still gets its off.
    seq->noteOff (19456, 60);
    run (*seq, 6000);

    REQUIRE_EQ (countOns (calls, 60), 1);   // no fifth step at 24000
    REQUIRE (offSamplesOf (calls, 72) == (std::vector<std::int64_t> { 21000 }));
}

PHREE_TEST (midi_fx_sequencer_starts_after_the_first_key_and_follows_the_lowest_held_note)
{
    std::vector<Call> calls;
    auto seq = makeFx (MidiFxKind::sequencer, calls,
                       seqDevice (0.0f, 2.0f, 4, 50.0f, { 0, 4, 7, 12 }));

    // Off the grid: the first step is the next grid sample, and it uses the
    // velocity of the note that started the pattern.
    seq->noteOn (2500, 67, 0.5f);
    run (*seq, 6000);

    REQUIRE (onSamplesOf (calls) == (std::vector<std::int64_t> { 6000 }));
    REQUIRE_EQ (calls.back().pitch, 67);
    REQUIRE_EQ (calls.back().velocity, 0.5f);

    // A lower key takes over while both are held.
    seq->noteOn (7000, 60, 1.0f);
    run (*seq, 6000);
    REQUIRE_EQ (calls.back().on, true);
    REQUIRE_EQ (calls.back().pitch, 64);   // base 60 + the step's +4

    // Releasing the low key hands the pattern back to the one still held.
    seq->noteOff (13000, 60);
    run (*seq, 6000);

    REQUIRE_EQ (calls.back().on, true);
    REQUIRE_EQ (calls.back().pitch, 74);   // base 67 + the step's +7
    REQUIRE_EQ (countOns (calls, 67), 1);  // the first note is not retriggered

    // Nothing left held: the pattern stops.
    seq->noteOff (18432, 67);
    run (*seq, 24000);
    REQUIRE_EQ ((int) onSamplesOf (calls).size(), 3);
}

PHREE_TEST (midi_fx_sequencer_off_steps_and_gate_leave_exact_gaps)
{
    std::vector<Call> calls;
    auto seq = makeFx (MidiFxKind::sequencer, calls,
                       seqDevice (0.0f, 2.0f, 4, 25.0f, { 0, 4, 7, 12 }, { 1, 0, 1, 0 }));

    seq->noteOn (0, 60, 1.0f);
    run (*seq, 19200);

    REQUIRE (onsOf (calls) == (std::vector<int> { 60, 67 }));
    REQUIRE (onSamplesOf (calls) == (std::vector<std::int64_t> { 0, 12000 }));
    REQUIRE_EQ (countOns (calls, 64), 0);
    REQUIRE_EQ (countOns (calls, 72), 0);

    // 25 % of a 6000-sample step is 1500 samples.
    REQUIRE (offSamplesOf (calls, 60) == (std::vector<std::int64_t> { 1500 }));
    REQUIRE (offSamplesOf (calls, 67) == (std::vector<std::int64_t> { 13500 }));
}

PHREE_TEST (midi_fx_sequencer_free_mode_follows_the_transport_and_passes_notes)
{
    std::vector<Call> calls;
    auto seq = makeFx (MidiFxKind::sequencer, calls,
                       seqDevice (1.0f, 2.0f, 4, 50.0f, { 0, 4, 7, 12 }));

    seq->setTransport (24000.0, false);

    // Stopped: the incoming note still passes through, the pattern is silent.
    seq->noteOn (1000, 48, 0.5f);
    seq->noteOff (2000, 48);
    run (*seq, 3000);

    REQUIRE (onsOf (calls) == (std::vector<int> { 48 }));
    REQUIRE (offSamplesOf (calls, 48) == (std::vector<std::int64_t> { 2000 }));

    // Playing: the next grid step is absolute step 1, so the pattern enters at
    // slot 1 (+4) rather than restarting from its first step.
    seq->setTransport (24000.0, true);
    run (*seq, 4000);

    REQUIRE (onSamplesOf (calls) == (std::vector<std::int64_t> { 1000, 6000 }));
    REQUIRE_EQ (calls.back().pitch, 64);

    // Stopped again: the pattern stops, its last note still releases.
    seq->setTransport (24000.0, false);
    run (*seq, 12000);

    REQUIRE_EQ (countOns (calls, 64), 1);
    REQUIRE_EQ ((int) onSamplesOf (calls).size(), 2);
    REQUIRE (offSamplesOf (calls, 64) == (std::vector<std::int64_t> { 9000 }));
}

PHREE_TEST (midi_fx_sequencer_seek_starts_on_the_next_grid_step)
{
    // Free mode keeps the pattern aligned to the timeline's zero after a seek.
    std::vector<Call> freeCalls;
    auto free = makeFx (MidiFxKind::sequencer, freeCalls,
                        seqDevice (1.0f, 2.0f, 4, 50.0f, { 0, 4, 7, 12 }));
    free->setTransport (24000.0, true);
    free->setPosition (9000);
    run (*free, 4000);   // 9000 -> 13096, the next grid step is 12000

    REQUIRE (onSamplesOf (freeCalls) == (std::vector<std::int64_t> { 12000 }));
    REQUIRE_EQ (freeCalls.back().pitch, 67);   // step 2 of the pattern

    // Key mode restarts at the next grid step too, and a seek drops the events
    // queued before it (the key pressed at 0 never starts the pattern).
    std::vector<Call> keyCalls;
    auto key = makeFx (MidiFxKind::sequencer, keyCalls,
                       seqDevice (0.0f, 2.0f, 4, 50.0f, { 0, 4, 7, 12 }));
    key->noteOn (0, 60, 1.0f);
    key->setPosition (9000);
    key->noteOn (9000, 60, 1.0f);
    run (*key, 4000);

    REQUIRE (onSamplesOf (keyCalls) == (std::vector<std::int64_t> { 12000 }));
    REQUIRE_EQ (keyCalls.back().pitch, 60);   // pattern step 0
}

PHREE_TEST (midi_fx_sequencer_all_notes_off_clears_held_and_queued_notes)
{
    std::vector<Call> calls;
    auto seq = makeFx (MidiFxKind::sequencer, calls,
                       seqDevice (0.0f, 2.0f, 4, 50.0f, { 0, 4, 7, 12 }));

    seq->noteOn (0, 60, 1.0f);
    run (*seq, 512);
    REQUIRE_EQ (countOns (calls, 60), 1);

    // A key queued for later is dropped by allNotesOff, and the released key
    // stops the pattern from playing any further steps.
    seq->noteOn (5000, 64, 1.0f);
    seq->allNotesOff();
    run (*seq, 24000);

    REQUIRE_EQ (countOns (calls, 60), 1);
    REQUIRE_EQ (countOns (calls, 64), 0);
}

PHREE_TEST (midi_fx_sequencer_mode_switch_releases_everything)
{
    std::vector<Call> calls;
    auto device = seqDevice (1.0f, 2.0f, 4, 50.0f, { 0 });   // Free
    auto inner = std::make_unique<Recorder> (calls);
    auto* recorder = inner.get();
    auto& controls = controlsFor (device);
    auto seq = makeMidiFx (MidiFxKind::sequencer, std::move (inner), controls, 120.0);
    seq->prepare (48000.0, 512);
    seq->setPosition (0);
    seq->setTransport (24000.0, true);

    // Free mode passes a key through. Switching to Key releases it and forgets
    // it, so its later note-off (the key is still held) is dropped instead of
    // leaving a note behind.
    seq->noteOn (0, 48, 1.0f);
    run (*seq, 512);
    REQUIRE_EQ (countOns (calls, 48), 1);

    device.values[(std::size_t) SeqParam::mode] = 0.0f;
    controls.store (device);
    seq->noteOff (512, 48);
    run (*seq, 512);

    REQUIRE_EQ (recorder->allOffs, 1);
    REQUIRE_EQ (countOffs (calls, 48), 0);

    // Key mode plays the held key; switching to Free releases the pattern note
    // and clears the key, and switching back does not restart a stale pattern.
    seq->noteOn (1024, 60, 1.0f);
    run (*seq, 6000);   // the first grid step after the key is 6000
    REQUIRE (countOns (calls, 60) > 0);
    const int played = countOns (calls, 60);

    device.values[(std::size_t) SeqParam::mode] = 1.0f;
    controls.store (device);
    run (*seq, 512);
    REQUIRE_EQ (recorder->allOffs, 2);

    device.values[(std::size_t) SeqParam::mode] = 0.0f;
    controls.store (device);
    run (*seq, 12000);
    REQUIRE_EQ (countOns (calls, 60), played);
}

PHREE_TEST (midi_fx_sequencer_longer_rate_and_shorter_length_wrap)
{
    std::vector<Call> calls;
    auto seq = makeFx (MidiFxKind::sequencer, calls,
                       seqDevice (0.0f, 1.0f, 2, 50.0f, { 0, 7, 5, 3 }));

    seq->noteOn (0, 60, 1.0f);
    run (*seq, 5000);    // step at 0
    run (*seq, 8000);    // 1/8 at 120 BPM is 12000 samples
    run (*seq, 12000);   // the length 2 pattern wraps at 24000

    REQUIRE (onSamplesOf (calls) == (std::vector<std::int64_t> { 0, 12000, 24000 }));
    REQUIRE (onsOf (calls) == (std::vector<int> { 60, 67, 60 }));
}

PHREE_TEST (midi_fx_sequencer_repress_starts_the_pattern_again)
{
    std::vector<Call> calls;
    auto seq = makeFx (MidiFxKind::sequencer, calls,
                       seqDevice (0.0f, 2.0f, 4, 50.0f, { 0, 4, 7, 12 }));

    seq->noteOn (0, 60, 1.0f);
    run (*seq, 4000);   // one step at 0, stopping before the next at 6000
    seq->noteOff (5000, 60);
    run (*seq, 3000);   // the 6000 step finds no key held

    // Pressed again after the 12000 step: its own first step is 18000.
    seq->noteOn (13000, 60, 1.0f);
    run (*seq, 12000);

    REQUIRE (onSamplesOf (calls) == (std::vector<std::int64_t> { 0, 18000 }));
    REQUIRE (onsOf (calls) == (std::vector<int> { 60, 60 }));
}

PHREE_TEST (midi_fx_sequencer_stores_all_thirty_seven_values)
{
    REQUIRE_EQ (midiFxParamsFor (MidiFxKind::sequencer), midiFxParamCount);
    REQUIRE_EQ (midiFxParamCount, 5 + 2 * midiFxSeqSteps);
    REQUIRE_EQ (seqNoteParam (0), 5);
    REQUIRE_EQ (seqOnParam (0), 6);
    REQUIRE_EQ (seqNoteParam (15), 35);
    REQUIRE_EQ (seqOnParam (15), 36);

    auto device = seqDevice (1.0f, 3.0f, 8, 75.0f, { 0, -12, 7 }, { 1, 0, 1 });
    device.values[(std::size_t) seqNoteParam (15)] = 24.0f;

    const std::vector<MidiFxDevice> one { device };
    const auto text = encodeMidiFx (one);

    REQUIRE_EQ ((int) std::count (text.begin(), text.end(), ','), midiFxParamCount - 1);
    REQUIRE (decodeMidiFx (text) == one);

    // A knob device still writes the five values it always did.
    const auto chordText = encodeMidiFx ({ defaultMidiFxDevice (MidiFxKind::chord) });
    REQUIRE_EQ ((int) std::count (chordText.begin(), chordText.end(), ','), midiFxKnobCount - 1);

    // A short line keeps the defaults for the values it does not carry, and
    // out-of-range ones are clamped to the knob.
    const auto shortLine = decodeMidiFx ("seq|0|7,9,99,2");
    REQUIRE_EQ ((int) shortLine.size(), 1);
    REQUIRE_EQ (shortLine[0].values[0], 1.0f);
    REQUIRE_EQ (shortLine[0].values[1], 3.0f);
    REQUIRE_EQ (shortLine[0].values[2], 16.0f);
    REQUIRE_EQ (shortLine[0].values[3], 5.0f);
    REQUIRE_EQ (shortLine[0].values[4], midiFxParamDefault (MidiFxKind::sequencer, 4));
    REQUIRE_EQ (shortLine[0].values[(std::size_t) seqNoteParam (0)], 0.0f);
    REQUIRE_EQ (shortLine[0].values[(std::size_t) seqOnParam (15)], 1.0f);
}

PHREE_TEST (midi_fx_sequencer_random_pattern_is_seeded_and_stays_inside_the_knobs)
{
    const auto base = seqDevice (1.0f, 2.0f, 16, 50.0f);   // Free mode, root 60
    const auto first = randomSequencerPattern (base, 12345u);
    const auto sameSeed = randomSequencerPattern (base, 12345u);
    const auto otherSeed = randomSequencerPattern (base, 999u);

    REQUIRE (first == sameSeed);      // the seed decides, never the clock
    REQUIRE (first != otherSeed);
    REQUIRE (first.kind == MidiFxKind::sequencer);

    // The user's mode and root survive; the pattern and its timing are drawn.
    REQUIRE_EQ (first.values[(std::size_t) SeqParam::mode], 1.0f);
    REQUIRE_EQ (first.values[(std::size_t) SeqParam::root], 60.0f);

    const int rate = (int) first.values[(std::size_t) SeqParam::rate];
    const float length = first.values[(std::size_t) SeqParam::length];
    const float gate = first.values[(std::size_t) SeqParam::gate];

    REQUIRE (rate >= 0 && rate <= 3);
    REQUIRE (length == 8.0f || length == 16.0f);
    REQUIRE (gate >= 5.0f && gate <= 100.0f);
    REQUIRE_EQ (first.values[(std::size_t) seqOnParam (0)], 1.0f);   // step 1 always plays

    int ons = 0;

    for (int step = 0; step < midiFxSeqSteps; ++step)
    {
        const float note = first.values[(std::size_t) seqNoteParam (step)];
        const float on = first.values[(std::size_t) seqOnParam (step)];

        REQUIRE (note >= -24.0f && note <= 24.0f);
        REQUIRE (on == 0.0f || on == 1.0f);
        ons += on >= 0.5f ? 1 : 0;
    }

    REQUIRE (ons > 1);

    // A knob device is not a sequencer: it comes back untouched.
    const auto chord = defaultMidiFxDevice (MidiFxKind::chord);
    REQUIRE (randomSequencerPattern (chord, 7u) == chord);
}

PHREE_TEST (midi_fx_sequencer_random_pattern_plays_its_on_steps_on_the_grid)
{
    // 120 BPM at 48 kHz: 1/16 is 6000 samples.
    const auto device = randomSequencerPattern (seqDevice (0.0f, 2.0f, 16, 50.0f), 4242u);
    const int length = (int) device.values[(std::size_t) SeqParam::length];

    std::vector<Call> calls;
    auto seq = makeFx (MidiFxKind::sequencer, calls, device);
    seq->noteOn (0, 60, 1.0f);
    run (*seq, 6000 * length);

    const auto ons = onSamplesOf (calls);
    const auto pitches = onsOf (calls);
    REQUIRE (! ons.empty());

    int played = 0;

    for (int step = 0; step < length; ++step)
    {
        if (device.values[(std::size_t) seqOnParam (step)] < 0.5f)
            continue;

        REQUIRE (played < (int) ons.size());
        REQUIRE_EQ (ons[(std::size_t) played], (std::int64_t) step * 6000);
        REQUIRE_EQ (pitches[(std::size_t) played],
                    60 + (int) device.values[(std::size_t) seqNoteParam (step)]);
        ++played;
    }

    REQUIRE (played > 0);
}
