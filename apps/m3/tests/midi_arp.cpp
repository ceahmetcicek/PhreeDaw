// Live arpeggiator (ADR 0106): steps land on the song grid, held notes cycle in
// the chosen order, gates end on time and latency stays the instrument's own.

#include "MidiArp.h"

#include "Test.h"

#include <cstdint>
#include <memory>
#include <vector>

using namespace phree::m3;

namespace
{
    struct Call
    {
        bool on;
        std::int64_t sample;
        int pitch;
    };

    class Recorder final : public NoteInstrument
    {
    public:
        explicit Recorder (std::vector<Call>& calls) : calls_ (calls) {}

        void noteOn (std::int64_t s, int p, float) noexcept override { calls_.push_back ({ true, s, p }); }
        void noteOff (std::int64_t s, int p) noexcept override { calls_.push_back ({ false, s, p }); }
        void allNotesOff() noexcept override {}
        void setPosition (std::int64_t) noexcept override {}
        void prepare (double, int) override {}
        void reset() noexcept override {}
        void process (float* const*, int, int) noexcept override {}
        int latencySamples() const noexcept override { return 77; }

    private:
        std::vector<Call>& calls_;
    };

    // 120 BPM at 48 kHz with rate 0.25: a step is exactly 6000 samples.
    [[nodiscard]] std::unique_ptr<ArpInstrument> makeArp (std::vector<Call>& calls, ArpSettings settings)
    {
        settings.enabled = true;

        // Outlives the node, like the app's per-track controls do.
        static std::vector<std::unique_ptr<ArpControls>> controlsPool;
        controlsPool.push_back (std::make_unique<ArpControls>());
        controlsPool.back()->store (settings);

        auto arp = std::make_unique<ArpInstrument> (std::make_unique<Recorder> (calls), *controlsPool.back(), 120.0);
        arp->prepare (48000.0, 512);
        arp->setPosition (0);
        return arp;
    }

    void run (ArpInstrument& arp, int samples)
    {
        float left[512] {}, right[512] {};
        float* channels[] { left, right };

        for (int done = 0; done < samples; done += 512)
            arp.process (channels, 2, 512);
    }

    [[nodiscard]] std::vector<int> pitchesOf (const std::vector<Call>& calls)
    {
        std::vector<int> pitches;

        for (const auto& call : calls)
            if (call.on)
                pitches.push_back (call.pitch);

        return pitches;
    }
}

PHREE_TEST (arp_steps_land_on_the_grid_with_their_gate)
{
    std::vector<Call> calls;
    auto arp = makeArp (calls, {});

    arp->noteOn (0, 60, 1.0f);
    run (*arp, 13000);

    REQUIRE_EQ ((int) calls.size(), 5);
    REQUIRE (calls[0].on && calls[0].sample == 0 && calls[0].pitch == 60);
    REQUIRE (! calls[1].on && calls[1].sample == 3000);
    REQUIRE (calls[2].on && calls[2].sample == 6000);
    REQUIRE (! calls[3].on && calls[3].sample == 9000);
    REQUIRE (calls[4].on && calls[4].sample == 12000);
}

PHREE_TEST (arp_off_grid_note_waits_for_the_next_step)
{
    std::vector<Call> calls;
    auto arp = makeArp (calls, {});

    arp->noteOn (100, 60, 1.0f);
    run (*arp, 7000);

    REQUIRE (! calls.empty());
    REQUIRE_EQ (calls[0].sample, (std::int64_t) 6000);
}

PHREE_TEST (arp_modes_order_the_held_notes)
{
    const auto play = [] (ArpMode mode, int octaves)
    {
        std::vector<Call> calls;
        ArpSettings settings;
        settings.mode = mode;
        settings.octaves = octaves;
        auto arp = makeArp (calls, settings);
        arp->noteOn (0, 64, 1.0f);
        arp->noteOn (0, 60, 1.0f);
        arp->noteOn (0, 67, 1.0f);
        run (*arp, 6000 * 6 + 1);
        return pitchesOf (calls);
    };

    REQUIRE (play (ArpMode::up, 1) == (std::vector<int> { 60, 64, 67, 60, 64, 67, 60 }));
    REQUIRE (play (ArpMode::down, 1) == (std::vector<int> { 67, 64, 60, 67, 64, 60, 67 }));
    REQUIRE (play (ArpMode::upDown, 1) == (std::vector<int> { 60, 64, 67, 64, 60, 64, 67 }));
    REQUIRE (play (ArpMode::up, 2) == (std::vector<int> { 60, 64, 67, 72, 76, 79, 60 }));
    REQUIRE (play (ArpMode::random, 1) == play (ArpMode::random, 1));   // repeatable render
}

PHREE_TEST (arp_stops_when_the_notes_are_released)
{
    std::vector<Call> calls;
    auto arp = makeArp (calls, {});

    arp->noteOn (0, 60, 1.0f);
    arp->noteOff (1000, 60);
    run (*arp, 20000);

    REQUIRE_EQ ((int) calls.size(), 2);
    REQUIRE (! calls[1].on && calls[1].sample == 3000);   // the step finishes its gate
}

PHREE_TEST (arp_knob_changes_the_running_node)
{
    std::vector<Call> calls;
    ArpControls controls;
    ArpSettings settings;
    settings.enabled = true;
    controls.store (settings);

    ArpInstrument arp (std::make_unique<Recorder> (calls), controls, 120.0);
    arp.prepare (48000.0, 512);
    arp.setPosition (0);
    arp.noteOn (0, 60, 1.0f);
    run (arp, 12000);

    settings.rateBeats = 0.125;   // 1/32: 3000 samples a step
    controls.store (settings);
    calls.clear();
    run (arp, 12288);

    int ons = 0;

    for (const auto& call : calls)
        if (call.on)
            ++ons;

    REQUIRE (ons >= 4);
}

PHREE_TEST (arp_card_values_map_both_ways)
{
    ArpSettings settings;

    for (int param = 0; param < 4; ++param)
    {
        const float value = param == 3 ? 75.0f : param == 2 ? 3.0f : 1.0f;
        setArpCardValue (settings, param, value);
        REQUIRE_EQ (arpCardValue (settings, param), value);
    }

    REQUIRE (settings.mode == ArpMode::down);
    REQUIRE_EQ (settings.rateBeats, 0.5);
    REQUIRE_EQ (settings.octaves, 3);
    REQUIRE_EQ (settings.gate, 0.75);
}

PHREE_TEST (arp_keeps_the_instrument_latency)
{
    std::vector<Call> calls;
    REQUIRE_EQ (makeArp (calls, {})->latencySamples(), 77);
}

PHREE_TEST (arp_settings_round_trip_and_off_is_empty)
{
    REQUIRE (! decodeArp ("").enabled);

    // A device that is switched off keeps its settings.
    ArpSettings off;
    off.mode = ArpMode::down;
    REQUIRE (! encodeArp (off).empty());
    REQUIRE (! decodeArp (encodeArp (off)).enabled);
    REQUIRE (decodeArp (encodeArp (off)).mode == ArpMode::down);

    ArpSettings settings;
    settings.enabled = true;
    settings.mode = ArpMode::upDown;
    settings.rateBeats = 0.5;
    settings.octaves = 3;
    settings.gate = 0.75;
    REQUIRE (decodeArp (encodeArp (settings)) == settings);
    REQUIRE_EQ (decodeArp ("octaves=99\n").octaves, 4);
}
