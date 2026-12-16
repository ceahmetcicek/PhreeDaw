// Multisampling (ADR 0107): a note plays the nearest recorded root at the right
// speed, note-off fades it, and zones survive the project text.

#include "MultiSample.h"

#include "Test.h"

#include <cmath>
#include <memory>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    [[nodiscard]] std::shared_ptr<dsp::SampleBuffer> makeDc (int length, float value)
    {
        auto buffer = std::make_shared<dsp::SampleBuffer>();
        buffer->left.assign ((std::size_t) length, value);
        buffer->right.assign ((std::size_t) length, value);
        return buffer;
    }

    [[nodiscard]] std::vector<float> render (MultiSampleNode& node, int length)
    {
        std::vector<float> left ((std::size_t) length), right ((std::size_t) length);
        float* channels[] { left.data(), right.data() };
        node.process (channels, 2, length);
        return left;
    }
}

PHREE_TEST (multisample_reads_the_root_from_file_names)
{
    REQUIRE_EQ (rootFromFileName ("Piano_C3"), 60);
    REQUIRE_EQ (rootFromFileName ("Piano C#3"), 61);
    REQUIRE_EQ (rootFromFileName ("Bass-Eb1"), 39);
    REQUIRE_EQ (rootFromFileName ("Trap_808_C1"), 36);
    REQUIRE_EQ (rootFromFileName ("Sub_C-1"), 12);
    REQUIRE_EQ (rootFromFileName ("Choir"), -1);
    REQUIRE_EQ (rootFromFileName ("Take3"), -1);
    REQUIRE_EQ (rootFromFileName ("A_take"), -1);
}

PHREE_TEST (multisample_picks_the_nearest_zone)
{
    ZoneMap zones;
    REQUIRE_EQ (nearestZone (zones, 60), -1);

    zones[3].path = "low.wav";
    zones[3].root = 48.0f;
    zones[7].path = "high.wav";
    zones[7].root = 72.0f;

    REQUIRE_EQ (nearestZone (zones, 50), 3);
    REQUIRE_EQ (nearestZone (zones, 70), 7);
    REQUIRE_EQ (nearestZone (zones, 60), 3);   // a tie goes to the lower root
}

PHREE_TEST (multisample_plays_the_zone_at_pitch_and_on_its_sample)
{
    ZoneMap zones;
    zones[0].path = "low.wav";
    zones[0].root = 48.0f;
    zones[1].path = "high.wav";
    zones[1].root = 72.0f;

    MultiSampleControls controls;
    controls.store (zones);

    MultiSampleNode::Samples samples;
    samples[0] = makeDc (100, 0.25f);
    samples[1] = makeDc (100, 0.75f);

    MultiSampleNode node (samples, controls);
    node.prepare (48000.0, 512);
    node.setPosition (0);

    node.noteOn (10, 84, 1.0f);   // an octave over the high zone: half the length
    const auto out = render (node, 200);

    REQUIRE_EQ (out[9], 0.0f);
    REQUIRE (std::abs (out[10] - 0.75f) < 1.0e-5f);
    REQUIRE (std::abs (out[59] - 0.75f) < 1.0e-5f);
    REQUIRE_EQ (out[61], 0.0f);
}

PHREE_TEST (multisample_note_off_fades_with_the_release)
{
    ZoneMap zones;
    zones[0].path = "a.wav";
    zones[0].releaseMs = 5.0f;

    MultiSampleControls controls;
    controls.store (zones);

    MultiSampleNode::Samples samples;
    samples[0] = makeDc (48000, 1.0f);

    MultiSampleNode node (samples, controls);
    node.prepare (48000.0, 4096);
    node.setPosition (0);

    node.noteOn (0, 60, 1.0f);
    node.noteOff (100, 60);
    const auto out = render (node, 4096);

    REQUIRE (std::abs (out[99] - 1.0f) < 1.0e-5f);
    REQUIRE (out[300] < 1.0f && out[300] > 0.0f);
    REQUIRE_EQ (out[4000], 0.0f);
}

PHREE_TEST (multisample_without_zones_is_silent_and_round_trips)
{
    MultiSampleControls controls;
    MultiSampleNode node ({}, controls);
    node.prepare (48000.0, 64);
    node.setPosition (0);
    node.noteOn (0, 60, 1.0f);

    for (const auto value : render (node, 64))
        REQUIRE_EQ (value, 0.0f);

    ZoneMap zones;
    zones[2].path = "Song Media/Audio/p=1.wav";
    zones[2].root = 41.0f;
    zones[2].levelDb = -2.5f;
    zones[2].releaseMs = 400.0f;
    REQUIRE (decodeZones (encodeZones (zones)) == zones);
}
