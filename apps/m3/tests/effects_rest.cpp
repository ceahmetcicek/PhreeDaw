// Rest on silence (ADR 0119): an effect that sleeps through silence must
// output exactly what it outputs when it never sleeps.
//
// Every stock effect type, at its defaults, on a few factory presets, and on
// a short-tail setting that lets the slow ones (reverb, delay) come to rest
// inside the render: one module runs through PhlyModuleNode, which may rest,
// and its twin is processed directly, as the node did before resting
// existed. Sound, long silence with a parameter moving and moving back,
// sound again, silence, sound; odd block sizes throughout. Every sample must
// be equal, each type that can rest must have rested and no other type may.

#include "EffectPresets.h"
#include "PhlyDevices.h"
#include "Test.h"

#include <PhlyModule.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    constexpr double kRate = 48000.0;
    constexpr int kMaxBlock = 512;
    constexpr int kBlocks[] = { 512, 300, 37, 512, 129, 1, 511, 256, 64 };

    const char* const kTypes[] = {
        "chorus", "comp", "crush", "deesser", "delay", "drive", "eq3", "eq8",
        "filter", "flanger", "gate", "limiter", "multiband", "phaser", "pitch",
        "reverb", "tape", "transient", "width"
    };

    /// Types whose module implements atRest(); every other type never rests.
    const std::set<std::string> kRestingTypes {
        "chorus", "comp", "delay", "drive", "eq3", "eq8", "flanger", "multiband",
        "phaser", "reverb", "tape"
    };

    /// Settings that end the type's tail within the render.
    std::string shortTail (const std::string& type)
    {
        if (type == "reverb") return "decay=0.2\n";
        if (type == "delay")  return "feedback=0\n";
        if (type == "comp")   return "release=5\n";   // the reduction releases to zero in time
        if (type == "tape")   return "drive=6\n";   // with the oversampler running
        return {};
    }

    bool sounding (std::int64_t t)
    {
        const double s = (double) t / kRate;
        return s < 0.4 || (s >= 6.0 && s < 6.3) || (s >= 9.0 && s < 9.1);
    }

    float signal (int channel, std::int64_t t)
    {
        if (! sounding (t))
            return 0.0f;

        // Deterministic noise plus a tone: enough to fill every line.
        auto x = (std::uint32_t) (t * 2654435761u + (std::uint32_t) channel * 40503u);
        x ^= x >> 13; x *= 0x5bd1e995u; x ^= x >> 15;
        const float noise = (float) (x & 0xffffu) / 32768.0f - 1.0f;
        return 0.25f * noise + 0.3f * (float) std::sin (0.031 * (double) t + channel);
    }

    struct Outcome
    {
        bool equal = true;
        bool rested = false;
        std::int64_t firstMismatch = -1;
    };

    Outcome render (const std::string& type, const std::string& state)
    {
        PhlyRack rack;
        auto* resting = rack.moduleFor ({ (model::InsertId) 1, phlyKey (type), false, state });
        auto* plain = rack.moduleFor ({ (model::InsertId) 2, phlyKey (type), false, state });

        Outcome outcome;

        if (resting == nullptr || plain == nullptr)
        {
            outcome.equal = false;
            return outcome;
        }

        PhlyModuleNode node (*resting);
        node.prepare (kRate, kMaxBlock);
        node.reset();
        plain->prepare (kRate, kMaxBlock);
        plain->reset();

        // A parameter moved and moved back while the effect is silent.
        const int moved = 0;
        const auto& range = resting->getType().params[(std::size_t) moved].range;
        const float original = resting->getBaseParam (moved);
        const float other = range.convertFrom0to1 (range.convertTo0to1 (original) > 0.5f ? 0.2f : 0.8f);

        std::vector<float> al (kMaxBlock), ar (kMaxBlock), bl (kMaxBlock), br (kMaxBlock);
        const auto total = (std::int64_t) (9.2 * kRate);
        std::int64_t t = 0;

        for (int k = 0; t < total; ++k)
        {
            const int n = (int) std::min<std::int64_t> (kBlocks[k % (int) std::size (kBlocks)], total - t);
            const double s = (double) t / kRate;

            if (s >= 4.5 && s < 4.5 + (double) n / kRate)
            {
                resting->setParam (moved, other);
                plain->setParam (moved, other);
            }
            else if (s >= 5.0 && s < 5.0 + (double) n / kRate)
            {
                resting->setParam (moved, original);
                plain->setParam (moved, original);
            }

            for (int i = 0; i < n; ++i)
            {
                al[(std::size_t) i] = bl[(std::size_t) i] = signal (0, t + i);
                ar[(std::size_t) i] = br[(std::size_t) i] = signal (1, t + i);
            }

            float* a[2] = { al.data(), ar.data() };
            node.process (a, 2, n);
            outcome.rested = outcome.rested || node.isResting();

            {
                const juce::ScopedNoDenormals noDenormals;
                float* b[2] = { bl.data(), br.data() };
                juce::AudioBuffer<float> view (b, 2, n);
                plain->process (view);
            }

            for (int i = 0; i < n && outcome.equal; ++i)
                if (al[(std::size_t) i] != bl[(std::size_t) i] || ar[(std::size_t) i] != br[(std::size_t) i])
                {
                    outcome.equal = false;
                    outcome.firstMismatch = t + i;
                }

            t += n;
        }

        return outcome;
    }
}

PHREE_TEST (resting_effects_match_their_continuous_render)
{
    // Every type and setting is rendered before failing, so one report names
    // all of them.
    std::string failures;

    for (const auto* typeName : kTypes)
    {
        const std::string type = typeName;
        std::vector<std::pair<std::string, std::string>> configs { { "defaults", "" } };

        if (const auto tail = shortTail (type); ! tail.empty())
            configs.push_back ({ "short tail", tail });

        const auto& presets = effectPresets (type);

        for (const std::size_t index : { (std::size_t) 0, (std::size_t) 4, (std::size_t) 9 })
            if (index < presets.size())
                configs.push_back ({ presets[index].name.toStdString(), presets[index].state });

        bool rested = false;

        for (const auto& [name, state] : configs)
        {
            const auto outcome = render (type, state);

            if (! outcome.equal)
                failures += type + " / " + name + ": first difference at sample "
                          + std::to_string (outcome.firstMismatch) + "\n";

            rested = rested || outcome.rested;
        }

        if (kRestingTypes.count (type) != 0 && ! rested)
            failures += type + " never came to rest\n";

        if (kRestingTypes.count (type) == 0 && rested)
            failures += type + " rested without implementing atRest()\n";
    }

    REQUIRE_MSG (failures.empty(), "\n" << failures);
}
