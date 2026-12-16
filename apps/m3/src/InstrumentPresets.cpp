// Factory presets for the Sample instrument (ADR 0055). The bank is built from
// the instrument's own defaults, so a value a preset does not reason about
// stays at the default instead of a zero that may be out of range, and every
// value goes through the instrument's setter, which clamps.
#include "InstrumentPresets.h"

namespace phree::m3
{

namespace
{
    /// Sampler: only the envelope, trim and per-voice filter, so a preset can
    /// be dropped over any file. `gate` false = one-shot (the note-off is
    /// ignored, the file plays to its end); `loop` repeats the file for as long
    /// as the note holds. `filter` is 0 off, 1 low-pass, 2 high-pass, 3 band-pass.
    /// start, end, root and the loop window are deliberately left alone.
    SamplerPreset samplerPresetOf (const char* category, const char* name, bool loop, bool gate,
                                   float attackMs, float decayMs, float sustain, float releaseMs,
                                   float gainDb, int filter, float cutoffHz, float resonance)
    {
        SamplerPreset preset;
        preset.name = name;
        preset.category = category;
        setSamplerValue (preset.settings, SamplerParam::gate, gate ? 1.0f : 0.0f);
        setSamplerValue (preset.settings, SamplerParam::attack, attackMs);
        setSamplerValue (preset.settings, SamplerParam::decay, decayMs);
        setSamplerValue (preset.settings, SamplerParam::sustain, sustain);
        setSamplerValue (preset.settings, SamplerParam::release, releaseMs);
        setSamplerValue (preset.settings, SamplerParam::gain, gainDb);
        setSamplerValue (preset.settings, SamplerParam::filter, (float) filter);
        setSamplerValue (preset.settings, SamplerParam::cutoff, cutoffHz);
        setSamplerValue (preset.settings, SamplerParam::resonance, resonance);
        setSamplerValue (preset.settings, SamplerParam::loop, loop ? 1.0f : 0.0f);
        return preset;
    }

    std::vector<SamplerPreset> buildSamplerBank()
    {
        // One-Shot: gate off, so the file runs to its end whatever the note
        // does. They differ in how hard the front is and in the filter.
        // Keys: gate on, a body that holds and a release in the hundreds of ms.
        // Pad: a slow attack, a long release and the loop on over a gentle
        // low-pass, so a short file sustains under the note.
        // Pluck: a fast decay to (near) zero sustain and a short release.
        // Bass: low-pass with some resonance to keep the low end round.
        // Lo-Fi: band-pass or high-pass, heavy resonance, a quiet trim: the
        // file loses its body without losing its level.
        return {
            samplerPresetOf ("One-Shot", "Full Hit",    false, false,   0.0f,    1.0f, 1.00f,   10.0f,  -3.0f, 0, 20000.0f, 0.00f),
            samplerPresetOf ("One-Shot", "Soft Hit",    false, false,   8.0f,  140.0f, 1.00f,   20.0f,  -5.0f, 1,  6000.0f, 0.10f),
            samplerPresetOf ("One-Shot", "Hard Cut",    false, false,   0.0f,    5.0f, 1.00f,   10.0f,  -4.0f, 2,   300.0f, 0.20f),
            samplerPresetOf ("One-Shot", "Room Thud",   false, false,   3.0f,  400.0f, 1.00f,   40.0f,  -6.0f, 1,  1500.0f, 0.15f),

            samplerPresetOf ("Keys", "Grand Piano",  false, true,   1.0f, 1200.0f, 0.25f,  250.0f,  -3.0f, 1, 12000.0f, 0.05f),
            samplerPresetOf ("Keys", "Soft E-Piano", false, true,   5.0f,  900.0f, 0.40f,  400.0f,  -4.0f, 1,  5000.0f, 0.10f),
            samplerPresetOf ("Keys", "Bright Keys",  false, true,   1.0f,  700.0f, 0.30f,  180.0f,  -3.0f, 0, 20000.0f, 0.00f),
            samplerPresetOf ("Keys", "Dark Keys",    false, true,   9.0f, 1500.0f, 0.50f,  600.0f,  -5.0f, 1,  2200.0f, 0.15f),

            samplerPresetOf ("Pad", "Warm Pad",   true, true,  800.0f, 2000.0f, 0.90f, 3000.0f,  -6.0f, 1,  4000.0f, 0.10f),
            samplerPresetOf ("Pad", "Air Pad",    true, true, 1500.0f, 2500.0f, 0.95f, 4000.0f,  -8.0f, 1,  8000.0f, 0.15f),
            samplerPresetOf ("Pad", "Deep Pad",   true, true, 1200.0f, 3000.0f, 0.90f, 3500.0f,  -7.0f, 1,  1200.0f, 0.10f),
            samplerPresetOf ("Pad", "Glass Pad",  true, true,  600.0f, 1800.0f, 0.85f, 2500.0f,  -9.0f, 2,   700.0f, 0.20f),

            samplerPresetOf ("Pluck", "Nylon Pluck",  false, true,  0.0f,  300.0f, 0.00f,  200.0f,  -4.0f, 1,  5000.0f, 0.05f),
            samplerPresetOf ("Pluck", "Bright Pluck", false, true,  1.0f,  180.0f, 0.00f,  120.0f,  -5.0f, 0, 20000.0f, 0.00f),
            samplerPresetOf ("Pluck", "Soft Pluck",   false, true,  7.0f,  500.0f, 0.05f,  350.0f,  -6.0f, 1,  2000.0f, 0.10f),
            samplerPresetOf ("Pluck", "Short Stab",   false, true,  0.0f,   80.0f, 0.00f,   60.0f,  -4.0f, 1,  9000.0f, 0.05f),

            samplerPresetOf ("Bass", "Sub Bass",    false, true,   2.0f,  400.0f, 0.80f,  150.0f,  -5.0f, 1,  300.0f, 0.15f),
            samplerPresetOf ("Bass", "Finger Bass", false, true,   1.0f,  250.0f, 0.60f,  120.0f,  -4.0f, 1,  800.0f, 0.30f),
            samplerPresetOf ("Bass", "Acid Bass",   false, true,   0.0f,  200.0f, 0.30f,  100.0f,  -7.0f, 1,  600.0f, 0.75f),
            samplerPresetOf ("Bass", "Round Bass",  false, true,  12.0f,  600.0f, 0.90f,  250.0f,  -6.0f, 1,  400.0f, 0.05f),

            samplerPresetOf ("Lo-Fi", "Radio",      false, true,   2.0f,  300.0f, 0.70f,  200.0f,  -7.0f, 3, 1800.0f, 0.40f),
            samplerPresetOf ("Lo-Fi", "Telephone",  false, true,   1.0f,  200.0f, 0.80f,  150.0f,  -9.0f, 3,  900.0f, 0.60f),
            samplerPresetOf ("Lo-Fi", "Thin Tape",  false, true,   6.0f,  400.0f, 0.50f,  300.0f,  -8.0f, 2, 1200.0f, 0.30f),
            samplerPresetOf ("Lo-Fi", "Crackle Box", false, true, 20.0f,  800.0f, 0.40f,  500.0f, -11.0f, 3, 3000.0f, 0.70f)
        };
    }
} // namespace

const std::vector<SamplerPreset>& samplerPresets()
{
    static const std::vector<SamplerPreset> bank = buildSamplerBank();
    return bank;
}

std::optional<SamplerSettings> samplerPresetNamed (const std::string& name)
{
    for (const auto& preset : samplerPresets())
        if (preset.name == name)
            return preset.settings;

    return std::nullopt;
}

} // namespace phree::m3
