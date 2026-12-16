// PhlySynth factory presets, ported from PhlyAudio (AGPLv3, same author;
// plugins/PhlySynth/Source/PhlySynthPresets.cpp). Only the values are kept:
// PhreeDaw stores a synth patch as "id=value" text, not an APVTS state.
#include "SynthPresets.h"

#include <algorithm>

#include <SynthEngine.h>
#include <SynthRandomizer.h>

#include <utility>

namespace phree::m3
{

namespace
{
    using Values = std::map<juce::String, float>;

    SynthPreset makeFactory (juce::String name, Values values, juce::String category = {})
    {
        return { std::move (name), std::move (category), std::move (values) };
    }

    // "Surprise Me": seeded, so a preset always sounds the same.
    SynthPreset makeSurprise (juce::String name, int seed, float outputDb)
    {
        juce::Random random (seed);
        auto values = phly::core::SynthRandomizer::generate (
            phly::core::SynthEngine::getParamType(), {},
            phly::core::SynthRandomizer::Mode::randomize, 1.0f, random);
        values["output"] = outputDb;
        return { std::move (name), "Surprise Me", std::move (values) };
    }

    std::vector<SynthPreset> build()
    {
    return {
        //--- Init -----------------------------------------------------------------
        makeFactory ("Init", {}),

        //--- Analog Core (v0.2) ---------------------------------------------------
        makeFactory ("Triple Saw", {
            { "osc1Level", 80.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 60.0f },
            { "osc3Tune", -7.0f }, { "osc3Level", 55.0f },
            { "cutoff", 4200.0f }, { "resonance", 15.0f }, { "filterEnvAmount", 1.0f },
            { "filterDrive", 18.0f },
            { "filterBOn", 1.0f }, { "filterBCutoff", 5200.0f }, { "filterBResonance", 8.0f },
            { "filterBMode", 1.0f }, { "filterRouting", 1.0f },
            { "ampAttack", 20.0f }, { "ampDecay", 800.0f }, { "ampSustain", 75.0f },
            { "ampRelease", 600.0f }, { "output", -1.6f }
        }, "Analog Core"),

        makeFactory ("Sub Bass", {
            { "osc1Octave", -1.0f }, { "osc1Level", 70.0f }, { "osc2Level", 0.0f },
            { "subLevel", 70.0f }, { "subWave", 1.0f }, { "subOctave", 0.0f },
            { "cutoff", 300.0f }, { "resonance", 16.0f }, { "filterEnvAmount", 1.4f },
            { "filterDecay", 420.0f }, { "filterSustain", 18.0f }, { "filterRelease", 260.0f },
            { "ampAttack", 4.0f }, { "ampDecay", 650.0f }, { "ampSustain", 88.0f },
            { "ampRelease", 240.0f }, { "output", -7.1f }
        }, "Analog Core"),

        makeFactory ("Dual Filter Pad", {
            { "osc1Level", 70.0f }, { "osc2Tune", 9.0f }, { "osc2Level", 60.0f },
            { "osc3Wave", 1.0f }, { "osc3Tune", -9.0f }, { "osc3Level", 40.0f },
            { "cutoff", 1800.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.8f },
            { "filterDrive", 12.0f },
            { "filterBOn", 1.0f }, { "filterBCutoff", 6000.0f }, { "filterBResonance", 24.0f },
            { "filterBMode", 2.0f }, { "filterBEnvAmount", 0.6f }, { "filterRouting", 1.0f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f },
            { "filterSustain", 65.0f }, { "filterRelease", 2600.0f },
            { "ampAttack", 900.0f }, { "ampDecay", 1400.0f }, { "ampSustain", 84.0f },
            { "ampRelease", 2600.0f },
            { "lfoRate", 0.28f }, { "lfoToCutoff", 0.45f }, { "output", -0.5f }
        }, "Analog Core"),

        makeFactory ("Notch Motion", {
            { "osc1Level", 80.0f }, { "osc2Tune", -12.0f }, { "osc2Level", 55.0f },
            { "osc3Tune", 12.0f }, { "osc3Level", 45.0f },
            { "cutoff", 7000.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 0.4f },
            { "filterBOn", 1.0f }, { "filterBCutoff", 1400.0f }, { "filterBResonance", 32.0f },
            { "filterBMode", 3.0f }, { "filterBEnvAmount", 1.6f }, { "filterRouting", 0.0f },
            { "filterDecay", 900.0f }, { "filterSustain", 40.0f }, { "filterRelease", 700.0f },
            { "ampAttack", 30.0f }, { "ampDecay", 900.0f }, { "ampSustain", 78.0f },
            { "ampRelease", 800.0f }, { "lfoRate", 0.42f }, { "lfoToCutoff", 0.8f },
            { "output", -8.0f }
        }, "Analog Core"),

        //--- v0.2b: unison, mono/legato, mod matrisi, karakter ----------------
        makeFactory ("Unison Stack", {
            { "osc1Level", 82.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 58.0f },
            { "osc3Tune", -7.0f }, { "osc3Level", 48.0f },
            { "cutoff", 5200.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 0.7f },
            { "ampAttack", 18.0f }, { "ampDecay", 750.0f }, { "ampSustain", 80.0f },
            { "ampRelease", 700.0f }, { "unisonCount", 3.0f }, { "unisonDetune", 18.0f },
            { "drift", 12.0f }, { "output", -8.0f }
        }, "Analog Core"),

        makeFactory ("Mono Legato Lead", {
            { "osc1Level", 86.0f }, { "osc2Tune", 12.0f }, { "osc2Level", 48.0f },
            { "cutoff", 3300.0f }, { "resonance", 18.0f }, { "filterEnvAmount", 1.2f },
            { "filterDecay", 420.0f }, { "filterSustain", 45.0f }, { "filterRelease", 350.0f },
            { "ampAttack", 8.0f }, { "ampDecay", 500.0f }, { "ampSustain", 82.0f },
            { "ampRelease", 420.0f }, { "glide", 90.0f }, { "voiceMode", 2.0f },
            { "unisonCount", 1.0f }, { "unisonDetune", 8.0f }, { "drift", 6.0f },
            { "output", -2.0f }
        }, "Analog Core"),

        makeFactory ("Mono Bass", {
            { "osc1Octave", -1.0f }, { "osc1Level", 90.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 4.0f }, { "osc2Level", 38.0f },
            { "subLevel", 28.0f },
            { "cutoff", 460.0f }, { "resonance", 28.0f }, { "filterEnvAmount", 2.2f },
            { "filterAttack", 1.0f }, { "filterDecay", 320.0f }, { "filterSustain", 12.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 3.0f }, { "ampDecay", 420.0f },
            { "ampSustain", 86.0f }, { "ampRelease", 220.0f }, { "glide", 28.0f },
            { "voiceMode", 1.0f }, { "unisonCount", 1.0f }, { "unisonDetune", 6.0f },
            { "drift", 9.0f }, { "output", -4.0f }
        }, "Analog Core"),

        makeFactory ("Sync Lead", {
            { "osc1Wave", 2.0f }, { "osc1Level", 82.0f },
            { "osc2Wave", 2.0f }, { "osc2Tune", 19.0f }, { "osc2Level", 46.0f },
            { "syncOsc2", 1.0f },
            { "cutoff", 4600.0f }, { "resonance", 16.0f }, { "filterEnvAmount", 1.6f },
            { "filterDecay", 380.0f }, { "filterSustain", 35.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 4.0f }, { "ampDecay", 420.0f }, { "ampSustain", 76.0f },
            { "ampRelease", 300.0f }, { "drift", 7.0f }, { "output", -7.0f }
        }, "Analog Core"),

        makeFactory ("Ring Motion", {
            { "osc1Wave", 2.0f }, { "osc1Level", 34.0f },
            { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 0.0f },
            { "ringMod", 68.0f }, { "cutoff", 5400.0f }, { "resonance", 12.0f },
            { "filterEnvAmount", 0.8f }, { "ampAttack", 12.0f }, { "ampDecay", 900.0f },
            { "ampSustain", 74.0f }, { "ampRelease", 700.0f },
            { "lfo2Rate", 0.35f }, { "mod1Source", 2.0f }, { "mod1Dest", 10.0f },
            { "mod1Amount", 35.0f }, { "output", -1.3f }
        }, "Analog Core"),

        makeFactory ("LFO2 Pad", {
            { "osc1Level", 72.0f }, { "osc2Tune", -9.0f }, { "osc2Level", 54.0f },
            { "osc3Wave", 1.0f }, { "osc3Tune", 9.0f }, { "osc3Level", 36.0f },
            { "cutoff", 2300.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.8f },
            { "filterAttack", 900.0f }, { "filterDecay", 1600.0f },
            { "filterSustain", 62.0f }, { "filterRelease", 2400.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1600.0f },
            { "ampSustain", 82.0f }, { "ampRelease", 2800.0f },
            { "lfo2Rate", 0.18f }, { "lfo2Fade", 800.0f },
            { "mod1Source", 2.0f }, { "mod1Dest", 10.0f }, { "mod1Amount", 42.0f },
            { "mod2Source", 2.0f }, { "mod2Dest", 14.0f }, { "mod2Amount", 20.0f },
            { "output", -5.6f }
        }, "Analog Core"),

        makeFactory ("Velocity Morph", {
            { "osc1Wave", 2.0f }, { "osc1Level", 82.0f },
            { "osc2Tune", -12.0f }, { "osc2Level", 42.0f },
            { "cutoff", 720.0f }, { "resonance", 24.0f }, { "filterEnvAmount", 1.0f },
            { "filterDecay", 520.0f }, { "filterSustain", 48.0f }, { "filterRelease", 380.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 650.0f }, { "ampSustain", 70.0f },
            { "ampRelease", 420.0f }, { "mod1Source", 6.0f }, { "mod1Dest", 10.0f },
            { "mod1Amount", 70.0f }, { "output", -6.0f }
        }, "Analog Core"),

        makeFactory ("Drift Pad", {
            { "osc1Level", 66.0f }, { "osc2Tune", 9.0f }, { "osc2Level", 54.0f },
            { "osc3Tune", -9.0f }, { "osc3Level", 46.0f },
            { "cutoff", 3000.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 0.6f },
            { "ampAttack", 1400.0f }, { "ampDecay", 1800.0f }, { "ampSustain", 82.0f },
            { "ampRelease", 3200.0f }, { "lfoRate", 0.2f }, { "lfoToCutoff", 0.4f },
            { "unisonCount", 3.0f }, { "unisonDetune", 22.0f }, { "drift", 35.0f },
            { "output", -6.4f }
        }, "Analog Core"),

        //--- Klasikler (v0.1) -----------------------------------------------------
        makeFactory ("Warm Saw", {
            { "cutoff", 4200.0f }, { "filterEnvAmount", 1.2f }
        }, "Classics"),

        makeFactory ("Detuned Wide", {
            { "osc2Tune", 14.0f }, { "osc2Level", 70.0f },
            { "cutoff", 7500.0f }, { "resonance", 10.0f }, { "output", -5.0f }
        }, "Classics"),

        makeFactory ("Pluck", {
            { "ampAttack", 1.0f }, { "ampDecay", 250.0f }, { "ampSustain", 0.0f }, { "ampRelease", 250.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 0.0f }, { "filterRelease", 200.0f },
            { "filterEnvAmount", 3.0f }, { "cutoff", 900.0f }, { "resonance", 25.0f }, { "output", 1.0f }
        }, "Classics"),

        makeFactory ("Acid", {
            { "osc1Wave", 3.0f }, { "osc1Width", 32.0f }, { "osc2Level", 0.0f },
            { "cutoff", 300.0f }, { "resonance", 58.0f }, { "filterEnvAmount", 4.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 200.0f }, { "filterSustain", 0.0f }, { "filterRelease", 180.0f },
            { "ampDecay", 280.0f }, { "ampSustain", 35.0f }, { "ampRelease", 180.0f },
            { "glide", 60.0f }, { "output", -4.0f }
        }, "Classics"),

        makeFactory ("Pad", {
            { "ampAttack", 900.0f }, { "ampDecay", 1200.0f }, { "ampSustain", 80.0f }, { "ampRelease", 2500.0f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1500.0f }, { "filterSustain", 60.0f }, { "filterRelease", 2500.0f },
            { "cutoff", 2200.0f }, { "filterEnvAmount", 1.2f },
            { "osc2Tune", -9.0f }, { "lfoRate", 0.4f }, { "lfoToCutoff", 0.6f }, { "output", -7.0f }
        }, "Classics"),

        makeFactory ("Bass", {
            { "osc1Octave", -1.0f }, { "osc2Wave", 3.0f }, { "osc2Octave", -1.0f },
            { "osc2Tune", 4.0f }, { "osc2Level", 45.0f },
            { "cutoff", 420.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 2.5f },
            { "filterDecay", 300.0f }, { "filterSustain", 10.0f }, { "filterRelease", 200.0f },
            { "ampDecay", 400.0f }, { "ampSustain", 70.0f }, { "ampRelease", 200.0f },
            { "output", -7.0f }
        }, "Classics"),

        makeFactory ("Soft Keys", {
            { "osc1Wave", 0.0f }, { "osc1Level", 70.0f },
            { "osc2Wave", 1.0f }, { "osc2Tune", 7.0f },
            { "cutoff", 4500.0f }, { "resonance", 5.0f }, { "filterEnvAmount", 0.8f },
            { "ampAttack", 5.0f }, { "ampDecay", 800.0f }, { "ampSustain", 50.0f }, { "ampRelease", 900.0f },
            { "output", -5.0f }
        }, "Classics"),

        //--- Bass -----------------------------------------------------------------
        makeFactory ("Deep Sub", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 100.0f }, { "osc2Level", 0.0f },
            { "cutoff", 220.0f }, { "resonance", 8.0f }, { "filterEnvAmount", 1.0f },
            { "filterDecay", 300.0f }, { "filterSustain", 20.0f }, { "filterRelease", 250.0f },
            { "ampAttack", 8.0f }, { "ampDecay", 600.0f }, { "ampSustain", 85.0f }, { "ampRelease", 300.0f },
            { "glide", 25.0f }, { "output", -5.4f }
        }, "Bass"),

        makeFactory ("Reese Bass", {
            { "osc1Octave", -1.0f }, { "osc1Level", 80.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", -18.0f }, { "osc2Level", 75.0f },
            { "cutoff", 650.0f }, { "resonance", 22.0f }, { "filterEnvAmount", 1.4f },
            { "filterDecay", 600.0f }, { "filterSustain", 35.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 800.0f }, { "ampSustain", 88.0f }, { "ampRelease", 350.0f },
            { "lfoRate", 0.22f }, { "lfoToCutoff", 0.35f }, { "output", -8.8f }
        }, "Bass"),

        makeFactory ("Rubber Bass", {
            { "osc1Wave", 3.0f }, { "osc1Octave", -1.0f }, { "osc1Width", 38.0f }, { "osc1Level", 90.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 5.0f }, { "osc2Level", 35.0f },
            { "cutoff", 330.0f }, { "resonance", 38.0f }, { "filterEnvAmount", 3.2f },
            { "filterAttack", 1.0f }, { "filterDecay", 260.0f }, { "filterSustain", 5.0f }, { "filterRelease", 200.0f },
            { "ampAttack", 2.0f }, { "ampDecay", 380.0f }, { "ampSustain", 62.0f }, { "ampRelease", 180.0f },
            { "output", -8.4f }
        }, "Bass"),

        makeFactory ("Growl Bass", {
            { "osc1Octave", -1.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", -8.0f },
            { "osc2Width", 32.0f }, { "osc2Level", 65.0f },
            { "noiseLevel", 4.0f },
            { "cutoff", 300.0f }, { "resonance", 42.0f }, { "filterEnvAmount", 2.8f },
            { "filterAttack", 1.0f }, { "filterDecay", 400.0f }, { "filterSustain", 10.0f }, { "filterRelease", 250.0f },
            { "ampAttack", 2.0f }, { "ampDecay", 600.0f }, { "ampSustain", 80.0f }, { "ampRelease", 220.0f },
            { "lfoWave", 1.0f }, { "lfoRate", 6.5f }, { "lfoToCutoff", 0.7f },
            { "output", -9.0f }
        }, "Bass"),

        makeFactory ("Pick Bass", {
            { "osc1Octave", -1.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 12.0f },
            { "osc2Width", 28.0f }, { "osc2Level", 45.0f },
            { "noiseLevel", 2.0f },
            { "cutoff", 750.0f }, { "resonance", 16.0f }, { "filterEnvAmount", 2.6f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 0.0f }, { "filterRelease", 150.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 320.0f }, { "ampSustain", 55.0f }, { "ampRelease", 160.0f },
            { "output", -6.4f }
        }, "Bass"),

        makeFactory ("Wobble Bass", {
            { "osc1Octave", -1.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 6.0f }, { "osc2Level", 50.0f },
            { "cutoff", 320.0f }, { "resonance", 40.0f }, { "filterEnvAmount", 1.8f },
            { "filterDecay", 500.0f }, { "filterSustain", 40.0f }, { "filterRelease", 250.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 500.0f }, { "ampSustain", 92.0f }, { "ampRelease", 220.0f },
            { "lfoWave", 3.0f }, { "lfoRate", 2.8f }, { "lfoToCutoff", 1.4f }, { "output", -9.5f }
        }, "Bass"),

        //--- Lead -----------------------------------------------------------------
        makeFactory ("Saw Lead", {
            { "osc1Level", 90.0f }, { "osc2Tune", 12.0f }, { "osc2Level", 60.0f },
            { "cutoff", 5200.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.2f },
            { "filterDecay", 400.0f }, { "filterSustain", 40.0f }, { "filterRelease", 350.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 350.0f },
            { "glide", 20.0f }, { "output", -5.0f }
        }, "Lead"),

        makeFactory ("Square Lead", {
            { "osc1Wave", 3.0f }, { "osc1Width", 50.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Width", 30.0f }, { "osc2Tune", -7.0f }, { "osc2Level", 45.0f },
            { "cutoff", 4200.0f }, { "resonance", 22.0f }, { "filterEnvAmount", 1.6f },
            { "filterDecay", 350.0f }, { "filterSustain", 35.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 8.0f }, { "ampDecay", 300.0f }, { "ampSustain", 72.0f }, { "ampRelease", 260.0f },
            { "output", -10.5f }
        }, "Lead"),

        makeFactory ("Octave Lead", {
            { "osc1Level", 90.0f },
            { "osc2Octave", 1.0f }, { "osc2Tune", 3.0f }, { "osc2Level", 40.0f },
            { "cutoff", 6000.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 1.0f },
            { "filterDecay", 400.0f }, { "filterSustain", 50.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 400.0f }, { "ampSustain", 72.0f }, { "ampRelease", 300.0f },
            { "output", -6.0f }
        }, "Lead"),

        makeFactory ("Portamento Lead", {
            { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Width", 40.0f }, { "osc2Tune", -12.0f }, { "osc2Level", 40.0f },
            { "cutoff", 3200.0f }, { "resonance", 28.0f }, { "filterEnvAmount", 1.8f },
            { "filterDecay", 500.0f }, { "filterSustain", 45.0f }, { "filterRelease", 400.0f },
            { "ampAttack", 10.0f }, { "ampDecay", 600.0f }, { "ampSustain", 82.0f }, { "ampRelease", 400.0f },
            { "glide", 220.0f }, { "output", -7.4f }
        }, "Lead"),

        makeFactory ("Screamer", {
            { "osc1Level", 90.0f }, { "osc2Tune", 25.0f }, { "osc2Level", 70.0f },
            { "cutoff", 7200.0f }, { "resonance", 42.0f }, { "filterEnvAmount", 2.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 300.0f }, { "filterSustain", 50.0f }, { "filterRelease", 250.0f },
            { "ampAttack", 2.0f }, { "ampDecay", 300.0f }, { "ampSustain", 85.0f }, { "ampRelease", 250.0f },
            { "lfoRate", 5.6f }, { "lfoToPitch", 0.15f }, { "output", -6.0f }
        }, "Lead"),

        makeFactory ("Whistle Lead", {
            { "osc1Wave", 0.0f }, { "osc1Level", 90.0f },
            { "osc2Wave", 0.0f }, { "osc2Tune", 4.0f }, { "osc2Level", 30.0f },
            { "cutoff", 9000.0f }, { "resonance", 5.0f }, { "filterEnvAmount", 0.5f },
            { "filterAttack", 20.0f }, { "filterDecay", 400.0f }, { "filterSustain", 60.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 60.0f }, { "ampDecay", 400.0f }, { "ampSustain", 85.0f }, { "ampRelease", 300.0f },
            { "lfoRate", 5.8f }, { "lfoToPitch", 0.25f },
            { "glide", 120.0f }, { "output", -8.8f }
        }, "Lead"),

        makeFactory ("Pulse Lead", {
            { "osc1Wave", 3.0f }, { "osc1Width", 20.0f }, { "osc1Level", 90.0f },
            { "osc2Wave", 3.0f }, { "osc2Width", 65.0f }, { "osc2Tune", -7.0f }, { "osc2Level", 50.0f },
            { "cutoff", 5000.0f }, { "resonance", 25.0f }, { "filterEnvAmount", 1.4f },
            { "filterAttack", 1.0f }, { "filterDecay", 250.0f }, { "filterSustain", 40.0f }, { "filterRelease", 200.0f },
            { "ampAttack", 3.0f }, { "ampDecay", 250.0f }, { "ampSustain", 70.0f }, { "ampRelease", 200.0f },
            { "output", -11.0f }
        }, "Lead"),

        makeFactory ("Hard Lead", {
            { "osc1Level", 90.0f },
            { "osc2Wave", 3.0f }, { "osc2Tune", 35.0f }, { "osc2Width", 45.0f }, { "osc2Level", 60.0f },
            { "cutoff", 2600.0f }, { "resonance", 45.0f }, { "filterEnvAmount", 2.4f },
            { "filterAttack", 1.0f }, { "filterDecay", 300.0f }, { "filterSustain", 45.0f }, { "filterRelease", 200.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 300.0f }, { "ampSustain", 82.0f }, { "ampRelease", 200.0f },
            { "output", -9.4f }
        }, "Lead"),

        //--- Pad ------------------------------------------------------------------
        makeFactory ("Warm Pad", {
            { "osc1Level", 75.0f }, { "osc2Tune", -12.0f }, { "osc2Level", 65.0f },
            { "cutoff", 1800.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 1500.0f }, { "filterDecay", 2000.0f }, { "filterSustain", 60.0f }, { "filterRelease", 3000.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 85.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.25f }, { "lfoToCutoff", 0.4f }, { "output", -8.0f }
        }, "Pad"),

        makeFactory ("Glass Pad", {
            { "osc1Wave", 0.0f }, { "osc1Level", 80.0f },
            { "osc2Wave", 1.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 5.0f }, { "osc2Level", 45.0f },
            { "cutoff", 7000.0f }, { "resonance", 8.0f }, { "filterEnvAmount", 0.8f },
            { "filterAttack", 1000.0f }, { "filterDecay", 1500.0f }, { "filterSustain", 55.0f }, { "filterRelease", 2500.0f },
            { "ampAttack", 800.0f }, { "ampDecay", 1200.0f }, { "ampSustain", 80.0f }, { "ampRelease", 2500.0f },
            { "lfoRate", 0.35f }, { "lfoToCutoff", 0.5f }, { "output", -7.0f }
        }, "Pad"),

        makeFactory ("String Pad", {
            { "osc1Level", 80.0f }, { "osc2Tune", 9.0f }, { "osc2Level", 70.0f },
            { "cutoff", 3000.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 800.0f }, { "filterDecay", 1200.0f }, { "filterSustain", 60.0f }, { "filterRelease", 1800.0f },
            { "ampAttack", 600.0f }, { "ampDecay", 1000.0f }, { "ampSustain", 82.0f }, { "ampRelease", 1800.0f },
            { "lfoWave", 1.0f }, { "lfoRate", 0.5f }, { "lfoToCutoff", 0.3f }, { "output", -8.0f }
        }, "Pad"),

        makeFactory ("Choir Pad", {
            { "osc1Wave", 1.0f }, { "osc1Level", 85.0f },
            { "osc2Tune", -10.0f }, { "osc2Level", 40.0f },
            { "noiseLevel", 2.0f },
            { "cutoff", 2200.0f }, { "resonance", 15.0f }, { "filterEnvAmount", 0.8f },
            { "filterAttack", 1500.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 60.0f }, { "filterRelease", 3000.0f },
            { "ampAttack", 1500.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 85.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.2f }, { "lfoToCutoff", 0.35f }, { "output", -7.0f }
        }, "Pad"),

        makeFactory ("Drone Pad", {
            { "osc1Octave", -1.0f }, { "osc1Level", 80.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f },
            { "osc2Width", 45.0f }, { "osc2Level", 55.0f },
            { "cutoff", 900.0f }, { "resonance", 24.0f }, { "filterEnvAmount", 0.6f },
            { "filterAttack", 2500.0f }, { "filterDecay", 3000.0f }, { "filterSustain", 70.0f }, { "filterRelease", 5000.0f },
            { "ampAttack", 2500.0f }, { "ampDecay", 2000.0f }, { "ampSustain", 90.0f }, { "ampRelease", 5000.0f },
            { "lfoRate", 0.08f }, { "lfoToCutoff", 0.8f }, { "output", -9.0f }
        }, "Pad"),

        makeFactory ("Shimmer Pad", {
            { "osc1Wave", 0.0f }, { "osc1Octave", 1.0f }, { "osc1Level", 60.0f },
            { "osc2Wave", 1.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 8.0f }, { "osc2Level", 55.0f },
            { "noiseLevel", 1.0f },
            { "cutoff", 9000.0f }, { "resonance", 5.0f }, { "filterEnvAmount", 0.5f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1500.0f }, { "filterSustain", 60.0f }, { "filterRelease", 3000.0f },
            { "ampAttack", 1000.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 78.0f }, { "ampRelease", 3500.0f },
            { "lfoRate", 0.45f }, { "lfoToCutoff", 0.7f }, { "output", -5.8f }
        }, "Pad"),

        makeFactory ("Dark Pad", {
            { "osc1Octave", -1.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", -10.0f },
            { "osc2Width", 38.0f }, { "osc2Level", 55.0f },
            { "cutoff", 700.0f }, { "resonance", 18.0f }, { "filterEnvAmount", 0.8f },
            { "filterAttack", 1800.0f }, { "filterDecay", 2000.0f }, { "filterSustain", 65.0f }, { "filterRelease", 4000.0f },
            { "ampAttack", 1800.0f }, { "ampDecay", 1600.0f }, { "ampSustain", 82.0f }, { "ampRelease", 4000.0f },
            { "lfoWave", 1.0f }, { "lfoRate", 0.15f }, { "lfoToCutoff", 0.3f }, { "output", -8.0f }
        }, "Pad"),

        makeFactory ("Motion Pad", {
            { "osc1Level", 80.0f }, { "osc2Tune", 15.0f }, { "osc2Level", 70.0f },
            { "cutoff", 2600.0f }, { "resonance", 22.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 1000.0f }, { "filterDecay", 1200.0f }, { "filterSustain", 60.0f }, { "filterRelease", 2600.0f },
            { "ampAttack", 900.0f }, { "ampDecay", 1200.0f }, { "ampSustain", 80.0f }, { "ampRelease", 2600.0f },
            { "lfoWave", 1.0f }, { "lfoRate", 0.65f }, { "lfoToCutoff", 1.2f }, { "output", -8.0f }
        }, "Pad"),

        //--- Keys -----------------------------------------------------------------
        makeFactory ("Bell Keys", {
            { "osc1Wave", 0.0f }, { "osc1Level", 75.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 3.0f }, { "osc2Level", 55.0f },
            { "cutoff", 8000.0f }, { "resonance", 5.0f }, { "filterEnvAmount", 0.5f },
            { "filterAttack", 1.0f }, { "filterDecay", 900.0f }, { "filterSustain", 20.0f }, { "filterRelease", 1000.0f },
            { "ampAttack", 2.0f }, { "ampDecay", 900.0f }, { "ampSustain", 30.0f }, { "ampRelease", 1200.0f },
            { "output", -5.0f }
        }, "Keys"),

        makeFactory ("Organ Keys", {
            { "osc1Wave", 3.0f }, { "osc1Width", 50.0f }, { "osc1Level", 70.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f }, { "osc2Level", 50.0f },
            { "cutoff", 5000.0f }, { "resonance", 8.0f }, { "filterEnvAmount", 0.6f },
            { "filterAttack", 1.0f }, { "filterDecay", 100.0f }, { "filterSustain", 95.0f }, { "filterRelease", 150.0f },
            { "ampAttack", 3.0f }, { "ampDecay", 100.0f }, { "ampSustain", 95.0f }, { "ampRelease", 150.0f },
            { "lfoRate", 6.0f }, { "lfoToCutoff", 0.15f }, { "output", -9.7f }
        }, "Keys"),

        makeFactory ("Clav Keys", {
            { "osc1Wave", 3.0f }, { "osc1Width", 15.0f }, { "osc1Level", 90.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", -5.0f },
            { "osc2Width", 32.0f }, { "osc2Level", 40.0f },
            { "cutoff", 3500.0f }, { "resonance", 30.0f }, { "filterEnvAmount", 2.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 200.0f }, { "filterSustain", 10.0f }, { "filterRelease", 180.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 300.0f }, { "ampSustain", 45.0f }, { "ampRelease", 200.0f },
            { "output", -10.8f }
        }, "Keys"),

        makeFactory ("Electric Keys", {
            { "osc1Wave", 1.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 5.0f }, { "osc2Level", 35.0f },
            { "cutoff", 4000.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 30.0f }, { "filterRelease", 700.0f },
            { "ampAttack", 2.0f }, { "ampDecay", 900.0f }, { "ampSustain", 45.0f }, { "ampRelease", 800.0f },
            { "output", -3.3f }
        }, "Keys"),

        makeFactory ("Toy Piano", {
            { "osc1Wave", 0.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", -7.0f }, { "osc2Level", 40.0f },
            { "cutoff", 7000.0f }, { "resonance", 5.0f }, { "filterEnvAmount", 0.5f },
            { "filterAttack", 1.0f }, { "filterDecay", 300.0f }, { "filterSustain", 0.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 350.0f }, { "ampSustain", 15.0f }, { "ampRelease", 400.0f },
            { "output", 1.1f }
        }, "Keys"),

        makeFactory ("Music Box", {
            { "osc1Wave", 0.0f }, { "osc1Octave", 1.0f }, { "osc1Level", 70.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", 2.0f }, { "osc2Tune", 2.0f }, { "osc2Level", 30.0f },
            { "cutoff", 10000.0f }, { "resonance", 3.0f }, { "filterEnvAmount", 0.3f },
            { "filterAttack", 1.0f }, { "filterDecay", 600.0f }, { "filterSustain", 0.0f }, { "filterRelease", 700.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 700.0f }, { "ampSustain", 0.0f }, { "ampRelease", 900.0f },
            { "output", 1.8f }
        }, "Keys"),

        //--- Pluck ----------------------------------------------------------------
        makeFactory ("Kalimba", {
            { "osc1Wave", 0.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 1.0f }, { "osc2Octave", 1.0f }, { "osc2Level", 30.0f },
            { "cutoff", 5000.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 250.0f }, { "filterSustain", 0.0f }, { "filterRelease", 200.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 350.0f }, { "ampSustain", 0.0f }, { "ampRelease", 350.0f },
            { "output", 0.5f }
        }, "Pluck"),

        makeFactory ("Marimba", {
            { "osc1Wave", 1.0f }, { "osc1Level", 90.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f }, { "osc2Level", 25.0f },
            { "cutoff", 3000.0f }, { "resonance", 8.0f }, { "filterEnvAmount", 1.5f },
            { "filterAttack", 1.0f }, { "filterDecay", 300.0f }, { "filterSustain", 0.0f }, { "filterRelease", 250.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 450.0f }, { "ampSustain", 0.0f }, { "ampRelease", 450.0f },
            { "output", 0.5f }
        }, "Pluck"),

        makeFactory ("Harp", {
            { "osc1Wave", 1.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 2.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 3.0f }, { "osc2Level", 25.0f },
            { "cutoff", 4000.0f }, { "resonance", 15.0f }, { "filterEnvAmount", 2.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 400.0f }, { "filterSustain", 0.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 600.0f }, { "ampSustain", 0.0f }, { "ampRelease", 600.0f },
            { "output", 2.9f }
        }, "Pluck"),

        makeFactory ("Muted Pluck", {
            { "osc1Wave", 3.0f }, { "osc1Width", 30.0f }, { "osc1Level", 85.0f },
            { "osc2Tune", -8.0f }, { "osc2Level", 30.0f },
            { "cutoff", 1200.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 2.5f },
            { "filterAttack", 1.0f }, { "filterDecay", 150.0f }, { "filterSustain", 0.0f }, { "filterRelease", 120.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 220.0f }, { "ampSustain", 0.0f }, { "ampRelease", 180.0f },
            { "output", -1.2f }
        }, "Pluck"),

        makeFactory ("Ping Pluck", {
            { "osc1Wave", 0.0f }, { "osc1Level", 75.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 12.0f }, { "osc2Level", 35.0f },
            { "cutoff", 9000.0f }, { "resonance", 8.0f }, { "filterEnvAmount", 1.2f },
            { "filterAttack", 1.0f }, { "filterDecay", 120.0f }, { "filterSustain", 0.0f }, { "filterRelease", 200.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 300.0f }, { "ampSustain", 0.0f }, { "ampRelease", 400.0f },
            { "output", 1.4f }
        }, "Pluck"),

        //--- Brass ----------------------------------------------------------------
        makeFactory ("Brass Stab", {
            { "osc1Level", 85.0f }, { "osc2Tune", 12.0f }, { "osc2Level", 60.0f },
            { "cutoff", 1800.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 2.2f },
            { "filterAttack", 20.0f }, { "filterDecay", 500.0f }, { "filterSustain", 40.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 20.0f }, { "ampDecay", 500.0f }, { "ampSustain", 60.0f }, { "ampRelease", 300.0f },
            { "output", -5.0f }
        }, "Brass"),

        makeFactory ("Horn Section", {
            { "osc1Level", 80.0f },
            { "osc2Wave", 3.0f }, { "osc2Width", 60.0f }, { "osc2Tune", -7.0f }, { "osc2Level", 50.0f },
            { "cutoff", 1400.0f }, { "resonance", 25.0f }, { "filterEnvAmount", 2.0f },
            { "filterAttack", 80.0f }, { "filterDecay", 600.0f }, { "filterSustain", 50.0f }, { "filterRelease", 400.0f },
            { "ampAttack", 80.0f }, { "ampDecay", 600.0f }, { "ampSustain", 70.0f }, { "ampRelease", 400.0f },
            { "output", -6.0f }
        }, "Brass"),

        makeFactory ("Fanfare", {
            { "osc1Level", 90.0f },
            { "osc2Octave", 1.0f }, { "osc2Tune", 4.0f }, { "osc2Level", 50.0f },
            { "cutoff", 3000.0f }, { "resonance", 15.0f }, { "filterEnvAmount", 1.8f },
            { "filterAttack", 10.0f }, { "filterDecay", 400.0f }, { "filterSustain", 60.0f }, { "filterRelease", 350.0f },
            { "ampAttack", 10.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 350.0f },
            { "output", -5.0f }
        }, "Brass"),

        makeFactory ("Soft Brass", {
            { "osc1Level", 80.0f },
            { "osc2Wave", 1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 50.0f },
            { "cutoff", 1600.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 1.5f },
            { "filterAttack", 60.0f }, { "filterDecay", 700.0f }, { "filterSustain", 55.0f }, { "filterRelease", 500.0f },
            { "ampAttack", 60.0f }, { "ampDecay", 700.0f }, { "ampSustain", 65.0f }, { "ampRelease", 500.0f },
            { "output", -6.0f }
        }, "Brass"),

        //--- FX -------------------------------------------------------------------
        makeFactory ("Riser", {
            { "osc1Level", 80.0f }, { "osc2Tune", 25.0f }, { "osc2Level", 70.0f },
            { "noiseLevel", 8.0f },
            { "cutoff", 200.0f }, { "resonance", 30.0f }, { "filterEnvAmount", 4.5f },
            { "filterAttack", 2000.0f }, { "filterDecay", 4000.0f }, { "filterSustain", 100.0f }, { "filterRelease", 1000.0f },
            { "ampAttack", 1500.0f }, { "ampDecay", 2000.0f }, { "ampSustain", 100.0f }, { "ampRelease", 1500.0f },
            { "output", -8.0f }
        }, "FX"),

        makeFactory ("Siren", {
            { "osc1Wave", 0.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Width", 40.0f }, { "osc2Tune", 10.0f }, { "osc2Level", 40.0f },
            { "cutoff", 4000.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 20.0f }, { "filterDecay", 500.0f }, { "filterSustain", 80.0f }, { "filterRelease", 400.0f },
            { "ampAttack", 20.0f }, { "ampDecay", 500.0f }, { "ampSustain", 90.0f }, { "ampRelease", 400.0f },
            { "lfoWave", 1.0f }, { "lfoRate", 0.8f }, { "lfoToPitch", 6.0f }, { "output", -9.6f }
        }, "FX"),

        makeFactory ("Laser Zap", {
            { "osc1Octave", 1.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 20.0f },
            { "osc2Width", 35.0f }, { "osc2Level", 50.0f },
            { "cutoff", 2000.0f }, { "resonance", 55.0f }, { "filterEnvAmount", 4.5f },
            { "filterAttack", 1.0f }, { "filterDecay", 120.0f }, { "filterSustain", 0.0f }, { "filterRelease", 100.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 150.0f }, { "ampSustain", 0.0f }, { "ampRelease", 120.0f },
            { "output", -0.2f }
        }, "FX"),

        makeFactory ("Wind Noise", {
            { "osc1Level", 0.0f }, { "osc2Level", 0.0f }, { "noiseLevel", 100.0f },
            { "cutoff", 800.0f }, { "resonance", 30.0f }, { "filterEnvAmount", 1.5f },
            { "filterAttack", 1500.0f }, { "filterDecay", 2000.0f }, { "filterSustain", 80.0f }, { "filterRelease", 2500.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 90.0f }, { "ampRelease", 2500.0f },
            { "lfoRate", 0.18f }, { "lfoToCutoff", 1.0f }, { "output", -1.9f }
        }, "FX"),

        makeFactory ("Alarm", {
            { "osc1Wave", 3.0f }, { "osc1Width", 50.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Width", 25.0f }, { "osc2Tune", 8.0f }, { "osc2Level", 45.0f },
            { "cutoff", 5000.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 100.0f }, { "filterSustain", 100.0f }, { "filterRelease", 100.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 100.0f }, { "ampSustain", 100.0f }, { "ampRelease", 100.0f },
            { "lfoWave", 3.0f }, { "lfoRate", 3.5f }, { "lfoToCutoff", 2.5f }, { "output", -13.2f }
        }, "FX"),

        makeFactory ("Impact Drop", {
            { "osc1Octave", -1.0f }, { "osc1Level", 90.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", -12.0f }, { "osc2Level", 70.0f },
            { "noiseLevel", 5.0f },
            { "cutoff", 3000.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 5.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 0.0f }, { "filterRelease", 500.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 0.0f }, { "ampRelease", 1000.0f },
            { "lfoWave", 2.0f }, { "lfoRate", 0.4f }, { "lfoToPitch", -12.0f }, { "output", -4.0f }
        }, "FX"),

        makeFactory ("Noise Sweep", {
            { "osc1Level", 0.0f }, { "osc2Level", 0.0f }, { "noiseLevel", 100.0f },
            { "cutoff", 12000.0f }, { "resonance", 40.0f }, { "filterEnvAmount", -4.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 2200.0f }, { "filterSustain", 0.0f }, { "filterRelease", 1500.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 2500.0f }, { "ampSustain", 0.0f }, { "ampRelease", 1500.0f },
            { "output", 1.0f }
        }, "FX"),

        makeFactory ("Radio Static", {
            { "osc1Level", 0.0f }, { "osc2Level", 0.0f }, { "noiseLevel", 100.0f },
            { "cutoff", 1500.0f }, { "resonance", 60.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 100.0f }, { "filterSustain", 100.0f }, { "filterRelease", 100.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 100.0f }, { "ampSustain", 100.0f }, { "ampRelease", 100.0f },
            { "lfoWave", 3.0f }, { "lfoRate", 8.0f }, { "lfoToCutoff", 2.0f }, { "output", -7.5f }
        }, "FX"),

        //--- Sequence -------------------------------------------------------------
        makeFactory ("Pulse Sequence", {
            { "osc1Wave", 3.0f }, { "osc1Width", 20.0f }, { "osc1Level", 90.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 5.0f },
            { "osc2Width", 50.0f }, { "osc2Level", 30.0f },
            { "cutoff", 1800.0f }, { "resonance", 35.0f }, { "filterEnvAmount", 3.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 150.0f }, { "filterSustain", 0.0f }, { "filterRelease", 100.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 180.0f }, { "ampSustain", 0.0f }, { "ampRelease", 100.0f },
            { "output", -3.9f }
        }, "Sequence"),

        makeFactory ("Bubble Seq", {
            { "osc1Wave", 1.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f }, { "osc2Level", 30.0f },
            { "cutoff", 1500.0f }, { "resonance", 50.0f }, { "filterEnvAmount", 4.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 100.0f }, { "filterSustain", 0.0f }, { "filterRelease", 80.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 150.0f }, { "ampSustain", 0.0f }, { "ampRelease", 120.0f },
            { "glide", 40.0f }, { "output", 0.5f }
        }, "Sequence"),

        //--- Step sequencer (v0.7) ------------------------------------------------
        // Notalar arp deseninin yerine calar; kok = tutulan en alcak nota.
        makeFactory ("Pulse Steps", {
            { "osc1Wave", 3.0f }, { "osc1Width", 22.0f }, { "osc1Level", 90.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f }, { "osc2Width", 42.0f },
            { "osc2Level", 25.0f },
            { "cutoff", 1600.0f }, { "resonance", 42.0f }, { "filterEnvAmount", 3.2f },
            { "filterAttack", 1.0f }, { "filterDecay", 150.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 90.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 170.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 90.0f },
            { "seqOn", 1.0f }, { "seqLength", 8.0f },
            { "seqNote1", 0.0f }, { "seqNote2", 0.0f }, { "seqNote3", 12.0f },
            { "seqNote4", 0.0f }, { "seqNote5", 7.0f }, { "seqNote6", 0.0f },
            { "seqNote7", 3.0f }, { "seqNote8", 10.0f },
            { "seqStepOn6", 0.0f },
            { "arpRate", 6.0f }, { "arpGate", 35.0f }, { "arpSwing", 0.0f },
            { "output", -1.5f }
        }, "Sequence"),

        makeFactory ("Octave Runner", {
            { "osc1Wave", 2.0f }, { "osc1Level", 82.0f },
            { "osc2Wave", 2.0f }, { "osc2Octave", 1.0f }, { "osc2Level", 30.0f },
            { "cutoff", 3200.0f }, { "resonance", 16.0f }, { "filterEnvAmount", 2.2f },
            { "filterAttack", 1.0f }, { "filterDecay", 220.0f }, { "filterSustain", 12.0f },
            { "filterRelease", 160.0f },
            { "ampAttack", 3.0f }, { "ampDecay", 240.0f }, { "ampSustain", 35.0f },
            { "ampRelease", 160.0f },
            { "seqOn", 1.0f }, { "seqLength", 8.0f },
            { "seqNote1", 0.0f }, { "seqNote2", 12.0f }, { "seqNote3", 0.0f },
            { "seqNote4", 12.0f }, { "seqNote5", 7.0f }, { "seqNote6", 12.0f },
            { "seqNote7", 0.0f }, { "seqNote8", 12.0f },
            { "arpRate", 4.0f }, { "arpGate", 55.0f },
            { "drift", 6.0f }, { "output", 2.0f }
        }, "Sequence"),

        makeFactory ("Seq Bass", {
            { "osc1Wave", 2.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 90.0f },
            { "osc2Wave", 2.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 4.0f },
            { "osc2Level", 30.0f }, { "subLevel", 25.0f },
            { "cutoff", 380.0f }, { "resonance", 26.0f }, { "filterEnvAmount", 2.6f },
            { "filterAttack", 1.0f }, { "filterDecay", 260.0f }, { "filterSustain", 8.0f },
            { "filterRelease", 180.0f },
            { "ampAttack", 2.0f }, { "ampDecay", 350.0f }, { "ampSustain", 70.0f },
            { "ampRelease", 180.0f },
            { "glide", 22.0f }, { "voiceMode", 1.0f }, { "unisonCount", 1.0f },
            { "seqOn", 1.0f }, { "seqLength", 8.0f },
            { "seqNote1", 0.0f }, { "seqNote2", 0.0f }, { "seqNote3", 12.0f },
            { "seqNote4", 0.0f }, { "seqNote5", 7.0f }, { "seqNote6", 0.0f },
            { "seqNote7", -12.0f }, { "seqNote8", 0.0f },
            { "arpRate", 6.0f }, { "arpGate", 45.0f },
            { "output", -3.0f }
        }, "Sequence"),

        makeFactory ("Glass Steps", {
            { "osc1Wave", 0.0f }, { "osc1Level", 70.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 35.0f },
            { "cutoff", 4200.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 1.2f },
            { "filterAttack", 1.0f }, { "filterDecay", 600.0f }, { "filterSustain", 8.0f },
            { "filterRelease", 500.0f },
            { "ampAttack", 2.0f }, { "ampDecay", 600.0f }, { "ampSustain", 8.0f },
            { "ampRelease", 500.0f },
            { "seqOn", 1.0f }, { "seqLength", 8.0f },
            { "seqNote1", 0.0f }, { "seqNote2", 7.0f }, { "seqNote3", 12.0f },
            { "seqNote4", 16.0f }, { "seqNote5", 12.0f }, { "seqNote6", 7.0f },
            { "seqNote7", 3.0f }, { "seqNote8", 7.0f },
            { "arpRate", 4.0f }, { "arpGate", 65.0f },
            { "drift", 4.0f }, { "output", 0.5f }
        }, "Sequence"),
        //--- Expanded: Analog Core ---------------------------------------------
        makeFactory ("Folded Saw", {
            { "osc1Wave", 2.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 19.0f },
            { "osc2Level", 45.0f }, { "osc3Wave", 2.0f }, { "osc3Tune", -7.0f }, { "osc3Level", 40.0f },
            { "cutoff", 3200.0f }, { "resonance", 32.0f }, { "filterEnvAmount", 2.0f }, { "filterAttack", 3.0f },
            { "filterDecay", 600.0f }, { "filterSustain", 50.0f }, { "filterRelease", 450.0f }, { "ampAttack", 10.0f },
            { "ampDecay", 700.0f }, { "ampSustain", 78.0f }, { "ampRelease", 600.0f }, { "output", -6.5f },
            { "syncOsc2", 1.0f }, { "filterDrive", 35.0f }, { "filterBOn", 1.0f }, { "filterBCutoff", 400.0f },
            { "filterBResonance", 12.0f }, { "filterBMode", 1.0f }, { "filterRouting", 1.0f }, { "lfo2Rate", 0.25f },
            { "mod1Source", 2.0f }, { "mod1Dest", 11.0f }, { "mod1Amount", 30.0f }
        }, "Analog Core"),
        makeFactory ("Parallel Universe", {
            { "osc1Wave", 2.0f }, { "osc1Level", 75.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 60.0f }, { "osc3Wave", 1.0f }, { "osc3Tune", 7.0f }, { "osc3Level", 40.0f },
            { "cutoff", 2600.0f }, { "resonance", 15.0f }, { "filterEnvAmount", 1.1f }, { "filterAttack", 3.0f },
            { "filterDecay", 600.0f }, { "filterSustain", 50.0f }, { "filterRelease", 450.0f }, { "ampAttack", 10.0f },
            { "ampDecay", 700.0f }, { "ampSustain", 78.0f }, { "ampRelease", 600.0f }, { "output", -4.7f },
            { "filterBOn", 1.0f }, { "filterBCutoff", 350.0f }, { "filterBResonance", 18.0f }, { "filterBMode", 1.0f },
            { "filterBEnvAmount", -0.4f }, { "filterRouting", 1.0f }, { "unisonCount", 1.0f }, { "unisonDetune", 10.0f },
            { "stereoSpread", 55.0f }, { "mod1Source", 1.0f }, { "mod1Dest", 10.0f }, { "mod1Amount", 25.0f }
        }, "Analog Core"),
        makeFactory ("Pulse Cascade", {
            { "osc1Wave", 3.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 55.0f }, { "osc3Wave", 3.0f }, { "osc3Tune", -12.0f }, { "osc3Level", 35.0f },
            { "cutoff", 3800.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 0.8f }, { "filterAttack", 3.0f },
            { "filterDecay", 600.0f }, { "filterSustain", 50.0f }, { "filterRelease", 450.0f }, { "ampAttack", 10.0f },
            { "ampDecay", 700.0f }, { "ampSustain", 78.0f }, { "ampRelease", 600.0f }, { "output", -9.1f },
            { "osc1Width", 22.0f }, { "osc2Width", 50.0f }, { "osc3Width", 65.0f }, { "lfo2Rate", 0.4f },
            { "mod1Source", 2.0f }, { "mod1Dest", 7.0f }, { "mod1Amount", 45.0f }, { "mod2Source", 2.0f },
            { "mod2Dest", 8.0f }, { "mod2Amount", -35.0f }
        }, "Analog Core"),
        makeFactory ("Subharmonic Engine", {
            { "osc1Wave", 2.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 2.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 50.0f }, { "cutoff", 800.0f },
            { "resonance", 18.0f }, { "filterEnvAmount", 1.8f }, { "filterAttack", 1.0f }, { "filterDecay", 300.0f },
            { "filterSustain", 10.0f }, { "filterRelease", 220.0f }, { "ampAttack", 3.0f }, { "ampDecay", 500.0f },
            { "ampSustain", 75.0f }, { "ampRelease", 250.0f }, { "output", -7.0f }, { "subLevel", 55.0f },
            { "subWave", 1.0f }, { "subOctave", 1.0f }, { "glide", 40.0f }, { "voiceMode", 1.0f }
        }, "Analog Core"),
        makeFactory ("Resonant Divide", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 45.0f }, { "osc3Wave", 2.0f }, { "osc3Tune", -7.0f }, { "osc3Level", 40.0f },
            { "cutoff", 1200.0f }, { "resonance", 48.0f }, { "filterEnvAmount", 1.0f }, { "filterAttack", 3.0f },
            { "filterDecay", 600.0f }, { "filterSustain", 50.0f }, { "filterRelease", 450.0f }, { "ampAttack", 10.0f },
            { "ampDecay", 700.0f }, { "ampSustain", 78.0f }, { "ampRelease", 600.0f }, { "output", -5.5f },
            { "osc2Width", 35.0f }, { "filterBOn", 1.0f }, { "filterBCutoff", 2400.0f }, { "filterBResonance", 38.0f },
            { "filterBMode", 2.0f }, { "filterBEnvAmount", 0.8f }, { "filterRouting", 1.0f }, { "lfoRate", 0.55f },
            { "lfoToCutoff", 0.8f }
        }, "Analog Core"),
        makeFactory ("Phase Drift", {
            { "osc1Wave", 2.0f }, { "osc1Level", 65.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 11.0f },
            { "osc2Level", 55.0f }, { "osc3Wave", 2.0f }, { "osc3Tune", -11.0f }, { "osc3Level", 45.0f },
            { "cutoff", 2800.0f }, { "resonance", 14.0f }, { "filterEnvAmount", 0.7f }, { "filterAttack", 3.0f },
            { "filterDecay", 600.0f }, { "filterSustain", 50.0f }, { "filterRelease", 450.0f }, { "ampAttack", 10.0f },
            { "ampDecay", 700.0f }, { "ampSustain", 78.0f }, { "ampRelease", 600.0f }, { "output", -7.5f },
            { "unisonCount", 3.0f }, { "unisonDetune", 26.0f }, { "drift", 50.0f }, { "stereoSpread", 70.0f },
            { "lfoRate", 0.18f }
        }, "Analog Core"),
        makeFactory ("Aftertouch Bloom", {
            { "osc1Wave", 1.0f }, { "osc1Level", 75.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 40.0f }, { "osc3Wave", 2.0f }, { "osc3Tune", -7.0f }, { "osc3Level", 40.0f },
            { "cutoff", 1500.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.0f }, { "filterAttack", 3.0f },
            { "filterDecay", 600.0f }, { "filterSustain", 50.0f }, { "filterRelease", 450.0f }, { "ampAttack", 400.0f },
            { "ampDecay", 1400.0f }, { "ampSustain", 78.0f }, { "ampRelease", 2200.0f }, { "output", -5.0f },
            { "filterBOn", 1.0f }, { "filterBCutoff", 3000.0f }, { "filterBResonance", 30.0f }, { "filterBMode", 2.0f },
            { "filterBEnvAmount", 0.6f }, { "filterRouting", 1.0f }, { "mod1Source", 8.0f }, { "mod1Dest", 10.0f },
            { "mod1Amount", 55.0f }, { "mod2Source", 8.0f }, { "mod2Dest", 14.0f }, { "mod2Amount", 40.0f },
            { "mod3Source", 5.0f }, { "mod3Dest", 11.0f }, { "mod3Amount", 35.0f }
        }, "Analog Core"),

        //--- Expanded: Classics ------------------------------------------------
        makeFactory ("Mono Mini", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", -7.0f },
            { "osc2Level", 50.0f }, { "cutoff", 1800.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 2.0f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 300.0f },
            { "output", -5.5f }, { "voiceMode", 2.0f }, { "glide", 60.0f }
        }, "Classics"),
        makeFactory ("String Machine", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 55.0f }, { "cutoff", 2400.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.45f }, { "lfoToCutoff", 0.4f }, { "output", -7.0f }, { "unisonCount", 1.0f },
            { "unisonDetune", 8.0f }, { "stereoSpread", 35.0f }
        }, "Classics"),
        makeFactory ("Organ Drawbar", {
            { "osc1Wave", 3.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 0.0f }, { "osc2Level", 40.0f }, { "cutoff", 5000.0f }, { "resonance", 8.0f },
            { "filterEnvAmount", 0.0f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 3.0f }, { "ampDecay", 800.0f }, { "ampSustain", 45.0f },
            { "ampRelease", 300.0f }, { "output", -6.5f }, { "osc1Width", 50.0f }, { "osc3Wave", 0.0f },
            { "osc3Octave", 2.0f }, { "osc3Level", 30.0f }
        }, "Classics"),
        makeFactory ("Juno Breeze", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 55.0f }, { "cutoff", 2400.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.35f }, { "lfoToCutoff", 0.7f }, { "output", -8.9f }, { "osc2Width", 40.0f },
            { "unisonCount", 1.0f }, { "unisonDetune", 6.0f }
        }, "Classics"),

        //--- Expanded: Bass ----------------------------------------------------
        makeFactory ("808 Slide", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 2.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 0.0f }, { "cutoff", 250.0f },
            { "resonance", 8.0f }, { "filterEnvAmount", 1.0f }, { "filterAttack", 1.0f }, { "filterDecay", 600.0f },
            { "filterSustain", 40.0f }, { "filterRelease", 220.0f }, { "ampAttack", 2.0f }, { "ampDecay", 1200.0f },
            { "ampSustain", 85.0f }, { "ampRelease", 400.0f }, { "output", -5.5f }, { "subLevel", 0.0f },
            { "glide", 120.0f }, { "voiceMode", 1.0f }
        }, "Bass"),
        makeFactory ("909 Sub", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 0.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 20.0f }, { "cutoff", 180.0f },
            { "resonance", 6.0f }, { "filterEnvAmount", 1.2f }, { "filterAttack", 1.0f }, { "filterDecay", 250.0f },
            { "filterSustain", 15.0f }, { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 400.0f },
            { "ampSustain", 85.0f }, { "ampRelease", 200.0f }, { "output", -5.5f }, { "subLevel", 40.0f },
            { "subWave", 1.0f }, { "subOctave", 1.0f }
        }, "Bass"),
        makeFactory ("Acid Squelch", {
            { "osc1Wave", 3.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 2.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 0.0f }, { "cutoff", 260.0f },
            { "resonance", 65.0f }, { "filterEnvAmount", 4.2f }, { "filterAttack", 1.0f }, { "filterDecay", 180.0f },
            { "filterSustain", 0.0f }, { "filterRelease", 220.0f }, { "ampAttack", 3.0f }, { "ampDecay", 250.0f },
            { "ampSustain", 40.0f }, { "ampRelease", 250.0f }, { "output", -3.7f }, { "osc1Width", 28.0f },
            { "glide", 35.0f }, { "voiceMode", 1.0f }
        }, "Bass"),
        makeFactory ("Neuro Reese", {
            { "osc1Wave", 2.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", -22.0f }, { "osc2Level", 80.0f }, { "cutoff", 420.0f },
            { "resonance", 30.0f }, { "filterEnvAmount", 1.8f }, { "filterAttack", 1.0f }, { "filterDecay", 300.0f },
            { "filterSustain", 10.0f }, { "filterRelease", 220.0f }, { "ampAttack", 3.0f }, { "ampDecay", 500.0f },
            { "ampSustain", 75.0f }, { "ampRelease", 250.0f }, { "output", -6.4f }, { "ringMod", 12.0f },
            { "filterBOn", 1.0f }, { "filterBCutoff", 1300.0f }, { "filterBResonance", 40.0f }, { "filterBMode", 2.0f },
            { "filterBEnvAmount", 0.8f }, { "filterRouting", 1.0f }, { "lfo2Rate", 0.22f }, { "mod1Source", 2.0f },
            { "mod1Dest", 11.0f }, { "mod1Amount", 40.0f }
        }, "Bass"),
        makeFactory ("Dub Foundation", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 0.0f }, { "cutoff", 120.0f },
            { "resonance", 10.0f }, { "filterEnvAmount", 0.8f }, { "filterAttack", 1.0f }, { "filterDecay", 400.0f },
            { "filterSustain", 50.0f }, { "filterRelease", 220.0f }, { "ampAttack", 8.0f }, { "ampDecay", 900.0f },
            { "ampSustain", 90.0f }, { "ampRelease", 500.0f }, { "output", -6.0f }, { "subLevel", 50.0f },
            { "subWave", 1.0f }, { "subOctave", 1.0f }
        }, "Bass"),
        makeFactory ("Funk Finger", {
            { "osc1Wave", 2.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 3.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 12.0f }, { "osc2Level", 50.0f }, { "cutoff", 550.0f },
            { "resonance", 24.0f }, { "filterEnvAmount", 2.8f }, { "filterAttack", 1.0f }, { "filterDecay", 150.0f },
            { "filterSustain", 0.0f }, { "filterRelease", 220.0f }, { "ampAttack", 3.0f }, { "ampDecay", 300.0f },
            { "ampSustain", 55.0f }, { "ampRelease", 250.0f }, { "output", -6.5f }, { "osc2Width", 35.0f }
        }, "Bass"),
        makeFactory ("Industrial Pulse", {
            { "osc1Wave", 3.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", -7.0f }, { "osc2Level", 55.0f }, { "cutoff", 700.0f },
            { "resonance", 35.0f }, { "filterEnvAmount", 2.0f }, { "filterAttack", 1.0f }, { "filterDecay", 300.0f },
            { "filterSustain", 10.0f }, { "filterRelease", 220.0f }, { "ampAttack", 3.0f }, { "ampDecay", 500.0f },
            { "ampSustain", 75.0f }, { "ampRelease", 250.0f }, { "output", -8.4f }, { "osc1Width", 30.0f },
            { "noiseLevel", 8.0f }, { "filterDrive", 60.0f }, { "ringMod", 30.0f }
        }, "Bass"),
        makeFactory ("Sync Bass", {
            { "osc1Wave", 2.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 19.0f }, { "osc2Level", 45.0f }, { "cutoff", 500.0f },
            { "resonance", 30.0f }, { "filterEnvAmount", 2.5f }, { "filterAttack", 1.0f }, { "filterDecay", 240.0f },
            { "filterSustain", 10.0f }, { "filterRelease", 220.0f }, { "ampAttack", 3.0f }, { "ampDecay", 500.0f },
            { "ampSustain", 75.0f }, { "ampRelease", 250.0f }, { "output", -7.0f }, { "syncOsc2", 1.0f }
        }, "Bass"),
        makeFactory ("Mono Rubber", {
            { "osc1Wave", 3.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 2.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 0.0f }, { "cutoff", 350.0f },
            { "resonance", 38.0f }, { "filterEnvAmount", 3.0f }, { "filterAttack", 1.0f }, { "filterDecay", 260.0f },
            { "filterSustain", 5.0f }, { "filterRelease", 220.0f }, { "ampAttack", 3.0f }, { "ampDecay", 350.0f },
            { "ampSustain", 65.0f }, { "ampRelease", 250.0f }, { "output", -6.5f }, { "osc1Width", 30.0f },
            { "glide", 25.0f }, { "voiceMode", 1.0f }
        }, "Bass"),
        makeFactory ("Sub Pluck", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 2.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 0.0f }, { "cutoff", 300.0f },
            { "resonance", 12.0f }, { "filterEnvAmount", 1.5f }, { "filterAttack", 1.0f }, { "filterDecay", 150.0f },
            { "filterSustain", 0.0f }, { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 220.0f },
            { "ampSustain", 0.0f }, { "ampRelease", 180.0f }, { "output", -2.3f }, { "subLevel", 45.0f },
            { "subWave", 1.0f }, { "subOctave", 1.0f }
        }, "Bass"),

        //--- Expanded: Lead ----------------------------------------------------
        makeFactory ("Hyper Saw", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 50.0f }, { "cutoff", 6000.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.3f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 300.0f },
            { "output", -7.0f }, { "osc3Wave", 2.0f }, { "osc3Tune", -7.0f }, { "osc3Level", 35.0f },
            { "unisonCount", 3.0f }, { "unisonDetune", 30.0f }, { "stereoSpread", 60.0f }
        }, "Lead"),
        makeFactory ("Retro Sync", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 24.0f },
            { "osc2Level", 50.0f }, { "cutoff", 3200.0f }, { "resonance", 28.0f }, { "filterEnvAmount", 2.5f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 300.0f },
            { "output", -7.4f }, { "syncOsc2", 1.0f }
        }, "Lead"),
        makeFactory ("Chip Lead", {
            { "osc1Wave", 3.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 40.0f }, { "cutoff", 7000.0f }, { "resonance", 15.0f }, { "filterEnvAmount", 0.8f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 220.0f }, { "ampSustain", 65.0f }, { "ampRelease", 300.0f },
            { "output", -8.0f }, { "osc1Width", 25.0f }, { "osc2Width", 50.0f }
        }, "Lead"),
        makeFactory ("Formant Cry", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 45.0f }, { "cutoff", 1200.0f }, { "resonance", 55.0f }, { "filterEnvAmount", 1.3f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 300.0f },
            { "output", -4.8f }, { "osc1Width", 35.0f }, { "filterMode", 2.0f }, { "filterBOn", 1.0f },
            { "filterBCutoff", 2200.0f }, { "filterBResonance", 45.0f }, { "filterBMode", 2.0f }, { "filterBEnvAmount", 0.6f },
            { "filterRouting", 1.0f }, { "lfo2Rate", 0.35f }, { "mod1Source", 2.0f }, { "mod1Dest", 10.0f },
            { "mod1Amount", 40.0f }
        }, "Lead"),
        makeFactory ("Vocal Lead", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 50.0f }, { "cutoff", 800.0f }, { "resonance", 48.0f }, { "filterEnvAmount", 1.3f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 300.0f },
            { "output", -4.0f }, { "osc2Width", 45.0f }, { "filterMode", 2.0f }, { "filterBOn", 1.0f },
            { "filterBCutoff", 1600.0f }, { "filterBResonance", 42.0f }, { "filterBMode", 2.0f }, { "filterBEnvAmount", 0.8f },
            { "filterRouting", 1.0f }, { "lfo2Rate", 0.35f }, { "mod1Source", 2.0f }, { "mod1Dest", 10.0f },
            { "mod1Amount", 40.0f }
        }, "Lead"),
        makeFactory ("Acid Scream", {
            { "osc1Wave", 3.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 20.0f }, { "cutoff", 320.0f }, { "resonance", 68.0f }, { "filterEnvAmount", 4.5f },
            { "filterAttack", 2.0f }, { "filterDecay", 200.0f }, { "filterSustain", 10.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 250.0f }, { "ampSustain", 65.0f }, { "ampRelease", 300.0f },
            { "output", -8.0f }, { "osc1Width", 35.0f }
        }, "Lead"),
        makeFactory ("Trance Gate", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 50.0f }, { "cutoff", 5000.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.3f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 300.0f },
            { "output", -6.5f }, { "unisonCount", 2.0f }, { "unisonDetune", 18.0f }, { "lfoWave", 4.0f },
            { "lfoRate", 8.0f }, { "mod1Source", 1.0f }, { "mod1Dest", 15.0f }, { "mod1Amount", -55.0f }
        }, "Lead"),
        makeFactory ("Soft Solo", {
            { "osc1Wave", 1.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 0.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 35.0f }, { "cutoff", 3500.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 1.3f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 30.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 300.0f },
            { "output", -7.0f }, { "glide", 150.0f }
        }, "Lead"),
        makeFactory ("Laser Lead", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 35.0f }, { "cutoff", 6000.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.3f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 300.0f },
            { "output", -8.0f }, { "osc1Width", 20.0f }, { "osc2Width", 50.0f }, { "lfoWave", 5.0f },
            { "lfoRate", 9.0f }, { "lfoToPitch", 1.5f }
        }, "Lead"),
        makeFactory ("Mono Whistle", {
            { "osc1Wave", 0.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 30.0f }, { "cutoff", 8000.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.3f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 400.0f }, { "ampSustain", 75.0f }, { "ampRelease", 300.0f },
            { "output", -7.0f }, { "glide", 180.0f }, { "lfoRate", 5.5f }, { "lfoToPitch", 0.25f },
            { "voiceMode", 1.0f }
        }, "Lead"),

        //--- Expanded: Pad -----------------------------------------------------
        makeFactory ("Nebula Pad", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 50.0f }, { "cutoff", 900.0f }, { "resonance", 18.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.3f }, { "lfoToCutoff", 0.4f }, { "output", -7.0f }, { "osc1Octave", -1.0f },
            { "drift", 30.0f }
        }, "Pad"),
        makeFactory ("Frozen Choir", {
            { "osc1Wave", 0.0f }, { "osc1Level", 75.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 50.0f }, { "cutoff", 2500.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.3f }, { "lfoToCutoff", 0.4f }, { "output", -6.5f }, { "noiseLevel", 2.0f }
        }, "Pad"),
        makeFactory ("Warm Horizon", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 55.0f }, { "cutoff", 1800.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.3f }, { "lfoToCutoff", 0.4f }, { "output", -7.0f }, { "unisonCount", 1.0f },
            { "unisonDetune", 6.0f }
        }, "Pad"),
        makeFactory ("Cosmic Drift", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 55.0f }, { "cutoff", 2400.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.3f }, { "lfoToCutoff", 0.4f }, { "output", -8.0f }, { "osc3Wave", 1.0f },
            { "osc3Tune", -12.0f }, { "osc3Level", 40.0f }, { "unisonCount", 2.0f }, { "unisonDetune", 20.0f },
            { "stereoSpread", 70.0f }, { "lfo2Rate", 0.12f }, { "mod1Source", 2.0f }, { "mod1Dest", 10.0f },
            { "mod1Amount", 30.0f }, { "mod2Source", 2.0f }, { "mod2Dest", 14.0f }, { "mod2Amount", 35.0f }
        }, "Pad"),
        makeFactory ("Breathing Pad", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 55.0f }, { "cutoff", 2400.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.3f }, { "lfoToCutoff", 0.4f }, { "output", -7.7f }, { "lfo2Rate", 0.15f },
            { "lfo2Polarity", 1.0f }, { "mod1Source", 2.0f }, { "mod1Dest", 15.0f }, { "mod1Amount", 35.0f }
        }, "Pad"),
        makeFactory ("Glass Cathedral", {
            { "osc1Wave", 0.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 0.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 45.0f }, { "cutoff", 8000.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.25f }, { "lfoToCutoff", 0.4f }, { "output", -5.5f }, { "filterBOn", 1.0f },
            { "filterBCutoff", 900.0f }, { "filterBResonance", 10.0f }, { "filterBMode", 1.0f }, { "filterRouting", 1.0f }
        }, "Pad"),
        makeFactory ("Muted Tape Pad", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 50.0f }, { "cutoff", 650.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.3f }, { "lfoToCutoff", 0.4f }, { "output", -6.0f }, { "filterDrive", 20.0f },
            { "noiseLevel", 2.0f }, { "drift", 40.0f }
        }, "Pad"),
        makeFactory ("Deep Space", {
            { "osc1Wave", 0.0f }, { "osc1Level", 75.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 55.0f }, { "cutoff", 500.0f }, { "resonance", 14.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.3f }, { "lfoToCutoff", 0.4f }, { "output", -7.1f }, { "osc1Octave", -1.0f },
            { "subLevel", 30.0f }, { "subWave", 1.0f }, { "subOctave", 1.0f }, { "noiseLevel", 4.0f }
        }, "Pad"),
        makeFactory ("Vapor Pad", {
            { "osc1Wave", 1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 45.0f }, { "cutoff", 2200.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.4f }, { "lfoToCutoff", 0.4f }, { "output", -6.5f }, { "unisonCount", 1.0f },
            { "unisonDetune", 8.0f }
        }, "Pad"),
        makeFactory ("Polar Night", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 50.0f }, { "cutoff", 1400.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 1200.0f }, { "filterDecay", 1800.0f }, { "filterSustain", 65.0f }, { "filterRelease", 2800.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 3000.0f },
            { "lfoRate", 0.3f }, { "lfoToCutoff", 0.4f }, { "output", -6.5f }, { "osc1Octave", -1.0f },
            { "osc2Width", 30.0f }, { "filterBOn", 1.0f }, { "filterBCutoff", 1200.0f }, { "filterBResonance", 20.0f },
            { "filterBMode", 1.0f }, { "filterRouting", 1.0f }
        }, "Pad"),

        //--- Expanded: Keys ----------------------------------------------------
        makeFactory ("Wurly Keys", {
            { "osc1Wave", 1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 40.0f }, { "cutoff", 3000.0f }, { "resonance", 8.0f },
            { "filterEnvAmount", 1.0f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 2.0f }, { "ampDecay", 800.0f }, { "ampSustain", 45.0f },
            { "ampRelease", 800.0f }, { "output", -5.5f }, { "lfoRate", 5.0f }, { "mod1Source", 1.0f },
            { "mod1Dest", 15.0f }, { "mod1Amount", 18.0f }
        }, "Keys"),
        makeFactory ("FM Piano", {
            { "osc1Wave", 0.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 40.0f }, { "cutoff", 5000.0f }, { "resonance", 8.0f },
            { "filterEnvAmount", 1.0f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 2.0f }, { "ampDecay", 800.0f }, { "ampSustain", 45.0f },
            { "ampRelease", 800.0f }, { "output", -5.5f }, { "ringMod", 35.0f }
        }, "Keys"),
        makeFactory ("Clavinet Funk", {
            { "osc1Wave", 3.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 40.0f }, { "cutoff", 2500.0f }, { "resonance", 28.0f },
            { "filterEnvAmount", 2.0f }, { "filterAttack", 1.0f }, { "filterDecay", 200.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 2.0f }, { "ampDecay", 250.0f }, { "ampSustain", 25.0f },
            { "ampRelease", 800.0f }, { "output", -6.0f }, { "osc1Width", 15.0f }, { "osc2Width", 30.0f }
        }, "Keys"),
        makeFactory ("Cathedral Organ", {
            { "osc1Wave", 0.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 0.0f }, { "osc2Level", 40.0f }, { "cutoff", 6000.0f }, { "resonance", 8.0f },
            { "filterEnvAmount", 0.0f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 30.0f }, { "ampDecay", 800.0f }, { "ampSustain", 95.0f },
            { "ampRelease", 500.0f }, { "output", -7.7f }, { "osc3Wave", 0.0f }, { "osc3Octave", 2.0f },
            { "osc3Level", 35.0f }
        }, "Keys"),
        makeFactory ("Celesta", {
            { "osc1Wave", 0.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 2.0f },
            { "osc2Tune", 0.0f }, { "osc2Level", 40.0f }, { "cutoff", 9000.0f }, { "resonance", 8.0f },
            { "filterEnvAmount", 1.0f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 2.0f }, { "ampDecay", 500.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 800.0f }, { "output", 0.5f }
        }, "Keys"),
        makeFactory ("Vibraphone", {
            { "osc1Wave", 0.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 40.0f }, { "cutoff", 4000.0f }, { "resonance", 8.0f },
            { "filterEnvAmount", 1.0f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 2.0f }, { "ampDecay", 1400.0f }, { "ampSustain", 15.0f },
            { "ampRelease", 800.0f }, { "output", -4.0f }, { "lfoRate", 4.5f }, { "mod1Source", 1.0f },
            { "mod1Dest", 15.0f }, { "mod1Amount", 20.0f }
        }, "Keys"),
        makeFactory ("Tack Piano", {
            { "osc1Wave", 3.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 40.0f }, { "cutoff", 6000.0f }, { "resonance", 8.0f },
            { "filterEnvAmount", 1.0f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 2.0f }, { "ampDecay", 500.0f }, { "ampSustain", 5.0f },
            { "ampRelease", 800.0f }, { "output", -5.0f }, { "osc1Width", 20.0f }, { "filterDrive", 20.0f }
        }, "Keys"),
        makeFactory ("Harmonium", {
            { "osc1Wave", 2.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 1.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 40.0f }, { "cutoff", 2600.0f }, { "resonance", 8.0f },
            { "filterEnvAmount", 1.0f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 80.0f }, { "ampDecay", 800.0f }, { "ampSustain", 90.0f },
            { "ampRelease", 800.0f }, { "output", -6.0f }
        }, "Keys"),
        makeFactory ("Mallet Keys", {
            { "osc1Wave", 1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 40.0f }, { "cutoff", 6000.0f }, { "resonance", 8.0f },
            { "filterEnvAmount", 1.0f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 2.0f }, { "ampDecay", 450.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 800.0f }, { "output", 0.5f }
        }, "Keys"),

        //--- Expanded: Pluck ---------------------------------------------------
        makeFactory ("Nylon Pluck", {
            { "osc1Wave", 1.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 30.0f }, { "cutoff", 2500.0f }, { "resonance", 12.0f },
            { "filterEnvAmount", 3.0f }, { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 380.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 350.0f }, { "output", 1.0f }
        }, "Pluck"),
        makeFactory ("Steel String", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 30.0f }, { "cutoff", 6000.0f }, { "resonance", 12.0f },
            { "filterEnvAmount", 2.5f }, { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 380.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 350.0f }, { "output", 0.5f }
        }, "Pluck"),
        makeFactory ("Koto", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 30.0f }, { "cutoff", 3000.0f }, { "resonance", 12.0f },
            { "filterEnvAmount", 2.2f }, { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 450.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 350.0f }, { "output", -0.3f }, { "osc1Width", 25.0f }
        }, "Pluck"),
        makeFactory ("Banjo", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 30.0f }, { "cutoff", 7000.0f }, { "resonance", 12.0f },
            { "filterEnvAmount", 2.8f }, { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 180.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 350.0f }, { "output", 0.5f }, { "osc2Width", 30.0f }, { "ringMod", 15.0f }
        }, "Pluck"),
        makeFactory ("Wood Tap", {
            { "osc1Wave", 1.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 30.0f }, { "cutoff", 1800.0f }, { "resonance", 12.0f },
            { "filterEnvAmount", 2.5f }, { "filterAttack", 1.0f }, { "filterDecay", 500.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 700.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 350.0f }, { "output", 1.5f }, { "noiseLevel", 25.0f }
        }, "Pluck"),
        makeFactory ("Bass Pluck", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Octave", -1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 30.0f }, { "cutoff", 700.0f }, { "resonance", 12.0f },
            { "filterEnvAmount", 3.0f }, { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 380.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 350.0f }, { "output", 0.5f }, { "osc1Octave", -1.0f }
        }, "Pluck"),
        makeFactory ("Ice Drop", {
            { "osc1Wave", 0.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 30.0f }, { "cutoff", 9000.0f }, { "resonance", 12.0f },
            { "filterEnvAmount", 2.5f }, { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 380.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 350.0f }, { "output", 1.5f }, { "lfoWave", 5.0f }, { "lfoRate", 7.0f },
            { "lfoToPitch", 1.5f }
        }, "Pluck"),

        //--- Expanded: Brass ---------------------------------------------------
        makeFactory ("French Horn", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 55.0f }, { "cutoff", 1200.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.8f },
            { "filterAttack", 70.0f }, { "filterDecay", 500.0f }, { "filterSustain", 50.0f }, { "filterRelease", 350.0f },
            { "ampAttack", 70.0f }, { "ampDecay", 500.0f }, { "ampSustain", 70.0f }, { "ampRelease", 350.0f },
            { "output", -6.0f }
        }, "Brass"),
        makeFactory ("Trumpet Solo", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 55.0f }, { "cutoff", 2500.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 2.5f },
            { "filterAttack", 15.0f }, { "filterDecay", 500.0f }, { "filterSustain", 50.0f }, { "filterRelease", 350.0f },
            { "ampAttack", 15.0f }, { "ampDecay", 500.0f }, { "ampSustain", 70.0f }, { "ampRelease", 350.0f },
            { "output", -6.0f }
        }, "Brass"),
        makeFactory ("Trombone", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 55.0f }, { "cutoff", 900.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 2.2f },
            { "filterAttack", 40.0f }, { "filterDecay", 500.0f }, { "filterSustain", 50.0f }, { "filterRelease", 350.0f },
            { "ampAttack", 40.0f }, { "ampDecay", 500.0f }, { "ampSustain", 70.0f }, { "ampRelease", 350.0f },
            { "output", -6.5f }, { "osc1Octave", -1.0f }, { "osc2Width", 35.0f }
        }, "Brass"),
        makeFactory ("Muted Trumpet", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 55.0f }, { "cutoff", 1800.0f }, { "resonance", 35.0f }, { "filterEnvAmount", 2.0f },
            { "filterAttack", 30.0f }, { "filterDecay", 500.0f }, { "filterSustain", 50.0f }, { "filterRelease", 350.0f },
            { "ampAttack", 30.0f }, { "ampDecay", 500.0f }, { "ampSustain", 70.0f }, { "ampRelease", 350.0f },
            { "output", -1.7f }, { "osc1Width", 35.0f }, { "filterMode", 2.0f }
        }, "Brass"),
        makeFactory ("Synth Horn", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 55.0f }, { "cutoff", 1500.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 2.5f },
            { "filterAttack", 25.0f }, { "filterDecay", 500.0f }, { "filterSustain", 50.0f }, { "filterRelease", 350.0f },
            { "ampAttack", 25.0f }, { "ampDecay", 500.0f }, { "ampSustain", 70.0f }, { "ampRelease", 350.0f },
            { "output", -8.2f }, { "osc2Width", 40.0f }
        }, "Brass"),

        //--- Expanded: FX ------------------------------------------------------
        makeFactory ("Alien Chatter", {
            { "osc1Wave", 3.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 45.0f }, { "cutoff", 2500.0f }, { "resonance", 25.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 10.0f }, { "ampDecay", 1000.0f }, { "ampSustain", 70.0f }, { "ampRelease", 800.0f },
            { "output", -7.0f }, { "osc1Width", 20.0f }, { "osc2Width", 40.0f }, { "ringMod", 40.0f },
            { "lfoWave", 5.0f }, { "lfoRate", 6.0f }, { "lfoToPitch", 2.5f }
        }, "FX"),
        makeFactory ("Black Hole", {
            { "osc1Wave", 0.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 0.0f }, { "cutoff", 300.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 2000.0f }, { "ampDecay", 1000.0f }, { "ampSustain", 70.0f }, { "ampRelease", 800.0f },
            { "output", -6.0f }, { "osc1Octave", -1.0f }, { "noiseLevel", 10.0f }, { "lfoRate", 0.1f },
            { "lfoToPitch", -2.0f }
        }, "FX"),
        makeFactory ("Data Stream", {
            { "osc1Wave", 3.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 45.0f }, { "cutoff", 3000.0f }, { "resonance", 25.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 10.0f }, { "ampDecay", 1000.0f }, { "ampSustain", 70.0f }, { "ampRelease", 800.0f },
            { "output", -6.5f }, { "osc1Width", 10.0f }, { "osc2Width", 50.0f }, { "lfoWave", 5.0f },
            { "lfoRate", 12.0f }, { "mod1Source", 1.0f }, { "mod1Dest", 10.0f }, { "mod1Amount", 45.0f }
        }, "FX"),
        makeFactory ("Ghost Choir", {
            { "osc1Wave", 0.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 45.0f }, { "cutoff", 1200.0f }, { "resonance", 40.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 10.0f }, { "ampDecay", 1000.0f }, { "ampSustain", 70.0f }, { "ampRelease", 800.0f },
            { "output", 3.9f }, { "noiseLevel", 6.0f }, { "filterMode", 2.0f }, { "lfo2Rate", 0.15f },
            { "mod1Source", 2.0f }, { "mod1Dest", 10.0f }, { "mod1Amount", 30.0f }
        }, "FX"),
        makeFactory ("Malfunction", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 45.0f }, { "cutoff", 1800.0f }, { "resonance", 25.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 10.0f }, { "ampDecay", 1000.0f }, { "ampSustain", 70.0f }, { "ampRelease", 800.0f },
            { "output", -7.0f }, { "ringMod", 60.0f }, { "lfoWave", 5.0f }, { "lfoRate", 8.0f },
            { "lfoToPitch", 4.0f }
        }, "FX"),
        makeFactory ("Rotor Wash", {
            { "osc1Wave", 2.0f }, { "osc1Level", 0.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 0.0f }, { "cutoff", 800.0f }, { "resonance", 50.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 10.0f }, { "ampDecay", 1000.0f }, { "ampSustain", 70.0f }, { "ampRelease", 800.0f },
            { "output", -0.6f }, { "noiseLevel", 100.0f }, { "filterMode", 2.0f }, { "lfo2Rate", 0.25f },
            { "mod1Source", 2.0f }, { "mod1Dest", 14.0f }, { "mod1Amount", 60.0f }
        }, "FX"),
        makeFactory ("Sub Drop", {
            { "osc1Wave", 0.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 0.0f }, { "cutoff", 400.0f }, { "resonance", 25.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 1.0f }, { "ampDecay", 1200.0f }, { "ampSustain", 0.0f }, { "ampRelease", 800.0f },
            { "output", -4.0f }, { "osc1Octave", -1.0f }, { "lfoWave", 3.0f }, { "lfoRate", 0.5f },
            { "lfoToPitch", -12.0f }
        }, "FX"),
        makeFactory ("White Out", {
            { "osc1Wave", 2.0f }, { "osc1Level", 0.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 0.0f }, { "cutoff", 3000.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 1000.0f }, { "ampDecay", 1000.0f }, { "ampSustain", 70.0f }, { "ampRelease", 800.0f },
            { "output", -5.4f }, { "noiseLevel", 100.0f }, { "filterMode", 1.0f }
        }, "FX"),
        makeFactory ("Glitch Burst", {
            { "osc1Wave", 3.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 45.0f }, { "cutoff", 2500.0f }, { "resonance", 25.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 10.0f }, { "ampDecay", 180.0f }, { "ampSustain", 0.0f }, { "ampRelease", 800.0f },
            { "output", -3.0f }, { "osc1Width", 5.0f }, { "noiseLevel", 40.0f }, { "lfoWave", 5.0f },
            { "lfoRate", 14.0f }, { "lfoToCutoff", 2.5f }
        }, "FX"),
        makeFactory ("Deep Rumble", {
            { "osc1Wave", 0.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 0.0f }, { "cutoff", 150.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 500.0f }, { "ampDecay", 1000.0f }, { "ampSustain", 70.0f }, { "ampRelease", 800.0f },
            { "output", -5.1f }, { "osc1Octave", -2.0f }, { "noiseLevel", 15.0f }
        }, "FX"),

        //--- Expanded: Sequence ------------------------------------------------
        makeFactory ("Acid Line", {
            { "osc1Wave", 3.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 0.0f }, { "cutoff", 300.0f }, { "resonance", 65.0f }, { "filterEnvAmount", 4.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 220.0f }, { "ampSustain", 20.0f }, { "ampRelease", 160.0f },
            { "seqOn", 1.0f }, { "seqLength", 8.0f }, { "arpRate", 6.0f }, { "arpGate", 45.0f },
            { "output", 1.6f }, { "osc1Width", 28.0f }, { "seqNote1", 0.0f }, { "seqNote2", 0.0f },
            { "seqNote3", 12.0f }, { "seqNote4", 0.0f }, { "seqNote5", 7.0f }, { "seqNote6", 0.0f },
            { "seqNote7", 3.0f }, { "seqNote8", 10.0f }
        }, "Sequence"),
        makeFactory ("Pixel Arp", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 30.0f }, { "cutoff", 4000.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 200.0f }, { "ampSustain", 10.0f }, { "ampRelease", 160.0f },
            { "seqOn", 0.0f }, { "seqLength", 8.0f }, { "arpRate", 6.0f }, { "arpGate", 35.0f },
            { "output", 2.0f }, { "arpOn", 1.0f }, { "osc1Width", 25.0f }, { "osc2Width", 50.0f },
            { "arpMode", 0.0f }, { "arpOctaves", 1.0f }
        }, "Sequence"),
        makeFactory ("Dream Arp", {
            { "osc1Wave", 1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 35.0f }, { "cutoff", 3500.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.8f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 10.0f }, { "ampDecay", 700.0f }, { "ampSustain", 30.0f }, { "ampRelease", 160.0f },
            { "seqOn", 0.0f }, { "seqLength", 8.0f }, { "arpRate", 4.0f }, { "arpGate", 70.0f },
            { "output", 1.5f }, { "arpOn", 1.0f }, { "arpMode", 2.0f }, { "arpOctaves", 1.0f }
        }, "Sequence"),
        makeFactory ("Chrome Arp", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 45.0f }, { "cutoff", 5000.0f }, { "resonance", 30.0f }, { "filterEnvAmount", 2.5f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 220.0f }, { "ampSustain", 20.0f }, { "ampRelease", 160.0f },
            { "seqOn", 0.0f }, { "seqLength", 8.0f }, { "arpRate", 7.0f }, { "arpGate", 40.0f },
            { "output", 1.0f }, { "arpOn", 1.0f }, { "unisonCount", 1.0f }, { "unisonDetune", 8.0f },
            { "arpMode", 0.0f }, { "arpOctaves", 2.0f }
        }, "Sequence"),
        makeFactory ("Bassline 303", {
            { "osc1Wave", 2.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 0.0f }, { "cutoff", 350.0f }, { "resonance", 58.0f }, { "filterEnvAmount", 3.8f },
            { "filterAttack", 1.0f }, { "filterDecay", 160.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 200.0f }, { "ampSustain", 10.0f }, { "ampRelease", 160.0f },
            { "seqOn", 1.0f }, { "seqLength", 8.0f }, { "arpRate", 6.0f }, { "arpGate", 45.0f },
            { "output", 2.5f }, { "osc1Octave", -1.0f }, { "seqNote1", 0.0f }, { "seqNote2", 0.0f },
            { "seqNote3", 0.0f }, { "seqNote4", 7.0f }, { "seqNote5", 0.0f }, { "seqNote6", 0.0f },
            { "seqNote7", 10.0f }, { "seqNote8", 0.0f }
        }, "Sequence"),
        makeFactory ("Octal Arp", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 40.0f }, { "cutoff", 4500.0f }, { "resonance", 30.0f }, { "filterEnvAmount", 2.5f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 220.0f }, { "ampSustain", 20.0f }, { "ampRelease", 160.0f },
            { "seqOn", 0.0f }, { "seqLength", 8.0f }, { "arpRate", 6.0f }, { "arpGate", 30.0f },
            { "output", 1.5f }, { "arpOn", 1.0f }, { "arpMode", 2.0f }, { "arpOctaves", 3.0f }
        }, "Sequence"),
        makeFactory ("Swing Steps", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 30.0f }, { "cutoff", 2500.0f }, { "resonance", 28.0f }, { "filterEnvAmount", 2.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 220.0f }, { "ampSustain", 20.0f }, { "ampRelease", 160.0f },
            { "seqOn", 1.0f }, { "seqLength", 8.0f }, { "arpRate", 6.0f }, { "arpGate", 45.0f },
            { "output", 1.6f }, { "osc1Width", 35.0f }, { "osc2Width", 45.0f }, { "arpSwing", 55.0f },
            { "seqNote1", 0.0f }, { "seqNote2", 7.0f }, { "seqNote3", 0.0f }, { "seqNote4", 10.0f },
            { "seqNote5", 3.0f }, { "seqNote6", 7.0f }, { "seqNote7", 0.0f }, { "seqNote8", 12.0f }
        }, "Sequence"),
        makeFactory ("Random Walk Arp", {
            { "osc1Wave", 1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 30.0f }, { "cutoff", 3000.0f }, { "resonance", 25.0f }, { "filterEnvAmount", 1.5f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 220.0f }, { "ampSustain", 20.0f }, { "ampRelease", 160.0f },
            { "seqOn", 0.0f }, { "seqLength", 8.0f }, { "arpRate", 5.0f }, { "arpGate", 50.0f },
            { "output", 3.0f }, { "arpOn", 1.0f }, { "osc2Width", 60.0f }, { "arpMode", 4.0f },
            { "arpOctaves", 2.0f }
        }, "Sequence"),

        //--- Expanded: Analog Core ---------------------------------------------
        makeFactory ("Ring Bell", {
            { "osc1Wave", 0.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 0.0f }, { "osc2Tune", 19.0f },
            { "osc2Level", 60.0f }, { "osc3Wave", 2.0f }, { "osc3Tune", -7.0f }, { "osc3Level", 0.0f },
            { "cutoff", 7000.0f }, { "resonance", 8.0f }, { "filterEnvAmount", 0.4f }, { "filterAttack", 1.0f },
            { "filterDecay", 900.0f }, { "filterSustain", 0.0f }, { "filterRelease", 700.0f }, { "ampAttack", 1.0f },
            { "ampDecay", 1500.0f }, { "ampSustain", 0.0f }, { "ampRelease", 1200.0f }, { "output", -4.0f },
            { "ringMod", 65.0f }
        }, "Analog Core"),
        makeFactory ("Sync Sweep", {
            { "osc1Wave", 2.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 24.0f },
            { "osc2Level", 60.0f }, { "osc3Wave", 2.0f }, { "osc3Tune", -7.0f }, { "osc3Level", 40.0f },
            { "cutoff", 900.0f }, { "resonance", 40.0f }, { "filterEnvAmount", 3.2f }, { "filterAttack", 800.0f },
            { "filterDecay", 2500.0f }, { "filterSustain", 20.0f }, { "filterRelease", 1500.0f }, { "ampAttack", 20.0f },
            { "ampDecay", 2000.0f }, { "ampSustain", 70.0f }, { "ampRelease", 1500.0f }, { "output", -9.5f },
            { "syncOsc2", 1.0f }, { "lfo2Rate", 0.18f }, { "mod1Source", 2.0f }, { "mod1Dest", 10.0f },
            { "mod1Amount", 45.0f }
        }, "Analog Core"),
        makeFactory ("PWM Choir", {
            { "osc1Wave", 3.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", -7.0f },
            { "osc2Level", 60.0f }, { "osc3Wave", 3.0f }, { "osc3Tune", 7.0f }, { "osc3Level", 35.0f },
            { "cutoff", 2200.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.5f }, { "filterAttack", 900.0f },
            { "filterDecay", 1800.0f }, { "filterSustain", 70.0f }, { "filterRelease", 2200.0f }, { "ampAttack", 700.0f },
            { "ampDecay", 1800.0f }, { "ampSustain", 85.0f }, { "ampRelease", 2500.0f }, { "output", -10.0f },
            { "osc1Width", 45.0f }, { "osc2Width", 55.0f }, { "osc3Width", 35.0f }, { "lfo2Rate", 0.12f },
            { "mod1Source", 2.0f }, { "mod1Dest", 7.0f }, { "mod1Amount", 35.0f }, { "mod2Source", 2.0f },
            { "mod2Dest", 8.0f }, { "mod2Amount", -25.0f }, { "unisonCount", 2.0f }, { "unisonDetune", 18.0f },
            { "stereoSpread", 65.0f }
        }, "Analog Core"),
        makeFactory ("Sub Harmonic", {
            { "osc1Wave", 2.0f }, { "osc1Level", 75.0f }, { "osc2Wave", 0.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 55.0f }, { "osc3Wave", 2.0f }, { "osc3Tune", -7.0f }, { "osc3Level", 0.0f },
            { "cutoff", 500.0f }, { "resonance", 25.0f }, { "filterEnvAmount", 1.8f }, { "filterAttack", 5.0f },
            { "filterDecay", 700.0f }, { "filterSustain", 30.0f }, { "filterRelease", 500.0f }, { "ampAttack", 5.0f },
            { "ampDecay", 800.0f }, { "ampSustain", 80.0f }, { "ampRelease", 600.0f }, { "output", -6.0f },
            { "osc1Octave", -1.0f }, { "subLevel", 60.0f }, { "subWave", 0.0f }, { "subOctave", 1.0f },
            { "voiceMode", 1.0f }, { "glide", 60.0f }, { "ringMod", 12.0f }
        }, "Analog Core"),

        //--- Expanded: Classics ------------------------------------------------
        makeFactory ("Harpsichord", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 30.0f }, { "cutoff", 7000.0f }, { "resonance", 10.0f },
            { "filterEnvAmount", 1.2f }, { "filterAttack", 1.0f }, { "filterDecay", 300.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 250.0f }, { "ampAttack", 1.0f }, { "ampDecay", 500.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 300.0f }, { "output", -4.0f }, { "osc1Width", 10.0f }, { "osc2Width", 20.0f }
        }, "Classics"),
        makeFactory ("Accordion", {
            { "osc1Wave", 3.0f }, { "osc1Level", 75.0f }, { "osc2Wave", 2.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 50.0f }, { "cutoff", 3000.0f }, { "resonance", 18.0f },
            { "filterEnvAmount", 0.6f }, { "filterAttack", 20.0f }, { "filterDecay", 600.0f }, { "filterSustain", 60.0f },
            { "filterRelease", 500.0f }, { "ampAttack", 40.0f }, { "ampDecay", 600.0f }, { "ampSustain", 80.0f },
            { "ampRelease", 500.0f }, { "output", -8.5f }, { "osc1Width", 30.0f }, { "lfoRate", 5.5f },
            { "mod1Source", 1.0f }, { "mod1Dest", 15.0f }, { "mod1Amount", 12.0f }
        }, "Classics"),
        makeFactory ("Cello Section", {
            { "osc1Wave", 2.0f }, { "osc1Level", 75.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 55.0f }, { "cutoff", 1800.0f }, { "resonance", 16.0f }, { "filterEnvAmount", 0.8f },
            { "filterAttack", 300.0f }, { "filterDecay", 1200.0f }, { "filterSustain", 65.0f }, { "filterRelease", 1200.0f },
            { "ampAttack", 350.0f }, { "ampDecay", 1200.0f }, { "ampSustain", 80.0f }, { "ampRelease", 1500.0f },
            { "lfoRate", 4.8f }, { "lfoToCutoff", 0.4f }, { "output", -7.0f }, { "osc1Octave", -1.0f },
            { "lfoToPitch", 0.15f }, { "mod1Source", 1.0f }, { "mod1Dest", 10.0f }, { "mod1Amount", 15.0f },
            { "unisonCount", 2.0f }, { "unisonDetune", 14.0f }, { "stereoSpread", 45.0f }
        }, "Classics"),
        makeFactory ("Hollow Flute", {
            { "osc1Wave", 0.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 20.0f }, { "cutoff", 5000.0f }, { "resonance", 8.0f }, { "filterEnvAmount", 0.5f },
            { "filterAttack", 40.0f }, { "filterDecay", 500.0f }, { "filterSustain", 70.0f }, { "filterRelease", 400.0f },
            { "ampAttack", 60.0f }, { "ampDecay", 400.0f }, { "ampSustain", 85.0f }, { "ampRelease", 500.0f },
            { "output", -7.0f }, { "noiseLevel", 6.0f }, { "lfoRate", 5.0f }, { "lfoToPitch", 0.12f },
            { "voiceMode", 1.0f }, { "glide", 100.0f }
        }, "Classics"),
        makeFactory ("Piccolo", {
            { "osc1Wave", 1.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 0.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 25.0f }, { "cutoff", 8000.0f }, { "resonance", 8.0f }, { "filterEnvAmount", 0.6f },
            { "filterAttack", 15.0f }, { "filterDecay", 300.0f }, { "filterSustain", 75.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 15.0f }, { "ampDecay", 300.0f }, { "ampSustain", 75.0f }, { "ampRelease", 300.0f },
            { "output", -5.0f }, { "osc1Octave", 1.0f }, { "noiseLevel", 8.0f }, { "lfoRate", 5.5f },
            { "lfoToPitch", 0.1f }, { "voiceMode", 1.0f }, { "glide", 30.0f }
        }, "Classics"),
        makeFactory ("Choir Aah", {
            { "osc1Wave", 2.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 50.0f }, { "cutoff", 800.0f }, { "resonance", 45.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 500.0f }, { "filterDecay", 1500.0f }, { "filterSustain", 70.0f }, { "filterRelease", 2000.0f },
            { "ampAttack", 600.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 85.0f }, { "ampRelease", 2500.0f },
            { "lfoRate", 4.6f }, { "lfoToCutoff", 0.4f }, { "output", 1.0f }, { "noiseLevel", 3.0f },
            { "filterMode", 2.0f }, { "filterBOn", 1.0f }, { "filterBCutoff", 1800.0f }, { "filterBResonance", 35.0f },
            { "filterBMode", 2.0f }, { "filterBEnvAmount", 0.5f }, { "filterRouting", 1.0f }, { "lfoToPitch", 0.1f },
            { "mod1Source", 1.0f }, { "mod1Dest", 10.0f }, { "mod1Amount", 20.0f }, { "unisonCount", 2.0f },
            { "unisonDetune", 12.0f }, { "stereoSpread", 55.0f }
        }, "Classics"),

        //--- Expanded: Bass ----------------------------------------------------
        makeFactory ("FM Bass", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 0.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 12.0f }, { "osc2Level", 55.0f }, { "cutoff", 600.0f },
            { "resonance", 20.0f }, { "filterEnvAmount", 2.0f }, { "filterAttack", 1.0f }, { "filterDecay", 220.0f },
            { "filterSustain", 10.0f }, { "filterRelease", 180.0f }, { "ampAttack", 1.0f }, { "ampDecay", 400.0f },
            { "ampSustain", 70.0f }, { "ampRelease", 220.0f }, { "output", -8.5f }, { "ringMod", 55.0f }
        }, "Bass"),
        makeFactory ("Donk Bass", {
            { "osc1Wave", 3.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 3.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 12.0f }, { "osc2Level", 35.0f }, { "cutoff", 350.0f },
            { "resonance", 55.0f }, { "filterEnvAmount", 3.5f }, { "filterAttack", 1.0f }, { "filterDecay", 120.0f },
            { "filterSustain", 0.0f }, { "filterRelease", 100.0f }, { "ampAttack", 1.0f }, { "ampDecay", 180.0f },
            { "ampSustain", 40.0f }, { "ampRelease", 150.0f }, { "output", -5.0f }, { "osc1Width", 15.0f },
            { "osc2Width", 25.0f }
        }, "Bass"),
        makeFactory ("Upright Bass", {
            { "osc1Wave", 1.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 0.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 25.0f }, { "cutoff", 900.0f },
            { "resonance", 8.0f }, { "filterEnvAmount", 1.2f }, { "filterAttack", 5.0f }, { "filterDecay", 400.0f },
            { "filterSustain", 20.0f }, { "filterRelease", 300.0f }, { "ampAttack", 8.0f }, { "ampDecay", 600.0f },
            { "ampSustain", 65.0f }, { "ampRelease", 400.0f }, { "output", -6.0f }, { "noiseLevel", 3.0f },
            { "voiceMode", 1.0f }, { "glide", 30.0f }
        }, "Bass"),
        makeFactory ("Octave Bass", {
            { "osc1Wave", 2.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f },
            { "osc2Octave", 1.0f }, { "osc2Tune", 0.0f }, { "osc2Level", 50.0f }, { "cutoff", 800.0f },
            { "resonance", 18.0f }, { "filterEnvAmount", 2.2f }, { "filterAttack", 1.0f }, { "filterDecay", 300.0f },
            { "filterSustain", 15.0f }, { "filterRelease", 220.0f }, { "ampAttack", 2.0f }, { "ampDecay", 450.0f },
            { "ampSustain", 75.0f }, { "ampRelease", 300.0f }, { "output", -6.5f }, { "unisonCount", 1.0f },
            { "unisonDetune", 6.0f }
        }, "Bass"),

        //--- Expanded: Lead ----------------------------------------------------
        makeFactory ("Theremin", {
            { "osc1Wave", 0.0f }, { "osc1Level", 90.0f }, { "osc2Wave", 1.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 15.0f }, { "cutoff", 6000.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 0.5f },
            { "filterAttack", 20.0f }, { "filterDecay", 400.0f }, { "filterSustain", 60.0f }, { "filterRelease", 400.0f },
            { "ampAttack", 80.0f }, { "ampDecay", 400.0f }, { "ampSustain", 90.0f }, { "ampRelease", 600.0f },
            { "output", -7.0f }, { "lfoRate", 5.2f }, { "lfoToPitch", 0.35f }, { "mod1Source", 1.0f },
            { "mod1Dest", 1.0f }, { "mod1Amount", 15.0f }, { "glide", 220.0f }, { "voiceMode", 2.0f }
        }, "Lead"),
        makeFactory ("Reed Lead", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 45.0f }, { "cutoff", 2200.0f }, { "resonance", 38.0f }, { "filterEnvAmount", 1.5f },
            { "filterAttack", 10.0f }, { "filterDecay", 350.0f }, { "filterSustain", 50.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 20.0f }, { "ampDecay", 350.0f }, { "ampSustain", 80.0f }, { "ampRelease", 350.0f },
            { "output", -7.0f }, { "osc1Width", 20.0f }, { "lfoRate", 5.5f }, { "lfoToPitch", 0.12f },
            { "voiceMode", 2.0f }, { "glide", 50.0f }
        }, "Lead"),
        makeFactory ("Harmonica", {
            { "osc1Wave", 3.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 50.0f }, { "cutoff", 1200.0f }, { "resonance", 35.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 2.0f }, { "filterDecay", 400.0f }, { "filterSustain", 45.0f }, { "filterRelease", 300.0f },
            { "ampAttack", 20.0f }, { "ampDecay", 250.0f }, { "ampSustain", 70.0f }, { "ampRelease", 250.0f },
            { "output", 1.0f }, { "osc1Width", 30.0f }, { "filterMode", 2.0f }, { "lfoRate", 5.2f },
            { "lfoToPitch", 0.08f }, { "voiceMode", 2.0f }, { "glide", 20.0f }
        }, "Lead"),

        //--- Expanded: Pad -----------------------------------------------------
        makeFactory ("Vocal Pad", {
            { "osc1Wave", 3.0f }, { "osc1Level", 65.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 55.0f }, { "cutoff", 1000.0f }, { "resonance", 30.0f }, { "filterEnvAmount", 0.9f },
            { "filterAttack", 900.0f }, { "filterDecay", 1600.0f }, { "filterSustain", 70.0f }, { "filterRelease", 2500.0f },
            { "ampAttack", 1000.0f }, { "ampDecay", 1600.0f }, { "ampSustain", 85.0f }, { "ampRelease", 2800.0f },
            { "lfoRate", 0.25f }, { "lfoToCutoff", 0.3f }, { "output", 0.0f }, { "osc1Width", 35.0f },
            { "noiseLevel", 3.0f }, { "filterMode", 2.0f }, { "filterBOn", 1.0f }, { "filterBCutoff", 2000.0f },
            { "filterBResonance", 25.0f }, { "filterBMode", 2.0f }, { "filterBEnvAmount", 0.4f }, { "filterRouting", 1.0f },
            { "unisonCount", 2.0f }, { "unisonDetune", 20.0f }, { "stereoSpread", 60.0f }
        }, "Pad"),
        makeFactory ("Metallic Pad", {
            { "osc1Wave", 0.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 0.0f }, { "osc2Tune", 19.0f },
            { "osc2Level", 55.0f }, { "cutoff", 6000.0f }, { "resonance", 15.0f }, { "filterEnvAmount", 0.4f },
            { "filterAttack", 1500.0f }, { "filterDecay", 2000.0f }, { "filterSustain", 60.0f }, { "filterRelease", 3000.0f },
            { "ampAttack", 1500.0f }, { "ampDecay", 2000.0f }, { "ampSustain", 80.0f }, { "ampRelease", 3500.0f },
            { "lfoRate", 0.15f }, { "lfoToCutoff", 0.4f }, { "output", -7.0f }, { "ringMod", 45.0f },
            { "osc3Wave", 2.0f }, { "osc3Tune", 12.0f }, { "osc3Level", 30.0f }, { "unisonCount", 2.0f },
            { "unisonDetune", 16.0f }, { "stereoSpread", 75.0f }
        }, "Pad"),
        makeFactory ("Sub Pad", {
            { "osc1Wave", 0.0f }, { "osc1Level", 75.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 35.0f }, { "cutoff", 450.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.5f },
            { "filterAttack", 1200.0f }, { "filterDecay", 2000.0f }, { "filterSustain", 70.0f }, { "filterRelease", 3000.0f },
            { "ampAttack", 1500.0f }, { "ampDecay", 2000.0f }, { "ampSustain", 85.0f }, { "ampRelease", 3500.0f },
            { "lfoRate", 0.2f }, { "lfoToCutoff", 0.2f }, { "output", -8.5f }, { "osc1Octave", -1.0f },
            { "subLevel", 45.0f }, { "subWave", 1.0f }, { "subOctave", 1.0f }
        }, "Pad"),

        //--- Expanded: Keys ----------------------------------------------------
        makeFactory ("FM Bell", {
            { "osc1Wave", 0.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 19.0f }, { "osc2Level", 60.0f }, { "cutoff", 8000.0f }, { "resonance", 5.0f },
            { "filterEnvAmount", 0.5f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 1.0f }, { "ampDecay", 1800.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 1500.0f }, { "output", -4.0f }, { "ringMod", 60.0f }
        }, "Keys"),
        makeFactory ("Prepared Piano", {
            { "osc1Wave", 1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 35.0f }, { "cutoff", 2500.0f }, { "resonance", 30.0f },
            { "filterEnvAmount", 1.5f }, { "filterAttack", 1.0f }, { "filterDecay", 250.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 200.0f }, { "ampAttack", 1.0f }, { "ampDecay", 350.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 250.0f }, { "output", 0.5f }, { "osc2Width", 20.0f }, { "noiseLevel", 8.0f },
            { "ringMod", 20.0f }
        }, "Keys"),
        makeFactory ("Reed Piano", {
            { "osc1Wave", 3.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 1.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 35.0f }, { "cutoff", 2800.0f }, { "resonance", 20.0f },
            { "filterEnvAmount", 1.2f }, { "filterAttack", 5.0f }, { "filterDecay", 500.0f }, { "filterSustain", 10.0f },
            { "filterRelease", 400.0f }, { "ampAttack", 5.0f }, { "ampDecay", 700.0f }, { "ampSustain", 25.0f },
            { "ampRelease", 500.0f }, { "output", -6.0f }, { "osc1Width", 25.0f }, { "lfoRate", 5.0f },
            { "mod1Source", 1.0f }, { "mod1Dest", 15.0f }, { "mod1Amount", 10.0f }
        }, "Keys"),
        makeFactory ("Toy Glockenspiel", {
            { "osc1Wave", 0.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 2.0f },
            { "osc2Tune", 0.0f }, { "osc2Level", 35.0f }, { "cutoff", 10000.0f }, { "resonance", 5.0f },
            { "filterEnvAmount", 0.0f }, { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f },
            { "filterRelease", 700.0f }, { "ampAttack", 1.0f }, { "ampDecay", 600.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 500.0f }, { "output", -3.0f }, { "noiseLevel", 5.0f }, { "ringMod", 15.0f }
        }, "Keys"),

        //--- Expanded: Pluck ---------------------------------------------------
        makeFactory ("Sitar", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 35.0f }, { "cutoff", 4000.0f }, { "resonance", 45.0f },
            { "filterEnvAmount", 2.0f }, { "filterAttack", 1.0f }, { "filterDecay", 400.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 900.0f }, { "ampSustain", 5.0f },
            { "ampRelease", 350.0f }, { "output", -3.0f }, { "osc1Width", 20.0f }, { "ringMod", 30.0f },
            { "lfoRate", 6.0f }, { "lfoToPitch", 0.15f }
        }, "Pluck"),
        makeFactory ("Mandolin", {
            { "osc1Wave", 2.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 7.0f }, { "osc2Level", 55.0f }, { "cutoff", 5000.0f }, { "resonance", 18.0f },
            { "filterEnvAmount", 2.5f }, { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 300.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 250.0f }, { "output", 5.0f }, { "unisonCount", 2.0f }, { "unisonDetune", 12.0f },
            { "stereoSpread", 35.0f }, { "lfoRate", 8.0f }, { "mod1Source", 1.0f }, { "mod1Dest", 15.0f },
            { "mod1Amount", 20.0f }
        }, "Pluck"),
        makeFactory ("Ukulele", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 30.0f }, { "cutoff", 3500.0f }, { "resonance", 12.0f },
            { "filterEnvAmount", 2.0f }, { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 250.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 220.0f }, { "output", -2.0f }, { "osc1Width", 15.0f }
        }, "Pluck"),
        makeFactory ("Santoor", {
            { "osc1Wave", 3.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 40.0f }, { "cutoff", 6000.0f }, { "resonance", 25.0f },
            { "filterEnvAmount", 2.2f }, { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 500.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 350.0f }, { "output", -3.0f }, { "osc1Width", 10.0f }, { "ringMod", 20.0f }
        }, "Pluck"),
        makeFactory ("Rubber Pluck", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", -12.0f }, { "osc2Level", 40.0f }, { "cutoff", 600.0f }, { "resonance", 55.0f },
            { "filterEnvAmount", 3.5f }, { "filterAttack", 1.0f }, { "filterDecay", 200.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 150.0f }, { "ampAttack", 1.0f }, { "ampDecay", 250.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 200.0f }, { "output", -4.0f }, { "osc1Width", 30.0f }, { "osc2Width", 50.0f },
            { "glide", 20.0f }
        }, "Pluck"),
        makeFactory ("Metal Pluck", {
            { "osc1Wave", 0.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Octave", 1.0f },
            { "osc2Tune", 24.0f }, { "osc2Level", 50.0f }, { "cutoff", 9000.0f }, { "resonance", 8.0f },
            { "filterEnvAmount", 1.5f }, { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 0.0f },
            { "filterRelease", 220.0f }, { "ampAttack", 1.0f }, { "ampDecay", 700.0f }, { "ampSustain", 0.0f },
            { "ampRelease", 500.0f }, { "output", -3.0f }, { "ringMod", 55.0f }
        }, "Pluck"),

        //--- Expanded: Brass ---------------------------------------------------
        makeFactory ("Tuba", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 0.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 45.0f }, { "cutoff", 700.0f }, { "resonance", 18.0f }, { "filterEnvAmount", 1.6f },
            { "filterAttack", 60.0f }, { "filterDecay", 600.0f }, { "filterSustain", 55.0f }, { "filterRelease", 400.0f },
            { "ampAttack", 60.0f }, { "ampDecay", 600.0f }, { "ampSustain", 75.0f }, { "ampRelease", 400.0f },
            { "output", -6.0f }, { "osc1Octave", -1.0f }, { "osc2Octave", -1.0f }
        }, "Brass"),
        makeFactory ("Muted Stab", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 50.0f }, { "cutoff", 1500.0f }, { "resonance", 45.0f }, { "filterEnvAmount", 2.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 0.0f }, { "filterRelease", 150.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 220.0f }, { "ampSustain", 0.0f }, { "ampRelease", 200.0f },
            { "output", 7.0f }, { "osc1Width", 25.0f }, { "osc2Width", 40.0f }, { "filterMode", 2.0f }
        }, "Brass"),
        makeFactory ("Brass Swell", {
            { "osc1Wave", 2.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 55.0f }, { "cutoff", 1000.0f }, { "resonance", 18.0f }, { "filterEnvAmount", 1.5f },
            { "filterAttack", 1200.0f }, { "filterDecay", 2000.0f }, { "filterSustain", 60.0f }, { "filterRelease", 1500.0f },
            { "ampAttack", 1200.0f }, { "ampDecay", 2000.0f }, { "ampSustain", 85.0f }, { "ampRelease", 2000.0f },
            { "output", -7.0f }, { "osc3Wave", 1.0f }, { "osc3Tune", -12.0f }, { "osc3Level", 30.0f },
            { "unisonCount", 2.0f }, { "unisonDetune", 14.0f }, { "stereoSpread", 50.0f }
        }, "Brass"),

        //--- Expanded: FX ------------------------------------------------------
        makeFactory ("Vinyl Crackle", {
            { "osc1Wave", 2.0f }, { "osc1Level", 0.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 0.0f }, { "cutoff", 2500.0f }, { "resonance", 30.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 1.0f }, { "ampDecay", 1000.0f }, { "ampSustain", 70.0f }, { "ampRelease", 500.0f },
            { "output", 5.0f }, { "noiseLevel", 35.0f }, { "filterMode", 2.0f }, { "lfoWave", 5.0f },
            { "lfoRate", 12.0f }, { "mod1Source", 1.0f }, { "mod1Dest", 15.0f }, { "mod1Amount", 25.0f }
        }, "FX"),
        makeFactory ("Servo", {
            { "osc1Wave", 3.0f }, { "osc1Level", 70.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 50.0f }, { "cutoff", 1800.0f }, { "resonance", 45.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 20.0f }, { "ampDecay", 500.0f }, { "ampSustain", 70.0f }, { "ampRelease", 400.0f },
            { "output", -9.5f }, { "osc1Width", 20.0f }, { "osc2Width", 80.0f }, { "ringMod", 30.0f },
            { "lfoWave", 5.0f }, { "lfoRate", 6.0f }, { "lfoToPitch", 2.5f }, { "mod1Source", 1.0f },
            { "mod1Dest", 10.0f }, { "mod1Amount", 40.0f }
        }, "FX"),
        makeFactory ("Rain", {
            { "osc1Wave", 2.0f }, { "osc1Level", 0.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 0.0f }, { "cutoff", 5000.0f }, { "resonance", 35.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 500.0f }, { "ampDecay", 1500.0f }, { "ampSustain", 80.0f }, { "ampRelease", 2000.0f },
            { "output", -2.5f }, { "noiseLevel", 60.0f }, { "filterMode", 2.0f }, { "lfoWave", 5.0f },
            { "lfoRate", 0.8f }, { "mod1Source", 1.0f }, { "mod1Dest", 15.0f }, { "mod1Amount", 35.0f }
        }, "FX"),
        makeFactory ("Reverse Cymbal", {
            { "osc1Wave", 2.0f }, { "osc1Level", 0.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", 7.0f },
            { "osc2Level", 0.0f }, { "cutoff", 4000.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.5f },
            { "ampAttack", 2500.0f }, { "ampDecay", 200.0f }, { "ampSustain", 0.0f }, { "ampRelease", 50.0f },
            { "output", -6.0f }, { "noiseLevel", 80.0f }, { "filterMode", 1.0f }
        }, "FX"),

        //--- Expanded: Sequence ------------------------------------------------
        makeFactory ("Triplet Arp", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 35.0f }, { "cutoff", 3500.0f }, { "resonance", 22.0f }, { "filterEnvAmount", 1.2f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 180.0f }, { "ampSustain", 10.0f }, { "ampRelease", 160.0f },
            { "seqOn", 0.0f }, { "seqLength", 8.0f }, { "arpRate", 5.0f }, { "arpGate", 32.0f },
            { "output", 1.0f }, { "arpOn", 1.0f }, { "osc1Width", 30.0f }, { "osc2Width", 50.0f },
            { "arpMode", 2.0f }, { "arpOctaves", 2.0f }
        }, "Sequence"),
        makeFactory ("Chord Arp", {
            { "osc1Wave", 1.0f }, { "osc1Level", 80.0f }, { "osc2Wave", 0.0f }, { "osc2Tune", 12.0f },
            { "osc2Level", 40.0f }, { "cutoff", 3000.0f }, { "resonance", 12.0f }, { "filterEnvAmount", 0.8f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 20.0f }, { "ampDecay", 600.0f }, { "ampSustain", 40.0f }, { "ampRelease", 160.0f },
            { "seqOn", 0.0f }, { "seqLength", 8.0f }, { "arpRate", 4.0f }, { "arpGate", 80.0f },
            { "output", 1.0f }, { "arpOn", 1.0f }, { "arpMode", 5.0f }, { "arpOctaves", 1.0f }
        }, "Sequence"),
        makeFactory ("Down Arp", {
            { "osc1Wave", 2.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 3.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 45.0f }, { "cutoff", 2200.0f }, { "resonance", 30.0f }, { "filterEnvAmount", 1.8f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 160.0f }, { "ampSustain", 5.0f }, { "ampRelease", 160.0f },
            { "seqOn", 0.0f }, { "seqLength", 8.0f }, { "arpRate", 6.0f }, { "arpGate", 40.0f },
            { "output", 1.0f }, { "arpOn", 1.0f }, { "osc2Width", 35.0f }, { "arpMode", 1.0f },
            { "arpOctaves", 3.0f }
        }, "Sequence"),
        makeFactory ("Euclidean Seq", {
            { "osc1Wave", 3.0f }, { "osc1Level", 85.0f }, { "osc2Wave", 2.0f }, { "osc2Tune", -12.0f },
            { "osc2Level", 35.0f }, { "cutoff", 1600.0f }, { "resonance", 35.0f }, { "filterEnvAmount", 2.8f },
            { "filterAttack", 1.0f }, { "filterDecay", 160.0f }, { "filterSustain", 5.0f }, { "filterRelease", 140.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 200.0f }, { "ampSustain", 15.0f }, { "ampRelease", 160.0f },
            { "seqOn", 1.0f }, { "seqLength", 16.0f }, { "arpRate", 6.0f }, { "arpGate", 45.0f },
            { "output", 1.5f }, { "osc1Width", 35.0f }, { "seqNote1", 0.0f }, { "seqNote2", 7.0f },
            { "seqNote3", 12.0f }, { "seqNote4", 3.0f }, { "seqNote5", 10.0f }, { "seqNote6", 0.0f },
            { "seqNote7", 7.0f }, { "seqNote8", 15.0f }, { "seqNote9", 0.0f }, { "seqNote10", 7.0f },
            { "seqNote11", 12.0f }, { "seqNote12", 5.0f }, { "seqNote13", 10.0f }, { "seqNote14", 3.0f },
            { "seqNote15", 7.0f }, { "seqNote16", 12.0f }, { "seqStepOn2", 0.0f }, { "seqStepOn3", 0.0f },
            { "seqStepOn5", 0.0f }, { "seqStepOn7", 0.0f }, { "seqStepOn8", 0.0f }, { "seqStepOn10", 0.0f },
            { "seqStepOn12", 0.0f }, { "seqStepOn13", 0.0f }, { "seqStepOn15", 0.0f }, { "seqStepOn16", 0.0f }
        }, "Sequence"),

        //--- Bass Library (v26) ---------------------------------------------------
        makeFactory ("Floor Sub", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 92.0f }, { "osc2Level", 0.0f },
            { "subLevel", 55.0f }, { "subWave", 1.0f }, { "subOctave", 0.0f },
            { "cutoff", 240.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 1.2f },
            { "filterDecay", 320.0f }, { "filterSustain", 22.0f }, { "filterRelease", 240.0f },
            { "ampAttack", 6.0f }, { "ampDecay", 600.0f }, { "ampSustain", 90.0f }, { "ampRelease", 260.0f },
            { "voiceMode", 1.0f }, { "glide", 18.0f }, { "output", -6.0f }
        }, "Bass"),
        makeFactory ("Tunnel Sub", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 80.0f }, { "osc2Level", 0.0f },
            { "subLevel", 80.0f }, { "subWave", 1.0f }, { "subOctave", 1.0f },
            { "cutoff", 180.0f }, { "resonance", 6.0f }, { "filterEnvAmount", 0.8f },
            { "filterDecay", 380.0f }, { "filterSustain", 30.0f }, { "filterRelease", 320.0f },
            { "ampAttack", 12.0f }, { "ampDecay", 700.0f }, { "ampSustain", 92.0f }, { "ampRelease", 420.0f },
            { "drift", 4.0f }, { "output", -7.0f }
        }, "Bass"),
        makeFactory ("Reese Twin", {
            { "osc1Octave", -1.0f }, { "osc1Level", 78.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", -16.0f }, { "osc2Level", 76.0f },
            { "cutoff", 560.0f }, { "resonance", 24.0f }, { "filterEnvAmount", 1.4f },
            { "filterDecay", 550.0f }, { "filterSustain", 40.0f }, { "filterRelease", 280.0f },
            { "ampAttack", 6.0f }, { "ampDecay", 700.0f }, { "ampSustain", 88.0f }, { "ampRelease", 300.0f },
            { "lfoRate", 0.24f }, { "lfoToCutoff", 0.4f }, { "voiceMode", 1.0f }, { "output", -8.5f }
        }, "Bass"),
        makeFactory ("Reese Wide", {
            { "osc1Octave", -1.0f }, { "osc1Level", 72.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", 14.0f }, { "osc2Level", 70.0f },
            { "osc3Octave", -1.0f }, { "osc3Tune", -9.0f }, { "osc3Level", 40.0f },
            { "cutoff", 720.0f }, { "resonance", 18.0f }, { "filterEnvAmount", 1.2f },
            { "filterDecay", 620.0f }, { "filterSustain", 45.0f }, { "filterRelease", 320.0f },
            { "ampAttack", 8.0f }, { "ampDecay", 700.0f }, { "ampSustain", 86.0f }, { "ampRelease", 340.0f },
            { "unisonCount", 3.0f }, { "unisonDetune", 20.0f }, { "stereoSpread", 45.0f }, { "output", -9.0f }
        }, "Bass"),
        makeFactory ("Acid Slide", {
            { "osc1Wave", 3.0f }, { "osc1Octave", -1.0f }, { "osc1Width", 25.0f }, { "osc1Level", 92.0f },
            { "osc2Level", 0.0f },
            { "cutoff", 280.0f }, { "resonance", 72.0f }, { "filterEnvAmount", 4.2f },
            { "filterAttack", 1.0f }, { "filterDecay", 190.0f }, { "filterSustain", 0.0f }, { "filterRelease", 160.0f },
            { "filterDrive", 20.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 300.0f }, { "ampSustain", 45.0f }, { "ampRelease", 170.0f },
            { "glide", 70.0f }, { "voiceMode", 1.0f }, { "output", -5.0f }
        }, "Bass"),
        makeFactory ("Acid Squeal", {
            { "osc1Wave", 3.0f }, { "osc1Octave", -1.0f }, { "osc1Width", 12.0f }, { "osc1Level", 90.0f },
            { "osc2Level", 0.0f },
            { "cutoff", 320.0f }, { "resonance", 66.0f }, { "filterEnvAmount", 3.6f },
            { "filterAttack", 1.0f }, { "filterDecay", 140.0f }, { "filterSustain", 5.0f }, { "filterRelease", 120.0f },
            { "filterDrive", 45.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 220.0f }, { "ampSustain", 38.0f }, { "ampRelease", 140.0f },
            { "glide", 45.0f }, { "voiceMode", 1.0f }, { "output", -5.5f }
        }, "Bass"),
        makeFactory ("FM Thump", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 80.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 19.0f }, { "osc2Level", 60.0f },
            { "ringMod", 55.0f },
            { "cutoff", 900.0f }, { "resonance", 22.0f }, { "filterEnvAmount", 1.8f },
            { "filterAttack", 1.0f }, { "filterDecay", 240.0f }, { "filterSustain", 8.0f }, { "filterRelease", 180.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 380.0f }, { "ampSustain", 62.0f }, { "ampRelease", 200.0f },
            { "output", -7.0f }
        }, "Bass"),
        makeFactory ("FM Snap", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 1.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 31.0f }, { "osc2Level", 45.0f },
            { "ringMod", 72.0f },
            { "cutoff", 1200.0f }, { "resonance", 16.0f }, { "filterEnvAmount", 2.4f },
            { "filterAttack", 1.0f }, { "filterDecay", 160.0f }, { "filterSustain", 0.0f }, { "filterRelease", 130.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 260.0f }, { "ampSustain", 30.0f }, { "ampRelease", 150.0f },
            { "voiceMode", 1.0f }, { "output", -6.0f }
        }, "Bass"),
        makeFactory ("Pluck Bass", {
            { "osc1Octave", -1.0f }, { "osc1Level", 88.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f },
            { "osc2Width", 30.0f }, { "osc2Level", 40.0f },
            { "cutoff", 600.0f }, { "resonance", 30.0f }, { "filterEnvAmount", 3.2f },
            { "filterAttack", 1.0f }, { "filterDecay", 200.0f }, { "filterSustain", 0.0f }, { "filterRelease", 160.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 320.0f }, { "ampSustain", 18.0f }, { "ampRelease", 190.0f },
            { "output", -6.0f }
        }, "Bass"),
        makeFactory ("Thumb Pluck", {
            { "osc1Wave", 1.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 90.0f },
            { "osc2Wave", 0.0f }, { "osc2Tune", 12.0f }, { "osc2Level", 35.0f },
            { "noiseLevel", 4.0f },
            { "cutoff", 1100.0f }, { "resonance", 14.0f }, { "filterEnvAmount", 2.4f },
            { "filterAttack", 1.0f }, { "filterDecay", 150.0f }, { "filterSustain", 0.0f }, { "filterRelease", 130.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 240.0f }, { "ampSustain", 12.0f }, { "ampRelease", 170.0f },
            { "output", -5.5f }
        }, "Bass"),
        makeFactory ("Wobble Low", {
            { "osc1Octave", -1.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 5.0f },
            { "osc2Width", 30.0f }, { "osc2Level", 55.0f },
            { "cutoff", 300.0f }, { "resonance", 46.0f }, { "filterEnvAmount", 1.6f },
            { "filterDecay", 480.0f }, { "filterSustain", 42.0f }, { "filterRelease", 240.0f },
            { "ampAttack", 4.0f }, { "ampDecay", 500.0f }, { "ampSustain", 92.0f }, { "ampRelease", 220.0f },
            { "lfoWave", 3.0f }, { "lfoRate", 2.2f }, { "lfoToCutoff", 1.6f }, { "output", -9.0f }
        }, "Bass"),
        makeFactory ("Wobble Wide", {
            { "osc1Wave", 3.0f }, { "osc1Octave", -1.0f }, { "osc1Width", 40.0f }, { "osc1Level", 80.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", -6.0f }, { "osc2Level", 65.0f },
            { "cutoff", 420.0f }, { "resonance", 38.0f }, { "filterEnvAmount", 1.4f },
            { "filterDecay", 520.0f }, { "filterSustain", 44.0f }, { "filterRelease", 260.0f },
            { "ampAttack", 5.0f }, { "ampDecay", 520.0f }, { "ampSustain", 90.0f }, { "ampRelease", 240.0f },
            { "lfoWave", 4.0f }, { "lfoRate", 3.4f }, { "lfoToCutoff", 2.2f },
            { "unisonCount", 2.0f }, { "unisonDetune", 16.0f }, { "stereoSpread", 40.0f }, { "output", -9.5f }
        }, "Bass"),
        makeFactory ("Vintage Bass", {
            { "osc1Octave", -1.0f }, { "osc1Level", 82.0f },
            { "osc2Wave", 1.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 4.0f }, { "osc2Level", 48.0f },
            { "cutoff", 520.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 2.0f },
            { "filterDecay", 340.0f }, { "filterSustain", 18.0f }, { "filterRelease", 240.0f },
            { "filterDrive", 12.0f },
            { "ampAttack", 3.0f }, { "ampDecay", 420.0f }, { "ampSustain", 78.0f }, { "ampRelease", 230.0f },
            { "drift", 12.0f }, { "voiceMode", 1.0f }, { "glide", 24.0f }, { "output", -6.0f }
        }, "Bass"),
        makeFactory ("Warm Bass", {
            { "osc1Wave", 0.0f }, { "osc1Octave", -1.0f }, { "osc1Level", 70.0f },
            { "osc2Wave", 1.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 55.0f },
            { "cutoff", 760.0f }, { "resonance", 8.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 14.0f }, { "filterDecay", 500.0f }, { "filterSustain", 55.0f }, { "filterRelease", 400.0f },
            { "ampAttack", 16.0f }, { "ampDecay", 600.0f }, { "ampSustain", 84.0f }, { "ampRelease", 420.0f },
            { "drift", 8.0f }, { "output", -5.0f }
        }, "Bass"),
        makeFactory ("Dirty Bass", {
            { "osc1Wave", 3.0f }, { "osc1Octave", -1.0f }, { "osc1Width", 35.0f }, { "osc1Level", 88.0f },
            { "osc2Octave", -1.0f }, { "osc2Tune", -12.0f }, { "osc2Level", 50.0f },
            { "filterDrive", 78.0f },
            { "cutoff", 480.0f }, { "resonance", 32.0f }, { "filterEnvAmount", 2.6f },
            { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 14.0f }, { "filterRelease", 200.0f },
            { "ampAttack", 2.0f }, { "ampDecay", 380.0f }, { "ampSustain", 70.0f }, { "ampRelease", 210.0f },
            { "output", -7.0f }
        }, "Bass"),
        makeFactory ("Crushed Bass", {
            { "osc1Wave", 3.0f }, { "osc1Octave", -1.0f }, { "osc1Width", 45.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", -1.0f }, { "osc2Tune", 12.0f },
            { "osc2Width", 20.0f }, { "osc2Level", 45.0f },
            { "noiseLevel", 5.0f }, { "filterDrive", 92.0f },
            { "cutoff", 900.0f }, { "resonance", 52.0f }, { "filterEnvAmount", 3.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 180.0f }, { "filterSustain", 0.0f }, { "filterRelease", 150.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 300.0f }, { "ampSustain", 50.0f }, { "ampRelease", 180.0f },
            { "output", -5.0f }
        }, "Bass"),

        //--- Lead Library (v26) ---------------------------------------------------
        makeFactory ("Wide Saw", {
            { "osc1Level", 78.0f }, { "osc2Tune", 9.0f }, { "osc2Level", 62.0f },
            { "osc3Tune", -9.0f }, { "osc3Level", 48.0f },
            { "cutoff", 6200.0f }, { "resonance", 14.0f }, { "filterEnvAmount", 1.0f },
            { "filterDecay", 500.0f }, { "filterSustain", 55.0f }, { "filterRelease", 400.0f },
            { "ampAttack", 6.0f }, { "ampDecay", 400.0f }, { "ampSustain", 78.0f }, { "ampRelease", 380.0f },
            { "unisonCount", 3.0f }, { "unisonDetune", 18.0f }, { "stereoSpread", 55.0f }, { "output", -8.0f }
        }, "Lead"),
        makeFactory ("Saw Stack", {
            { "osc1Level", 82.0f }, { "osc2Tune", 12.0f }, { "osc2Level", 55.0f },
            { "osc3Tune", 7.0f }, { "osc3Level", 40.0f },
            { "cutoff", 5000.0f }, { "resonance", 20.0f }, { "filterEnvAmount", 1.3f },
            { "filterDecay", 450.0f }, { "filterSustain", 50.0f }, { "filterRelease", 360.0f },
            { "ampAttack", 4.0f }, { "ampDecay", 380.0f }, { "ampSustain", 76.0f }, { "ampRelease", 350.0f },
            { "unisonCount", 2.0f }, { "unisonDetune", 22.0f }, { "stereoSpread", 35.0f },
            { "drift", 8.0f }, { "output", -9.5f }
        }, "Lead"),
        makeFactory ("Hollow Square", {
            { "osc1Wave", 3.0f }, { "osc1Width", 14.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Width", 88.0f }, { "osc2Tune", -12.0f }, { "osc2Level", 55.0f },
            { "cutoff", 4600.0f }, { "resonance", 18.0f }, { "filterEnvAmount", 1.2f },
            { "filterDecay", 420.0f }, { "filterSustain", 55.0f }, { "filterRelease", 320.0f },
            { "ampAttack", 8.0f }, { "ampDecay", 350.0f }, { "ampSustain", 74.0f }, { "ampRelease", 300.0f },
            { "output", -10.0f }
        }, "Lead"),
        makeFactory ("Square Buzz", {
            { "osc1Wave", 3.0f }, { "osc1Width", 50.0f }, { "osc1Level", 88.0f },
            { "osc2Wave", 3.0f }, { "osc2Width", 25.0f }, { "osc2Tune", 5.0f }, { "osc2Level", 52.0f },
            { "filterDrive", 30.0f },
            { "cutoff", 3800.0f }, { "resonance", 34.0f }, { "filterEnvAmount", 1.8f },
            { "filterAttack", 1.0f }, { "filterDecay", 280.0f }, { "filterSustain", 30.0f }, { "filterRelease", 250.0f },
            { "ampAttack", 3.0f }, { "ampDecay", 300.0f }, { "ampSustain", 72.0f }, { "ampRelease", 260.0f },
            { "output", -10.5f }
        }, "Lead"),
        makeFactory ("Sync Rise", {
            { "osc1Level", 82.0f },
            { "osc2Tune", 24.0f }, { "osc2Level", 58.0f }, { "syncOsc2", 1.0f },
            { "cutoff", 3000.0f }, { "resonance", 26.0f }, { "filterEnvAmount", 2.4f },
            { "filterAttack", 20.0f }, { "filterDecay", 700.0f }, { "filterSustain", 45.0f }, { "filterRelease", 500.0f },
            { "ampAttack", 6.0f }, { "ampDecay", 450.0f }, { "ampSustain", 78.0f }, { "ampRelease", 450.0f },
            { "output", -8.0f }
        }, "Lead"),
        makeFactory ("Sync Bite", {
            { "osc1Wave", 3.0f }, { "osc1Width", 30.0f }, { "osc1Level", 80.0f },
            { "osc2Tune", 19.0f }, { "osc2Level", 62.0f }, { "syncOsc2", 1.0f },
            { "cutoff", 2600.0f }, { "resonance", 40.0f }, { "filterEnvAmount", 2.8f },
            { "filterAttack", 1.0f }, { "filterDecay", 320.0f }, { "filterSustain", 30.0f }, { "filterRelease", 260.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 300.0f }, { "ampSustain", 80.0f }, { "ampRelease", 240.0f },
            { "voiceMode", 1.0f }, { "glide", 40.0f }, { "output", -9.0f }
        }, "Lead"),
        makeFactory ("Soft Flute", {
            { "osc1Wave", 0.0f }, { "osc1Level", 85.0f },
            { "osc2Wave", 1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 30.0f },
            { "noiseLevel", 2.0f },
            { "cutoff", 3200.0f }, { "resonance", 6.0f }, { "filterEnvAmount", 0.6f },
            { "filterAttack", 60.0f }, { "filterDecay", 500.0f }, { "filterSustain", 60.0f }, { "filterRelease", 500.0f },
            { "ampAttack", 90.0f }, { "ampDecay", 500.0f }, { "ampSustain", 86.0f }, { "ampRelease", 600.0f },
            { "lfoRate", 4.8f }, { "lfoToPitch", 0.06f }, { "output", -6.0f }
        }, "Lead"),
        makeFactory ("Velvet Lead", {
            { "osc1Wave", 1.0f }, { "osc1Level", 80.0f },
            { "osc2Wave", 0.0f }, { "osc2Tune", 4.0f }, { "osc2Level", 45.0f },
            { "cutoff", 2600.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 0.8f },
            { "filterAttack", 40.0f }, { "filterDecay", 600.0f }, { "filterSustain", 60.0f }, { "filterRelease", 600.0f },
            { "ampAttack", 60.0f }, { "ampDecay", 600.0f }, { "ampSustain", 84.0f }, { "ampRelease", 700.0f },
            { "lfoRate", 5.0f }, { "lfoToPitch", 0.05f }, { "output", -6.5f }
        }, "Lead"),
        makeFactory ("Glide Lead", {
            { "osc1Level", 85.0f },
            { "osc2Wave", 3.0f }, { "osc2Width", 40.0f }, { "osc2Tune", -12.0f }, { "osc2Level", 40.0f },
            { "cutoff", 3400.0f }, { "resonance", 24.0f }, { "filterEnvAmount", 1.6f },
            { "filterDecay", 500.0f }, { "filterSustain", 50.0f }, { "filterRelease", 400.0f },
            { "ampAttack", 10.0f }, { "ampDecay", 500.0f }, { "ampSustain", 82.0f }, { "ampRelease", 400.0f },
            { "glide", 260.0f }, { "voiceMode", 2.0f }, { "output", -7.0f }
        }, "Lead"),
        makeFactory ("Slide Lead", {
            { "osc1Wave", 3.0f }, { "osc1Width", 35.0f }, { "osc1Level", 82.0f },
            { "osc2Tune", 12.0f }, { "osc2Level", 45.0f },
            { "cutoff", 2800.0f }, { "resonance", 30.0f }, { "filterEnvAmount", 1.8f },
            { "filterDecay", 520.0f }, { "filterSustain", 50.0f }, { "filterRelease", 420.0f },
            { "ampAttack", 12.0f }, { "ampDecay", 600.0f }, { "ampSustain", 80.0f }, { "ampRelease", 450.0f },
            { "glide", 160.0f }, { "voiceMode", 1.0f }, { "drift", 10.0f }, { "output", -7.5f }
        }, "Lead"),
        makeFactory ("Scream Lead", {
            { "osc1Level", 88.0f }, { "osc2Tune", 25.0f }, { "osc2Level", 62.0f },
            { "filterDrive", 45.0f },
            { "cutoff", 5000.0f }, { "resonance", 58.0f }, { "filterEnvAmount", 2.6f },
            { "filterAttack", 1.0f }, { "filterDecay", 300.0f }, { "filterSustain", 55.0f }, { "filterRelease", 250.0f },
            { "ampAttack", 2.0f }, { "ampDecay", 300.0f }, { "ampSustain", 85.0f }, { "ampRelease", 250.0f },
            { "lfoRate", 5.8f }, { "lfoToPitch", 0.3f }, { "output", -9.0f }
        }, "Lead"),
        makeFactory ("Shriek Lead", {
            { "osc1Wave", 3.0f }, { "osc1Width", 22.0f }, { "osc1Level", 85.0f },
            { "osc2Tune", 31.0f }, { "osc2Level", 55.0f },
            { "cutoff", 7000.0f }, { "resonance", 68.0f }, { "filterEnvAmount", 3.2f },
            { "filterAttack", 1.0f }, { "filterDecay", 220.0f }, { "filterSustain", 40.0f }, { "filterRelease", 200.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 260.0f }, { "ampSustain", 84.0f }, { "ampRelease", 220.0f },
            { "lfoRate", 6.4f }, { "lfoToCutoff", 1.4f }, { "output", -10.0f }
        }, "Lead"),
        makeFactory ("8-Bit Lead", {
            { "osc1Wave", 3.0f }, { "osc1Width", 50.0f }, { "osc1Level", 88.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f }, { "osc2Width", 25.0f }, { "osc2Level", 40.0f },
            { "cutoff", 12000.0f }, { "resonance", 4.0f }, { "filterEnvAmount", 0.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 100.0f }, { "filterSustain", 90.0f }, { "filterRelease", 90.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 120.0f }, { "ampSustain", 92.0f }, { "ampRelease", 90.0f },
            { "voiceMode", 1.0f }, { "output", -8.0f }
        }, "Lead"),
        makeFactory ("Chip Blip", {
            { "osc1Wave", 3.0f }, { "osc1Width", 12.0f }, { "osc1Level", 90.0f },
            { "osc2Wave", 3.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 12.0f },
            { "osc2Width", 65.0f }, { "osc2Level", 30.0f },
            { "cutoff", 9000.0f }, { "resonance", 10.0f }, { "filterEnvAmount", 1.0f },
            { "filterAttack", 1.0f }, { "filterDecay", 90.0f }, { "filterSustain", 0.0f }, { "filterRelease", 80.0f },
            { "ampAttack", 1.0f }, { "ampDecay", 140.0f }, { "ampSustain", 60.0f }, { "ampRelease", 100.0f },
            { "voiceMode", 1.0f }, { "output", -7.5f }
        }, "Lead"),
        makeFactory ("Bell Lead", {
            { "osc1Wave", 0.0f }, { "osc1Level", 78.0f },
            { "osc2Wave", 0.0f }, { "osc2Octave", 2.0f }, { "osc2Tune", 3.0f }, { "osc2Level", 35.0f },
            { "ringMod", 45.0f },
            { "cutoff", 9000.0f }, { "resonance", 6.0f }, { "filterEnvAmount", 0.4f },
            { "filterAttack", 1.0f }, { "filterDecay", 900.0f }, { "filterSustain", 20.0f }, { "filterRelease", 800.0f },
            { "ampAttack", 2.0f }, { "ampDecay", 1200.0f }, { "ampSustain", 25.0f }, { "ampRelease", 1100.0f },
            { "output", -6.0f }
        }, "Lead"),
        makeFactory ("Chime Lead", {
            { "osc1Wave", 0.0f }, { "osc1Level", 72.0f },
            { "osc2Wave", 1.0f }, { "osc2Octave", 1.0f }, { "osc2Tune", 7.0f }, { "osc2Level", 40.0f },
            { "ringMod", 28.0f },
            { "cutoff", 10000.0f }, { "resonance", 8.0f }, { "filterEnvAmount", 0.5f },
            { "filterAttack", 1.0f }, { "filterDecay", 800.0f }, { "filterSustain", 25.0f }, { "filterRelease", 700.0f },
            { "ampAttack", 3.0f }, { "ampDecay", 900.0f }, { "ampSustain", 40.0f }, { "ampRelease", 1000.0f },
            { "lfoRate", 6.0f }, { "lfoToPitch", 0.08f }, { "output", -6.5f }
        }, "Lead"),

        //--- Surprise Me (v0.9; randomizer'dan tohumlu) ---------------------------
        makeSurprise ("Lucky Dice", 10241, -3.9f),
        makeSurprise ("Happy Accident", 20483, -5.2f),
        makeSurprise ("Coin Toss", 30727, 0.4f),
        makeSurprise ("Wild Card", 40961, -3.9f),
        makeSurprise ("Roll Again", 51251, 3.9f),
        makeSurprise ("Chance Pad", 61493, -4.2f),
        makeSurprise ("Random Walk", 71681, -6.6f),
        makeSurprise ("Serendipity", 81923, 0.0f),

    };
    }
} // namespace

const std::vector<SynthPreset>& synthPresets()
{
    static const std::vector<SynthPreset> list = build();
    return list;
}

std::vector<int> synthPresetMenuOrder()
{
    std::vector<juce::String> groups;
    const auto& presets = synthPresets();

    for (const auto& preset : presets)
        if (std::find (groups.begin(), groups.end(), preset.category) == groups.end())
            groups.push_back (preset.category);

    std::vector<int> order;

    for (const auto& group : groups)
        for (int i = 0; i < (int) presets.size(); ++i)
            if (presets[(std::size_t) i].category == group)
                order.push_back (i);

    return order;
}

} // namespace phree::m3
