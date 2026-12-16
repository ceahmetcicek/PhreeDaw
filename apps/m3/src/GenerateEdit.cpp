#include "GenerateEdit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace phree::m3
{

namespace
{
    /// xorshift: deterministic across compilers, so redo gives the same notes.
    struct Rng
    {
        unsigned state = 0x9e3779b9u;

        explicit Rng (unsigned seed) : state (seed == 0 ? 0x9e3779b9u : seed) {}

        unsigned next()
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return state;
        }

        double unit() { return (double) (next() & 0xffffff) / (double) 0xffffff; }

        int range (int lo, int hi)
        {
            const int span = hi - lo + 1;
            return lo + std::min (span - 1, (int) (unit() * (double) span));
        }
    };

    constexpr std::array<int, 7> kMajor { 0, 2, 4, 5, 7, 9, 11 };
    constexpr std::array<int, 7> kMinor { 0, 2, 3, 5, 7, 8, 10 };
    constexpr std::array<int, 5> kPentatonic { 0, 2, 4, 7, 9 };

    struct ScaleSteps
    {
        const int* steps = kMajor.data();
        int size = (int) kMajor.size();
    };

    ScaleSteps stepsFor (MelodyScale scale)
    {
        switch (scale)
        {
            case MelodyScale::minor:
                return { kMinor.data(), (int) kMinor.size() };
            case MelodyScale::pentatonic:
                return { kPentatonic.data(), (int) kPentatonic.size() };
            case MelodyScale::major:
            default:
                return { kMajor.data(), (int) kMajor.size() };
        }
    }

    int normalisePitchClass (int pitchClass)
    {
        return ((pitchClass % 12) + 12) % 12;
    }

    /// Scale degree 0 is the root at C4; degrees above `size` move up octaves,
    /// so a triad on any degree stays in the same register.
    int degreePitch (int rootPitchClass, ScaleSteps steps, int degree)
    {
        const int size = steps.size;
        const int octave = degree >= 0 ? degree / size : (degree - size + 1) / size;
        const int index = degree - octave * size;
        return std::clamp (60 + normalisePitchClass (rootPitchClass)
                               + steps.steps[index] + 12 * octave,
                           0, 127);
    }

    model::Pattern finish (model::Pattern pattern)
    {
        if (pattern.notes.size() > model::maxPatternNotes)
            pattern.notes.resize (model::maxPatternNotes);

        model::sortNotes (pattern.notes);
        return pattern;
    }

    model::Pattern generateMelody (const model::Pattern& source, const GenerateSettings& settings)
    {
        model::Pattern pattern = source;
        pattern.notes.clear();

        const double length = pattern.lengthBeats;

        if (! (length > 0.0) || ! std::isfinite (length))
            return pattern;

        Rng rng (settings.seed);
        const auto steps = stepsFor (settings.scale);
        const int stepCount = std::max (1, (int) std::floor (length / 0.25 + 1.0e-9));
        const double density = std::clamp (settings.density, 0.0, 1.0);

        // The rhythm first, so every note can end where the next one starts.
        std::vector<double> onsets;

        for (int step = 0; step < stepCount; ++step)
        {
            const double beat = (double) step * 0.25;

            if (beat >= length)
                break;

            const bool downbeat = step % 4 == 0;
            const bool offbeat = step % 2 == 1;
            const double chance = std::clamp (density * (downbeat ? 1.6 : offbeat ? 0.55 : 1.0),
                                              0.0, 0.95);

            if (step == 0 || rng.unit() < chance)
                onsets.push_back (beat);
        }

        // A random walk over two octaves: small steps keep a melody singable.
        int degree = steps.size;
        const int topDegree = steps.size * 2;

        for (std::size_t i = 0; i < onsets.size(); ++i)
        {
            if (pattern.notes.size() >= model::maxPatternNotes)
                break;

            const double beat = onsets[i];
            const double next = i + 1 < onsets.size() ? onsets[i + 1] : length;
            const double gate = std::clamp (std::min (next - beat, 1.0), 0.1, 1.0);

            degree = std::clamp (degree + rng.range (-2, 2), 0, topDegree);

            model::Note note;
            note.beat = beat;
            note.length = gate;
            note.pitch = degreePitch (settings.rootPitchClass, steps, degree);
            note.velocity = std::clamp (0.7f + (beat == 0.0 ? 0.15f : 0.0f)
                                            + (float) rng.unit() * 0.15f,
                                        0.05f, 1.0f);
            pattern.notes.push_back (note);
        }

        return finish (pattern);
    }

    model::Pattern generateRhythm (const model::Pattern& source, const GenerateSettings& settings)
    {
        model::Pattern pattern = source;
        pattern.notes.clear();

        const double length = pattern.lengthBeats;

        if (! (length > 0.0) || ! std::isfinite (length))
            return pattern;

        Rng rng (settings.seed);

        // One 16-step bar per style; longer cycles repeat it. The track's
        // sampler plays note 60 unpitched (SampleInstrument::root).
        static constexpr std::array<int, 4> four { 0, 4, 8, 12 };
        static constexpr std::array<int, 6> breakbeat { 0, 3, 6, 10, 12, 14 };
        static constexpr std::array<int, 4> half { 0, 6, 8, 14 };

        const int* mask = four.data();
        int maskSize = (int) four.size();

        if (settings.rhythm == RhythmStyle::breakbeat)
        {
            mask = breakbeat.data();
            maskSize = (int) breakbeat.size();
        }
        else if (settings.rhythm == RhythmStyle::halfTime)
        {
            mask = half.data();
            maskSize = (int) half.size();
        }

        const int stepCount = std::max (1, (int) std::floor (length / 0.25 + 1.0e-9));

        for (int step = 0; step < stepCount; ++step)
        {
            const double beat = (double) step * 0.25;

            if (beat >= length)
                break;

            const int inBar = step % 16;
            bool hit = false;

            for (int i = 0; i < maskSize; ++i)
                hit = hit || mask[i] == inBar;

            if (! hit)
                continue;

            model::Note note;
            note.beat = beat;
            note.length = std::min (0.25, length - beat);
            note.pitch = 60;
            note.velocity = std::clamp (inBar == 0 ? 1.0f
                                        : inBar % 4 == 0 ? 0.9f
                                                         : 0.7f + (float) rng.unit() * 0.05f,
                                        0.05f, 1.0f);
            pattern.notes.push_back (note);
        }

        return finish (pattern);
    }

    model::Pattern generateChords (const model::Pattern& source, const GenerateSettings& settings)
    {
        model::Pattern pattern = source;
        pattern.notes.clear();

        const double length = pattern.lengthBeats;

        if (! (length > 0.0) || ! std::isfinite (length))
            return pattern;

        const bool minor = settings.progression == ChordProgression::minorPop;
        const auto steps = stepsFor (minor ? MelodyScale::minor : MelodyScale::major);

        std::array<int, 4> degrees { 0, 4, 5, 3 };

        if (settings.progression == ChordProgression::majorTwoFiveOne)
            degrees = { 1, 4, 0, 5 };
        else if (settings.progression == ChordProgression::minorPop)
            degrees = { 0, 5, 2, 6 };

        // Four chords per cycle, one per slot; a cycle shorter than a beat
        // gets a single chord rather than notes on top of each other.
        const int slots = length >= 1.0 ? 4 : 1;
        const double slotLength = length / (double) slots;

        for (int slot = 0; slot < slots; ++slot)
        {
            const int degree = degrees[(std::size_t) slot];

            for (int interval = 0; interval <= 4; interval += 2)
            {
                model::Note note;
                note.beat = (double) slot * slotLength;
                note.length = std::max (0.1, slotLength * 0.9);
                note.pitch = degreePitch (settings.rootPitchClass, steps, degree + interval);
                note.velocity = 0.85f;
                pattern.notes.push_back (note);
            }
        }

        return finish (pattern);
    }
} // namespace

int snapPitchToScale (int pitch, int rootPitchClass, MelodyScale scale) noexcept
{
    pitch = std::clamp (pitch, 0, 127);

    const auto steps = stepsFor (scale);
    const int root = normalisePitchClass (rootPitchClass);
    const int pitchClass = normalisePitchClass (pitch - root);

    // Perde sınıfının altındaki ve üstündeki en yakın dereceler; tablolar 0'ı
    // içerdiği için alt taraf vardır, üst taraf bir oktav sarar.
    int lower = -1;
    int upper = 12;

    for (int i = 0; i < steps.size; ++i)
    {
        const int step = steps.steps[i];

        if (step <= pitchClass)
            lower = std::max (lower, step);

        if (step >= pitchClass)
            upper = std::min (upper, step);
    }

    if (upper > 11)
        upper = steps.steps[0] + 12;

    const int base = pitch - pitchClass;
    const int down = base + lower;
    const int up = base + upper;

    // Eşit uzaklıkta aşağı yuvarlanır (ADR 0090). MIDI sınırlarında seçilen
    // taraf 0..127 dışına çıkabilir; aralıktaysa diğer tarafı kullan.
    int result = (pitchClass - lower) <= (upper - pitchClass) ? down : up;

    if (result < 0 || result > 127)
    {
        const int other = result == down ? up : down;

        if (other >= 0 && other <= 127)
            result = other;
    }

    return std::clamp (result, 0, 127);
}

model::Pattern generateNotes (const model::Pattern& pattern, const GenerateSettings& settings)
{
    switch (settings.kind)
    {
        case GeneratorKind::rhythm:
            return generateRhythm (pattern, settings);
        case GeneratorKind::chords:
            return generateChords (pattern, settings);
        case GeneratorKind::melody:
        default:
            return generateMelody (pattern, settings);
    }
}

} // namespace phree::m3
