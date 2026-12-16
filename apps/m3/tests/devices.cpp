// Built-in PhlyAudio devices (ADR 0043): every device runs in the graph node
// wrapper without NaN/inf, state text round-trips, and the default Gain is a
// bit-exact pass-through (the null test for a device at unity).

#include "DeviceCard.h"
#include "EffectPresets.h"
#include "PhlyDevices.h"
#include "SynthInstrument.h"
#include "SynthPresets.h"

#include "Test.h"

#include <PhlyModule.h>
#include <PhlySynthOsc.h>
#include <SynthFilterDsp.h>
#include <ConvolveModule.h>
#include "MidiArp.h"
#include "MidiFx.h"

#include <juce_dsp/juce_dsp.h>

#include <phree/model/Persistence.h>
#include "SynthInstrument.h"
#include "SynthPresets.h"
#include <Eq8Module.h>
#include <MultibandModule.h>
#include <phree/model/Commands.h>
#include <phree/model/UndoStack.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    using M = phly::core::MultibandModule;

    constexpr int kBlock = 512;

    struct SineRun
    {
        float leftRms = 0.0f;
        float rightRms = 0.0f;
    };

    /** Bir bandı etkin kompresör, diğerlerini şeffaf yapar. */
    void configureOneBand (M& module, M::Band active)
    {
        const int threshold[3] = { M::lowThreshold, M::midThreshold, M::highThreshold };
        const int ratio[3]     = { M::lowRatio,     M::midRatio,     M::highRatio };
        const int attack[3]    = { M::lowAttack,    M::midAttack,    M::highAttack };
        const int release[3]   = { M::lowRelease,   M::midRelease,   M::highRelease };
        const int makeup[3]    = { M::lowMakeup,    M::midMakeup,    M::highMakeup };

        for (int band = 0; band < 3; ++band)
        {
            module.setParam (threshold[band], 0.0f);
            module.setParam (ratio[band], 1.0f);
            module.setParam (attack[band], 10.0f);
            module.setParam (release[band], 100.0f);
            module.setParam (makeup[band], 0.0f);
        }

        module.setParam (threshold[(int) active], -30.0f);
        module.setParam (ratio[(int) active], 10.0f);
        module.setParam (attack[(int) active], 1.0f);
        module.setParam (release[(int) active], 100.0f);
        module.setParam (M::mix, 100.0f);
        module.setParam (M::bypass, 0.0f);
    }

    /** Kompresyonsuz, yalnız low makeup + mix kurar (makeup/mix testleri). */
    void configureTransparent (M& module)
    {
        const int threshold[3] = { M::lowThreshold, M::midThreshold, M::highThreshold };
        const int ratio[3]     = { M::lowRatio,     M::midRatio,     M::highRatio };
        const int makeup[3]    = { M::lowMakeup,    M::midMakeup,    M::highMakeup };

        for (int band = 0; band < 3; ++band)
        {
            module.setParam (threshold[band], 0.0f);
            module.setParam (ratio[band], 1.0f);
            module.setParam (makeup[band], 0.0f);
        }

        module.setParam (M::mix, 100.0f);
        module.setParam (M::bypass, 0.0f);
    }

    /** `blocks` blok sinüs çalar; son 8 bloğun kanal RMS'ini döndürür. */
    SineRun runSine (M& module, double frequency, float leftAmplitude, float rightAmplitude,
                     int blocks)
    {
        juce::AudioBuffer<float> buffer (2, kBlock);
        double phase = 0.0;
        const auto increment = 2.0 * juce::MathConstants<double>::pi * frequency / 48000.0;
        const int measureFrom = blocks > 8 ? blocks - 8 : 0;
        double sumLeft = 0.0, sumRight = 0.0;
        int measured = 0;

        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const auto value = (float) std::sin (phase);
                phase += increment;

                if (phase >= 2.0 * juce::MathConstants<double>::pi)
                    phase -= 2.0 * juce::MathConstants<double>::pi;

                buffer.setSample (0, i, leftAmplitude * value);
                buffer.setSample (1, i, rightAmplitude * value);
            }

            module.process (buffer);

            if (block >= measureFrom)
            {
                const auto* left = buffer.getReadPointer (0);
                const auto* right = buffer.getReadPointer (1);

                for (int i = 0; i < kBlock; ++i)
                {
                    sumLeft += (double) left[i] * (double) left[i];
                    sumRight += (double) right[i] * (double) right[i];
                }

                measured += kBlock;
            }
        }

        const auto scale = 1.0 / (double) juce::jmax (1, measured);
        return { (float) std::sqrt (sumLeft * scale),
                 (float) std::sqrt (sumRight * scale) };
    }
}


PHREE_TEST (every_device_processes_noise_to_finite_output)
{
    REQUIRE_EQ (phlyDeviceTypes().size(), (std::size_t) 22);

    PhlyRack rack;
    model::InsertId id = 1;

    for (const auto& type : phlyDeviceTypes())
    {
        auto* module = rack.moduleFor ({ id++, phlyKey (type.typeId), false, "" });
        REQUIRE_MSG (module != nullptr, type.typeId.toStdString());

        PhlyModuleNode node (*module);
        node.prepare (48000.0, 512);

        std::vector<float> left (512), right (512);
        float* channels[2] = { left.data(), right.data() };
        juce::Random random (7);

        for (int block = 0; block < 40; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                left[(std::size_t) i] = random.nextFloat() * 0.5f - 0.25f;
                right[(std::size_t) i] = random.nextFloat() * 0.5f - 0.25f;
            }

            node.process (channels, 2, 512);

            for (int i = 0; i < 512; ++i)
                REQUIRE_MSG (std::isfinite (left[(std::size_t) i]) && std::isfinite (right[(std::size_t) i]),
                             type.typeId.toStdString() << " block " << block);
        }
    }
}

PHREE_TEST (device_state_round_trips_and_defaults_fill_gaps)
{
    PhlyRack rack;
    auto* comp = rack.moduleFor ({ 1, "phly:comp", false, "threshold=-30\nratio=8\nbogus=5\n" });
    REQUIRE (comp != nullptr);

    const auto& type = comp->getType();
    REQUIRE_EQ (comp->getBaseParam (type.indexOf ("threshold")), -30.0f);
    REQUIRE_EQ (comp->getBaseParam (type.indexOf ("ratio")), 8.0f);
    REQUIRE_EQ (comp->getBaseParam (type.indexOf ("attack")),
                type.params[(std::size_t) type.indexOf ("attack")].defaultValue);

    const auto state = encodePhlyState (*comp);
    const auto values = phlyValues (type, state);

    for (int i = 0; i < comp->getNumParams(); ++i)
        REQUIRE (std::abs (values[(std::size_t) i] - comp->getBaseParam (i)) < 1.0e-4f);

    // A model change (undo/load) reaches the live module.
    model::Project project;
    model::UndoStack undo;
    model::Track track;
    track.id = 1;
    undo.execute (std::make_unique<model::AddTrack> (track), project);
    undo.execute (std::make_unique<model::SetTrackInserts> (1, std::vector<model::Insert> {
        { 1, "phly:comp", false, "threshold=-12\n" } }), project);
    rack.syncStates (project);
    REQUIRE_EQ (comp->getBaseParam (type.indexOf ("threshold")), -12.0f);
    REQUIRE_EQ (comp->getBaseParam (type.indexOf ("ratio")),
                type.params[(std::size_t) type.indexOf ("ratio")].defaultValue);

    REQUIRE (rack.moduleFor ({ 2, "phly:nope", false, "" }) == nullptr);
    REQUIRE (! isPhlyKey ("vst3:abc"));
}

PHREE_TEST (convolve_custom_ir_is_part_of_insert_state)
{
    const auto wavFile = juce::File::getCurrentWorkingDirectory()
                             .getChildFile ("phree-custom-ir-state.wav");
    wavFile.deleteFile();

    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = wavFile.createOutputStream();
        REQUIRE (stream != nullptr);

        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriter::Options{}
                                                       .withSampleRate (48000.0)
                                                       .withNumChannels (2)
                                                       .withBitsPerSample (24));
        REQUIRE (writer != nullptr);

        juce::AudioBuffer<float> buffer (2, 256);
        buffer.clear();
        buffer.setSample (0, 0, 1.0f);
        buffer.setSample (1, 0, 1.0f);
        REQUIRE (writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()));
    }

    REQUIRE (wavFile.existsAsFile());

    PhlyRack rack;
    auto* convolve = rack.moduleFor ({ 1, "phly:convolve", false, "" });
    auto* module = dynamic_cast<phly::core::ConvolveModule*> (convolve);
    REQUIRE (module != nullptr);
    REQUIRE (module->loadCustomIr (wavFile));

    // The rebuild prep is what actually loads the file; it must keep the
    // custom IR (and not fall back to the built-in room).
    module->prepare (48000.0, 256);
    REQUIRE (module->hasCustomIr());
    REQUIRE_EQ (module->getIrPath(), wavFile.getFullPathName());

    const auto state = encodePhlyState (*convolve);
    REQUIRE (state.find ("ir=" + wavFile.getFullPathName().toStdString()) != std::string::npos);

    // The same state on a fresh module restores the file reference.
    auto* restored = dynamic_cast<phly::core::ConvolveModule*> (
        rack.moduleFor ({ 2, "phly:convolve", false, state }));
    REQUIRE (restored != nullptr);
    REQUIRE (restored->hasCustomIr());
    REQUIRE_EQ (restored->getIrPath(), wavFile.getFullPathName());

    // Dropping the line goes back to the built-in room.
    applyPhlyState (*restored, "mix=50\n");
    REQUIRE (! restored->hasCustomIr());

    // A stale path (moved or deleted IR) must fall back, not claim a load.
    const auto missingFile = juce::File::getCurrentWorkingDirectory()
                                 .getChildFile ("phree-missing-ir.wav");
    missingFile.deleteFile();

    auto* missing = dynamic_cast<phly::core::ConvolveModule*> (
        rack.moduleFor ({ 3, "phly:convolve", false,
                          "ir=" + missingFile.getFullPathName().toStdString() + "\n" }));
    REQUIRE (missing != nullptr);
    REQUIRE (! missing->hasCustomIr());

    wavFile.deleteFile();
    missingFile.deleteFile();
}

PHREE_TEST (default_gain_is_a_bit_exact_pass_through)
{
    PhlyRack rack;
    auto* gain = rack.moduleFor ({ 1, "phly:gain", false, "" });
    REQUIRE (gain != nullptr);

    PhlyModuleNode node (*gain);
    node.prepare (48000.0, 256);

    std::vector<float> left (256), right (256), inL (256), inR (256);
    float* channels[2] = { left.data(), right.data() };

    for (int block = 0; block < 8; ++block)
    {
        for (int i = 0; i < 256; ++i)
        {
            inL[(std::size_t) i] = left[(std::size_t) i] = std::sin (0.01f * (float) (block * 256 + i));
            inR[(std::size_t) i] = right[(std::size_t) i] = 0.5f * inL[(std::size_t) i];
        }

        node.process (channels, 2, 256);
        REQUIRE (left == inL);
        REQUIRE (right == inR);
    }
}

// ADR 0066: the EQ8 card draws its curve from the same coefficient maths the
// audio path uses. This checks the two agree: a +12 dB bell at 1 kHz must lift
// a 1 kHz sine by the magnitude the curve formula predicts.
PHREE_TEST (eq8_audio_response_matches_the_curve_maths)
{
    PhlyRack rack;
    auto* eq = rack.moduleFor ({ 1, "phly:eq8", false,
                                 "b3on=1\nb3type=2\nb3freq=1000\nb3gain=12\nb3q=1\n" });
    REQUIRE (eq != nullptr);

    PhlyModuleNode node (*eq);
    node.prepare (48000.0, 512);

    constexpr int blockSize = 512;
    std::vector<float> left (blockSize), right (blockSize);
    float* channels[2] = { left.data(), right.data() };
    double phase = 0.0;

    for (int block = 0; block < 64; ++block)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const auto value = (float) (0.1 * std::sin (phase));
            phase += 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0;
            left[(std::size_t) i] = right[(std::size_t) i] = value;
        }

        node.process (channels, 2, blockSize);
    }

    double sum = 0.0;

    for (int i = 0; i < blockSize; ++i)
    {
        const auto value = (double) left[(std::size_t) i];
        sum += value * value;
    }

    const auto measured = std::sqrt (sum / blockSize) / (0.1 / std::sqrt (2.0));
    const auto cascade = phly::eq_dsp::makeCascade (phly::core::Eq8Module::shapeFor (2),
                                                    1000.0f, 12.0f, 1.0f, 48000.0, 0);
    const auto predicted = phly::eq_dsp::magnitudeAt (cascade, 1000.0, 48000.0);

    REQUIRE_MSG (std::abs (measured - predicted) < 0.02 * predicted,
                 "measured " << measured << " predicted " << predicted);
}

PHREE_TEST (phlysynth_starts_on_the_note_sample_and_presets_load)
{
    SynthControls controls;
    SynthInstrumentNode node (controls);
    node.prepare (48000.0, 512);
    node.setPosition (0);

    std::vector<float> left (512), right (512);
    float* channels[2] = { left.data(), right.data() };

    // Note at sample 300: silence before it, sound after (sample accurate).
    node.noteOn (300, 60, 0.9f);
    node.process (channels, 2, 512);

    float before = 0.0f, after = 0.0f;
    for (int i = 0; i < 300; ++i)
        before = std::max (before, std::abs (left[(std::size_t) i]));
    for (int i = 300; i < 512; ++i)
        after = std::max (after, std::abs (left[(std::size_t) i]));

    REQUIRE (before == 0.0f);
    REQUIRE (after > 1.0e-4f);

    // Every factory preset decodes, plays and stays finite.
    REQUIRE (synthPresets().size() > 50);
    REQUIRE (synthPresets().front().name == "Init");

    for (int p = 0; p < (int) synthPresets().size(); ++p)
    {
        controls.store (decodeSynth (synthPresetState (p)));
        SynthInstrumentNode voice (controls);
        voice.prepare (48000.0, 512);
        voice.setPosition (0);
        voice.noteOn (0, 48, 1.0f);

        for (int block = 0; block < 8; ++block)
        {
            voice.process (channels, 2, 512);

            for (int i = 0; i < 512; ++i)
                REQUIRE_MSG (std::isfinite (left[(std::size_t) i]) && std::abs (left[(std::size_t) i]) <= 4.0f,
                             synthPresets()[(std::size_t) p].name.toStdString());
        }
    }

    // RANDOM: seeded, so the same seed gives the same patch; vary stays close.
    const auto a = synthRandomState ({}, false, 1.0f, 42);
    REQUIRE (a == synthRandomState ({}, false, 1.0f, 42));
    REQUIRE (a != synthRandomState ({}, false, 1.0f, 43));
    REQUIRE (! synthRandomState (a, true, 0.2f, 7).empty());

    // A patch round-trips through its text.
    const auto patch = decodeSynth (synthPresetState (3));
    REQUIRE (decodeSynth (encodeSynth (patch)) == patch);
}

// PhlySynth's arp and sequencer follow the project tempo (setTransport): a
// held note at 1/16 steps twice as often at 120 BPM as at 60 BPM, and the
// steps sit on the project grid (step onsets on multiples of a 1/16).
PHREE_TEST (phlysynth_seq_stops_for_good_when_the_transport_stops)
{
    // A seq stepping on a held clip note when the transport stops: the stop
    // sends all-notes-off. The seq must drop the note it holds, or it starts
    // stepping again the moment a key on another track wakes the graph.
    const auto& type = synthParamType();

    for (const char* pattern : { "seqOn", "arpOn" })
    {
        SynthControls controls;
        controls.set (type.indexOf (pattern), 1.0f);
        controls.set (type.indexOf ("ampAttack"), 1.0f);
        controls.set (type.indexOf ("ampRelease"), 5.0f);

        SynthInstrumentNode node (controls);
        node.prepare (48000.0, 480);
        node.setPosition (0);
        node.noteOn (0, 60, 0.9f);

        std::vector<float> left (480), right (480);
        float* channels[2] = { left.data(), right.data() };
        float before = 0.0f, after = 0.0f;

        for (int block = 0; block < 100; ++block)
        {
            node.setTransport (24000.0, true);
            node.process (channels, 2, 480);

            for (const auto v : left)
                before = std::max (before, std::abs (v));
        }

        node.allNotesOff();

        for (int block = 0; block < 300; ++block)   // 3 s stopped
        {
            node.setTransport (24000.0, false);
            node.process (channels, 2, 480);

            if (block >= 20)                         // past the release
                for (const auto v : left)
                    after = std::max (after, std::abs (v));
        }

        REQUIRE_MSG (before > 1.0e-2f, pattern << " never sounded");
        REQUIRE_MSG (after < 1.0e-4f, pattern << " still steps after the stop: " << after);
    }
}

PHREE_TEST (phlysynth_arp_follows_the_project_tempo)
{
    const auto& type = synthParamType();

    const auto countSteps = [&] (double bpm, std::vector<std::int64_t>& onsets)
    {
        SynthControls controls;
        controls.set (type.indexOf ("arpOn"), 1.0f);
        controls.set (type.indexOf ("arpGate"), 25.0f);
        controls.set (type.indexOf ("ampAttack"), 1.0f);
        controls.set (type.indexOf ("ampDecay"), 1.0f);
        controls.set (type.indexOf ("ampSustain"), 100.0f);
        controls.set (type.indexOf ("ampRelease"), 5.0f);

        SynthInstrumentNode node (controls);
        node.prepare (48000.0, 480);
        node.setPosition (0);
        node.noteOn (0, 60, 0.9f);

        std::vector<float> left (480), right (480);
        float* channels[2] = { left.data(), right.data() };
        bool sounding = false;
        int quiet = 0;

        for (int block = 0; block < 200; ++block)   // 2 s
        {
            node.setTransport (48000.0 * 60.0 / bpm, true);
            node.process (channels, 2, 480);

            for (int i = 0; i < 480; ++i)
            {
                const bool loud = std::abs (left[(std::size_t) i]) > 1.0e-3f;
                quiet = loud ? 0 : quiet + 1;

                if (loud && ! sounding)
                {
                    onsets.push_back ((std::int64_t) block * 480 + i);
                    sounding = true;
                }
                else if (sounding && quiet > 600)
                    sounding = false;
            }
        }

        return (int) onsets.size();
    };

    std::vector<std::int64_t> slow, fast;
    const int at60 = countSteps (60.0, slow);
    const int at120 = countSteps (120.0, fast);

    REQUIRE_MSG (at60 >= 7 && at60 <= 9, "60 BPM steps " << at60);
    REQUIRE_MSG (at120 >= 15 && at120 <= 17, "120 BPM steps " << at120);

    // 1/16 at 60 BPM = 12000 samples; onsets land within 2 ms of the grid.
    for (const auto onset : slow)
    {
        const auto offGrid = onset % 12000;
        REQUIRE_MSG (offGrid < 96 || offGrid > 12000 - 96, "onset " << onset);
    }
}

// The PhlySynth bass and lead library (v26): all 32 presets must render a held
// note through the real engine without NaN, stay at or below unity, and fall
// silent after release. Every parameter id must exist in the engine's own list.
PHREE_TEST (phlysynth_bass_and_lead_library_renders_cleanly)
{
    const std::vector<juce::String> bassPresets {
        "Floor Sub", "Tunnel Sub", "Reese Twin", "Reese Wide",
        "Acid Slide", "Acid Squeal", "FM Thump", "FM Snap",
        "Pluck Bass", "Thumb Pluck", "Wobble Low", "Wobble Wide",
        "Vintage Bass", "Warm Bass", "Dirty Bass", "Crushed Bass"
    };
    const std::vector<juce::String> leadPresets {
        "Wide Saw", "Saw Stack", "Hollow Square", "Square Buzz",
        "Sync Rise", "Sync Bite", "Soft Flute", "Velvet Lead",
        "Glide Lead", "Slide Lead", "Scream Lead", "Shriek Lead",
        "8-Bit Lead", "Chip Blip", "Bell Lead", "Chime Lead"
    };

    REQUIRE_EQ ((int) bassPresets.size(), 16);
    REQUIRE_EQ ((int) leadPresets.size(), 16);

    // Names are unique across the whole factory list.
    for (int i = 0; i < (int) synthPresets().size(); ++i)
        for (int j = i + 1; j < (int) synthPresets().size(); ++j)
            REQUIRE_MSG (synthPresets()[(std::size_t) i].name
                             != synthPresets()[(std::size_t) j].name,
                         "duplicate preset name "
                             << synthPresets()[(std::size_t) i].name.toStdString());

    const auto& type = synthParamType();

    // The preset's category and every parameter it sets must be real.
    const auto findPreset = [&type] (const juce::String& name, const juce::String& category)
    {
        for (int index = 0; index < (int) synthPresets().size(); ++index)
        {
            const auto& preset = synthPresets()[(std::size_t) index];

            if (preset.name != name)
                continue;

            REQUIRE_MSG (preset.category == category,
                         name.toStdString() << " is in \""
                                            << preset.category.toStdString() << "\"");
            REQUIRE (! preset.values.empty());

            for (const auto& entry : preset.values)
            {
                const int param = type.indexOf (entry.first);
                REQUIRE_MSG (param >= 0, name.toStdString() << ": unknown parameter "
                                                             << entry.first.toStdString());

                const auto& descriptor = type.params[(std::size_t) param];
                REQUIRE_MSG (entry.second >= descriptor.range.start
                                 && entry.second <= descriptor.range.end,
                             name.toStdString() << ": " << entry.first.toStdString()
                                                << " = " << entry.second);
            }

            return index;
        }

        REQUIRE_MSG (false, "missing preset " << name.toStdString());
        return -1;
    };

    const auto render = [&findPreset] (const juce::String& name, const juce::String& category,
                                       int pitch)
    {
        const int index = findPreset (name, category);

        if (index < 0)
            return;

        SynthControls controls;
        controls.store (decodeSynth (synthPresetState (index)));

        SynthInstrumentNode node (controls);
        node.prepare (48000.0, 512);
        node.setPosition (0);

        std::vector<float> left (512), right (512);
        float* channels[2] = { left.data(), right.data() };

        constexpr int heldBlocks = 48;    // ~0.5 s: attack and sustain
        constexpr int tailBlocks = 235;   // ~2.5 s: release and its tail

        node.noteOn (0, pitch, 0.9f);

        float peak = 0.0f;

        for (int block = 0; block < heldBlocks + tailBlocks; ++block)
        {
            if (block == heldBlocks)
                node.noteOff ((std::int64_t) block * 512, pitch);

            node.process (channels, 2, 512);

            const bool measuringSilence = block >= heldBlocks + tailBlocks - 8;

            for (int i = 0; i < 512; ++i)
            {
                const auto l = std::abs (left[(std::size_t) i]);
                const auto r = std::abs (right[(std::size_t) i]);

                REQUIRE_MSG (std::isfinite (l) && std::isfinite (r),
                             name.toStdString() << " is not finite at block " << block);
                REQUIRE_MSG (l <= 1.0f && r <= 1.0f,
                             name.toStdString() << " goes over unity at block " << block);

                if (block < heldBlocks)
                    peak = std::max (peak, std::max (l, r));
                else if (measuringSilence)
                    REQUIRE_MSG (l < 1.0e-4f && r < 1.0e-4f,
                                 name.toStdString() << " still rings at block " << block);
            }
        }

        REQUIRE_MSG (peak > 1.0e-3f, name.toStdString() << " is silent");
    };

    for (const auto& name : bassPresets)
        render (name, "Bass", 36);   // C2

    for (const auto& name : leadPresets)
        render (name, "Lead", 60);   // C4
}

// ADR 0086: the multiband compressor is a normal registered device with the
// documented per-band parameter set.
PHREE_TEST (multiband_type_registers_and_params_are_valid)
{
    const auto* type = phly::core::findModuleType ("multiband");
    REQUIRE (type != nullptr);
    REQUIRE_EQ (type->typeId, juce::String ("multiband"));
    REQUIRE_EQ (type->displayName, juce::String ("Multiband"));
    REQUIRE (type->hasGainReductionMeter);
    REQUIRE_EQ (type->params.size(), (std::size_t) 17);

    REQUIRE (phlyTypeFor ("phly:multiband") != nullptr);

    auto module = phly::core::createModule ("multiband");
    REQUIRE (module != nullptr);
    REQUIRE (dynamic_cast<M*> (module.get()) != nullptr);
    REQUIRE_EQ (module->getNumParams(), 17);

    int registrations = 0;

    for (const auto& candidate : phly::core::allModuleTypes())
        if (candidate.typeId == "multiband")
            ++registrations;

    REQUIRE_EQ (registrations, 1);

    juce::StringArray ids;

    for (const auto& param : type->params)
    {
        REQUIRE (! ids.contains (param.id));
        ids.add (param.id);
        REQUIRE (param.range.start <= param.defaultValue);
        REQUIRE (param.defaultValue <= param.range.end);
    }

    const auto checkKnob = [type] (const juce::String& id, float start, float end,
                                   float defaultValue)
    {
        const int index = type->indexOf (id);
        REQUIRE_MSG (index >= 0, id.toRawUTF8());

        const auto& param = type->params[(std::size_t) index];
        REQUIRE_MSG (param.kind == phly::core::ParamKind::Knob, id.toRawUTF8());
        REQUIRE_MSG (std::abs (param.range.start - start) < 1.0e-6f, id.toRawUTF8());
        REQUIRE_MSG (std::abs (param.range.end - end) < 1.0e-6f, id.toRawUTF8());
        REQUIRE_MSG (std::abs (param.defaultValue - defaultValue) < 1.0e-6f,
                     id.toRawUTF8());
    };

    const char* bands[3] = { "low", "mid", "high" };

    for (const auto* band : bands)
    {
        const juce::String prefix (band);
        checkKnob (prefix + "Threshold", -60.0f, 0.0f, -18.0f);
        checkKnob (prefix + "Ratio",       1.0f, 20.0f, 4.0f);
        checkKnob (prefix + "Attack",      0.1f, 100.0f, 10.0f);
        checkKnob (prefix + "Release",    10.0f, 1000.0f, 100.0f);
        checkKnob (prefix + "Makeup",      0.0f, 24.0f, 0.0f);
    }

    checkKnob ("mix", 0.0f, 100.0f, 100.0f);

    const int bypassIndex = type->indexOf ("bypass");
    REQUIRE (bypassIndex >= 0);
    REQUIRE_MSG (type->params[(std::size_t) bypassIndex].kind
                     == phly::core::ParamKind::Toggle,
                 "bypass is a toggle");
    REQUIRE_EQ (type->params[(std::size_t) bypassIndex].defaultValue, 0.0f);
}

// ADR 0086: with bypass on the device must not even read-and-write the buffer;
// the output is bit-identical to the input (the null test).
PHREE_TEST (multiband_bypass_is_bit_identical)
{
    M module;
    module.prepare (48000.0, 256);
    module.setParam (M::bypass, 1.0f);

    juce::AudioBuffer<float> buffer (2, 256);
    juce::AudioBuffer<float> reference (2, 256);
    juce::Random random (20261029);

    for (int block = 0; block < 8; ++block)
    {
        for (int channel = 0; channel < 2; ++channel)
        {
            for (int i = 0; i < 256; ++i)
            {
                const auto value = random.nextFloat() * 2.0f - 1.0f;
                buffer.setSample (channel, i, value);
                reference.setSample (channel, i, value);
            }
        }

        module.process (buffer);

        for (int channel = 0; channel < 2; ++channel)
            REQUIRE (std::memcmp (buffer.getReadPointer (channel),
                                  reference.getReadPointer (channel),
                                  sizeof (float) * 256) == 0);
    }

    REQUIRE_EQ (module.getGainReductionDb(), 0.0f);
}

PHREE_TEST (multiband_low_band_compresses_low_sine)
{
    M module;
    module.prepare (48000.0, kBlock);
    configureOneBand (module, M::low);

    runSine (module, 100.0, 0.8f, 0.8f, 40);
    REQUIRE (module.getBandGainReductionDb (M::low) > 10.0f);
    REQUIRE (module.getBandGainReductionDb (M::mid) < 0.2f);
    REQUIRE (module.getBandGainReductionDb (M::high) < 0.2f);

    // The same level at 5 kHz never reaches the low band detector.
    module.reset();
    configureOneBand (module, M::low);
    runSine (module, 5000.0, 0.8f, 0.8f, 40);
    REQUIRE (module.getBandGainReductionDb (M::low) < 0.2f);
}

PHREE_TEST (multiband_high_band_compresses_high_sine)
{
    M module;
    module.prepare (48000.0, kBlock);
    configureOneBand (module, M::high);

    runSine (module, 5000.0, 0.8f, 0.8f, 40);
    REQUIRE (module.getBandGainReductionDb (M::high) > 10.0f);
    REQUIRE (module.getBandGainReductionDb (M::low) < 0.2f);
    REQUIRE (module.getBandGainReductionDb (M::mid) < 0.2f);

    // Symmetric check: 100 Hz must not reach the high band detector.
    module.reset();
    configureOneBand (module, M::high);
    runSine (module, 100.0, 0.8f, 0.8f, 40);
    REQUIRE (module.getBandGainReductionDb (M::high) < 0.2f);
}

// ADR 0086: one detector per band, linked across channels. A loud left channel
// must therefore reduce the quiet right channel by the same amount as when
// both channels were loud; a quiet pair reduces (and passes) differently.
PHREE_TEST (multiband_stereo_link_uses_the_louder_channel)
{
    struct Run
    {
        float reduction = 0.0f;
        float rightRms = 0.0f;
    };

    const auto run = [] (float leftAmplitude, float rightAmplitude)
    {
        M module;
        module.prepare (48000.0, kBlock);
        configureOneBand (module, M::low);

        const auto sine = runSine (module, 100.0, leftAmplitude, rightAmplitude, 40);
        return Run { module.getBandGainReductionDb (M::low), sine.rightRms };
    };

    const auto bothLoud = run (0.8f, 0.8f);
    const auto linked = run (0.8f, 0.05f);
    const auto rightSilent = run (0.8f, 0.0f);
    const auto bothQuiet = run (0.05f, 0.05f);

    REQUIRE (bothLoud.reduction > 10.0f);
    REQUIRE (std::abs (linked.reduction - bothLoud.reduction) < 0.5f);
    REQUIRE (std::abs (rightSilent.reduction - bothLoud.reduction) < 0.5f);
    REQUIRE (bothQuiet.reduction < linked.reduction - 5.0f);

    // The quiet right channel is attenuated by the loud left detector, so it
    // comes out quieter than the same right channel in an all-quiet run.
    REQUIRE (linked.rightRms < bothQuiet.rightRms * 0.5f);
}

PHREE_TEST (multiband_makeup_and_mix_are_applied)
{
    const auto runMakeup = [] (float makeupDb)
    {
        M module;
        module.prepare (48000.0, kBlock);
        configureTransparent (module);
        module.setParam (M::lowMakeup, makeupDb);

        return runSine (module, 100.0, 0.1f, 0.1f, 32).leftRms;
    };

    const auto flat = runMakeup (0.0f);
    const auto boosted = runMakeup (12.0f);

    REQUIRE (flat > 0.0f);
    const auto makeupRatio = boosted / flat;
    REQUIRE_MSG (makeupRatio > 3.5f && makeupRatio < 4.5f,
                 "makeup ratio " << makeupRatio);

    const auto runMix = [] (float mixPercent)
    {
        M module;
        module.prepare (48000.0, kBlock);
        configureTransparent (module);
        module.setParam (M::lowMakeup, 12.0f);
        module.setParam (M::mix, mixPercent);

        return runSine (module, 100.0, 0.1f, 0.1f, 32).leftRms;
    };

    const auto dry = runMix (0.0f);
    const auto half = runMix (50.0f);
    const auto wet = runMix (100.0f);

    REQUIRE (wet > dry * 3.5f);
    REQUIRE (half > dry * 1.3f);
    REQUIRE (half < wet * 0.9f);

    // Mix at 0 % is the untouched dry signal (not the bypass path).
    M module;
    module.prepare (48000.0, kBlock);
    configureTransparent (module);
    module.setParam (M::lowMakeup, 12.0f);
    module.setParam (M::mix, 0.0f);
    module.prepare (48000.0, kBlock); // mix 0'a anında oturur (rampa beklemesin)

    juce::AudioBuffer<float> buffer (2, 128);
    juce::AudioBuffer<float> reference (2, 128);
    juce::Random random (99);

    for (int channel = 0; channel < 2; ++channel)
    {
        for (int i = 0; i < 128; ++i)
        {
            const auto value = random.nextFloat() * 2.0f - 1.0f;
            buffer.setSample (channel, i, value);
            reference.setSample (channel, i, value);
        }
    }

    module.process (buffer);

    for (int channel = 0; channel < 2; ++channel)
        REQUIRE (std::memcmp (buffer.getReadPointer (channel),
                              reference.getReadPointer (channel),
                              sizeof (float) * 128) == 0);
}

PHREE_TEST (multiband_has_no_nan_and_flushes_denormals)
{
    M module;
    module.prepare (48000.0, kBlock);
    module.setParam (M::lowThreshold, -40.0f);
    module.setParam (M::lowRatio, 10.0f);
    module.setParam (M::lowMakeup, 12.0f);
    module.setParam (M::mix, 100.0f);

    juce::AudioBuffer<float> buffer (2, kBlock);

    // Subnormal input must not leave denormal state or output behind.
    for (int block = 0; block < 12; ++block)
    {
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < kBlock; ++i)
                buffer.setSample (channel, i, (i % 2 == 0 ? 1.0f : -1.0f) * 1.0e-40f);

        module.process (buffer);

        for (int channel = 0; channel < 2; ++channel)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const auto value = buffer.getSample (channel, i);
                REQUIRE (std::isfinite (value));
                REQUIRE (std::fpclassify (value) != FP_SUBNORMAL);
            }
        }
    }

    // Full-scale drive with maximum makeup must stay finite.
    module.setParam (M::lowThreshold, -60.0f);
    module.setParam (M::lowRatio, 20.0f);
    module.setParam (M::lowMakeup, 24.0f);
    module.reset();

    for (int block = 0; block < 12; ++block)
    {
        for (int i = 0; i < kBlock; ++i)
        {
            const auto value = 0.98f
                * std::sin (0.05f * (float) (block * kBlock + i));
            buffer.setSample (0, i, value);
            buffer.setSample (1, i, -value);
        }

        module.process (buffer);

        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < kBlock; ++i)
                REQUIRE (std::isfinite (buffer.getSample (channel, i)));
    }

    REQUIRE (std::isfinite (module.getGainReductionDb()));
}

// ADR 0086: the crossover is IIR only; no lookahead and no bulk delay, so the
// graph must report zero latency (no extra PDC work).
PHREE_TEST (multiband_zero_latency_or_reported_pdc)
{
    M module;
    PhlyModuleNode node (module);
    node.prepare (48000.0, kBlock);

    REQUIRE_EQ (node.latencySamples(), 0);

    juce::AudioBuffer<float> buffer (2, kBlock);
    float* channels[2] = { buffer.getWritePointer (0), buffer.getWritePointer (1) };

    buffer.clear();
    buffer.setSample (0, 0, 0.5f);
    buffer.setSample (1, 0, 0.5f);
    node.process (channels, 2, kBlock);
    REQUIRE (std::abs (buffer.getSample (0, 0)) > 0.0f);

    node.reset();
    buffer.clear();
    buffer.setSample (0, 128, 0.5f);
    buffer.setSample (1, 128, 0.5f);
    node.process (channels, 2, kBlock);

    for (int i = 0; i < 128; ++i)
        REQUIRE_EQ (buffer.getSample (0, i), 0.0f);

    REQUIRE (std::abs (buffer.getSample (0, 128)) > 0.0f);
}

PHREE_TEST (convolve_ir_state_resolves_relative_to_the_project)
{
    const auto base = juce::File::getCurrentWorkingDirectory()
                          .getNonexistentChildFile ("phree-ir-project", "");
    const auto ir = base.getChildFile ("Project Media/Impulse Responses/room.wav");
    REQUIRE (ir.getParentDirectory().createDirectory().wasOk());
    REQUIRE (ir.replaceWithText ("ir"));

    // The model stores a project-relative path; the rack resolves it before
    // handing the file to ConvolveModule (ADR 0103).
    PhlyRack rack;
    rack.setMediaDirectory (base);

    auto* module = rack.moduleFor ({ 1, "phly:convolve", false,
                                     "ir=Project Media/Impulse Responses/room.wav\n" });
    auto* convolve = dynamic_cast<phly::core::ConvolveModule*> (module);
    REQUIRE (convolve != nullptr);
    REQUIRE (convolve->hasCustomIr());
    REQUIRE_EQ (convolve->getIrPath(), ir.getFullPathName());

    base.deleteRecursively();
}


namespace
{
    /// One engine build: a node over the rack's module, prepared as a graph would.
    /// Returns how loud the module is after `impulse` (or its silence) goes through.
    float renderThroughBuild (PhlyRack& rack, const model::Insert& insert, int block, bool impulse)
    {
        rack.beginBuild();
        auto* module = rack.moduleFor (insert);
        PhlyModuleNode node (*module, rack.liveMark (insert.id), rack.build());
        node.prepare (48000.0, block);
        node.reset();

        std::vector<float> left ((std::size_t) block, 0.0f), right ((std::size_t) block, 0.0f);
        float* channels[2] = { left.data(), right.data() };
        float peak = 0.0f;

        for (int run = 0; run < 8; ++run)
        {
            std::fill (left.begin(), left.end(), 0.0f);
            std::fill (right.begin(), right.end(), 0.0f);

            if (impulse && run == 0)
                left[0] = right[0] = 1.0f;

            node.process (channels, 2, block);

            for (const auto sample : left)
                peak = std::max (peak, std::abs (sample));
        }

        return peak;
    }
}

PHREE_TEST (a_reverb_tail_rings_on_through_an_engine_rebuild)
{
    PhlyRack rack;
    const model::Insert verb { 1, phlyKey ("reverb"), false, "" };

    REQUIRE (renderThroughBuild (rack, verb, 512, true) > 0.0f);
    REQUIRE (renderThroughBuild (rack, verb, 512, false) > 1.0e-5f);   // next build, no input
}

PHREE_TEST (a_device_that_sat_out_a_build_starts_clean)
{
    PhlyRack rack;
    const model::Insert verb { 1, phlyKey ("reverb"), false, "" };

    REQUIRE (renderThroughBuild (rack, verb, 512, true) > 0.0f);

    rack.beginBuild();   // bypassed: this engine did not hold it

    REQUIRE_EQ (renderThroughBuild (rack, verb, 512, false), 0.0f);
}

PHREE_TEST (another_block_size_or_a_forgotten_rack_prepares_again)
{
    PhlyRack rack;
    const model::Insert verb { 1, phlyKey ("reverb"), false, "" };

    REQUIRE (renderThroughBuild (rack, verb, 512, true) > 0.0f);
    REQUIRE_EQ (renderThroughBuild (rack, verb, 256, false), 0.0f);

    REQUIRE (renderThroughBuild (rack, verb, 256, true) > 0.0f);
    rack.forgetLive();
    REQUIRE_EQ (renderThroughBuild (rack, verb, 256, false), 0.0f);
}

PHREE_TEST (a_node_without_a_mark_always_starts_from_silence)
{
    PhlyRack rack;
    const model::Insert verb { 1, phlyKey ("reverb"), false, "" };

    REQUIRE (renderThroughBuild (rack, verb, 512, true) > 0.0f);

    auto* module = rack.moduleFor (verb);
    PhlyModuleNode node (*module);
    node.prepare (48000.0, 512);
    node.reset();

    std::vector<float> left (512, 0.0f), right (512, 0.0f);
    float* channels[2] = { left.data(), right.data() };
    node.process (channels, 2, 512);

    for (const auto sample : left)
        REQUIRE (sample == 0.0f);
}
int main()
{
    return phree::test::runAll();
}

// The IR request reaches the convolution through process() without a lock. A
// one-sample IR has no tail; the built-in room has one.
PHREE_TEST (convolve_ir_change_reaches_the_audio_path)
{
    const auto wavFile = juce::File::getCurrentWorkingDirectory()
                             .getChildFile ("phree-dirac-ir.wav");
    wavFile.deleteFile();

    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = wavFile.createOutputStream();
        REQUIRE (stream != nullptr);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriter::Options{}
                                                       .withSampleRate (48000.0)
                                                       .withNumChannels (2)
                                                       .withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        juce::AudioBuffer<float> ir (2, 64);
        ir.clear();
        ir.setSample (0, 0, 1.0f);
        ir.setSample (1, 0, 1.0f);
        REQUIRE (writer->writeFromAudioSampleBuffer (ir, 0, ir.getNumSamples()));
    }

    phly::core::ConvolveModule module;
    module.setParam (module.getType().indexOf ("mix"), 100.0f);
    module.setParam (module.getType().indexOf ("predelay"), 0.0f);
    module.prepare (48000.0, 256);

    juce::AudioBuffer<float> block (2, 256);

    const auto settle = [&]
    {
        // JUCE builds the engine on its own thread; process() installs it and
        // crossfades, so blocks have to keep running while it arrives.
        for (int i = 0; i < 40; ++i)
        {
            block.clear();
            module.process (block);
            juce::Thread::sleep (10);
        }
    };

    const auto tailEnergy = [&]
    {
        block.clear();
        block.setSample (0, 0, 1.0f);
        block.setSample (1, 0, 1.0f);
        module.process (block);

        float energy = 0.0f;

        for (int i = 0; i < 20; ++i)   // skips the first block: only the tail counts
        {
            block.clear();
            module.process (block);
            energy += block.getRMSLevel (0, 0, 256);
        }

        return energy;
    };

    settle();
    const auto room = tailEnergy();
    REQUIRE (room > 1.0e-3f);

    REQUIRE (module.loadCustomIr (wavFile));
    settle();
    REQUIRE (tailEnergy() < room * 0.1f);

    // Back to the room; a burst of requests only keeps the newest.
    module.clearCustomIr();
    REQUIRE (module.loadCustomIr (wavFile));
    module.clearCustomIr();
    settle();
    REQUIRE (tailEnergy() > room * 0.5f);

    // This test writes next to the binary; leave nothing behind for the next
    // run (or for git status after a full test run).
    wavFile.deleteFile();
    REQUIRE (! wavFile.existsAsFile());
}

namespace
{
    // PhlySynth with a fast envelope: sound during a note, silence after it.
    std::vector<float> fastSynthPatch()
    {
        return decodeSynth ("ampAttack=1\nampDecay=1\nampSustain=100\nampRelease=5\n"
                            "filterEnvAmount=0\ncutoff=12000\noutput=0\nglide=0\n");
    }

    float loudness (const std::vector<float>& data, int from, int to)
    {
        float peak = 0.0f;

        for (int i = from; i < to; ++i)
            peak = std::max (peak, std::abs (data[(std::size_t) i]));

        return peak;
    }
}

// A held note through the real synth: the arpeggiator must chop it into steps.
PHREE_TEST (arp_plays_steps_through_phlysynth)
{
    phree::m3::SynthControls synth;
    synth.store (fastSynthPatch());

    phree::m3::ArpControls controls;
    phree::m3::ArpSettings settings;
    settings.enabled = true;
    settings.rateBeats = 1.0;   // 120 BPM: 24000 samples a step
    settings.gate = 0.25;       // 6000 on, 18000 off
    controls.store (settings);

    phree::m3::ArpInstrument arp (std::make_unique<phree::m3::SynthInstrumentNode> (synth), controls, 120.0);
    arp.prepare (48000.0, 512);
    arp.setPosition (0);
    arp.noteOn (0, 60, 1.0f);

    std::vector<float> left (96000), right (96000);

    for (int done = 0; done < 96000; done += 512)
    {
        const int block = std::min (512, 96000 - done);
        float* channels[] { left.data() + done, right.data() + done };
        arp.process (channels, 2, block);
    }

    // Sound in each gate, silence between them, on all four steps.
    for (int step = 0; step < 4; ++step)
    {
        const int start = step * 24000;
        REQUIRE (loudness (left, start + 500, start + 5500) > 0.01f);
        REQUIRE (loudness (left, start + 12000, start + 23500) < 0.001f);
    }
}

PHREE_TEST (synth_oscillator_switch_silences_it_and_card_is_symmetric)
{
    const auto& card = phree::m3::synthCardType();

    for (const auto* osc : { "osc1", "osc2", "osc3" })
    {
        const auto wave = card.indexOf (juce::String (osc) + "Wave");
        REQUIRE_EQ (card.indexOf (juce::String (osc) + "On"), wave - 1);
        REQUIRE_EQ (card.indexOf (juce::String (osc) + "Level"), wave + 1);
        REQUIRE_EQ (card.indexOf (juce::String (osc) + "Tune"), wave + 2);
        REQUIRE (card.params[(std::size_t) wave].kind == phly::core::ParamKind::Knob);
    }

    const auto render = [] (const std::string& text)
    {
        phree::m3::SynthControls synth;
        synth.store (phree::m3::decodeSynth (text));
        phree::m3::SynthInstrumentNode node (synth);
        node.prepare (48000.0, 512);
        node.setPosition (0);
        node.noteOn (0, 60, 1.0f);
        std::vector<float> left (9600), right (9600);

        for (int done = 0; done < 9600; done += 512)
        {
            const int block = std::min (512, 9600 - done);
            float* channels[] { left.data() + done, right.data() + done };
            node.process (channels, 2, block);
        }

        return loudness (left, 4800, 9600);
    };

    const std::string base = "ampAttack=1\nampSustain=100\noutput=0\nosc2Level=0\nosc3Level=0\n"
                             "subLevel=0\nnoiseLevel=0\nosc1Level=80\n";
    REQUIRE (render (base) > 0.01f);
    REQUIRE (render (base + "osc1On=0\n") < 0.0001f);
}

PHREE_TEST (preset_arrows_stay_inside_a_group)
{
    const auto order = phree::m3::synthPresetMenuOrder();
    const auto& presets = phree::m3::synthPresets();
    REQUIRE_EQ (order.size(), presets.size());

    // A group never comes back once it has ended.
    std::vector<juce::String> seen;

    for (const auto index : order)
    {
        const auto& group = presets[(std::size_t) index].category;

        if (seen.empty() || seen.back() != group)
        {
            REQUIRE (std::find (seen.begin(), seen.end(), group) == seen.end());
            seen.push_back (group);
        }
    }
}

// Effect presets are data, not code: every id has to be a parameter of that
// device, every value inside its range, and every preset has to sound sane on
// the real module (no NaN, no runaway level).
PHREE_TEST (effect_presets_name_real_parameters_in_range_and_run_clean)
{
    int banks = 0, total = 0;

    for (const auto& type : phree::m3::phlyDeviceTypes())
    {
        const auto& bank = effectPresets (type.typeId.toStdString());

        if (bank.empty())
            continue;

        ++banks;
        juce::StringArray names;

        for (const auto& preset : bank)
        {
            ++total;
            const auto where = type.typeId.toStdString() + " / " + preset.name.toStdString();

            REQUIRE_MSG (! preset.name.isEmpty(), type.typeId.toStdString());
            REQUIRE_MSG (! names.contains (preset.name),
                         "duplicate name: " + where);
            names.add (preset.name);

            for (const auto& line : juce::StringArray::fromLines (juce::String (preset.state)))
            {
                const auto entry = line.trim();

                if (entry.isEmpty())
                    continue;

                const auto id = entry.upToFirstOccurrenceOf ("=", false, false).trim();
                const auto text = entry.fromFirstOccurrenceOf ("=", false, false).trim();
                const int param = type.indexOf (id);

                REQUIRE_MSG (param >= 0, "no parameter " + id.toStdString() + ": " + where);

                const auto& range = type.params[(std::size_t) param].range;
                const auto value = text.getFloatValue();

                REQUIRE_MSG (value >= range.start - 1.0e-4f && value <= range.end + 1.0e-4f,
                             text.toStdString() + " is outside [" + std::to_string (range.start)
                                 + ", " + std::to_string (range.end) + "]: " + where);
            }
        }

        // The real module on a quiet test tone: no NaN/inf, no runaway gain.
        for (const auto& preset : bank)
        {
            auto module = phly::core::createModule (type.typeId);
            REQUIRE (module != nullptr);

            applyPhlyState (*module, preset.state);
            module->prepare (48000.0, 256);

            juce::AudioBuffer<float> block (2, 256);
            double phase = 0.0;
            float peak = 0.0f;
            bool finite = true;

            for (int i = 0; i < 24; ++i)
            {
                for (int n = 0; n < 256; ++n)
                {
                    const auto sample = 0.1f * (float) std::sin (phase);
                    phase += 2.0 * juce::MathConstants<double>::pi * 220.0 / 48000.0;

                    if (phase >= 2.0 * juce::MathConstants<double>::pi)
                        phase -= 2.0 * juce::MathConstants<double>::pi;

                    block.setSample (0, n, sample);
                    block.setSample (1, n, sample);
                }

                module->process (block);

                for (int channel = 0; channel < 2; ++channel)
                    for (int n = 0; n < 256; ++n)
                    {
                        const auto value = block.getSample (channel, n);

                        if (! std::isfinite (value))
                            finite = false;

                        peak = std::max (peak, std::abs (value));
                    }
            }

            const auto where = type.typeId.toStdString() + " / " + preset.name.toStdString();
            REQUIRE_MSG (finite, "not finite: " + where);
            REQUIRE_MSG (peak <= 2.0f, "peak " + std::to_string (peak) + ": " + where);
        }
    }

    // The shipped banks: 19 devices carry presets (Nest and Synth do not).
    REQUIRE_EQ (banks, 19);
    REQUIRE (total > 0);
}

// Every bank ships exactly ten presets, so the menu and the preset arrows have
// a predictable length whichever effect is on the card.
PHREE_TEST (every_effect_preset_bank_has_ten_presets)
{
    int banks = 0;

    for (const auto& type : phree::m3::phlyDeviceTypes())
    {
        const auto& bank = effectPresets (type.typeId.toStdString());

        if (bank.empty())
            continue;

        ++banks;
        REQUIRE_MSG ((int) bank.size() == 10,
                     type.typeId.toStdString() + " has " + std::to_string (bank.size()) + " presets");
    }

    REQUIRE_EQ (banks, 19);
}

// The browser builds one row per category from synthPresetMenuOrder(); a preset
// that is missing there, listed twice, or under the wrong row would be
// unreachable or load the wrong sound.
PHREE_TEST (every_synth_preset_is_listed_once_under_its_category)
{
    const auto& presets = synthPresets();
    const auto order = synthPresetMenuOrder();
    REQUIRE_EQ (order.size(), presets.size());

    const auto categoryOf = [] (const SynthPreset& preset)
    {
        return preset.category.isEmpty() ? juce::String ("Classics") : preset.category;
    };

    std::map<juce::String, std::vector<int>> groups;
    std::vector<juce::String> categories;

    for (const auto index : order)
    {
        REQUIRE (index >= 0 && index < (int) presets.size());

        const auto category = categoryOf (presets[(std::size_t) index]);

        if (groups.find (category) == groups.end())
            categories.push_back (category);

        groups[category].push_back (index);
    }

    std::vector<int> seen (presets.size(), 0);

    for (const auto& category : categories)
        for (const auto index : groups[category])
        {
            ++seen[(std::size_t) index];

            REQUIRE_MSG (categoryOf (presets[(std::size_t) index]) == category,
                         "listed under the wrong category: "
                             + presets[(std::size_t) index].name.toStdString());
        }

    for (std::size_t i = 0; i < seen.size(); ++i)
        REQUIRE_MSG (seen[i] == 1, "listed " + std::to_string (seen[i]) + " times: "
                                       + presets[i].name.toStdString());

    // Every row has something in it. A category name is used once: an empty
    // category and a "Classics" group share the name the menu shows, and the
    // tree lists them in one row, the way the menu merges them.
    for (const auto& category : categories)
        REQUIRE_MSG (! groups[category].empty(), category.toStdString());

    juce::StringArray rows;

    for (const auto& category : categories)
        rows.addIfNotAlreadyThere (category);

    REQUIRE_EQ (rows.size(), categories.size());
}

// --- The live MIDI effects on the real instruments (v26) ---------------------
// These render audible notes, not just note calls: a chain that plays the
// wrong pitches or never releases one shows up as silence, NaN or a ringing
// tail through the actual synth engine.
namespace
{
    struct NoteRun
    {
        std::vector<float> mono;
        float heldPeak = 0.0f;
        float tailPeak = 0.0f;
        double energy = 0.0;
        bool finite = true;
    };

    /// One note at sample 0, released after `heldBlocks`, then a silent tail.
    NoteRun runInstrumentNote (NoteInstrument& node, int pitch, int heldBlocks, int tailBlocks)
    {
        constexpr int block = 512;
        std::vector<float> left ((std::size_t) block), right ((std::size_t) block);
        float* channels[] { left.data(), right.data() };
        NoteRun run;
        run.mono.reserve ((std::size_t) (heldBlocks + tailBlocks) * (std::size_t) block);

        node.noteOn (0, pitch, 0.9f);

        for (int b = 0; b < heldBlocks + tailBlocks; ++b)
        {
            if (b == heldBlocks)
                node.noteOff ((std::int64_t) b * block, pitch);

            std::fill (left.begin(), left.end(), 0.0f);
            std::fill (right.begin(), right.end(), 0.0f);
            node.process (channels, 2, block);

            for (int i = 0; i < block; ++i)
            {
                const auto l = left[(std::size_t) i];

                if (! std::isfinite (l) || ! std::isfinite (right[(std::size_t) i]))
                    run.finite = false;

                if (b < heldBlocks)
                {
                    run.heldPeak = std::max (run.heldPeak, std::abs (l));
                    run.energy += (double) l * (double) l;
                }

                if (b >= heldBlocks + tailBlocks - 8)
                    run.tailPeak = std::max (run.tailPeak, std::abs (l));

                run.mono.push_back (l);
            }
        }

        return run;
    }

    /// Peak bin of a Hann-windowed FFT, interpolated: the dominant frequency.
    double dominantFrequency (const std::vector<float>& data, double sampleRate)
    {
        constexpr int order = 14;
        const int size = 1 << order;
        REQUIRE_MSG ((int) data.size() >= size, "short capture");

        juce::dsp::FFT fft (order);
        std::vector<float> spectrum ((std::size_t) size * 2, 0.0f);
        const auto from = data.size() - (std::size_t) size;

        for (int i = 0; i < size; ++i)
        {
            const auto window = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi
                                                      * (double) i / (double) (size - 1));
            spectrum[(std::size_t) i] = (float) ((double) data[from + (std::size_t) i] * window);
        }

        fft.performFrequencyOnlyForwardTransform (spectrum.data());

        int peak = 1;

        for (int i = 2; i < size / 2; ++i)
            if (spectrum[(std::size_t) i] > spectrum[(std::size_t) peak])
                peak = i;

        const auto a = (double) spectrum[(std::size_t) peak - 1];
        const auto b = (double) spectrum[(std::size_t) peak];
        const auto c = (double) spectrum[(std::size_t) peak + 1];
        const auto denominator = a - 2.0 * b + c;
        const auto offset = std::abs (denominator) > 1.0e-12 ? 0.5 * (a - c) / denominator : 0.0;

        return ((double) peak + offset) * sampleRate / (double) size;
    }
}

// The eight MIDI effects, each in front of PhlySynth with default knobs: the
// note is audible and finite, and after its release and a tail nothing sounds.
PHREE_TEST (midi_fx_devices_play_through_phlysynth_and_release_cleanly)
{
    for (const auto kind : { MidiFxKind::chord, MidiFxKind::pitch, MidiFxKind::scale,
                             MidiFxKind::velocity, MidiFxKind::length, MidiFxKind::random,
                             MidiFxKind::echo, MidiFxKind::sequencer })
    {
        SynthControls synth;
        synth.store (fastSynthPatch());

        MidiFxControls controls;
        controls.store (defaultMidiFxDevice (kind));

        auto node = makeMidiFx (kind, std::make_unique<SynthInstrumentNode> (synth), controls, 120.0);
        node->prepare (48000.0, 512);
        node->setPosition (0);

        // ~0.5 s held, ~2.3 s tail: longer than the longest delay any default
        // knob can schedule.
        const auto run = runInstrumentNote (*node, 60, 48, 220);
        const std::string name (midiFxKindId (kind));

        REQUIRE_MSG (run.finite, name << " produced NaN/inf");
        REQUIRE_MSG (run.heldPeak > 0.01f, name << " is silent while the note is held");
        REQUIRE_MSG (run.tailPeak < 1.0e-4f,
                     name << " is still ringing (" << run.tailPeak << ") after the tail");
    }
}

// Chord in front of the arpeggiator, in front of PhlySynth: the arpeggiator
// gates the chord's three voices into steps, and the release reaches all of
// them (no stuck notes).
PHREE_TEST (midi_fx_chord_into_the_arp_through_phlysynth_steps_and_releases)
{
    SynthControls synth;
    synth.store (fastSynthPatch());

    ArpControls arpControls;
    ArpSettings settings;
    settings.enabled = true;
    settings.rateBeats = 1.0;   // 120 BPM: a step every 24000 samples
    settings.gate = 0.25;
    arpControls.store (settings);

    auto arp = std::make_unique<ArpInstrument> (std::make_unique<SynthInstrumentNode> (synth),
                                                arpControls, 120.0);

    MidiFxControls controls;
    controls.store (defaultMidiFxDevice (MidiFxKind::chord));

    auto node = makeMidiFx (MidiFxKind::chord, std::move (arp), controls, 120.0);
    node->prepare (48000.0, 512);
    node->setPosition (0);

    const auto run = runInstrumentNote (*node, 60, 96, 220);   // ~1 s held
    REQUIRE (run.finite);
    REQUIRE (run.heldPeak > 0.01f);

    // The gate leaves holes: some blocks inside the held note are silent and
    // others are not, which is the arpeggiator, not a held chord.
    constexpr int block = 512;
    int sounding = 0, holes = 0;

    for (int b = 0; b < 96; ++b)
    {
        float blockPeak = 0.0f;

        for (int i = 0; i < block; ++i)
            blockPeak = std::max (blockPeak,
                                  std::abs (run.mono[(std::size_t) (b * block + i)]));

        if (blockPeak > 0.01f)
            ++sounding;
        else if (blockPeak < 1.0e-4f)
            ++holes;
    }

    REQUIRE (sounding > 4);
    REQUIRE (holes > 4);
    REQUIRE (run.tailPeak < 1.0e-4f);
}

// The chord is three notes on the same engine: more voices, so more energy
// than the dry note, and still no NaN.
PHREE_TEST (midi_fx_chord_through_phlysynth_has_more_energy_than_the_dry_note)
{
    SynthControls drySynth;
    drySynth.store (fastSynthPatch());

    SynthInstrumentNode dry (drySynth);
    dry.prepare (48000.0, 512);
    dry.setPosition (0);
    const auto dryRun = runInstrumentNote (dry, 60, 48, 8);

    SynthControls chordSynth;
    chordSynth.store (fastSynthPatch());

    MidiFxControls controls;
    controls.store (defaultMidiFxDevice (MidiFxKind::chord));

    auto chord = makeMidiFx (MidiFxKind::chord, std::make_unique<SynthInstrumentNode> (chordSynth),
                             controls, 120.0);
    chord->prepare (48000.0, 512);
    chord->setPosition (0);
    const auto chordRun = runInstrumentNote (*chord, 60, 48, 220);

    REQUIRE (dryRun.heldPeak > 0.01f);
    REQUIRE (chordRun.finite);
    REQUIRE_MSG (chordRun.energy > dryRun.energy * 1.2,
                 "dry energy " << dryRun.energy << ", chord energy " << chordRun.energy);
}

// Pitch +12 semitones has to move the sounding note up exactly an octave,
// measured on the rendered audio, not on the note call.
PHREE_TEST (midi_fx_pitch_twelve_moves_phlysynth_up_an_octave)
{
    const auto patch = decodeSynth ("osc1Wave=0\nosc1Level=100\nosc2Level=0\nosc3Level=0\n"
                                    "subLevel=0\nnoiseLevel=0\nunisonCount=0\nampAttack=1\n"
                                    "ampDecay=1\nampSustain=100\nampRelease=5\n"
                                    "filterEnvAmount=0\ncutoff=18000\nresonance=0\noutput=0\n");

    const auto measure = [&patch] (float semitones)
    {
        SynthControls synth;
        synth.store (patch);

        auto device = defaultMidiFxDevice (MidiFxKind::pitch);
        device.values[0] = semitones;

        MidiFxControls controls;
        controls.store (device);

        auto node = makeMidiFx (MidiFxKind::pitch, std::make_unique<SynthInstrumentNode> (synth),
                                controls, 120.0);
        node->prepare (48000.0, 512);
        node->setPosition (0);

        return dominantFrequency (runInstrumentNote (*node, 60, 40, 4).mono, 48000.0);
    };

    const auto dry = measure (0.0f);
    const auto up = measure (12.0f);

    REQUIRE (dry > 50.0);
    REQUIRE_MSG (std::abs (up / dry - 2.0) < 0.05,
                 "dry " << dry << " Hz, +12 semitones " << up << " Hz");
}

// A project with a full eight-device chain plus the arpeggiator saves, loads
// and serialises byte-identically; a v25 file (before the chain existed) loads
// with no effects instead of failing.
PHREE_TEST (midi_fx_full_chain_and_arp_round_trip_through_the_project_file)
{
    model::Project project;
    model::UndoStack undo;
    model::Track track;
    track.id = 1;
    track.name = "chain";
    undo.execute (std::make_unique<model::AddTrack> (std::move (track)), project);

    std::vector<MidiFxDevice> devices;

    for (const auto kind : { MidiFxKind::chord, MidiFxKind::pitch, MidiFxKind::scale,
                             MidiFxKind::velocity, MidiFxKind::length, MidiFxKind::random,
                             MidiFxKind::echo, MidiFxKind::sequencer })
        devices.push_back (defaultMidiFxDevice (kind));

    devices.back().enabled = false;   // a bypassed device survives the file too
    devices.back().values[(std::size_t) seqNoteParam (3)] = 7.0f;
    devices.back().values[(std::size_t) seqOnParam (5)] = 0.0f;
    const auto chain = encodeMidiFx (devices);
    REQUIRE_EQ ((int) decodeMidiFx (chain).size(), midiFxMaxDevices);

    ArpSettings arp;
    arp.enabled = true;
    arp.rateBeats = 0.125;
    arp.octaves = 2;
    const auto arpText = encodeArp (arp);

    undo.execute (std::make_unique<model::SetTrackMidiFx> (1, chain), project);
    undo.execute (std::make_unique<model::SetTrackArp> (1, arpText), project);
    undo.execute (std::make_unique<model::SetTrackInserts> (1, std::vector<model::Insert> {
        { 1, "phly:eq3", false, "low=2\n" }, { 2, "phly:comp", false, "ratio=4\n" } }), project);

    const auto first = model::serialise (project);
    REQUIRE (first.find ("\"midiFx\"") != std::string::npos);

    // The file round trip: write, read, load, serialise again: same bytes.
    const auto dir = juce::File::getCurrentWorkingDirectory()
                         .getNonexistentChildFile ("phree-midifx-roundtrip", "", false);
    REQUIRE_MSG (dir.createDirectory(), "cannot create " << dir.getFullPathName());
    const auto file = dir.getChildFile ("chain.phd");
    REQUIRE (file.replaceWithText (juce::String (first)));

    std::string error;
    auto loaded = model::deserialise (file.loadFileAsString().toStdString(), error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE_EQ (loaded->findTrack (1)->midiFx, chain);
    REQUIRE_EQ (loaded->findTrack (1)->arp, arpText);
    REQUIRE_EQ ((int) loaded->findTrack (1)->inserts.size(), 2);
    REQUIRE_EQ (model::serialise (*loaded), first);

    // A v25 file predates the MIDI effect chain (v26): it loads, with none.
    auto legacy = first;
    const std::string currentVersion = "\"schemaVersion\": 28";
    const auto versionAt = legacy.find (currentVersion);
    REQUIRE (versionAt != std::string::npos);
    legacy.replace (versionAt, currentVersion.size(), "\"schemaVersion\": 25");

    auto oldProject = model::deserialise (legacy, error);
    REQUIRE_MSG (oldProject.has_value(), error);
    REQUIRE (oldProject->findTrack (1)->midiFx.empty());
    REQUIRE_EQ (oldProject->findTrack (1)->arp, arpText);
    REQUIRE_EQ ((int) oldProject->findTrack (1)->inserts.size(), 2);
    REQUIRE_EQ (model::serialise (*oldProject).find ("\"midiFx\""), std::string::npos);

    dir.deleteRecursively();
}

// --- Where the arpeggiator sits in the chain (v26 marker) --------------------
// The chain text holds the arpeggiator as an `arp|0|` marker line, so an effect
// stored after it processes the notes it plays and an effect stored before it
// changes what the arpeggiator receives. No marker means last, which is what
// every earlier project has.
namespace
{
    struct ChainCall
    {
        bool on = false;
        std::int64_t sample = 0;
        int pitch = 0;
        float velocity = 0.0f;
    };

    /// Records what the chain plays; these tests care about note calls, not audio.
    class ChainRecorder final : public NoteInstrument
    {
    public:
        explicit ChainRecorder (std::vector<ChainCall>& calls) : calls_ (calls) {}

        void noteOn (std::int64_t s, int p, float v) noexcept override
        {
            calls_.push_back ({ true, s, p, v });
        }

        void noteOff (std::int64_t s, int p) noexcept override
        {
            calls_.push_back ({ false, s, p, 0.0f });
        }

        void allNotesOff() noexcept override {}
        void setPosition (std::int64_t) noexcept override {}
        void prepare (double, int) override {}
        void reset() noexcept override {}
        void process (float* const*, int, int) noexcept override {}
        int latencySamples() const noexcept override { return 0; }

    private:
        std::vector<ChainCall>& calls_;
    };

    void fillControls (std::array<MidiFxControls, midiFxMaxDevices>& block,
                       const std::vector<MidiFxDevice>& devices)
    {
        for (std::size_t i = 0; i < devices.size() && i < block.size(); ++i)
            block[i].store (devices[i]);
    }

    void driveChain (NoteInstrument& node, int samples)
    {
        float left[512] {}, right[512] {};
        float* channels[] { left, right };

        for (int done = 0; done < samples; done += 512)
            node.process (channels, 2, 512);
    }

    [[nodiscard]] ArpSettings chainArp (double rateBeats)
    {
        ArpSettings settings;
        settings.enabled = true;
        settings.rateBeats = rateBeats;
        settings.gate = 1.0;
        return settings;
    }
}

PHREE_TEST (midi_fx_chain_puts_the_arp_where_its_marker_says)
{
    const auto arpSettings = chainArp (1.0);   // a step a beat: 24000 samples
    ArpControls arpControls;
    arpControls.store (arpSettings);
    const auto arpText = encodeArp (arpSettings);

    const auto onsAt = [] (const std::vector<ChainCall>& calls, std::int64_t sample)
    {
        std::vector<ChainCall> ons;

        for (const auto& call : calls)
            if (call.on && call.sample == sample)
                ons.push_back (call);

        return ons;
    };

    const std::vector<MidiFxDevice> chord { defaultMidiFxDevice (MidiFxKind::chord) };

    // Chord after the arpeggiator: every step is a three-note chord.
    std::array<MidiFxControls, midiFxMaxDevices> afterControls;
    fillControls (afterControls, chord);

    std::vector<ChainCall> afterCalls;

    {
        auto chain = buildMidiFxChain (std::make_unique<ChainRecorder> (afterCalls),
                                       encodeMidiFx (chord, 0), afterControls, arpText,
                                       arpControls, 120.0);
        chain->prepare (48000.0, 512);
        chain->setPosition (0);
        chain->noteOn (0, 60, 0.8f);
        driveChain (*chain, 3 * 24000);
    }

    REQUIRE_EQ ((int) onsAt (afterCalls, 0).size(), 3);
    REQUIRE_EQ ((int) onsAt (afterCalls, 24000).size(), 3);
    REQUIRE_EQ ((int) onsAt (afterCalls, 48000).size(), 3);

    // Chord before the arpeggiator (no marker: the arp is last): the arp plays
    // one pitch per step and cycles the chord's three notes.
    std::array<MidiFxControls, midiFxMaxDevices> beforeControls;
    fillControls (beforeControls, chord);

    std::vector<ChainCall> beforeCalls;

    {
        auto chain = buildMidiFxChain (std::make_unique<ChainRecorder> (beforeCalls),
                                       encodeMidiFx (chord), beforeControls, arpText,
                                       arpControls, 120.0);
        chain->prepare (48000.0, 512);
        chain->setPosition (0);
        chain->noteOn (0, 60, 0.8f);
        driveChain (*chain, 3 * 24000);
    }

    const auto first = onsAt (beforeCalls, 0);
    const auto second = onsAt (beforeCalls, 24000);
    const auto third = onsAt (beforeCalls, 48000);

    REQUIRE_EQ ((int) first.size(), 1);
    REQUIRE_EQ ((int) second.size(), 1);
    REQUIRE_EQ ((int) third.size(), 1);
    REQUIRE (first[0].pitch != second[0].pitch);
    REQUIRE (second[0].pitch != third[0].pitch);
    REQUIRE (first[0].pitch != third[0].pitch);
}

PHREE_TEST (midi_fx_velocity_slot_changes_the_steps_or_the_note_it_gets)
{
    const auto arpSettings = chainArp (0.5);   // a step every 12000 samples
    ArpControls arpControls;
    arpControls.store (arpSettings);
    const auto arpText = encodeArp (arpSettings);

    MidiFxDevice spread = defaultMidiFxDevice (MidiFxKind::velocity);
    spread.values[0] = 100.0f;   // gain
    spread.values[2] = 100.0f;   // spread: one random value per translation
    spread.values[3] = 1.0f;     // min
    spread.values[4] = 100.0f;   // max

    const std::vector<MidiFxDevice> devices { spread };

    const auto stepVelocities = [&] (const std::string& text)
    {
        std::array<MidiFxControls, midiFxMaxDevices> controls;
        fillControls (controls, devices);

        std::vector<ChainCall> calls;
        auto node = buildMidiFxChain (std::make_unique<ChainRecorder> (calls), text, controls,
                                      arpText, arpControls, 120.0);
        node->prepare (48000.0, 512);
        node->setPosition (0);
        node->noteOn (0, 60, 0.5f);
        driveChain (*node, 5 * 12000);

        std::vector<float> velocities;

        for (std::int64_t step = 0; step < 4; ++step)
            for (const auto& call : calls)
                if (call.on && call.sample == step * 12000)
                {
                    velocities.push_back (call.velocity);
                    break;
                }

        return velocities;
    };

    // After the arpeggiator each step is a separate translation, so the spread
    // gives every step its own velocity.
    const auto after = stepVelocities (encodeMidiFx (devices, 0));
    REQUIRE_EQ ((int) after.size(), 4);

    // Before it (no marker: the arp is last) the spread changes the one note
    // the arpeggiator receives, so every step plays that same velocity.
    const auto before = stepVelocities (encodeMidiFx (devices));
    REQUIRE_EQ ((int) before.size(), 4);

    bool afterVaries = false, beforeVaries = false;

    for (std::size_t i = 1; i < after.size(); ++i)
    {
        if (std::abs (after[i] - after[0]) > 1.0e-4f)
            afterVaries = true;

        if (std::abs (before[i] - before[0]) > 1.0e-4f)
            beforeVaries = true;
    }

    REQUIRE_MSG (afterVaries, "every step got the same velocity after the arp");
    REQUIRE_MSG (! beforeVaries, "the arp did not pass one velocity through");
}

namespace
{
    /// The first sample where a render with a second note 10 samples after the
    /// first differs from one without it: that is where the second note began.
    /// Each run gets a fresh node of the same patch.
    template <typename Node, typename Controls>
    int secondNoteOnset (const Controls& controls, int first, int second)
    {
        const auto render = [&controls, first] (int secondAt)
        {
            Node node (controls);
            node.prepare (48000.0, 512);
            node.setPosition (0);
            node.noteOn (first, 60, 0.9f);

            if (secondAt >= 0)
                node.noteOn (secondAt, 67, 0.9f);

            std::vector<float> left (512), right (512);
            float* channels[2] = { left.data(), right.data() };
            node.process (channels, 2, 512);
            return left;
        };

        const auto alone = render (-1);
        const auto both = render (second);

        for (int i = 0; i < 512; ++i)
            if (alone[(std::size_t) i] != both[(std::size_t) i])
                return i;

        return -1;
    }
}

// JUCE's Synthesiser handles an event closer than 32 samples to the last render
// boundary early unless told otherwise (AGENTS.md rule 3).
PHREE_TEST (phlysynth_second_note_in_a_block_lands_on_its_exact_sample)
{
    SynthControls controls;
    controls.store (decodeSynth (synthPresetState (0)));

    const auto onset = secondNoteOnset<SynthInstrumentNode> (controls, 100, 110);
    REQUIRE_MSG (onset >= 110 && onset < 200, "second note began at " << onset);
}

namespace
{
    int oscillatorCyclesInOneSecond (phly::synth_dsp::PolyBlepOscillator& osc, int sampleRate)
    {
        int cycles = 0;

        for (int i = 0; i < sampleRate; ++i)
        {
            (void) osc.getNextSample();
            cycles += osc.hasWrapped() ? 1 : 0;
        }

        return cycles;
    }
}

// The oscillator's default frequency is 440 Hz with no increment yet, so a first
// request for exactly 440 Hz has to take effect, and so does the same request
// after the sample rate changes.
PHREE_TEST (oscillator_plays_exactly_440_hz_and_follows_a_new_sample_rate)
{
    phly::synth_dsp::PolyBlepOscillator osc;
    osc.setSampleRate (48000.0);
    osc.setFrequency (440.0);
    osc.reset();
    REQUIRE (std::abs (oscillatorCyclesInOneSecond (osc, 48000) - 440) <= 1);

    osc.setSampleRate (96000.0);
    osc.setFrequency (440.0);
    osc.reset();
    REQUIRE (std::abs (oscillatorCyclesInOneSecond (osc, 96000) - 440) <= 1);
}

namespace
{
    std::uint64_t hashBlockBits (std::uint64_t hash, const float* left, const float* right, int numSamples) noexcept
    {
        for (int i = 0; i < numSamples; ++i)
        {
            std::uint32_t bitsL = 0, bitsR = 0;
            std::memcpy (&bitsL, &left[i], sizeof (bitsL));
            hash ^= bitsL;
            hash *= 1099511628211ull;
            std::memcpy (&bitsR, &right[i], sizeof (bitsR));
            hash ^= bitsR;
            hash *= 1099511628211ull;
        }
        return hash;
    }

    template <typename Node, typename Controls, typename DecodeFn>
    std::uint64_t renderDeviceTestHash (const std::string& patchText, DecodeFn decodeFn)
    {
        constexpr double sampleRate = 48000.0;
        constexpr int blockSize = 512;
        constexpr int totalBlocks = 28;

        Controls controls;
        controls.store (decodeFn (patchText));

        Node node (controls);
        node.prepare (sampleRate, blockSize);
        node.setPosition (0);

        std::vector<float> left ((std::size_t) blockSize, 0.0f);
        std::vector<float> right ((std::size_t) blockSize, 0.0f);
        float* channels[2] = { left.data(), right.data() };

        std::uint64_t hash = 1469598103934665603ull;
        double totalEnergy = 0.0;

        for (int block = 0; block < totalBlocks; ++block)
        {
            const auto sampleTime = (std::int64_t) block * blockSize;
            if (block == 0)
                node.noteOn (sampleTime, 48, 0.85f);
            else if (block == 4)
                node.noteOn (sampleTime, 60, 0.85f);
            else if (block == 16)
            {
                node.noteOff (sampleTime, 48);
                node.noteOff (sampleTime, 60);
            }

            std::fill (left.begin(), left.end(), 0.0f);
            std::fill (right.begin(), right.end(), 0.0f);
            node.process (channels, 2, blockSize);

            for (int i = 0; i < blockSize; ++i)
                totalEnergy += std::abs ((double) left[i]) + std::abs ((double) right[i]);

            hash = hashBlockBits (hash, left.data(), right.data(), blockSize);
        }

        REQUIRE_MSG (totalEnergy > 1.0, "rendered audio must have audible energy");
        return hash;
    }

    std::string findSynthPresetStateByName (const char* name)
    {
        const auto& list = synthPresets();
        for (std::size_t i = 0; i < list.size(); ++i)
            if (list[i].name == name)
                return synthPresetState ((int) i);
        return {};
    }
} // namespace

PHREE_TEST (phlysynth_renders_are_bit_identical)
{
    struct Pin
    {
        const char* name;
        std::uint64_t expected;
    };

    const Pin pins[] = {
        { "Dual Filter Pad", 0xda3b610925a9ea0full }, // both filters, drive, LFO
        { "Unison Stack",    0x66e7c9f26e11176dull }, // unison
        { "Glide Lead",      0xada709685a568da3ull }, // glide
        { "Down Arp",        0x90645a47a8eeda0bull }, // arp
        { "Pulse Steps",     0x4f610c987d4ac0f3ull }, // sequencer
        { "Pulse Cascade",   0xc95c23ad72e55fe9ull }  // mod matrix
    };

    for (const auto& pin : pins)
    {
        const auto state = findSynthPresetStateByName (pin.name);
        REQUIRE_MSG (! state.empty(), pin.name);
        const auto hash = renderDeviceTestHash<SynthInstrumentNode, SynthControls> (state, decodeSynth);
        if (hash != pin.expected)
            std::printf ("MISMATCH PhlySynth %s: expected 0x%016llxull, got 0x%016llxull\n",
                         pin.name, (unsigned long long) pin.expected, (unsigned long long) hash);
        REQUIRE_EQ (hash, pin.expected);
    }
}

// PhlySynth runs its filters four to an SSE register (SynthFilterDsp.h). Each
// lane has to be the scalar filter exactly: the same four outputs and the same
// state, bit for bit, with different coefficients and inputs per lane, through
// inputs loud enough to hit the saturator's clamp, and at every nonlinearity.
PHREE_TEST (synth_filter_four_lanes_match_the_scalar_filter_bit_for_bit)
{
    namespace sf = phly::core::synth_filter;

    const auto bits = [] (float value)
    {
        std::uint32_t u = 0;
        std::memcpy (&u, &value, sizeof (u));
        return u;
    };

    std::uint32_t seed = 0x2545f491u;
    const auto unit = [&seed]   // 0 .. 1
    {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return (float) (seed >> 8) / 16777216.0f;
    };

    sf::Coefficients scalarCoefficients[4];
    sf::Channel scalarState[4];
    sf::Coefficients4 coefficients {};
    sf::Channel4 state;

    const float nonlinearities[] = { 0.0f, 0.35f, 0.7f, 1.0f };
    int mismatches = 0;
    float loudest = 0.0f;

    for (int i = 0; i < 40000; ++i)
    {
        if (i % 50 == 0)
        {
            for (auto& c : scalarCoefficients)
                c = phly::filter_dsp::makeCoefficients (20.0f * std::pow (1000.0f, unit()),
                                                        0.1f + 1.3f * unit(), 48000.0);

            const auto& c = scalarCoefficients;
            coefficients = { _mm_setr_ps (c[0].k,  c[1].k,  c[2].k,  c[3].k),
                             _mm_setr_ps (c[0].a1, c[1].a1, c[2].a1, c[3].a1),
                             _mm_setr_ps (c[0].a2, c[1].a2, c[2].a2, c[3].a2),
                             _mm_setr_ps (c[0].a3, c[1].a3, c[2].a3, c[3].a3) };
        }

        const float nonlinearity = nonlinearities[(i / 1000) % 4];
        const float level = (i / 4000) % 2 == 0 ? 1.0f : 12.0f;   // 12: well past the clamp at 3

        float in[4];
        for (auto& x : in)
            x = level * (2.0f * unit() - 1.0f);

        const auto packed = sf::process4 (_mm_loadu_ps (in), state, coefficients, _mm_set1_ps (nonlinearity));

        float lp[4], hp[4], bp[4], notch[4];
        _mm_storeu_ps (lp, packed.lp);
        _mm_storeu_ps (hp, packed.hp);
        _mm_storeu_ps (bp, packed.bp);
        _mm_storeu_ps (notch, packed.notch);

        for (int lane = 0; lane < 4; ++lane)
        {
            const auto scalar = sf::process (in[lane], scalarState[lane], scalarCoefficients[lane], nonlinearity);

            if (bits (scalar.lp) != bits (lp[lane]) || bits (scalar.hp) != bits (hp[lane])
                || bits (scalar.bp) != bits (bp[lane]) || bits (scalar.notch) != bits (notch[lane])
                || bits (scalarState[lane].ic1eq) != bits (state.ic1eq[lane])
                || bits (scalarState[lane].ic2eq) != bits (state.ic2eq[lane]))
                ++mismatches;

            loudest = std::max (loudest, std::abs (scalarState[lane].ic1eq));
        }
    }

    REQUIRE_EQ (mismatches, 0);
    REQUIRE (loudest > 3.0f);   // the clamp was really reached

    // A NaN poisons the same lane, and only that lane, either way.
    float in[4] = { 0.25f, std::numeric_limits<float>::quiet_NaN(), -0.5f, 0.75f };
    const auto packed = sf::process4 (_mm_loadu_ps (in), state, coefficients, _mm_set1_ps (1.0f));
    juce::ignoreUnused (packed);

    for (int lane = 0; lane < 4; ++lane)
    {
        sf::process (in[lane], scalarState[lane], scalarCoefficients[lane], 1.0f);
        REQUIRE_EQ (std::isnan (state.ic1eq[lane]), std::isnan (scalarState[lane].ic1eq));
        REQUIRE_EQ (std::isnan (state.ic1eq[lane]), lane == 1);

        if (lane != 1)
        {
            REQUIRE_EQ (bits (state.ic1eq[lane]), bits (scalarState[lane].ic1eq));
            REQUIRE_EQ (bits (state.ic2eq[lane]), bits (scalarState[lane].ic2eq));
        }
    }
}

// PhlySynth's card (ADR 0070): Arp/Seq in the title switches the body between
// the 32 sound controls and the arp page (9 settings, 16 note / on steps), at
// one width so the chain does not move, and reports the page to its owner.
PHREE_TEST (phlysynth_card_switches_to_the_arp_page)
{
    using phree::m3::DeviceCard;
    DeviceCard card ("PhlySynth", &phree::m3::synthCardType(), false, false, false, false);

    bool reported = false;
    card.onArpPage = [&] (bool open) { reported = open; };
    card.showPresetButtons();
    card.showArpPage (phree::m3::synthCardArpFrom, phree::m3::synthCardStepsFrom, false);

    const int body = card.preferredBodyHeight();
    const int width = card.widthFor (body);
    card.setSize (width, DeviceCard::titleHeight + body);

    juce::TextButton* arp = nullptr;
    const auto visibleCells = [&]
    {
        int count = 0;
        for (auto* child : card.getChildren())
        {
            if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr
                && button->getButtonText() == "Arp/Seq")
                arp = button;

            if (child->isVisible() && dynamic_cast<juce::Button*> (child) == nullptr
                && dynamic_cast<juce::Label*> (child) == nullptr)
            {
                REQUIRE (card.getLocalBounds().contains (child->getBounds()));
                ++count;
            }
        }
        return count;
    };

    REQUIRE_EQ (visibleCells(), phree::m3::synthCardArpFrom);
    REQUIRE (arp != nullptr);

    arp->onClick();   // synchronous: triggerClick posts to the message loop

    REQUIRE (reported);
    REQUIRE_EQ (visibleCells(), phree::m3::synthCardStepsFrom - phree::m3::synthCardArpFrom + 2 * 16);
    REQUIRE_EQ (card.widthFor (body), width);

    arp->onClick();   // synchronous: triggerClick posts to the message loop
    REQUIRE (! reported);
    REQUIRE_EQ (visibleCells(), phree::m3::synthCardArpFrom);
}

// A narrow device card (four knobs and the Preset chip) still shows its
// name: the card grows to fit the title bar.
PHREE_TEST (device_card_title_is_never_squeezed_out)
{
    // Every stock effect card as the Device view builds it: Preset and
    // Random chips, the move arrows, the close button. The name must fit
    // inside the label's own border, which is where the label draws it.
    using phree::m3::DeviceCard;
    PhlyRack rack;
    model::InsertId id = 1;

    for (const auto& type : phlyDeviceTypes())
    {
        auto* module = rack.moduleFor ({ id++, phlyKey (type.typeId), false, "" });
        REQUIRE (module != nullptr);

        const auto name = type.displayName;
        DeviceCard card (name, &module->getType(), false, false, true, true);
        card.onPresetMenu = [] {};
        card.onRandom = [] {};
        card.showPresetButton();
        card.showRandomButton();
        const int body = card.preferredBodyHeight();
        card.setSize (card.widthFor (body), DeviceCard::titleHeight + body);

        bool found = false;

        for (auto* child : card.getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child); label != nullptr && label->getText() == name)
            {
                found = true;
                const auto needed = juce::GlyphArrangement::getStringWidthInt (label->getFont(), name)
                                  + label->getBorderSize().getLeftAndRight();
                REQUIRE_MSG (label->getWidth() >= needed,
                             name << ": title " << label->getWidth() << " px, needs " << needed);
            }

        REQUIRE_MSG (found, name);
    }
}

// RANDOM on a stock effect: seeded, every value legal, output and mix kept.
PHREE_TEST (effect_random_state_is_legal_and_keeps_the_level)
{
    for (const auto& type : phlyDeviceTypes())
    {
        PhlyRack rack;
        if (! phlyCanRandomize (type))
            continue;   // no Random on the card either

        auto* module = rack.moduleFor ({ (model::InsertId) 1, phlyKey (type.typeId), false, "" });
        REQUIRE (module != nullptr);

        std::vector<float> current;
        for (int p = 0; p < module->getNumParams(); ++p)
            current.push_back (module->getBaseParam (p));

        const auto a = phlyRandomState (module->getType(), current, 42);
        REQUIRE (a == phlyRandomState (module->getType(), current, 42));
        // One switch can land the same way twice; some other seed must differ.
        bool differs = false;
        for (juce::int64 seed = 43; seed < 51 && ! differs; ++seed)
            differs = a != phlyRandomState (module->getType(), current, seed);
        REQUIRE_MSG (differs, type.typeId);

        applyPhlyState (*module, a);

        for (int p = 0; p < module->getNumParams(); ++p)
        {
            const auto& param = module->getType().params[(std::size_t) p];
            const auto v = module->getBaseParam (p);
            REQUIRE (v >= param.range.start && v <= param.range.end);

            if (param.id == "output" || param.id == "mix")
                REQUIRE_EQ (v, current[(std::size_t) p]);
        }
    }
}

// The sequencer card's arrows step its factory patterns, and only SHIFT+arrow
// moves the card in the chain. juce::Button fires clicked (modifiers) and then
// the plain onClick, so one press must not do both: with both handlers wired a
// plain arrow click stepped the bank and reordered the chain at the same time.

// The sequencer card's arrows carry one modifier-aware click: a plain click
// steps the factory bank, SHIFT+arrow moves the card in the chain. juce::Button
// also runs the plain onClick after that callback, and the arrows used to carry
// the chain-move handler there, so one plain click stepped the bank and moved
// the card at once. The plain path must stay empty.
PHREE_TEST (sequencer_card_arrows_do_not_also_move_the_chain)
{
    const auto& type = midiFxDeviceType (MidiFxKind::sequencer);
    REQUIRE (type.typeId == "midifx-seq");

    // Second in the chain: it can move right, not left.
    DeviceCard card (type.displayName, &type, false, false, false, true);
    bool moved = false;

    card.onPresetStep = [] (int) {};
    card.onLeft = [&] { moved = true; };
    card.onRight = [&] { moved = true; };
    card.showPresetArrows();

    juce::Button* previous = nullptr;
    juce::Button* next = nullptr;

    for (auto* child : card.getChildren())
        if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr)
        {
            if (button->getTooltip().startsWith ("Previous preset"))
                previous = button;

            if (button->getTooltip().startsWith ("Next preset"))
                next = button;
        }

    REQUIRE (previous != nullptr);
    REQUIRE (next != nullptr);
    REQUIRE (previous->onClick == nullptr);
    REQUIRE (next->onClick == nullptr);

    // What juce::Button delivers after clicked (modifiers); the modifier
    // callback itself needs the real keyboard state.
    if (next->onClick != nullptr)
        next->onClick();

    REQUIRE (! moved);
}
