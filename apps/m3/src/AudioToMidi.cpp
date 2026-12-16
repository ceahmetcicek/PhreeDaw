#include "AudioToMidi.h"

#include "PatternEdit.h"
#include "SessionContent.h"

#include <algorithm>
#include <cmath>

namespace phree::m3
{

std::vector<model::Note> notesFromOnsets (const std::vector<std::int64_t>& onsets,
                                          std::int64_t contentOffset,
                                          std::int64_t contentLength,
                                          double sampleRate, double tempo,
                                          double lengthBeats,
                                          int pitch, float velocity)
{
    std::vector<model::Note> notes;

    // Anlamsız bir dönüşüm sessizce boş liste verir; bölme yapılmaz.
    if (! std::isfinite (sampleRate) || ! (sampleRate > 0.0)
        || ! std::isfinite (tempo) || ! (tempo > 0.0)
        || ! std::isfinite (lengthBeats) || ! (lengthBeats > 0.0)
        || contentLength <= 0)
        return notes;

    const int clampedPitch = std::clamp (pitch, 0, 127);
    const float clampedVelocity = std::isfinite (velocity)
        ? std::clamp (velocity, 0.01f, 1.0f) : 0.9f;

    // Önce nota başlangıçlarını topla: gate, sonraki onset'e olan uzaklığa
    // bağlı olduğu için sıralı bir liste gerekir.
    std::vector<double> beats;
    beats.reserve (onsets.size());

    for (const auto onset : onsets)
    {
        if (onset < contentOffset || onset >= contentOffset + contentLength)
            continue;

        const double beat = (double) (onset - contentOffset) * tempo
                          / (60.0 * sampleRate);

        if (beat < lengthBeats)
            beats.push_back (beat);
    }

    std::sort (beats.begin(), beats.end());

    // Gate bir sonraki onset'te biter: üst üste binen notalar yerine kısa
    // aralıklarda 0.05 beat'e kadar kırpılır. Tek başına kalan nota 0.25.
    notes.reserve (std::min (beats.size(), model::maxPatternNotes));

    for (std::size_t i = 0; i < beats.size(); ++i)
    {
        if (notes.size() >= model::maxPatternNotes)
            break;

        double gate = 0.25;

        if (i + 1 < beats.size())
            gate = std::min (0.25, 0.9 * (beats[i + 1] - beats[i]));

        gate = std::max (0.05, gate);

        notes.push_back (model::Note { beats[i], gate, clampedPitch,
                                       clampedVelocity });
    }

    model::sortNotes (notes);
    return notes;
}

std::unique_ptr<model::Command> makeSampleToMidiCommand (
    const model::Project& project, model::ClipId audioClip,
    const std::vector<model::Note>& notes,
    const std::string& instrumentKey, const std::string& trackName)
{
    if (notes.empty())
        return nullptr;

    const auto* source = project.findClip (audioClip);

    if (source == nullptr || source->content.kind != model::ContentKind::Audio)
        return nullptr;

    // Track komutu eklenmeden önce id'si belli olmalı: AddPattern ve AddClip
    // aynı id'yi kullanır. Kural makeAddTrack ile birebir aynıdır (mevcut
    // track'lerde max (id + 1), taban 1); makeAddTrack değiştirilmez.
    model::TrackId trackId = 1;

    for (const auto& track : project.tracks())
        trackId = std::max (trackId, track.id + 1);

    auto addTrack = makeAddTrack (project, instrumentKey, trackName);

    if (addTrack == nullptr)
        return nullptr;

    const auto meter = project.timeSignature();
    const double beatsPerBar = meter.denominator > 0
        ? (double) meter.numerator * 4.0 / (double) meter.denominator
        : 4.0;

    auto pattern = patternFromNotes (notes, beatsPerBar, nextPatternId (project));
    auto clip = model::Clip {};

    clip.id = nextClipId (project);
    clip.content = { model::ContentKind::Pattern, pattern.id };
    clip.placement = { source->placement.start, source->placement.length, 0 };

    if (! model::isValid (clip.placement) || ! model::isValid (pattern))
        return nullptr;

    std::vector<std::unique_ptr<model::Command>> steps;
    steps.reserve (3);
    steps.push_back (std::move (addTrack));
    steps.push_back (std::make_unique<model::AddPattern> (std::move (pattern)));
    steps.push_back (std::make_unique<model::AddClip> (trackId, clip));

    return std::make_unique<model::CommandGroup> ("SampleToMidi",
                                                  std::move (steps));
}

} // namespace phree::m3
