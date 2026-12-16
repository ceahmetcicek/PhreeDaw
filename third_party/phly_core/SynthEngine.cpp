#include "SynthEngine.h"

#include <cmath>

#include "SynthVoice.h"

namespace phly::core
{
namespace
{
//==============================================================================
/** Çıkışta şeffaf soft limit: 0.9'un altında hiç dokunmaz, üstünde yumuşar. */
float softLimit (float x) noexcept
{
    constexpr float knee = 0.9f;
    const auto magnitude = std::abs (x);

    if (magnitude <= knee)
        return x;

    const auto limited = knee + (1.0f - knee) * std::tanh ((magnitude - knee) / (1.0f - knee));
    return std::copysign (limited, x);
}

//==============================================================================
/** Synth için tek "ses" tanımı: tüm notalara ve kanallara uygulanır. */
struct SynthSound final : public juce::SynthesiserSound
{
    bool appliesToNote (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

//==============================================================================
/** "+1" / "0" / "-2" biçimi (işaretli tam sayı). */
juce::String signedInt (float value)
{
    const auto number = juce::roundToInt (value);
    return (number > 0 ? "+" : "") + juce::String (number);
}

/** "+1.5" / "0.0" biçimi (işaretli ondalık). */
juce::String signedDecimal (float value)
{
    return (value > 0.0f ? "+" : "") + juce::String (value, 1);
}

juce::String millisecondsValue (float value)
{
    return value >= 1000.0f ? juce::String (value / 1000.0f, 2)
                            : juce::String (juce::roundToInt (value));
}

juce::String millisecondsUnit (float value)
{
    return value >= 1000.0f ? "s" : "ms";
}

juce::String frequencyValue (float value)
{
    return value < 1000.0f ? juce::String (juce::roundToInt (value))
                           : juce::String (value / 1000.0f, 2);
}

juce::String frequencyUnit (float value)
{
    return value < 1000.0f ? "Hz" : "kHz";
}

juce::NormalisableRange<float> logRange (float minimum, float maximum, float centre)
{
    juce::NormalisableRange<float> range { minimum, maximum };
    range.setSkewForCentre (centre);
    return range;
}
} // namespace

//==============================================================================
juce::StringArray SynthEngine::getModSourceChoices()
{
    return { "Off", "LFO 1", "LFO 2", "Amp Env", "Filter Env", "Mod Env",
             "Velocity", "Mod Wheel", "Aftertouch", "Key Track" };
}

juce::StringArray SynthEngine::getModDestinationChoices()
{
    return { "Off", "Pitch",
             "OSC 1 Level", "OSC 2 Level", "OSC 3 Level", "Sub Level", "Noise Level",
             "OSC 1 Width", "OSC 2 Width", "OSC 3 Width",
             "Filter A Cutoff", "Filter B Cutoff",
             "Filter A Reso", "Filter B Reso",
             "Pan", "Amp Level" };
}

//==============================================================================
const ModuleType& SynthEngine::getParamType()
{
    static const ModuleType type = []
    {
        ModuleType result;
        result.typeId      = "synth";
        result.displayName = "PHLYSYNTH";

        //--- Yardımcılar ------------------------------------------------------
        const auto knob = [] (juce::String id, juce::String name,
                              juce::NormalisableRange<float> range, float defaultValue,
                              std::function<juce::String (float)> displayValue,
                              std::function<juce::String (float)> displayUnit,
                              std::function<float (const juce::String&)> parse = {},
                              bool bipolar = false)
        {
            ParamDescriptor descriptor;
            descriptor.id   = std::move (id);
            descriptor.name = std::move (name);
            descriptor.kind = ParamKind::Knob;
            descriptor.range = std::move (range);
            descriptor.defaultValue = defaultValue;
            descriptor.displayValueFromValue = std::move (displayValue);
            descriptor.displayUnitFromValue  = std::move (displayUnit);
            descriptor.bipolar = bipolar;

            // DAW metni: "6.00 kHz", "10 ms", "+7 ct"...
            const auto display = descriptor.displayValueFromValue;
            const auto unit    = descriptor.displayUnitFromValue;
            descriptor.textFromValue = [display, unit] (float value)
            {
                const auto unitText = unit != nullptr ? unit (value) : juce::String();
                const auto valueText = display != nullptr ? display (value) : juce::String (value, 2);
                return unitText.isEmpty() ? valueText : valueText + " " + unitText;
            };

            descriptor.valueFromText = std::move (parse);
            return descriptor;
        };

        const auto choice = [] (juce::String id, juce::String name,
                                juce::StringArray choices, int defaultIndex)
        {
            ParamDescriptor descriptor;
            descriptor.id   = std::move (id);
            descriptor.name = std::move (name);
            descriptor.kind = ParamKind::Selector;
            descriptor.choices = std::move (choices);
            descriptor.defaultValue = static_cast<float> (defaultIndex);
            descriptor.range = { 0.0f, static_cast<float> (descriptor.choices.size() - 1), 1.0f };
            return descriptor;
        };

        const auto toggle = [] (juce::String id, juce::String name, bool defaultOn)
        {
            ParamDescriptor descriptor;
            descriptor.id   = std::move (id);
            descriptor.name = std::move (name);
            descriptor.kind = ParamKind::Toggle;
            descriptor.range = { 0.0f, 1.0f, 1.0f };
            descriptor.defaultValue = defaultOn ? 1.0f : 0.0f;
            return descriptor;
        };

        const auto parsePercent = [] (const juce::String& text)
        {
            return juce::jlimit (0.0f, 100.0f, text.getFloatValue());
        };

        const auto parseSignedPercent = [] (const juce::String& text)
        {
            return juce::jlimit (-100.0f, 100.0f, text.getFloatValue());
        };

        const auto parseCutoff = [] (const juce::String& text)
        {
            const auto trimmed = text.trim();
            const auto multiplier = trimmed.containsIgnoreCase ("k") ? 1000.0f : 1.0f;
            return juce::jlimit (20.0f, 20000.0f, trimmed.getFloatValue() * multiplier);
        };

        const auto parseTime = [] (float minimum, float maximum)
        {
            return [minimum, maximum] (const juce::String& text)
            {
                const auto trimmed = text.trim();
                const auto isSeconds = trimmed.containsIgnoreCase ("s")
                                       && ! trimmed.containsIgnoreCase ("ms");
                const auto multiplier = isSeconds ? 1000.0f : 1.0f;
                return juce::jlimit (minimum, maximum, trimmed.getFloatValue() * multiplier);
            };
        };

        const auto parseSigned = [] (float minimum, float maximum)
        {
            return [minimum, maximum] (const juce::String& text)
            {
                return juce::jlimit (minimum, maximum, text.getFloatValue());
            };
        };

        const auto waveformChoices = juce::StringArray { "Sine", "Triangle", "Saw", "Pulse" };
        const auto lfoChoices      = juce::StringArray { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "S&H" };
        const auto filterChoices   = juce::StringArray { "Low-pass", "High-pass", "Band-pass", "Notch" };
        const auto modSourceChoices = getModSourceChoices();
        const auto modDestinationChoices = getModDestinationChoices();

        const auto tuneRange = juce::NormalisableRange<float> { -50.0f, 50.0f, 1.0f };
        const auto octaveRange = juce::NormalisableRange<float> { -2.0f, 2.0f, 1.0f };
        const auto widthRange = juce::NormalisableRange<float> { 5.0f, 95.0f, 1.0f };
        const auto levelRange = juce::NormalisableRange<float> { 0.0f, 100.0f, 1.0f };
        const auto envAmountRange = juce::NormalisableRange<float> { -5.0f, 5.0f, 0.01f };
        const auto lfoPitchRange = juce::NormalisableRange<float> { -12.0f, 12.0f, 0.01f };

        const auto percent = [] (float value) { return juce::String (juce::roundToInt (value)); };
        const auto percentUnit = [] (float) { return juce::String ("%"); };

        const auto centValue = [] (float value) { return signedInt (value); };
        const auto centUnit  = [] (float) { return juce::String ("ct"); };

        const auto octaveValue = [] (float value)
        {
            return value == 0.0f ? juce::String ("0") : signedInt (value);
        };
        const auto octaveUnit = [] (float) { return juce::String ("oct"); };

        const auto decibelValue = [] (float value) { return signedDecimal (value); };
        const auto decibelUnit  = [] (float) { return juce::String ("dB"); };

        const auto semitoneValue = [] (float value) { return signedDecimal (value); };
        const auto semitoneUnit  = [] (float) { return juce::String ("st"); };

        const auto lfoRateValue = [] (float value) { return juce::String (value, 2); };
        const auto lfoRateUnit  = [] (float) { return juce::String ("Hz"); };

        const auto phaseValue = [] (float value) { return juce::String (juce::roundToInt (value)); };
        const auto phaseUnit  = [] (float) { return juce::String ("deg"); };

        const auto detuneValue = [] (float value) { return juce::String (juce::roundToInt (value)); };
        const auto detuneUnit  = [] (float) { return juce::String ("ct"); };

        // Step sequencer: adım notası işaretli tam sayı ("+7", "0", "-12"),
        // uzunluk ise tam sayı ("16"). İkisi de yazıyla da girilebilir.
        const auto seqNoteValue = [] (float value)
        {
            return juce::roundToInt (value) == 0 ? juce::String ("0") : signedInt (value);
        };
        const auto seqNoteUnit = [] (float) { return juce::String ("st"); };

        const auto stepCountValue = [] (float value)
        {
            return juce::String (juce::roundToInt (value));
        };
        const auto stepCountUnit = [] (float) { return juce::String ("steps"); };

        const auto parseStepCount = [] (const juce::String& text)
        {
            return juce::jlimit (1.0f, (float) Arpeggiator::maxSeqSteps,
                                 (float) text.getIntValue());
        };

        //--- Osilatörler ------------------------------------------------------
        // v0.1 uyumluluğu: OSC1/OSC2 varsayılanları değişmedi. OSC3 varsayılan
        // olarak kapalıdır; eski presetler aynı sesi verir.
        const std::array<float, 3> defaultTune  { 0.0f, 7.0f, 0.0f };
        const std::array<float, 3> defaultLevel { 80.0f, 55.0f, 0.0f };

        for (int oscillator = 1; oscillator <= 3; ++oscillator)
        {
            const auto index = static_cast<size_t> (oscillator - 1);
            const auto prefix = "osc" + juce::String (oscillator);

            result.params.push_back (choice (prefix + "Wave",
                                             "Osc " + juce::String (oscillator) + " Wave",
                                             waveformChoices, 2)); // Saw

            result.params.push_back (knob (prefix + "Octave",
                                           "Osc " + juce::String (oscillator) + " Octave",
                                           octaveRange, 0.0f,
                                           octaveValue, octaveUnit,
                                           parseSigned (-2.0f, 2.0f), true));

            result.params.push_back (knob (prefix + "Tune",
                                           "Osc " + juce::String (oscillator) + " Tune",
                                           tuneRange, defaultTune[index],
                                           centValue, centUnit,
                                           parseSigned (-50.0f, 50.0f), true));

            result.params.push_back (knob (prefix + "Level",
                                           "Osc " + juce::String (oscillator) + " Level",
                                           levelRange, defaultLevel[index],
                                           percent, percentUnit, parsePercent));

            result.params.push_back (knob (prefix + "Width",
                                           "Osc " + juce::String (oscillator) + " Width",
                                           widthRange, 50.0f,
                                           percent, percentUnit, parsePercent));
        }

        //--- Alt osilatör -----------------------------------------------------
        result.params.push_back (knob ("subLevel", "Sub Level",
                                       levelRange, 0.0f,
                                       percent, percentUnit, parsePercent));

        result.params.push_back (choice ("subWave", "Sub Wave",
                                         juce::StringArray { "Square", "Sine" }, 0));

        result.params.push_back (choice ("subOctave", "Sub Octave",
                                         juce::StringArray { "-1 Oct", "-2 Oct" }, 0));

        result.params.push_back (knob ("noiseLevel", "Noise Level",
                                       levelRange, 0.0f,
                                       percent, percentUnit, parsePercent));

        //--- Filtre -----------------------------------------------------------
        result.params.push_back (knob ("cutoff", "Cutoff",
                                       logRange (20.0f, 20000.0f, 632.45553f), 6000.0f,
                                       frequencyValue, frequencyUnit, parseCutoff));

        result.params.push_back (knob ("resonance", "Resonance",
                                       { 0.0f, 100.0f, 1.0f }, 15.0f,
                                       percent, percentUnit, parsePercent));

        result.params.push_back (choice ("filterMode", "Filter Mode",
                                         filterChoices, 0));

        result.params.push_back (knob ("filterEnvAmount", "Filter Env Amount",
                                       envAmountRange, 1.5f,
                                       signedDecimal, octaveUnit,
                                       parseSigned (-5.0f, 5.0f), true));

        result.params.push_back (knob ("filterDrive", "Filter Drive",
                                       { 0.0f, 100.0f, 1.0f }, 0.0f,
                                       percent, percentUnit, parsePercent));

        //--- İkinci filtre (B) ------------------------------------------------
        result.params.push_back (toggle ("filterBOn", "Filter B On", false));

        result.params.push_back (knob ("filterBCutoff", "Filter B Cutoff",
                                       logRange (20.0f, 20000.0f, 632.45553f), 6000.0f,
                                       frequencyValue, frequencyUnit, parseCutoff));

        result.params.push_back (knob ("filterBResonance", "Filter B Resonance",
                                       { 0.0f, 100.0f, 1.0f }, 15.0f,
                                       percent, percentUnit, parsePercent));

        result.params.push_back (choice ("filterBMode", "Filter B Mode",
                                         filterChoices, 0));

        result.params.push_back (knob ("filterBEnvAmount", "Filter B Env Amount",
                                       envAmountRange, 0.0f,
                                       signedDecimal, octaveUnit,
                                       parseSigned (-5.0f, 5.0f), true));

        result.params.push_back (choice ("filterRouting", "Filter Routing",
                                         juce::StringArray { "Serial", "Parallel" }, 0));

        //--- Filtre zarfı -----------------------------------------------------
        result.params.push_back (knob ("filterAttack", "Filter Attack",
                                       logRange (1.0f, 5000.0f, 100.0f), 5.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (1.0f, 5000.0f)));

        result.params.push_back (knob ("filterDecay", "Filter Decay",
                                       logRange (1.0f, 5000.0f, 300.0f), 400.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (1.0f, 5000.0f)));

        result.params.push_back (knob ("filterSustain", "Filter Sustain",
                                       { 0.0f, 100.0f, 1.0f }, 25.0f,
                                       percent, percentUnit, parsePercent));

        result.params.push_back (knob ("filterRelease", "Filter Release",
                                       logRange (5.0f, 10000.0f, 400.0f), 400.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (5.0f, 10000.0f)));

        //--- Amp zarfı --------------------------------------------------------
        result.params.push_back (knob ("ampAttack", "Amp Attack",
                                       logRange (1.0f, 5000.0f, 100.0f), 10.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (1.0f, 5000.0f)));

        result.params.push_back (knob ("ampDecay", "Amp Decay",
                                       logRange (1.0f, 5000.0f, 300.0f), 500.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (1.0f, 5000.0f)));

        result.params.push_back (knob ("ampSustain", "Amp Sustain",
                                       { 0.0f, 100.0f, 1.0f }, 65.0f,
                                       percent, percentUnit, parsePercent));

        result.params.push_back (knob ("ampRelease", "Amp Release",
                                       logRange (5.0f, 10000.0f, 400.0f), 600.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (5.0f, 10000.0f)));

        //--- LFO --------------------------------------------------------------
        result.params.push_back (choice ("lfoWave", "LFO Wave", lfoChoices, 0));

        result.params.push_back (knob ("lfoRate", "LFO Rate",
                                       logRange (0.05f, 20.0f, 1.0f), 4.0f,
                                       lfoRateValue, lfoRateUnit,
                                       parseSigned (0.05f, 20.0f)));

        result.params.push_back (knob ("lfoToCutoff", "LFO to Cutoff",
                                       envAmountRange, 0.0f,
                                       signedDecimal, octaveUnit,
                                       parseSigned (-5.0f, 5.0f), true));

        result.params.push_back (knob ("lfoToPitch", "LFO to Pitch",
                                       lfoPitchRange, 0.0f,
                                       semitoneValue, semitoneUnit,
                                       parseSigned (-12.0f, 12.0f), true));

        //--- Genel ------------------------------------------------------------
        result.params.push_back (knob ("glide", "Glide",
                                       logRange (0.0f, 1000.0f, 100.0f), 0.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (0.0f, 1000.0f)));

        result.params.push_back (knob ("output", "Output",
                                       { -60.0f, 12.0f, 0.1f }, -3.0f,
                                       decibelValue, decibelUnit,
                                       parseSigned (-60.0f, 12.0f)));

        //--- LFO 2 ------------------------------------------------------------
        result.params.push_back (choice ("lfo2Wave", "LFO 2 Wave", lfoChoices, 0));

        result.params.push_back (knob ("lfo2Rate", "LFO 2 Rate",
                                       logRange (0.05f, 20.0f, 1.0f), 0.5f,
                                       lfoRateValue, lfoRateUnit,
                                       parseSigned (0.05f, 20.0f)));

        result.params.push_back (knob ("lfo2Phase", "LFO 2 Phase",
                                       { 0.0f, 360.0f, 1.0f }, 0.0f,
                                       phaseValue, phaseUnit,
                                       parseSigned (0.0f, 360.0f)));

        result.params.push_back (knob ("lfo2Fade", "LFO 2 Fade",
                                       { 0.0f, 5000.0f, 1.0f }, 0.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (0.0f, 5000.0f)));

        result.params.push_back (toggle ("lfo2Retrigger", "LFO 2 Retrigger", true));

        //--- Modülasyon zarfı -------------------------------------------------
        result.params.push_back (knob ("modAttack", "Mod Attack",
                                       logRange (1.0f, 5000.0f, 100.0f), 5.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (1.0f, 5000.0f)));

        result.params.push_back (knob ("modDecay", "Mod Decay",
                                       logRange (1.0f, 5000.0f, 300.0f), 300.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (1.0f, 5000.0f)));

        result.params.push_back (knob ("modSustain", "Mod Sustain",
                                       { 0.0f, 100.0f, 1.0f }, 0.0f,
                                       percent, percentUnit, parsePercent));

        result.params.push_back (knob ("modRelease", "Mod Release",
                                       logRange (5.0f, 10000.0f, 400.0f), 300.0f,
                                       millisecondsValue, millisecondsUnit,
                                       parseTime (5.0f, 10000.0f)));

        //--- Mod matrisi (8 slot) --------------------------------------------
        for (int slot = 1; slot <= SynthEngine::numModSlots; ++slot)
        {
            const auto prefix = "mod" + juce::String (slot);

            result.params.push_back (choice (prefix + "Source",
                                             "Mod " + juce::String (slot) + " Source",
                                             modSourceChoices, 0));

            result.params.push_back (choice (prefix + "Dest",
                                             "Mod " + juce::String (slot) + " Destination",
                                             modDestinationChoices, 0));

            result.params.push_back (knob (prefix + "Amount",
                                           "Mod " + juce::String (slot) + " Amount",
                                           { -100.0f, 100.0f, 1.0f }, 0.0f,
                                           signedInt, percentUnit,
                                           parseSignedPercent, true));
        }

        //--- Ses modu / unison / karakter ------------------------------------
        result.params.push_back (choice ("unisonCount", "Unison",
                                         juce::StringArray { "1", "2", "3", "4" }, 0));

        result.params.push_back (knob ("unisonDetune", "Unison Detune",
                                       { 0.0f, 50.0f, 1.0f }, 12.0f,
                                       detuneValue, detuneUnit,
                                       parsePercent));

        result.params.push_back (choice ("voiceMode", "Voice Mode",
                                         juce::StringArray { "Poly", "Mono", "Legato" }, 0));

        result.params.push_back (knob ("drift", "Analog Drift",
                                       { 0.0f, 100.0f, 1.0f }, 0.0f,
                                       percent, percentUnit, parsePercent));

        result.params.push_back (knob ("ringMod", "Ring Mod",
                                       { 0.0f, 100.0f, 1.0f }, 0.0f,
                                       percent, percentUnit, parsePercent));

        result.params.push_back (toggle ("syncOsc2", "Sync OSC 2 to OSC 1", false));
        result.params.push_back (toggle ("syncOsc3", "Sync OSC 3 to OSC 1", false));

        //--- Arpeggiator (v0.4) ----------------------------------------------
        result.params.push_back (toggle ("arpOn", "Arp", false));

        result.params.push_back (choice ("arpMode", "Arp Mode",
                                         Arpeggiator::getModeChoices(), 0));

        result.params.push_back (choice ("arpRate", "Arp Rate",
                                         Arpeggiator::getDivisionChoices(), 6)); // 1/16

        result.params.push_back (choice ("arpOctaves", "Arp Octaves",
                                         juce::StringArray { "1", "2", "3", "4" }, 0));

        result.params.push_back (knob ("arpGate", "Arp Gate",
                                       { 5.0f, 100.0f, 1.0f }, 50.0f,
                                       percent, percentUnit, parsePercent));

        result.params.push_back (knob ("arpSwing", "Arp Swing",
                                       { 0.0f, 100.0f, 1.0f }, 0.0f,
                                       percent, percentUnit, parsePercent));

        result.params.push_back (toggle ("arpHold", "Arp Hold", false));

        //--- Filtre klavye takibi (v0.5) -------------------------------------
        // %100 = kesim frekansı nota ile birebir yürür (bir oktav yukarı =
        // kesim iki katı); 0 = takip yok. Varsayılan 0: mevcut presetler
        // birebir aynı kalsın.
        result.params.push_back (knob ("filterKeyTrack", "Filter Key Track",
                                       { 0.0f, 100.0f, 1.0f }, 0.0f,
                                       percent, percentUnit, parsePercent));

        // Velocity -> kesim: sert basınca filtre açılır. %100'de tam hızda
        // +2 oktav. Varsayılan 0 (mevcut presetler aynı kalsın).
        result.params.push_back (knob ("filterVelocity", "Filter Velocity",
                                       { 0.0f, 100.0f, 1.0f }, 0.0f,
                                       percent, percentUnit, parsePercent));

        // Unison katmanlarını ve sesleri stereo alanda yayar. Varsayılan 0:
        // mevcut presetler birebir aynı (tam mono merkez) kalsın.
        //--- LFO tempo kilidi + kutupluluk (v0.8) ----------------------------
        // Arp host ızgarasına kilitliyken LFO'nun serbest kalması, tempolu
        // bir parçada LFO'nun sürekli kaymasına yol açıyordu.
        const auto lfoDivisionChoices = Arpeggiator::getDivisionChoices();

        result.params.push_back (choice ("lfoSync", "LFO Sync",
                                         juce::StringArray { "Free", "Sync" }, 0));

        result.params.push_back (choice ("lfoDivision", "LFO Division",
                                         lfoDivisionChoices, 2)); // 1/4

        result.params.push_back (choice ("lfoPolarity", "LFO Polarity",
                                         juce::StringArray { "Bipolar", "Unipolar" }, 0));

        result.params.push_back (choice ("lfo2Sync", "LFO 2 Sync",
                                         juce::StringArray { "Free", "Sync" }, 0));

        result.params.push_back (choice ("lfo2Division", "LFO 2 Division",
                                         lfoDivisionChoices, 4)); // 1/8

        result.params.push_back (choice ("lfo2Polarity", "LFO 2 Polarity",
                                         juce::StringArray { "Bipolar", "Unipolar" }, 0));

        result.params.push_back (knob ("stereoSpread", "Stereo Spread",
                                       { 0.0f, 100.0f, 1.0f }, 0.0f,
                                       percent, percentUnit, parsePercent));

        //--- Step sequencer (v0.7) -------------------------------------------
        // Açıkken arp deseninin yerine geçer; tutulan en alçak nota kök.
        result.params.push_back (toggle ("seqOn", "Sequence", false));

        result.params.push_back (knob ("seqLength", "Seq Length",
                                       { 1.0f, (float) Arpeggiator::maxSeqSteps, 1.0f },
                                       (float) Arpeggiator::maxSeqSteps,
                                       stepCountValue, stepCountUnit, parseStepCount));

        // Varsayılan desen: kök / kök / oktav kalıbı — majör-minör ayrımı
        // yapmadan her akorun üstünde çalınabilir.
        constexpr int seqDefaultNotes[Arpeggiator::maxSeqSteps] =
        {
            0, 0, 12, 0, 0, 12, 0, 12,
            0, 0, 12, 0, 7, 0, 12, 7
        };

        for (int step = 1; step <= Arpeggiator::maxSeqSteps; ++step)
            result.params.push_back (knob ("seqNote" + juce::String (step),
                                           "Seq " + juce::String (step) + " Note",
                                           { (float) Arpeggiator::seqMinSemitone,
                                             (float) Arpeggiator::seqMaxSemitone, 1.0f },
                                           (float) seqDefaultNotes[(size_t) (step - 1)],
                                           seqNoteValue, seqNoteUnit,
                                           parseSigned ((float) Arpeggiator::seqMinSemitone,
                                                        (float) Arpeggiator::seqMaxSemitone),
                                           true));

        for (int step = 1; step <= Arpeggiator::maxSeqSteps; ++step)
            result.params.push_back (toggle ("seqStepOn" + juce::String (step),
                                             "Seq " + juce::String (step) + " Step", true));

        result.params.push_back (toggle ("osc1On", "Osc 1", true));
        result.params.push_back (toggle ("osc2On", "Osc 2", true));
        result.params.push_back (toggle ("osc3On", "Osc 3", true));

        jassert (result.params.size() == static_cast<size_t> (SynthEngine::numParams));

        return result;
    }();

    return type;
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout SynthEngine::createParameterLayout()
{
    return phly::core::createParameterLayout (getParamType());
}

//==============================================================================
SynthEngine::SynthEngine()
{
    const auto& type = getParamType();

    for (size_t i = 0; i < type.params.size(); ++i)
        params[i].store (type.params[i].defaultValue, std::memory_order_relaxed);

    for (int i = 0; i < numVoices; ++i)
    {
        auto* voice = new SynthVoice (*this, i);
        voicePointers[static_cast<size_t> (i)] = voice;
        synth.addVoice (voice);
    }

    synth.addSound (new SynthSound());
    synth.setNoteStealingEnabled (true);

    // JUCE's default handles an event up to 31 samples early; PhreeDaw's notes
    // land on their exact sample (AGENTS.md rule 3).
    synth.setMinimumRenderingSubdivisionSize (1, true);
}

//==============================================================================
void SynthEngine::prepare (double sampleRate, int maximumBlockSize)
{
    arp.prepare (sampleRate);
    arpBuffer.ensureSize (2048);
    juce::ignoreUnused (maximumBlockSize);

    synth.setCurrentPlaybackSampleRate (sampleRate);
    outputGain.reset (sampleRate, 0.02);
    outputGain.setCurrentAndTargetValue (std::pow (10.0f, getParam (SynthEngine::output) / 20.0f));

    reset();
}

void SynthEngine::reset()
{
    arp.reset();
    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* voice = synth.getVoice (i))
            voice->stopNote (0.0f, false);

    clearMonoState();

    lastVoiceMode = juce::jlimit (0, 2, juce::roundToInt (getParam (SynthEngine::voiceMode)));
    lastNoteFrequency.store (0.0f, std::memory_order_relaxed);
}

//==============================================================================
void SynthEngine::setTransport (double bpm, double ppqPosition, bool isPlaying) noexcept
{
    transportBpm = bpm;
    transportPpq = ppqPosition;
    transportPlaying = isPlaying;
}

void SynthEngine::render (juce::AudioBuffer<float>& output,
                          const juce::MidiBuffer& midi, int numSamples)
{
    juce::ScopedNoDenormals noDenormals;

    output.clear();

    if (numSamples <= 0 || output.getNumChannels() <= 0)
        return;

    const auto mode = juce::jlimit (0, 2, juce::roundToInt (getParam (SynthEngine::voiceMode)));

    if (mode != lastVoiceMode)
    {
        for (int i = 0; i < synth.getNumVoices(); ++i)
            if (auto* voice = synth.getVoice (i))
                voice->stopNote (0.0f, false);

        clearMonoState();
        lastVoiceMode = mode;
    }

    // Arpeggiator nota akışını DÖNÜŞTÜRÜR; ses yolu (poly/mono/unison/mod
    // matrisi) hiç değişmez: arp kapalıyken MIDI birebir geçer.
    Arpeggiator::Settings arpSettings;
    arpSettings.sequencerOn = getParam (SynthEngine::seqOn) > 0.5f;
    arpSettings.on       = getParam (SynthEngine::arpOn) > 0.5f || arpSettings.sequencerOn;
    arpSettings.mode     = juce::roundToInt (getParam (SynthEngine::arpMode));
    arpSettings.division = juce::roundToInt (getParam (SynthEngine::arpRate));
    arpSettings.octaves  = juce::roundToInt (getParam (SynthEngine::arpOctaves)) + 1;
    arpSettings.gate     = getParam (SynthEngine::arpGate) * 0.01f;
    arpSettings.swing    = getParam (SynthEngine::arpSwing) * 0.01f;
    arpSettings.hold     = getParam (SynthEngine::arpHold) > 0.5f;
    arpSettings.sequencerLength = juce::roundToInt (getParam (SynthEngine::seqLength));

    for (int i = 0; i < Arpeggiator::maxSeqSteps; ++i)
    {
        arpSettings.sequencerNotes[(size_t) i] =
            juce::roundToInt (getParam (SynthEngine::seqNote1 + i));
        arpSettings.sequencerGates[(size_t) i] =
            getParam (SynthEngine::seqStepOn1 + i) > 0.5f;
    }

    arpSettings.bpm      = transportBpm;
    arpSettings.ppqAtBlockStart = transportPpq;
    arpSettings.transportPlaying = transportPlaying;

    arp.process (midi, arpBuffer, numSamples, arpSettings);

    if (mode == 0)
        synth.renderNextBlock (output, arpBuffer, 0, numSamples);
    else
        renderMono (output, arpBuffer, numSamples);

    // Çıkış kazancı 20 ms yumuşatılır: knob hareketi çıt yapmaz.
    outputGain.setTargetValue (std::pow (10.0f, getParam (SynthEngine::output) / 20.0f));

    auto* channels = output.getArrayOfWritePointers();
    const auto numChannels = output.getNumChannels();

    for (int i = 0; i < numSamples; ++i)
    {
        const auto gain = outputGain.getNextValue();

        for (int channel = 0; channel < numChannels; ++channel)
            channels[channel][i] = softLimit (channels[channel][i] * gain);
    }

    scopeTap.push (output);
}

//==============================================================================
void SynthEngine::renderMono (juce::AudioBuffer<float>& output,
                              const juce::MidiBuffer& midi, int numSamples)
{
    int position = 0;

    for (const auto metadata : midi)
    {
        const auto eventPosition = juce::jlimit (0, numSamples, metadata.samplePosition);

        if (eventPosition > position)
        {
            renderMonoSegment (output, position, eventPosition - position);
            position = eventPosition;
        }

        handleMonoEvent (metadata.getMessage());
    }

    if (position < numSamples)
        renderMonoSegment (output, position, numSamples - position);
}

void SynthEngine::renderMonoSegment (juce::AudioBuffer<float>& output,
                                     int startSample, int numSamples)
{
    // Mono modunda kısa retrigger fade'leri de duyulmalı: tüm aktif sesleri çal.
    for (auto* voice : voicePointers)
        if (voice != nullptr && voice->isVoiceActive())
            voice->renderNextBlock (output, startSample, numSamples);
}

void SynthEngine::handleMonoEvent (const juce::MidiMessage& message)
{
    auto* voice = voicePointers[static_cast<size_t> (
        juce::jlimit (0, numVoices - 1, monoVoiceIndex))];

    if (message.isNoteOn())
    {
        monoNoteOn (message.getNoteNumber(), message.getFloatVelocity());
    }
    else if (message.isNoteOff())
    {
        monoNoteOff (message.getNoteNumber());
    }
    else if (message.isPitchWheel())
    {
        lastPitchWheel = message.getPitchWheelValue();

        if (voice != nullptr)
            voice->pitchWheelMoved (lastPitchWheel);
    }
    else if (message.isController())
    {
        const auto controller = message.getControllerNumber();
        const auto value = message.getControllerValue();

        if (controller == 64)
        {
            const auto isDown = value >= 64;

            if (! isDown && sustainPedalDown)
            {
                sustainPedalDown = false;
                releaseSustainedMonoNotes();
            }
            else
            {
                sustainPedalDown = isDown;
            }
        }
        else if (controller == 123 || controller == 120)
        {
            const auto immediate = controller == 120;

            numHeldNotes = 0;
            sustainedNotes.fill (false);
            stopMonoVoice (! immediate);
            monoCurrentNote = -1;
        }
        else if (controller == 121)
        {
            lastPitchWheel = 8192;
            sustainedNotes.fill (false);
            sustainPedalDown = false;

            if (voice != nullptr)
                voice->pitchWheelMoved (lastPitchWheel);
        }
        else if (voice != nullptr)
        {
            voice->controllerMoved (controller, value);
        }
    }
    else if (message.isAftertouch())
    {
        if (voice != nullptr)
            voice->aftertouchChanged (message.getAfterTouchValue());
    }
    else if (message.isChannelPressure())
    {
        if (voice != nullptr)
            voice->channelPressureChanged (message.getChannelPressureValue());
    }
}

void SynthEngine::monoNoteOn (int midiNote, float velocity)
{
    for (int i = 0; i < numHeldNotes; ++i)
    {
        if (heldNotes[static_cast<size_t> (i)] == midiNote)
        {
            for (int j = i; j < numHeldNotes - 1; ++j)
            {
                heldNotes[static_cast<size_t> (j)] = heldNotes[static_cast<size_t> (j + 1)];
                heldVelocities[static_cast<size_t> (j)] = heldVelocities[static_cast<size_t> (j + 1)];
            }

            --numHeldNotes;
            break;
        }
    }

    if (numHeldNotes < static_cast<int> (heldNotes.size()))
    {
        heldNotes[static_cast<size_t> (numHeldNotes)] = midiNote;
        heldVelocities[static_cast<size_t> (numHeldNotes)] = velocity;
        ++numHeldNotes;
    }

    sustainedNotes[static_cast<size_t> (juce::jlimit (0, 127, midiNote))] = false;

    startMonoVoice (midiNote, velocity);
}

void SynthEngine::startMonoVoice (int midiNote, float velocity)
{
    const auto mode = juce::jlimit (0, 2, juce::roundToInt (getParam (SynthEngine::voiceMode)));

    auto* current = voicePointers[static_cast<size_t> (monoVoiceIndex)];

    // Legato: mevcut sesi kesmeden yeni notaya geç.
    if (mode == 2 && monoCurrentNote >= 0 && current != nullptr && current->isVoiceActive())
    {
        current->changeNoteManaged (midiNote, velocity, lastPitchWheel);
        monoCurrentNote = midiNote;
        return;
    }

    auto targetIndex = monoVoiceIndex;

    if (current != nullptr && current->isVoiceActive())
    {
        // Mono retrigger: eski sesi 5 ms'de tıksız söndür, yeni sesi başlat.
        current->fadeOutForRetrigger (0.005f);

        targetIndex = -1;

        for (int i = 0; i < numVoices; ++i)
        {
            auto* candidate = voicePointers[static_cast<size_t> (i)];

            if (candidate != nullptr && ! candidate->isVoiceActive())
            {
                targetIndex = i;
                break;
            }
        }

        if (targetIndex < 0)
            targetIndex = (monoVoiceIndex + 1) % numVoices;
    }

    auto* target = voicePointers[static_cast<size_t> (targetIndex)];

    if (target != nullptr)
    {
        if (target->isVoiceActive())
            target->stopNoteManaged (false);

        target->startNoteManaged (midiNote, velocity, lastPitchWheel);
    }

    monoVoiceIndex = targetIndex;
    monoCurrentNote = midiNote;
}

void SynthEngine::monoNoteOff (int midiNote)
{
    int found = -1;

    for (int i = 0; i < numHeldNotes; ++i)
    {
        if (heldNotes[static_cast<size_t> (i)] == midiNote)
        {
            found = i;
            break;
        }
    }

    if (found >= 0)
    {
        for (int j = found; j < numHeldNotes - 1; ++j)
        {
            heldNotes[static_cast<size_t> (j)] = heldNotes[static_cast<size_t> (j + 1)];
            heldVelocities[static_cast<size_t> (j)] = heldVelocities[static_cast<size_t> (j + 1)];
        }

        --numHeldNotes;
    }

    if (sustainPedalDown)
    {
        sustainedNotes[static_cast<size_t> (juce::jlimit (0, 127, midiNote))] = true;
        return;
    }

    if (midiNote != monoCurrentNote)
        return;

    if (numHeldNotes > 0)
    {
        const auto fallback = heldNotes[static_cast<size_t> (numHeldNotes - 1)];
        const auto fallbackVelocity = heldVelocities[static_cast<size_t> (numHeldNotes - 1)];

        startMonoVoice (fallback, fallbackVelocity);
    }
    else
    {
        stopMonoVoice (true);
        monoCurrentNote = -1;
    }
}

void SynthEngine::stopMonoVoice (bool allowTailOff)
{
    const auto index = juce::jlimit (0, numVoices - 1, monoVoiceIndex);

    if (auto* voice = voicePointers[static_cast<size_t> (index)])
        if (voice->isVoiceActive())
            voice->stopNoteManaged (allowTailOff);
}

void SynthEngine::releaseSustainedMonoNotes()
{
    if (monoCurrentNote < 0)
        return;

    const auto currentIsSustained = sustainedNotes[static_cast<size_t> (juce::jlimit (0, 127, monoCurrentNote))];

    if (! currentIsSustained)
        return;

    for (int i = 0; i < numHeldNotes; ++i)
        if (heldNotes[static_cast<size_t> (i)] == monoCurrentNote)
            return;

    if (numHeldNotes > 0)
    {
        const auto fallback = heldNotes[static_cast<size_t> (numHeldNotes - 1)];
        const auto fallbackVelocity = heldVelocities[static_cast<size_t> (numHeldNotes - 1)];

        startMonoVoice (fallback, fallbackVelocity);
    }
    else
    {
        stopMonoVoice (true);
        monoCurrentNote = -1;
    }
}

void SynthEngine::clearMonoState()
{
    for (auto* voice : voicePointers)
        if (voice != nullptr && voice->isVoiceActive())
            voice->stopNoteManaged (false);

    numHeldNotes = 0;
    heldNotes.fill (0);
    heldVelocities.fill (0.0f);
    sustainedNotes.fill (false);
    sustainPedalDown = false;
    monoVoiceIndex = 0;
    monoCurrentNote = -1;
    lastPitchWheel = 8192;
}

//==============================================================================
void SynthEngine::setParam (int index, float value) noexcept
{
    if (index < 0 || index >= numParams)
        return;

    const auto& descriptor = getParamType().params[static_cast<size_t> (index)];
    const auto clamped = juce::jlimit (descriptor.range.start, descriptor.range.end, value);

    params[static_cast<size_t> (index)].store (clamped, std::memory_order_relaxed);
}

float SynthEngine::getParam (int index) const noexcept
{
    if (index < 0 || index >= numParams)
        return 0.0f;

    return params[static_cast<size_t> (index)].load (std::memory_order_relaxed);
}

int SynthEngine::getActiveVoiceCount() const noexcept
{
    const auto mode = juce::jlimit (0, 2, juce::roundToInt (getParam (SynthEngine::voiceMode)));

    if (mode != 0)
    {
        const auto index = juce::jlimit (0, numVoices - 1, monoVoiceIndex);
        const auto* voice = voicePointers[static_cast<size_t> (index)];
        return (voice != nullptr && voice->isVoiceActive()) ? 1 : 0;
    }

    int active = 0;

    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (const auto* voice = synth.getVoice (i))
            if (voice->isVoiceActive())
                ++active;

    return active;
}
} // namespace phly::core
