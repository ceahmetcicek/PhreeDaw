#include "PhlyDevices.h"


#include <ConvolveModule.h>
#include <PhlyModule.h>

#include <juce_audio_basics/juce_audio_basics.h>

namespace phree::m3
{

namespace
{
    constexpr const char* kPrefix = "phly:";

    /// The fixed channel-strip slots are built-in Phly devices (ADR 0082).
    const char* stripKey (model::StripSlot slot) noexcept
    {
        return slot == model::StripSlot::eq ? "phly:eq3" : "phly:comp";
    }
}

bool isPhlyKey (const std::string& key) noexcept
{
    return key.rfind (kPrefix, 0) == 0 && key.size() > 5;
}

std::string phlyKey (const juce::String& typeId)
{
    return kPrefix + typeId.toStdString();
}

const std::vector<phly::core::ModuleType>& phlyDeviceTypes()
{
    return phly::core::allModuleTypes();
}

const phly::core::ModuleType* phlyTypeFor (const std::string& key)
{
    if (! isPhlyKey (key))
        return nullptr;

    const auto id = juce::String (key.substr (5));

    for (const auto& type : phlyDeviceTypes())
        if (type.typeId == id)
            return &type;

    return nullptr;
}

juce::String phlyDisplayName (const std::string& key)
{
    if (const auto* type = phlyTypeFor (key))
        return type->displayName;

    return juce::String (key);
}

std::vector<float> phlyValues (const phly::core::ModuleType& type, const std::string& state)
{
    std::vector<float> values;

    for (const auto& param : type.params)
        values.push_back (param.defaultValue);

    for (const auto& line : juce::StringArray::fromLines (juce::String (state)))
    {
        const int eq = line.indexOfChar ('=');
        const int index = eq > 0 ? type.indexOf (line.substring (0, eq).trim()) : -1;

        if (index >= 0)
            values[(std::size_t) index] = type.params[(std::size_t) index].range.snapToLegalValue (
                line.substring (eq + 1).getFloatValue());
    }

    return values;
}

std::string encodePhlyState (const phly::core::Module& module)
{
    const auto& type = module.getType();
    std::string out;

    for (int i = 0; i < module.getNumParams(); ++i)
        out += type.params[(std::size_t) i].id.toStdString() + "="
             + juce::String (module.getBaseParam (i), 6).toStdString() + "\n";

    // The convolution IR is a file reference, not a numeric parameter. Keeping
    // it in the same state text makes the project carry the path and lets a
    // knob edit leave it intact.
    if (auto* convolve = dynamic_cast<const phly::core::ConvolveModule*> (&module))
    {
        const auto path = convolve->getIrPath();

        if (path.isNotEmpty())
            out += "ir=" + path.toStdString() + "\n";
    }

    return out;
}

void applyPhlyState (phly::core::Module& module, const std::string& state,
                     const juce::File& baseDirectory)
{
    const auto& type = module.getType();

    for (int i = 0; i < module.getNumParams(); ++i)
        module.setParam (i, type.params[(std::size_t) i].defaultValue);

    const auto lines = juce::StringArray::fromLines (juce::String (state));
    juce::String irPath;

    for (const auto& line : lines)
    {
        const int eq = line.indexOfChar ('=');

        if (eq <= 0)
            continue;

        const auto id = line.substring (0, eq).trim();

        if (id == "ir")
        {
            irPath = line.substring (eq + 1).trim();
            continue;
        }

        const int index = type.indexOf (id);

        if (index >= 0)
            module.setParam (index, line.substring (eq + 1).getFloatValue());
    }

    if (auto* convolve = dynamic_cast<phly::core::ConvolveModule*> (&module))
    {
        if (irPath.isNotEmpty())
        {
            // The model stores the path relative to the project so it can
            // travel with it; the module needs a real file, so resolve first.
            auto file = juce::File (irPath);

            if (! juce::File::isAbsolutePath (irPath) && baseDirectory != juce::File())
                file = baseDirectory.getChildFile (irPath);

            if (file.getFullPathName() != convolve->getIrPath())
                convolve->loadCustomIr (file);
        }
        else if (convolve->hasCustomIr())
        {
            convolve->clearCustomIr();
        }
    }
}

namespace
{
    /// Creates or re-syncs one rack slot. Returns the live module, or null
    /// when the key names no built-in device.
    phly::core::Module* syncModule (std::unique_ptr<phly::core::Module>& module,
                                    std::string& slotKey, std::string& appliedState,
                                    const std::string& key, const std::string& state,
                                    const juce::File& mediaDirectory, PhlyLiveMark& live)
    {
        const auto* type = phlyTypeFor (key);

        if (type == nullptr)
            return nullptr;

        if (module == nullptr || slotKey != key)
        {
            module = phly::core::createModule (type->typeId);
            slotKey = key;
            appliedState = {};
            live = {};

            if (module == nullptr)
                return nullptr;

            applyPhlyState (*module, state, mediaDirectory);
            appliedState = state;
        }
        else if (appliedState != state)
        {
            // A convolution loads its file in prepare(), so it cannot keep its state.
            if (type->typeId == "convolve")
                live = {};

            applyPhlyState (*module, state, mediaDirectory);
            appliedState = state;
        }

        return module.get();
    }
}

const phly::core::ModuleType& samplerDeviceType()
{
    static const phly::core::ModuleType type = []
    {
        using phly::core::ParamDescriptor;
        using phly::core::ParamKind;
        phly::core::ModuleType t;
        t.typeId = "sampler";
        t.displayName = "Sampler";

        const auto knob = [&t] (const char* id, const char* name, float lo, float hi, float def,
                                float skewCentre, const char* unit,
                                std::function<juce::String (float)> text)
        {
            ParamDescriptor p;
            p.id = id;
            p.name = name;
            p.kind = ParamKind::Knob;
            p.range = juce::NormalisableRange<float> (lo, hi);

            if (skewCentre > lo)
                p.range.setSkewForCentre (skewCentre);

            p.defaultValue = def;
            p.unitLabel = unit;
            p.textFromValue = std::move (text);
            t.params.push_back (std::move (p));
        };

        const auto percent = [] (float v) { return juce::String (v * 100.0f, 1) + " %"; };
        const auto ms = [] (float v) { return v < 1000.0f ? juce::String (v, 0) + " ms"
                                                          : juce::String (v / 1000.0f, 2) + " s"; };
        knob ("start", "Start", 0.0f, 1.0f, 0.0f, 0.0f, "", percent);
        knob ("end", "End", 0.0f, 1.0f, 1.0f, 0.0f, "", percent);
        knob ("root", "Root", 0.0f, 127.0f, 60.0f, 0.0f, "", [] (float v)
        {
            static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int n = juce::jlimit (0, 127, juce::roundToInt (v));
            return juce::String (names[n % 12]) + juce::String (n / 12 - 2);   // 60 = C3
        });
        t.params.back().range.interval = 1.0f;
        knob ("attack", "Attack", 0.0f, 5000.0f, 1.0f, 50.0f, "ms", ms);
        knob ("decay", "Decay", 1.0f, 10000.0f, 200.0f, 400.0f, "ms", ms);
        knob ("sustain", "Sustain", 0.0f, 1.0f, 1.0f, 0.0f, "", percent);
        knob ("release", "Release", 1.0f, 10000.0f, 60.0f, 300.0f, "ms", ms);

        ParamDescriptor gate;
        gate.id = "gate";
        gate.name = "Gate";
        gate.kind = ParamKind::Toggle;
        gate.range = juce::NormalisableRange<float> (0.0f, 1.0f, 1.0f);
        t.params.push_back (std::move (gate));

        knob ("gain", "Gain", -48.0f, 12.0f, 0.0f, 0.0f, "dB",
              [] (float v) { return juce::String (v, 1) + " dB"; });

        ParamDescriptor loop;
        loop.id = "loop";
        loop.name = "Loop";
        loop.kind = ParamKind::Toggle;
        loop.range = juce::NormalisableRange<float> (0.0f, 1.0f, 1.0f);
        t.params.push_back (std::move (loop));

        knob ("loopStart", "Loop In", 0.0f, 1.0f, 0.0f, 0.0f, "", percent);
        knob ("loopEnd", "Loop Out", 0.0f, 1.0f, 1.0f, 0.0f, "", percent);

        ParamDescriptor filter;
        filter.id = "filter";
        filter.name = "Filter";
        filter.kind = ParamKind::Selector;
        filter.range = juce::NormalisableRange<float> (0.0f, 3.0f, 1.0f);
        filter.choices = { "Off", "LP", "HP", "BP" };
        t.params.push_back (std::move (filter));

        knob ("cutoff", "Cutoff", 20.0f, 20000.0f, 20000.0f, 1000.0f, "Hz", [] (float v)
        {
            return v < 1000.0f ? juce::String (v, 0) + " Hz" : juce::String (v / 1000.0f, 2) + " kHz";
        });
        knob ("resonance", "Reso", 0.0f, 1.0f, 0.0f, 0.0f, "", percent);
        return t;
    }();

    return type;
}

const phly::core::ModuleType& drumPadDeviceType()
{
    static const phly::core::ModuleType type = []
    {
        using phly::core::ParamDescriptor;
        using phly::core::ParamKind;
        phly::core::ModuleType t;
        t.typeId = "drumrack";
        t.displayName = "DRUM RACK";

        const auto knob = [&t] (const char* id, const char* name, float lo, float hi,
                                const char* unit, std::function<juce::String (float)> text)
        {
            ParamDescriptor p;
            p.id = id;
            p.name = name;
            p.kind = ParamKind::Knob;
            p.range = juce::NormalisableRange<float> (lo, hi);
            p.defaultValue = 0.0f;
            p.unitLabel = unit;
            p.textFromValue = std::move (text);
            t.params.push_back (std::move (p));
        };

        knob ("level", "Level", -48.0f, 12.0f, "dB", [] (float v) { return juce::String (v, 1) + " dB"; });
        knob ("tune", "Tune", -24.0f, 24.0f, "st", [] (float v) { return juce::String (v, 1) + " st"; });
        knob ("pan", "Pan", -1.0f, 1.0f, "", [] (float v) { return juce::String (v, 2); });
        return t;
    }();

    return type;
}

const phly::core::ModuleType& zoneDeviceType()
{
    static const phly::core::ModuleType type = []
    {
        using phly::core::ParamDescriptor;
        using phly::core::ParamKind;
        phly::core::ModuleType t;
        t.typeId = "multisample";
        t.displayName = "MULTISAMPLE";

        const auto knob = [&t] (const char* id, const char* name, float lo, float hi, float def,
                                const char* unit, std::function<juce::String (float)> text)
        {
            ParamDescriptor p;
            p.id = id;
            p.name = name;
            p.kind = ParamKind::Knob;
            p.range = juce::NormalisableRange<float> (lo, hi);
            p.defaultValue = def;
            p.unitLabel = unit;
            p.textFromValue = std::move (text);
            t.params.push_back (std::move (p));
        };

        knob ("root", "Root", 0.0f, 127.0f, 60.0f, "", [] (float v)
        {
            return juce::MidiMessage::getMidiNoteName (juce::roundToInt (v), true, true, 3);
        });
        knob ("level", "Level", -48.0f, 12.0f, 0.0f, "dB", [] (float v) { return juce::String (v, 1) + " dB"; });
        knob ("release", "Release", 5.0f, 3000.0f, 150.0f, "ms", [] (float v) { return juce::String (v, 0) + " ms"; });
        return t;
    }();

    return type;
}

const phly::core::ModuleType& arpDeviceType()
{
    static const phly::core::ModuleType type = []
    {
        using phly::core::ParamDescriptor;
        using phly::core::ParamKind;
        phly::core::ModuleType t;
        t.typeId = "arpeggiator";
        t.displayName = "ARPEGGIATOR";

        const auto knob = [&t] (const char* id, const char* name, float lo, float hi, float step,
                                float def, std::function<juce::String (float)> text)
        {
            ParamDescriptor p;
            p.id = id;
            p.name = name;
            p.kind = ParamKind::Knob;
            p.range = juce::NormalisableRange<float> (lo, hi, step);
            p.defaultValue = def;
            p.textFromValue = std::move (text);
            t.params.push_back (std::move (p));
        };

        knob ("mode", "Mode", 0.0f, 3.0f, 1.0f, 0.0f, [] (float v)
        {
            static const char* const names[] = { "Up", "Down", "Up+Down", "Random" };
            return juce::String (names[juce::jlimit (0, 3, juce::roundToInt (v))]);
        });
        knob ("rate", "Rate", 0.0f, 3.0f, 1.0f, 2.0f, [] (float v)
        {
            static const char* const names[] = { "1/4", "1/8", "1/16", "1/32" };
            return juce::String (names[juce::jlimit (0, 3, juce::roundToInt (v))]);
        });
        knob ("octaves", "Octaves", 1.0f, 4.0f, 1.0f, 1.0f, [] (float v) { return juce::String (juce::roundToInt (v)); });
        knob ("gate", "Gate", 5.0f, 100.0f, 1.0f, 50.0f, [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; });
        return t;
    }();

    return type;
}

const phly::core::ModuleType& midiFxDeviceType (MidiFxKind kind)
{
    // Built once per kind: the strip asks for the same type on every refresh.
    static const std::array<phly::core::ModuleType, 8> types = []
    {
        using phly::core::ParamDescriptor;
        using phly::core::ParamKind;

        std::array<phly::core::ModuleType, 8> built {};
        const std::array<MidiFxKind, 8> kinds { MidiFxKind::chord, MidiFxKind::pitch,
                                               MidiFxKind::scale, MidiFxKind::velocity,
                                               MidiFxKind::length, MidiFxKind::random,
                                               MidiFxKind::echo, MidiFxKind::sequencer };

        const auto st = [] (float v)
        {
            const int whole = juce::roundToInt (v);
            return juce::String (whole > 0 ? "+" : "") + juce::String (whole) + " st";
        };
        const auto pct = [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; };
        const auto number = [] (float v) { return juce::String (juce::roundToInt (v)); };

        for (std::size_t index = 0; index < kinds.size(); ++index)
        {
            const auto kind = kinds[index];
            auto& t = built[index];
            t.typeId = std::string ("midifx-") + midiFxKindId (kind);

            const auto knob = [&t, kind] (const char* id, const char* name, int param,
                                          std::function<juce::String (float)> text)
            {
                ParamDescriptor p;
                p.id = id;
                p.name = name;
                p.kind = ParamKind::Knob;
                p.range = juce::NormalisableRange<float> (midiFxParamMin (kind, param),
                                                         midiFxParamMax (kind, param),
                                                         midiFxParamStep (kind, param));
                p.defaultValue = midiFxParamDefault (kind, param);
                p.textFromValue = std::move (text);
                t.params.push_back (std::move (p));
            };

            const auto toggle = [&t, kind] (const char* id, const char* name, int param)
            {
                ParamDescriptor p;
                p.id = id;
                p.name = name;
                p.kind = ParamKind::Toggle;
                p.range = juce::NormalisableRange<float> (0.0f, 1.0f, 1.0f);
                p.defaultValue = midiFxParamDefault (kind, param);
                t.params.push_back (std::move (p));
            };

            switch (kind)
            {
                case MidiFxKind::chord:
                    t.displayName = "CHORD";
                    knob ("shift1", "Shift 1", 0, st);
                    knob ("shift2", "Shift 2", 1, st);
                    knob ("shift3", "Shift 3", 2, st);
                    knob ("shift4", "Shift 4", 3, st);
                    break;

                case MidiFxKind::pitch:
                    t.displayName = "PITCH";
                    knob ("semitones", "Semitones", 0, st);
                    break;

                case MidiFxKind::scale:
                    t.displayName = "SCALE";
                    knob ("root", "Root", 0, [] (float v)
                    {
                        static const char* const names[] { "C", "C#", "D", "D#", "E", "F",
                                                           "F#", "G", "G#", "A", "A#", "B" };
                        return juce::String (names[juce::jlimit (0, 11, juce::roundToInt (v))]);
                    });
                    knob ("scale", "Scale", 1, [] (float v)
                    {
                        static const char* const names[] { "Major", "Minor", "Pentatonic" };
                        return juce::String (names[juce::jlimit (0, 2, juce::roundToInt (v))]);
                    });
                    break;

                case MidiFxKind::velocity:
                    t.displayName = "VELOCITY";
                    knob ("gain", "Gain", 0, pct);
                    knob ("offset", "Offset", 1, pct);
                    knob ("random", "Random", 2, pct);
                    knob ("min", "Min", 3, pct);
                    knob ("max", "Max", 4, pct);
                    break;

                case MidiFxKind::length:
                    t.displayName = "NOTE LENGTH";
                    knob ("length", "Length", 0, [] (float v)
                    {
                        static const char* const names[] { "1/32", "1/16", "1/8", "1/4",
                                                           "1/2", "1 bar", "2 bars" };
                        return juce::String (names[juce::jlimit (0, 6, juce::roundToInt (v))]);
                    });
                    knob ("gate", "Gate", 1, pct);
                    break;

                case MidiFxKind::random:
                    t.displayName = "RANDOM";
                    knob ("chance", "Chance", 0, pct);
                    knob ("range", "Range", 1, st);
                    knob ("direction", "Direction", 2, [] (float v)
                    {
                        static const char* const names[] { "Up", "Down", "Both" };
                        return juce::String (names[juce::jlimit (0, 2, juce::roundToInt (v))]);
                    });
                    break;

                case MidiFxKind::echo:
                    t.displayName = "NOTE ECHO";
                    knob ("delay", "Delay", 0, [] (float v)
                    {
                        static const char* const names[] { "1/32", "1/16", "1/8", "1/8 dot",
                                                           "1/4", "1/2" };
                        return juce::String (names[juce::jlimit (0, 5, juce::roundToInt (v))]);
                    });
                    knob ("repeats", "Repeats", 1, number);
                    knob ("decay", "Decay", 2, pct);
                    knob ("pitch", "Pitch", 3, st);
                    break;

                case MidiFxKind::sequencer:
                    t.displayName = "SEQUENCER";
                    knob ("mode", "Mode", (int) SeqParam::mode, [] (float v)
                    {
                        return juce::String (v >= 0.5f ? "Free" : "Key");
                    });
                    knob ("rate", "Rate", (int) SeqParam::rate, [] (float v)
                    {
                        static const char* const names[] { "1/4", "1/8", "1/16", "1/32" };
                        return juce::String (names[juce::jlimit (0, 3, juce::roundToInt (v))]);
                    });
                    knob ("length", "Steps", (int) SeqParam::length, number);
                    knob ("gate", "Gate", (int) SeqParam::gate, pct);
                    knob ("root", "Root", (int) SeqParam::root, [] (float v)
                    {
                        return juce::MidiMessage::getMidiNoteName (juce::roundToInt (v), true, true, 3);
                    });

                    // One note knob and one on switch per step, in the same
                    // order the chain text stores them (MidiFx.h).
                    for (int step = 0; step < midiFxSeqSteps; ++step)
                    {
                        const auto suffix = std::to_string (step + 1);
                        knob (("note" + suffix).c_str(), ("Note " + suffix).c_str(),
                              seqNoteParam (step), st);
                        toggle (("on" + suffix).c_str(), ("Step " + suffix).c_str(),
                                seqOnParam (step));
                    }

                    break;
            }
        }

        return built;
    }();

    return types[(std::size_t) juce::jlimit (0, 7, (int) kind)];
}

const phly::core::ModuleType& sidechainDeviceType()
{
    static const phly::core::ModuleType type = []
    {
        using phly::core::ParamDescriptor;
        using phly::core::ParamKind;
        phly::core::ModuleType t;
        t.typeId = "sidechain";
        t.displayName = "Sidechain";

        ParamDescriptor source;
        source.id = "source";
        source.name = "Source";
        source.kind = ParamKind::Selector;
        source.range = juce::NormalisableRange<float> (0.0f, 20.0f, 1.0f);
        source.choices.add ("Off");

        for (int i = 1; i <= 20; ++i)
            source.choices.add ("T" + juce::String (i));   // fits a card cell

        t.params.push_back (std::move (source));

        const auto knob = [&t] (const char* id, const char* name, float lo, float hi, float def,
                                float centre, std::function<juce::String (float)> text)
        {
            ParamDescriptor p;
            p.id = id;
            p.name = name;
            p.range = juce::NormalisableRange<float> (lo, hi);

            if (centre > lo)
                p.range.setSkewForCentre (centre);

            p.defaultValue = def;
            p.textFromValue = std::move (text);
            t.params.push_back (std::move (p));
        };

        const auto db = [] (float v) { return juce::String (v, 1) + " dB"; };
        const auto ms = [] (float v) { return juce::String (v, v < 10.0f ? 1 : 0) + " ms"; };
        knob ("threshold", "Threshold", -60.0f, 0.0f, -24.0f, 0.0f, db);
        knob ("ratio", "Ratio", 1.0f, 20.0f, 4.0f, 4.0f, [] (float v) { return juce::String (v, 1) + ":1"; });
        knob ("attack", "Attack", 0.1f, 200.0f, 5.0f, 10.0f, ms);
        knob ("release", "Release", 5.0f, 2000.0f, 150.0f, 150.0f, ms);
        knob ("makeup", "Makeup", 0.0f, 24.0f, 0.0f, 0.0f, db);
        return t;
    }();

    return type;
}

// ------------------------------------------------------------- PhlyModuleNode

void PhlyModuleNode::prepare (double sampleRate, int maxBlockSize)
{
    if (mark_ != nullptr && mark_->sampleRate == sampleRate && mark_->maxBlockSize == maxBlockSize
        && mark_->build + 1 == build_)
    {
        mark_->build = build_;
        keepState_ = true;
        return;
    }

    module_.prepare (sampleRate, maxBlockSize);

    if (mark_ != nullptr)
        *mark_ = { sampleRate, maxBlockSize, build_ };
}

void PhlyModuleNode::reset() noexcept
{
    resting_ = false;
    restCountdown_ = restBackoff_ = 1;

    // The reset that follows a prepare which found the module ready.
    if (keepState_)
    {
        keepState_ = false;
        return;
    }

    module_.reset();
}

void PhlyModuleNode::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr || numChannels < 1 || numSamples <= 0)
        return;

    bool silentIn = true;

    for (int ch = 0; ch < numChannels && silentIn; ++ch)
        silentIn = phly::core::isSilent (channels[ch], (std::size_t) numSamples);

    // Rest on silence (ADR 0119): the module said more silence would give
    // silence and change nothing but its clocks. While the input stays silent
    // and no parameter moves, the buffer already holds what it would output.
    if (resting_)
    {
        if (silentIn && module_.getParamVersion() == restVersion_)
        {
            const juce::ScopedNoDenormals noDenormals;   // same arithmetic as process()
            module_.skipSilence (numChannels, numSamples);
            return;
        }

        resting_ = false;
        restCountdown_ = restBackoff_ = 1;
    }

    // The version is read before the module reads its parameters, so a
    // change during this block shows as a new version and wakes it next block.
    const bool canRest = silentIn;
    const auto blockVersion = module_.getParamVersion();

    // Real-time: wraps the graph's buffers (no allocation) and keeps denormals
    // out of the module's filters and feedback paths.
    const juce::ScopedNoDenormals noDenormals;
    juce::AudioBuffer<float> view (channels, numChannels, numSamples);
    module_.process (view);

    if (! canRest)
    {
        restCountdown_ = restBackoff_ = 1;
        return;
    }

    // A tail still sounding is not at rest; asked again once it is quiet.
    for (int ch = 0; ch < numChannels; ++ch)
        if (! phly::core::isSilent (channels[ch], (std::size_t) numSamples))
            return;

    // atRest() scans the module's lines, so a module whose state is still
    // decaying is asked at doubling intervals, at most every 64 blocks.
    if (--restCountdown_ > 0)
        return;

    if (module_.atRest())
    {
        restVersion_ = blockVersion;
        resting_ = true;
        return;
    }

    restBackoff_ = std::min (restBackoff_ * 2, 64);
    restCountdown_ = restBackoff_;
}

// ------------------------------------------------------------------ PhlyRack

PhlyRack::PhlyRack() = default;
PhlyRack::~PhlyRack() = default;

phly::core::Module* PhlyRack::moduleFor (const model::Insert& insert)
{
    if (phlyTypeFor (insert.key) == nullptr)
        return nullptr;

    auto& slot = slots_[insert.id];
    return syncModule (slot.module, slot.key, slot.appliedState, insert.key, insert.state,
                       mediaDirectory_, slot.live);
}

phly::core::Module* PhlyRack::moduleFor (model::TrackId track, model::StripSlot which,
                                         const model::StripDevice& device)
{
    const std::string key = stripKey (which);

    if (phlyTypeFor (key) == nullptr)
        return nullptr;

    auto& slot = stripSlots_[{ track, which }];
    return syncModule (slot.module, slot.key, slot.appliedState, key, device.state,
                       mediaDirectory_, slot.live);
}

phly::core::Module* PhlyRack::find (model::InsertId id) const
{
    const auto it = slots_.find (id);
    return it != slots_.end() ? it->second.module.get() : nullptr;
}

phly::core::Module* PhlyRack::find (model::TrackId track, model::StripSlot which) const
{
    const auto it = stripSlots_.find ({ track, which });
    return it != stripSlots_.end() ? it->second.module.get() : nullptr;
}

PhlyLiveMark* PhlyRack::liveMark (model::InsertId id)
{
    const auto it = slots_.find (id);
    return it != slots_.end() ? &it->second.live : nullptr;
}

PhlyLiveMark* PhlyRack::liveMark (model::TrackId track, model::StripSlot which)
{
    const auto it = stripSlots_.find ({ track, which });
    return it != stripSlots_.end() ? &it->second.live : nullptr;
}

void PhlyRack::syncStates (const model::Project& project)
{
    // Every project track and the master (ADR 0123).
    std::vector<const model::Track*> tracks;

    for (const auto& track : project.tracks())
        tracks.push_back (&track);

    tracks.push_back (&project.masterTrack());

    for (const auto* track : tracks)
        for (const auto& insert : track->inserts)
            if (auto it = slots_.find (insert.id);
                it != slots_.end() && it->second.module != nullptr
                && it->second.key == insert.key && it->second.appliedState != insert.state)
            {
                if (it->second.key == phlyKey ("convolve"))
                    it->second.live = {};

                applyPhlyState (*it->second.module, insert.state, mediaDirectory_);
                it->second.appliedState = insert.state;
            }

    // Strip slots are fixed per track, so only their state text can differ.
    for (const auto* track : tracks)
        for (const auto slot : { model::StripSlot::eq, model::StripSlot::comp })
        {
            auto it = stripSlots_.find ({ track->id, slot });

            if (it == stripSlots_.end() || it->second.module == nullptr)
                continue;

            const auto& state = track->strip.device (slot).state;

            if (it->second.appliedState != state)
            {
                applyPhlyState (*it->second.module, state, mediaDirectory_);
                it->second.appliedState = state;
            }
        }
}

void PhlyRack::setMediaDirectory (const juce::File& directory)
{
    if (directory == mediaDirectory_)
        return;

    mediaDirectory_ = directory;

    // Force the next sync to re-apply every state: an existing module still
    // holds the old project's absolute path (Save As into another folder).
    for (auto& entry : slots_)
        entry.second.appliedState.clear();

    for (auto& entry : stripSlots_)
        entry.second.appliedState.clear();
}

void PhlyRack::markApplied (model::InsertId id, const std::string& state)
{
    if (auto it = slots_.find (id); it != slots_.end())
        it->second.appliedState = state;
}

void PhlyRack::markApplied (model::TrackId track, model::StripSlot slot,
                            const std::string& state)
{
    if (auto it = stripSlots_.find ({ track, slot }); it != stripSlots_.end())
        it->second.appliedState = state;
}

void PhlyRack::retain (const model::Project& project)
{
    for (auto it = slots_.begin(); it != slots_.end();)
    {
        bool found = false;

        for (const auto& track : project.tracks())
            for (const auto& insert : track.inserts)
                found = found || (insert.id == it->first && insert.key == it->second.key);

        for (const auto& insert : project.masterTrack().inserts)   // ADR 0123
            found = found || (insert.id == it->first && insert.key == it->second.key);

        it = found ? std::next (it) : slots_.erase (it);
    }

    for (auto it = stripSlots_.begin(); it != stripSlots_.end();)
    {
        bool found = false;

        for (const auto& track : project.tracks())
            found = found || track.id == it->first.first;

        found = found || it->first.first == model::masterTrackId;   // ADR 0123

        it = found ? std::next (it) : stripSlots_.erase (it);
    }
}

namespace
{
    bool keptByRandom (const phly::core::ParamDescriptor& param)
    {
        return param.id == "output" || param.id == "mix" || param.id == "makeup" || param.id == "bypass";
    }
}

bool phlyCanRandomize (const phly::core::ModuleType& type)
{
    return std::any_of (type.params.begin(), type.params.end(),
                        [] (const phly::core::ParamDescriptor& param) { return ! keptByRandom (param); });
}

std::string phlyRandomState (const phly::core::ModuleType& type, const std::vector<float>& current,
                             juce::int64 seed)
{
    // juce::Random is an LCG: neighbouring seeds (clicks a few ms apart) give
    // nearly the same first numbers. splitmix64 spreads them first.
    auto mixed = (std::uint64_t) seed + 0x9e3779b97f4a7c15ull;
    mixed = (mixed ^ (mixed >> 30)) * 0xbf58476d1ce4e5b9ull;
    mixed = (mixed ^ (mixed >> 27)) * 0x94d049bb133111ebull;
    mixed ^= mixed >> 31;
    juce::Random random ((juce::int64) mixed);
    std::string out;

    for (std::size_t i = 0; i < type.params.size(); ++i)
    {
        const auto& param = type.params[i];
        const auto kept = keptByRandom (param);
        float value = i < current.size() ? current[i] : param.defaultValue;

        if (! kept)
        {
            if (param.kind == phly::core::ParamKind::Toggle)
                value = random.nextBool() ? 1.0f : 0.0f;
            else if (param.kind == phly::core::ParamKind::Selector && ! param.choices.isEmpty())
                value = (float) random.nextInt (param.choices.size());
            else
                value = param.range.snapToLegalValue (param.range.convertFrom0to1 (random.nextFloat()));
        }

        out += param.id.toStdString() + "=" + juce::String (value, 6).toStdString() + "\n";
    }

    return out;
}

} // namespace phree::m3
