// Factory presets for the Sampler (InstrumentPresets.h): every preset survives
// the project text unchanged (which also proves its values are in range,
// because the setters clamp), names are unique inside the bank, each preset
// actually sounds through its node, and a name resolves to its settings
// without the browser.

#include "InstrumentPresets.h"

#include "Test.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace phree::m3;

namespace
{
    struct Render
    {
        float peak = 0.0f;
        double energy = 0.0;
        bool finite = true;
    };

    /// The sampler's filters need something to remove: a bare sine would leave a
    /// band-pass preset with nothing to pass. Four harmonics of 110 Hz sit
    /// inside every cutoff the bank uses.
    std::shared_ptr<phree::dsp::SampleBuffer> samplerSource()
    {
        auto source = std::make_shared<phree::dsp::SampleBuffer>();
        source->sampleRate = 48000.0;
        source->left.resize (24000);

        for (std::size_t i = 0; i < source->left.size(); ++i)
        {
            const double t = (double) i / 48000.0;
            double value = 0.0;

            for (int harmonic = 1; harmonic <= 4; ++harmonic)
                value += std::sin (2.0 * 3.14159265358979323846 * 110.0 * (double) harmonic * t)
                         / (double) harmonic;

            source->left[i] = 0.2f * (float) value;
        }

        source->right = source->left;
        return source;
    }

    Render playSampler (const SamplerSettings& settings, const std::vector<int>& pitches,
                        int length)
    {
        SamplerControls controls;
        controls.store (settings);
        SampleInstrumentNode node (samplerSource(), controls);
        node.prepare (48000.0, 512);
        node.setPosition (0);

        // A two-note interval, so the voice pool and the sum are both exercised.
        for (std::size_t i = 0; i < pitches.size(); ++i)
            node.noteOn ((std::int64_t) i * 64, pitches[i], 1.0f);

        Render result;
        std::vector<float> left (512), right (512);
        float* channels[] { left.data(), right.data() };

        for (int done = 0; done < length; done += 512)
        {
            node.process (channels, 2, 512);

            for (const auto value : left)
            {
                result.finite = result.finite && std::isfinite (value);
                result.peak = std::max (result.peak, std::abs (value));
                result.energy += std::abs ((double) value);
            }
        }

        return result;
    }

    void requireSounding (const Render& render, const char* name)
    {
        REQUIRE_MSG (render.finite, name);
        REQUIRE_MSG (render.energy > 1.0, name);
        REQUIRE_MSG (render.peak <= 1.0f, name);
    }
} // namespace

PHREE_TEST (sampler_presets_round_trip_and_stay_in_range)
{
    std::set<std::string> names;
    std::set<std::string> categories;
    const SamplerSettings defaults;

    REQUIRE_EQ ((int) samplerPresets().size(), 24);

    for (const auto& preset : samplerPresets())
    {
        REQUIRE_MSG (! preset.name.empty(), "every sampler preset needs a name");
        REQUIRE_MSG (names.insert (preset.name).second, preset.name.c_str());
        REQUIRE_MSG (! preset.category.empty(), preset.name.c_str());
        categories.insert (preset.category);

        const auto& settings = preset.settings;
        REQUIRE (settings.attackMs >= 0.0f && settings.attackMs <= 5000.0f);
        REQUIRE (settings.decayMs >= 1.0f && settings.decayMs <= 10000.0f);
        REQUIRE (settings.sustain >= 0.0f && settings.sustain <= 1.0f);
        REQUIRE (settings.releaseMs >= 1.0f && settings.releaseMs <= 10000.0f);
        REQUIRE (settings.gainDb >= -12.0f && settings.gainDb <= 0.0f);
        REQUIRE (settings.filter >= 0 && settings.filter <= 3);
        REQUIRE (settings.cutoffHz >= 20.0f && settings.cutoffHz <= 20000.0f);
        REQUIRE (settings.resonance >= 0.0f && settings.resonance <= 1.0f);

        // A preset shapes how the file plays, never where from: those five stay
        // at the defaults so any preset fits any file.
        REQUIRE_EQ (settings.start, defaults.start);
        REQUIRE_EQ (settings.end, defaults.end);
        REQUIRE_EQ (settings.root, defaults.root);
        REQUIRE_EQ (settings.loopStart, defaults.loopStart);
        REQUIRE_EQ (settings.loopEnd, defaults.loopEnd);

        // decodeSampler clamps, so an unchanged round trip proves the value was
        // already inside the range the node accepts.
        REQUIRE (decodeSampler (encodeSampler (settings)) == settings);
    }

    // Six categories, four sounds each, in the order the browser lists them.
    REQUIRE_EQ ((int) categories.size(), 6);

    for (const auto* category : { "One-Shot", "Keys", "Pad", "Pluck", "Bass", "Lo-Fi" })
    {
        int count = 0;

        for (const auto& preset : samplerPresets())
            if (preset.category == category)
                ++count;

        REQUIRE_MSG (count == 4, category);
    }
}

PHREE_TEST (sampler_presets_sound)
{
    // One second of a fifth at C4: every preset has to produce sound without
    // clipping or going non-finite, including the slow pads whose attack is
    // still climbing at the end.
    const std::vector<int> fifth { 60, 67 };

    for (const auto& preset : samplerPresets())
        requireSounding (playSampler (preset.settings, fifth, 48000), preset.name.c_str());
}

PHREE_TEST (sampler_presets_resolve_by_name)
{
    for (const auto& preset : samplerPresets())
    {
        const auto found = samplerPresetNamed (preset.name);
        REQUIRE (found.has_value());
        REQUIRE (*found == preset.settings);
    }

    REQUIRE (! samplerPresetNamed ("No Such Preset").has_value());
}
