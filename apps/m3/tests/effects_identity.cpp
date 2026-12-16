// Bit-identity tests for stock audio effects (ADR 0043).
//
// Every performance change in third_party/phly_core/*Module.cpp must preserve
// exact bit identity across all factory presets on deterministic stereo input.
// Hashes were captured from the unoptimised baseline before touching any module.

#include "EffectPresets.h"
#include "PhlyDevices.h"
#include "Test.h"

#include <PhlyModule.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace phree;
using namespace phree::m3;

namespace
{
    constexpr double kSampleRate = 48000.0;
    constexpr int kBlock = 512;
    constexpr int kTotalBlocks = 8;
    constexpr std::uint64_t kInitialHash = 1469598103934665603ull;

    inline std::uint64_t mixSample (std::uint64_t hash, float value) noexcept
    {
        std::uint32_t bits = 0;
        static_assert (sizeof (float) == sizeof (bits));
        std::memcpy (&bits, &value, sizeof (bits));
        hash ^= bits;
        return hash * 1099511628211ull;
    }

    inline std::uint64_t hashBlock (std::uint64_t hash, const float* left, const float* right,
                                    int numSamples) noexcept
    {
        for (int i = 0; i < numSamples; ++i)
        {
            hash = mixSample (hash, left[i]);
            hash = mixSample (hash, right[i]);
        }
        return hash;
    }

    std::uint64_t renderEffectPresetHash (const std::string& typeId, const std::string& state)
    {
        auto module = phly::core::createModule (juce::String (typeId));
        if (module == nullptr)
            return 0;

        applyPhlyState (*module, state);
        module->prepare (kSampleRate, kBlock);
        module->reset();

        juce::AudioBuffer<float> buffer (2, kBlock);
        std::uint64_t hash = kInitialHash;

        for (int block = 0; block < kTotalBlocks; ++block)
        {
            // At block 4, move the first knob parameter by 25% of its range to exercise
            // mid-render parameter smoothing / dynamic coefficient updates
            if (block == 4 && module->getNumParams() > 0)
            {
                const auto& type = module->getType();
                for (int p = 0; p < (int) type.params.size(); ++p)
                {
                    if (type.params[(std::size_t) p].kind == phly::core::ParamKind::Knob)
                    {
                        const auto& range = type.params[(std::size_t) p].range;
                        const float cur = module->getBaseParam (p);
                        const float span = range.end - range.start;
                        float next = juce::jlimit (range.start, range.end, cur + span * 0.25f);
                        if (std::abs (next - cur) < 1e-4f)
                            next = juce::jlimit (range.start, range.end, cur - span * 0.25f);
                        module->setParam (p, next);
                        break;
                    }
                }
            }

            // Fill deterministic stereo input: rich frequency mix + pseudo-random noise
            auto* l = buffer.getWritePointer (0);
            auto* r = buffer.getWritePointer (1);
            for (int i = 0; i < kBlock; ++i)
            {
                const int n = block * kBlock + i;
                const double t = (double) n / kSampleRate;
                const float s1 = 0.25f * (float) std::sin (2.0 * 3.141592653589793 * 220.0 * t);
                const float s2 = 0.15f * (float) std::sin (2.0 * 3.141592653589793 * 1000.0 * t);
                const float s3 = 0.10f * (float) std::sin (2.0 * 3.141592653589793 * 4500.0 * t);

                // Deterministic PRNG for stereo noise
                std::uint32_t sl = (std::uint32_t) (0x12345678u + (std::uint32_t) n * 7u);
                sl ^= sl << 13; sl ^= sl >> 17; sl ^= sl << 5;
                const float nl = 0.05f * ((float) (sl & 0xFFFF) / 32768.0f - 1.0f);

                std::uint32_t sr = (std::uint32_t) (0x87654321u + (std::uint32_t) n * 11u);
                sr ^= sr << 13; sr ^= sr >> 17; sr ^= sr << 5;
                const float nr = 0.05f * ((float) (sr & 0xFFFF) / 32768.0f - 1.0f);

                l[i] = s1 + s2 + nl;
                r[i] = s1 + s3 + nr;
            }

            module->process (buffer);
            hash = hashBlock (hash, buffer.getReadPointer (0), buffer.getReadPointer (1), kBlock);
        }

        return hash;
    }

    // What the preset render does not reach: every parameter moving in turn,
    // ragged blocks down to one sample, and a second prepare at another rate.
    // Cached coefficients that miss an update or a rate change show up here.
    std::uint64_t renderEffectStressHash (const std::string& typeId)
    {
        auto module = phly::core::createModule (juce::String (typeId));
        if (module == nullptr)
            return 0;

        constexpr int kBlocks[] = { 1, 37, 512, 129, 7, 300, 64, 511 };
        constexpr float kFractions[] = { 0.9f, 0.1f, 0.6f, 0.35f, 1.0f, 0.0f, 0.75f };
        const auto& params = module->getType().params;
        std::uint64_t hash = kInitialHash;
        int n = 0;
        int step = 0;

        for (const double rate : { 44100.0, 96000.0 })
        {
            module->prepare (rate, 512);
            module->reset();

            for (int block = 0; block < 48; ++block, ++step)
            {
                if (! params.empty())
                {
                    const auto p = (std::size_t) step % params.size();
                    const auto& range = params[p].range;
                    const float fraction = kFractions[(std::size_t) step % std::size (kFractions)];
                    module->setParam ((int) p, range.snapToLegalValue (
                        range.start + (range.end - range.start) * fraction));
                }

                const int size = kBlocks[(std::size_t) block % std::size (kBlocks)];
                juce::AudioBuffer<float> buffer (2, size);
                auto* l = buffer.getWritePointer (0);
                auto* r = buffer.getWritePointer (1);

                for (int i = 0; i < size; ++i, ++n)
                {
                    const double t = (double) n / rate;
                    std::uint32_t s = 0x2468ace1u + (std::uint32_t) n * 13u;
                    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
                    const float noise = 0.08f * ((float) (s & 0xFFFF) / 32768.0f - 1.0f);
                    l[i] = 0.4f * (float) std::sin (2.0 * 3.141592653589793 * 110.0 * t) + noise;
                    r[i] = 0.3f * (float) std::sin (2.0 * 3.141592653589793 * 3300.0 * t) - noise;
                }

                module->process (buffer);
                hash = hashBlock (hash, buffer.getReadPointer (0), buffer.getReadPointer (1), size);
            }
        }

        return hash;
    }

    struct EffectPin
    {
        const char* type;
        const char* preset;
        std::uint64_t expectedHash;
    };

    const EffectPin kEffectPins[] = {
        { "chorus", "Slow Wide", 0x316899821a61a42eull },
        { "chorus", "Lush", 0x9767d7c2d64967d2ull },
        { "chorus", "Subtle", 0xf67642af9f367d76ull },
        { "chorus", "Fast Shimmer", 0x85a37d98e3a0cd3dull },
        { "chorus", "Mono Thick", 0x1f3059e5e116100aull },
        { "chorus", "String Glue", 0x8b2e434446f75f65ull },
        { "comp", "Drum Smash", 0x6f92cecae83eed0eull },
        { "comp", "Vocal Level", 0xeb17cb8fcb401bfdull },
        { "comp", "Bass Tame", 0x77dc35879ac26d84ull },
        { "comp", "Glue Bus", 0xd69267bdec9f7c96ull },
        { "comp", "Gentle Peak", 0x1da058cff3872ef3ull },
        { "comp", "Fast Catch", 0x285fb7944de6a15bull },
        { "crush", "8-Bit Lead", 0xb605b759512cb716ull },
        { "crush", "Phone", 0xf3864ab1039abd74ull },
        { "crush", "Lo-Fi Beds", 0xdc53d693b191c3b1ull },
        { "crush", "Crushed Drum", 0xc191481e9ac8cf89ull },
        { "crush", "Digital Dust", 0xea117ecbb376d6f8ull },
        { "crush", "Radio", 0x0b83d4432f21b5a2ull },
        { "deesser", "Vocal Soft", 0x758a97f64d11e64full },
        { "deesser", "Vocal Strong", 0x8bc9de7652f05a5aull },
        { "deesser", "Female Vocal", 0x6fbad70f8f853ee1ull },
        { "deesser", "Male Vocal", 0xbe75c60c80d64c7eull },
        { "deesser", "Cymbal Tame", 0xfbc5fdeaac0c9d84ull },
        { "deesser", "Podcast", 0x878f85a656b9ffd6ull },
        { "delay", "Slap Back", 0x16bb5e1120ee21d3ull },
        { "delay", "Quarter Ping", 0xa9953bbadbba1e66ull },
        { "delay", "Dub Long", 0x489b60ab8ac852a0ull },
        { "delay", "Tape Echo", 0x09853838ff5d28d1ull },
        { "delay", "Short Room", 0x7dd295056108f216ull },
        { "delay", "Wide Bounce", 0x58e001a0cf020df2ull },
        { "drive", "Tube Warm", 0x66ffde1af23d0416ull },
        { "drive", "Tape Saturate", 0x34f77eb53ee3dca3ull },
        { "drive", "Hard Clip", 0xca0e3c759e792fe3ull },
        { "drive", "Bass Grit", 0x6ec7e83cb9cd1544ull },
        { "drive", "Vocal Bite", 0xfeefba4f0afdc608ull },
        { "drive", "Drum Crunch", 0x4553e2ada75fafdcull },
        { "eq3", "Bass Lift", 0xf37e49c9d3424f99ull },
        { "eq3", "Mid Cut", 0x8ac74022950ecc0full },
        { "eq3", "Air", 0x9b9806baf6e9154aull },
        { "eq3", "Warm", 0xb3e8b2121aa72a12ull },
        { "eq3", "Telephone", 0x92064b5f4a88bad7ull },
        { "eq3", "Flat Tilt", 0x1ac25b4352e8bd9full },
        { "eq8", "Low Cut 80", 0x7b4d83de9e791179ull },
        { "eq8", "High Cut 12k", 0xfe75db115fcadfb7ull },
        { "eq8", "Telephone", 0x0b30314e267ecc49ull },
        { "eq8", "Presence", 0xa23c9e6bdcd82f32ull },
        { "eq8", "Mud Cut", 0x3a59928199e97965ull },
        { "eq8", "Air Shelf", 0x298609fe188aa330ull },
        { "filter", "Low Pass 800", 0xa065766da5bb0d48ull },
        { "filter", "Low Pass 3k", 0xb318242886881010ull },
        { "filter", "High Pass 120", 0x8acc4f307938daf7ull },
        { "filter", "Telephone", 0x865ceeb43de6385aull },
        { "filter", "Resonant Sweep", 0xa1fa180247ae4c30ull },
        { "filter", "Thin Vox", 0xac2672c8ffdeae81ull },
        { "flanger", "Jet", 0xa9ad2cf7cca8e8fcull },
        { "flanger", "Slow Sweep", 0x97daf136a301b74cull },
        { "flanger", "Subtle Comb", 0xe663f7953d76a0c2ull },
        { "flanger", "Metallic", 0xcdc845caae4d46b6ull },
        { "flanger", "Stereo Wide", 0x8289cb0707f5d0c1ull },
        { "flanger", "Feedback Drone", 0x153af05db7ea82d4ull },
        { "gate", "Drum Tight", 0xb5a638dc57c211f6ull },
        { "gate", "Vocal Clean", 0x32f32a10937a6cf3ull },
        { "gate", "Ambience Cut", 0x1411c6e87e3d9e82ull },
        { "gate", "Sidechain Kick", 0x7877fd051862c162ull },
        { "gate", "Noise Floor", 0xd2668465347a758cull },
        { "gate", "Bass Gate", 0xc4c4bd154d62b326ull },
        { "limiter", "Master Safe", 0xf17e2f10293d1106ull },
        { "limiter", "Loud Master", 0x862a486f7ec9a6d1ull },
        { "limiter", "Warm Limit", 0xb6f7daaa41cc2cc1ull },
        { "limiter", "Drum Peak", 0xe00e3e264cefbf0full },
        { "limiter", "Gentle Ceiling", 0x6aad616c19e7837eull },
        { "limiter", "Hard Stop", 0x2f5ff92cfb5a55edull },
        { "multiband", "Master Glue", 0xb6171573a75a87c6ull },
        { "multiband", "Drum Bus", 0x31bd3ae5d5145fbeull },
        { "multiband", "Vocal Balance", 0x072b92a1e82352beull },
        { "multiband", "Bass Control", 0x18d123c75da0e5f6ull },
        { "multiband", "Gentle Level", 0xd11a23b1a9ab4e0bull },
        { "multiband", "Full Band", 0xf0ca337d405dd821ull },
        { "phaser", "Slow Shimmer", 0xb5c19f87a5e4c697ull },
        { "phaser", "Studio Sweep", 0x880e1d20552c979cull },
        { "phaser", "Subtle Motion", 0xc687179361c21957ull },
        { "phaser", "Deep Phase", 0x3b6ffe1e761c0671ull },
        { "phaser", "Vocal Phase", 0x9935a9a45a254b2bull },
        { "phaser", "Fast Wash", 0xfb2332037932e21full },
        { "pitch", "Octave Up", 0x311d185001597c2bull },
        { "pitch", "Octave Down", 0x89ad271b2e488f24ull },
        { "pitch", "Fifth Up", 0xdc4fdf9d180be6ddull },
        { "pitch", "Detune Wide", 0x67038fd754e50196ull },
        { "pitch", "Fifth Down", 0xf59be83721d91d1bull },
        { "pitch", "Formant Soft", 0xbf9372eae09cde9bull },
        { "reverb", "Small Room", 0x79e498b932b94d4eull },
        { "reverb", "Plate", 0xde48dcd3876a0843ull },
        { "reverb", "Hall", 0x7291f4c98f511f1aull },
        { "reverb", "Large Space", 0x489b60ab8ac852a0ull },
        { "reverb", "Tight Ambience", 0xfe3d502137db4f11ull },
        { "reverb", "Dark Room", 0x0564264aece66e96ull },
        { "tape", "Warm Tape", 0x92d354f6da272bf9ull },
        { "tape", "Old Cassette", 0xd677008c791be1a5ull },
        { "tape", "Subtle Glue", 0x8816bafeca4bcc09ull },
        { "tape", "Bright Tape", 0x86c064b892f4b1c2ull },
        { "tape", "Worn Reel", 0x3ad0d6d483364c4dull },
        { "tape", "Dub Tape", 0x373e963e580468deull },
        { "transient", "Punch", 0x41cd38ad3a41f630ull },
        { "transient", "Soft Attack", 0xeb369cdf93f48089ull },
        { "transient", "Drum Snap", 0x80dff592ac17651full },
        { "transient", "Sustain Boost", 0x07ac90a1d5c542a9ull },
        { "transient", "Short Clap", 0x02058bd4e0a5ac2dull },
        { "transient", "Gentle Touch", 0x3b137f621cab7c1dull },
        { "width", "Mono", 0xc9f0fc61a096191full },
        { "width", "Narrow 50", 0x754add3ea3adf9bfull },
        { "width", "Wide 130", 0x7f32bd764a94575eull },
        { "width", "Extra Wide", 0x142cf7056c1cd21full },
        { "width", "Safe Wide", 0x97b2af936ce5353bull },
        { "width", "Swap Channels", 0x3623634c6dc5778dull },
    };

    void verifyEffectTypePins (const char* targetType)
    {
        for (const auto& pin : kEffectPins)
        {
            if (std::strcmp (pin.type, targetType) != 0)
                continue;

            const auto& bank = effectPresets (pin.type);
            std::string state;
            for (const auto& preset : bank)
            {
                if (preset.name == pin.preset)
                {
                    state = preset.state;
                    break;
                }
            }

            REQUIRE_MSG (! state.empty(), "Preset state not found: " + std::string (pin.type) + " / " + pin.preset);
            const auto hash = renderEffectPresetHash (pin.type, state);
            if (hash != pin.expectedHash)
            {
                std::printf ("MISMATCH effect %s / %s: expected 0x%016llxull, got 0x%016llxull\n",
                             pin.type, pin.preset, (unsigned long long) pin.expectedHash, (unsigned long long) hash);
            }
            REQUIRE_EQ (hash, pin.expectedHash);
        }
    }
} // namespace

PHREE_TEST (effects_identity_chorus)
{
    verifyEffectTypePins ("chorus");
}

PHREE_TEST (effects_identity_comp)
{
    verifyEffectTypePins ("comp");
}

PHREE_TEST (effects_identity_crush)
{
    verifyEffectTypePins ("crush");
}

PHREE_TEST (effects_identity_deesser)
{
    verifyEffectTypePins ("deesser");
}

PHREE_TEST (effects_identity_delay)
{
    verifyEffectTypePins ("delay");
}

PHREE_TEST (effects_identity_drive)
{
    verifyEffectTypePins ("drive");
}

PHREE_TEST (effects_identity_eq3)
{
    verifyEffectTypePins ("eq3");
}

PHREE_TEST (effects_identity_eq8)
{
    verifyEffectTypePins ("eq8");
}

PHREE_TEST (effects_identity_filter)
{
    verifyEffectTypePins ("filter");
}

PHREE_TEST (effects_identity_flanger)
{
    verifyEffectTypePins ("flanger");
}

PHREE_TEST (effects_identity_gate)
{
    verifyEffectTypePins ("gate");
}

PHREE_TEST (effects_identity_limiter)
{
    verifyEffectTypePins ("limiter");
}

PHREE_TEST (effects_identity_multiband)
{
    verifyEffectTypePins ("multiband");
}

PHREE_TEST (effects_identity_phaser)
{
    verifyEffectTypePins ("phaser");
}

PHREE_TEST (effects_identity_pitch)
{
    verifyEffectTypePins ("pitch");
}

PHREE_TEST (effects_identity_reverb)
{
    verifyEffectTypePins ("reverb");
}

PHREE_TEST (effects_identity_tape)
{
    verifyEffectTypePins ("tape");
}

PHREE_TEST (effects_identity_transient)
{
    verifyEffectTypePins ("transient");
}

PHREE_TEST (effects_identity_width)
{
    verifyEffectTypePins ("width");
}

PHREE_TEST (effects_identity_under_parameter_rate_and_block_changes)
{
    // Pinned from the effects before any optimization.
    const std::pair<const char*, std::uint64_t> pins[] = {
        { "chorus", 0x105b6e6ef981a01eull }, { "comp", 0xca28c6592e70faedull }, { "crush", 0xe0373d07fd7c217aull }, { "deesser", 0x29012547c8a2f037ull }, { "delay", 0x174923a7684664a1ull },
        { "drive", 0x84aed211f5c57ec3ull }, { "eq3", 0xd69738bbff112525ull }, { "eq8", 0x07c54429e05c2d9full }, { "filter", 0xcab608a4c514780eull }, { "flanger", 0x8f6e0bd76626d9dfull },
        { "gate", 0x00b12bbf8d3ec0b4ull }, { "limiter", 0x6b02650ed10aeab2ull }, { "multiband", 0x5021a065fe9683e0ull }, { "phaser", 0x14f8c161a7fc69faull }, { "pitch", 0x006a01401b1e0acfull },
        { "reverb", 0xd0ebb9c2c7e53f74ull }, { "tape", 0x8f56089e911dfb24ull }, { "transient", 0xb623c455d090b531ull }, { "width", 0xe8fc6d0cb7917608ull },
    };

    bool allMatch = true;

    for (const auto& [type, expected] : pins)
    {
        const auto hash = renderEffectStressHash (type);

        if (hash != expected)
        {
            std::printf ("MISMATCH stress %s: expected 0x%016llxull, got 0x%016llxull\n",
                         type, (unsigned long long) expected, (unsigned long long) hash);
            allMatch = false;
        }
    }

    REQUIRE (allMatch);
}

PHREE_TEST (effects_identity_all_stock_effects)
{
    for (const auto& pin : kEffectPins)
    {
        const auto& bank = effectPresets (pin.type);
        std::string state;
        for (const auto& preset : bank)
        {
            if (preset.name == pin.preset)
            {
                state = preset.state;
                break;
            }
        }

        REQUIRE_MSG (! state.empty(), "Preset state not found: " + std::string (pin.type) + " / " + pin.preset);
        const auto hash = renderEffectPresetHash (pin.type, state);
        if (hash != pin.expectedHash)
        {
            std::printf ("MISMATCH effect %s / %s: expected 0x%016llxull, got 0x%016llxull\n",
                         pin.type, pin.preset, (unsigned long long) pin.expectedHash, (unsigned long long) hash);
        }
        REQUIRE_EQ (hash, pin.expectedHash);
    }
}
