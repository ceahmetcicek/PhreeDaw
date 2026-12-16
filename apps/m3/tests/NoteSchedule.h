#pragma once

// Dense note content for testing and timing ArrangementPlayer's scheduling:
// every way a clip can repeat a pattern, note lengths that overlap and ring past
// the cycle, chords, and a tempo whose beat is not a whole number of samples.

#include "ArrangementPlayer.h"
#include "ContentBank.h"
#include "NoteInstrument.h"
#include "RenderHash.h"

#include <phree/model/Clip.h>
#include <phree/model/Commands.h>
#include <phree/model/Pattern.h>
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace phree::m3::test
{

/// Folds every call the player makes into a hash, in order: a different event,
/// sample or order changes it. Plays nothing. With `hash` null it only receives
/// the calls, which is what the timing benchmark wants.
class ScheduleRecorder final : public NoteInstrument
{
public:
    explicit ScheduleRecorder (std::uint64_t* hash = nullptr) noexcept : hash_ (hash) {}

    void prepare (double, int) override {}
    void reset() noexcept override {}

    void process (float* const* channels, int numChannels, int numSamples) noexcept override
    {
        for (int c = 0; c < numChannels; ++c)
            std::fill_n (channels[c], numSamples, 0.0f);
    }

    int latencySamples() const noexcept override { return 0; }
    const char* name() const noexcept override { return "ScheduleRecorder"; }

    void noteOn (std::int64_t sample, int pitch, float velocity) noexcept override
    {
        mix (1, sample, pitch, velocity);
    }

    void noteOff (std::int64_t sample, int pitch) noexcept override
    {
        mix (2, sample, pitch, 0.0f);
    }

    void allNotesOff() noexcept override { mix (3, 0, 0, 0.0f); }
    void setPosition (std::int64_t sample) noexcept override { mix (4, sample, 0, 0.0f); }

private:
    void mix (int kind, std::int64_t sample, int pitch, float velocity) noexcept
    {
        if (hash_ == nullptr)
            return;

        *hash_ = hashSample (*hash_, (float) kind);
        *hash_ = hashSample (*hash_, (float) (sample & 0xffff));
        *hash_ = hashSample (*hash_, (float) (sample >> 16));
        *hash_ = hashSample (*hash_, (float) pitch);
        *hash_ = hashSample (*hash_, velocity);
    }

    std::uint64_t* hash_;
};

struct ScheduleProject
{
    model::Project project;
    ContentBank bank;
    double sampleRate = 48000.0;
    std::int64_t lengthSamples = 0;
};

/// `sortedContent` false hands the bank the same notes in reverse order: the
/// bank only promises they are "normally" sorted, so that must keep working.
inline ScheduleProject makeScheduleProject (int tracks, int notesPerPattern, bool sortedContent = true)
{
    constexpr double tempo = 123.0;
    constexpr double lengthBeats = 32.0;

    ScheduleProject out;
    model::UndoStack undo;

    undo.execute (std::make_unique<model::SetTimeSignature> (model::TimeSignature { 4, 4 }), out.project);
    undo.execute (std::make_unique<model::SetTempo> (tempo), out.project);
    undo.execute (std::make_unique<model::SetSampleRate> (out.sampleRate), out.project);

    const double samplesPerBeat = out.sampleRate * 60.0 / tempo;
    const auto beats = [samplesPerBeat] (double count)
    {
        return (std::int64_t) std::llround (count * samplesPerBeat);
    };

    auto sample = std::make_shared<dsp::SampleBuffer>();
    sample->sampleRate = out.sampleRate;
    sample->left.resize (2000);
    sample->right.resize (2000);

    for (std::size_t i = 0; i < sample->left.size(); ++i)
    {
        const auto value = 0.1f * (float) (i % 97) / 97.0f * (1.0f - (float) i / 2000.0f);
        sample->left[i] = value;
        sample->right[i] = -value;
    }

    for (int t = 0; t < tracks; ++t)
    {
        const auto id = (model::TrackId) (t + 1);

        model::Track track;
        track.id = id;
        track.name = "Track " + std::to_string (t + 1);
        track.kind = model::TrackKind::normal;
        undo.execute (std::make_unique<model::AddTrack> (std::move (track)), out.project);

        model::Pattern pattern;
        pattern.id = (model::PatternId) (1000 + t);
        pattern.lengthBeats = lengthBeats;

        for (int n = 0; n < notesPerPattern; ++n)
        {
            // Every eighth note is a chord with the one before it.
            const int slot = n - (n % 8 == 7 ? 1 : 0);
            const double beat = lengthBeats * (double) slot / (double) notesPerPattern;
            const double length = n % 5 == 0 ? 3.7 : 0.1 + (double) (n % 7) * 0.05;
            const float velocity = 0.2f + 0.8f * (float) (n % 13) / 13.0f;

            pattern.notes.push_back ({ beat, length, 36 + (n * 11 + t) % 48, velocity });
        }

        std::stable_sort (pattern.notes.begin(), pattern.notes.end(),
                          [] (const model::Note& a, const model::Note& b) { return a.beat < b.beat; });

        undo.execute (std::make_unique<model::AddPattern> (pattern), out.project);

        // The command may order the notes its own way; the bank mirrors what
        // the project ended up with, as contentFromProject does.
        const auto* stored = out.project.findPattern (pattern.id);

        ClipContent content;
        content.lengthBeats = lengthBeats;
        content.rootNote = 60;
        content.sample = sample;

        for (const auto& note : stored->notes)
            content.notes.push_back ({ note.beat, note.velocity, note.pitch });

        if (! sortedContent)
            std::reverse (content.notes.begin(), content.notes.end());

        out.bank.set (pattern.id, std::move (content));

        // Two clips, so a note cut at a clip's end and the gap after it are in
        // every pass. Each kind of repeat gets a quarter of the tracks.
        for (int part = 0; part < 2; ++part)
        {
            model::Clip clip;
            clip.id = (model::ClipId) (10000 + t * 10 + part);
            clip.content = { model::ContentKind::Pattern, pattern.id };
            clip.placement = { beats (part * 70.0), beats (66.5), 0 };

            switch (t % 4)
            {
                case 1:  clip.placement.offset = beats (3.0) + 17; break;
                case 2:  clip.loop = { true, beats (2.0), beats (10.0), false }; break;
                case 3:  clip.loop.once = true; break;
                default: break;
            }

            undo.execute (std::make_unique<model::AddClip> (id, clip), out.project);
            out.lengthSamples = std::max (out.lengthSamples, clip.placement.start + clip.placement.length);
        }
    }

    return out;
}

} // namespace phree::m3::test
