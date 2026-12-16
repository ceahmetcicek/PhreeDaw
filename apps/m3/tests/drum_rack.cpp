// Drum rack (ADR 0105): notes map to pads, a hit lands on its exact sample and
// plays the whole file, and the kit survives the project text.

#include "DrumRack.h"

#include "ProjectMedia.h"
#include "SessionContent.h"
#include "StepGrid.h"
#include "Test.h"

#include <phree/model/Commands.h>
#include <phree/model/UndoStack.h>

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

    struct Rendered
    {
        std::vector<float> left, right;
    };

    [[nodiscard]] Rendered render (DrumRackNode& node, int length)
    {
        Rendered out { std::vector<float> ((std::size_t) length, 9.0f),
                       std::vector<float> ((std::size_t) length, 9.0f) };
        float* channels[] { out.left.data(), out.right.data() };
        node.process (channels, 2, length);
        return out;
    }
}

PHREE_TEST (drum_rack_maps_notes_to_sixteen_pads)
{
    REQUIRE_EQ (drumPadForNote (35), -1);
    REQUIRE_EQ (drumPadForNote (36), 0);
    REQUIRE_EQ (drumPadForNote (51), 15);
    REQUIRE_EQ (drumPadForNote (52), -1);
}

PHREE_TEST (drum_rack_hit_is_sample_accurate_and_one_shot)
{
    DrumRackControls controls;
    DrumRackNode::Samples samples;
    samples[2] = makeDc (100, 0.5f);

    DrumRackNode node (samples, controls);
    node.prepare (48000.0, 512);
    node.setPosition (1000);

    node.noteOn (1037, drumFirstNote + 2, 1.0f);
    node.noteOff (1040, drumFirstNote + 2);   // ignored: the file plays out
    const auto out = render (node, 512);

    REQUIRE_EQ (out.left[36], 0.0f);
    REQUIRE (std::abs (out.left[37] - 0.5f) < 1.0e-5f);
    REQUIRE (std::abs (out.right[136] - 0.5f) < 1.0e-5f);
    REQUIRE_EQ (out.left[137], 0.0f);
}

PHREE_TEST (drum_rack_empty_pad_and_foreign_note_are_silent)
{
    DrumRackControls controls;
    DrumRackNode::Samples samples;
    samples[0] = makeDc (64, 1.0f);

    DrumRackNode node (samples, controls);
    node.prepare (48000.0, 128);
    node.setPosition (0);
    node.noteOn (0, drumFirstNote + 5, 1.0f);   // no sample
    node.noteOn (0, 20, 1.0f);                  // no pad
    const auto out = render (node, 128);

    for (const auto value : out.left)
        REQUIRE_EQ (value, 0.0f);
}

PHREE_TEST (drum_rack_pad_settings_shape_the_hit)
{
    DrumKit kit;
    kit[0].levelDb = -6.0f;
    kit[1].pan = 1.0f;
    kit[2].tune = 12.0f;

    DrumRackControls controls;
    controls.store (kit);

    DrumRackNode::Samples samples;
    samples[0] = makeDc (40, 1.0f);
    samples[1] = makeDc (40, 1.0f);
    samples[2] = makeDc (40, 1.0f);

    DrumRackNode node (samples, controls);
    node.prepare (48000.0, 256);
    node.setPosition (0);

    node.noteOn (0, drumFirstNote, 1.0f);
    node.noteOn (100, drumFirstNote + 1, 1.0f);
    node.noteOn (200, drumFirstNote + 2, 1.0f);
    const auto out = render (node, 256);

    REQUIRE (std::abs (out.left[0] - 0.5012f) < 1.0e-3f);    // -6 dB
    REQUIRE (std::abs (out.left[100]) < 1.0e-5f);            // hard right
    REQUIRE (std::abs (out.right[100] - 1.4142f) < 1.0e-3f);
    REQUIRE (std::abs (out.left[219] - 1.0f) < 1.0e-5f);     // an octave up: half as long
    REQUIRE_EQ (out.left[221], 0.0f);
}

PHREE_TEST (drum_rack_kit_round_trips_as_text)
{
    DrumKit kit;
    kit[0].path = "Song Media/Audio/kick=hard.wav";
    kit[0].levelDb = -3.5f;
    kit[15].path = "C:/Samples/hat.wav";
    kit[15].pan = -0.25f;
    kit[7].tune = 7.0f;

    REQUIRE (decodeDrumKit (encodeDrumKit (kit)) == kit);
    REQUIRE (encodeDrumKit (DrumKit {}).empty());
    REQUIRE (decodeDrumKit ("pad99.path=x\nnonsense\npad1.level=999\n")[1].levelDb == 12.0f);
}

PHREE_TEST (drum_rack_template_gets_absolute_pad_paths)
{
    auto session = makeEmptyProject (48000.0);
    auto& project = session.project;
    REQUIRE (! project.tracks().empty());

    DrumKit kit;
    kit[3].path = "Song Media/Audio/snare.wav";
    kit[4].path = "C:/Samples/hat.wav";

    model::UndoStack undo;
    const auto id = project.tracks().front().id;
    undo.execute (std::make_unique<model::SetTrackInstrument> (id, drumRackInstrumentKey), project);
    undo.execute (std::make_unique<model::SetTrackPluginState> (id, encodeDrumKit (kit)), project);

    const juce::File projectFile ("C:/Music/Song.phd");
    const auto decoded = decodeDrumKit (
        projectWithAbsoluteMedia (project, projectFile).tracks().front().pluginState);

    REQUIRE_EQ (juce::String (decoded[3].path),
                projectFile.getParentDirectory().getChildFile ("Song Media/Audio/snare.wav").getFullPathName());
    REQUIRE_EQ (juce::File (decoded[4].path).getFullPathName(),
                juce::File ("C:/Samples/hat.wav").getFullPathName());
}

PHREE_TEST (drum_steps_write_pad_notes)
{
    model::Pattern pattern;
    pattern.lengthBeats = 4.0;

    const auto edited = toggleStep (pattern, 0, 0, 4, 4.0, stepGridDrumPitches);
    REQUIRE_EQ ((int) edited.notes.size(), 1);
    REQUIRE_EQ (edited.notes[0].pitch, drumFirstNote);
    REQUIRE (drumPadForNote (edited.notes[0].pitch) == 0);
    REQUIRE (stepIsOn (edited, 0, 0, 4, 4.0, stepGridDrumPitches));
    REQUIRE (! stepIsOn (edited, 0, 0, 4, 4.0));   // the plain rows do not see it

    for (const int pitch : stepGridDrumPitches)
        REQUIRE (drumPadForNote (pitch) >= 0);
}
