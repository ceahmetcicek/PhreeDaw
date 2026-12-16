// Örnekten MIDI'ye (ADR 0088) başsız testleri: saf dönüşüm ve tek undo'lu
// komut. Ayrı çeviri birimi olarak phree_m3_tests'e eklenir; PHREE_TEST
// kayıtları main.cpp'deki runAll tarafından çalıştırılır.

#include "AudioToMidi.h"
#include "SessionContent.h"

#include "Test.h"

#include <phree/model/Commands.h>
#include <phree/model/Persistence.h>
#include <phree/model/UndoStack.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace phree;
using namespace phree::m3;
using namespace phree::test;

PHREE_TEST (sample_to_midi_maps_onsets_to_beats)
{
    // 48 kHz, 120 BPM: bir beat 24000 örnek.
    const auto notes = notesFromOnsets ({ 0, 24'000, 48'000 }, 0, 96'000,
                                        48'000.0, 120.0, 4.0);

    REQUIRE_EQ (notes.size(), (std::size_t) 3);
    REQUIRE_EQ (notes[0].beat, 0.0);
    REQUIRE_EQ (notes[1].beat, 1.0);
    REQUIRE_EQ (notes[2].beat, 2.0);

    for (const auto& note : notes)
    {
        REQUIRE_EQ (note.pitch, 60);
        REQUIRE_EQ (note.velocity, 0.9f);
        REQUIRE_EQ (note.length, 0.25);
    }
}

PHREE_TEST (sample_to_midi_ignores_onsets_outside_the_clip)
{
    // Yalnız [1000, 6000) içindekiler sayılır; tam kenarlar ve dışarısı düşer.
    const auto notes = notesFromOnsets ({ 0, 1000, 3000, 7000 }, 1000, 5000,
                                        48'000.0, 120.0, 4.0);

    REQUIRE_EQ (notes.size(), (std::size_t) 2);
    REQUIRE_EQ (notes[0].beat, 0.0);
    REQUIRE (std::abs (notes[1].beat - 1.0 / 12.0) < 1.0e-12);
}

PHREE_TEST (sample_to_midi_clamps_gate_to_next_onset)
{
    // 0.1 beat aralık: gate 0.9 * 0.1 = 0.09; sonraki onset'te biter.
    const auto notes = notesFromOnsets ({ 0, 2400 }, 0, 9600,
                                        48'000.0, 120.0, 4.0);

    REQUIRE_EQ (notes.size(), (std::size_t) 2);
    REQUIRE (std::abs (notes[0].length - 0.09) < 1.0e-12);
    REQUIRE (notes[0].length >= 0.05);

    // Çok yakın onset'lerde bile gate 0.05'in altına inmez.
    const auto tight = notesFromOnsets ({ 0, 100 }, 0, 9600,
                                        48'000.0, 120.0, 4.0);
    REQUIRE_EQ (tight.size(), (std::size_t) 2);
    REQUIRE_EQ (tight[0].length, 0.05);
}

PHREE_TEST (sample_to_midi_is_one_undo)
{
    model::Project project;
    model::UndoStack undo;

    model::Track track;
    track.id = 1;
    track.name = "Beat";
    track.instrument = "kick";
    undo.execute (std::make_unique<model::AddTrack> (std::move (track)), project);

    model::AudioFile file;
    file.id = 1;
    file.path = "C:/samples/beat.wav";
    file.lengthSamples = 96'000;
    file.sampleRate = 48'000.0;
    file.channels = 2;
    undo.execute (std::make_unique<model::AddAudioFile> (file), project);

    model::Clip audio;
    audio.id = 1;
    audio.content = { model::ContentKind::Audio, 1 };
    audio.placement = { 0, 48'000, 1000 };
    undo.execute (std::make_unique<model::AddClip> ((model::TrackId) 1, audio),
                  project);

    const auto before = model::serialise (project);
    const auto depthBefore = undo.depth();

    const std::vector<model::Note> notes {
        { 0.0, 0.25, 60, 0.9f },
        { 1.0, 0.25, 60, 0.9f },
        { 1.5, 0.50, 60, 0.9f },
    };
    const auto instrument = sampleInstrumentKey ("C:/samples/beat.wav");

    auto command = makeSampleToMidiCommand (project, 1, notes, instrument,
                                            "Sample MIDI");
    REQUIRE (command != nullptr);

    undo.execute (std::move (command), project);
    REQUIRE_EQ (undo.depth(), depthBefore + 1);

    // Yeni track + pattern + clip geldi; audio clip ve pool değişmedi.
    REQUIRE_EQ (project.tracks().size(), (std::size_t) 2);

    const auto& createdTrack = project.tracks()[1];
    REQUIRE_EQ (createdTrack.id, (model::TrackId) 2);
    REQUIRE (createdTrack.kind == model::TrackKind::normal);
    REQUIRE_EQ (createdTrack.name, std::string ("Sample MIDI"));
    REQUIRE_EQ (createdTrack.instrument, instrument);
    REQUIRE_EQ (createdTrack.clipOrder.size(), (std::size_t) 1);

    const auto* createdClip = project.findClip (createdTrack.clipOrder.front());
    REQUIRE (createdClip != nullptr);
    REQUIRE (createdClip->content.kind == model::ContentKind::Pattern);
    REQUIRE_EQ (createdClip->content.id, (std::uint64_t) 1);
    REQUIRE_EQ (createdClip->placement.start, 0);
    REQUIRE_EQ (createdClip->placement.length, 48'000);
    REQUIRE_EQ (createdClip->placement.offset, 0);

    const auto* pattern = project.findPattern (createdClip->content.id);
    REQUIRE (pattern != nullptr);
    REQUIRE_EQ (pattern->lengthBeats, 4.0);
    REQUIRE_EQ (pattern->notes.size(), notes.size());

    REQUIRE (project.findClip (1) != nullptr);
    REQUIRE (*project.findClip (1) == audio);
    REQUIRE_EQ (project.audioFiles().size(), (std::size_t) 1);
    REQUIRE (project.findAudioFile (1) != nullptr);

    const auto after = model::serialise (project);

    // Tek undo: proje bayt-birebir eski hâline döner.
    REQUIRE (undo.undo (project));
    REQUIRE_EQ (model::serialise (project), before);
    REQUIRE (project.findTrack (2) == nullptr);
    REQUIRE (project.findPattern (1) == nullptr);
    REQUIRE (project.findClip (1) != nullptr);

    // Redo aynı üçlüyü geri getirir.
    REQUIRE (undo.redo (project));
    REQUIRE_EQ (model::serialise (project), after);
    REQUIRE (project.findTrack (2) != nullptr);
    REQUIRE (project.findPattern (1) != nullptr);
    REQUIRE (project.findClip (2) != nullptr);
}

PHREE_TEST (sample_to_midi_with_no_notes_makes_no_command)
{
    model::Project project;
    model::UndoStack undo;

    model::Track track;
    track.id = 1;
    track.name = "Beat";
    undo.execute (std::make_unique<model::AddTrack> (std::move (track)), project);

    model::AudioFile file;
    file.id = 1;
    file.path = "C:/samples/beat.wav";
    file.lengthSamples = 96'000;
    file.sampleRate = 48'000.0;
    file.channels = 2;
    undo.execute (std::make_unique<model::AddAudioFile> (file), project);

    model::Clip audio;
    audio.id = 1;
    audio.content = { model::ContentKind::Audio, 1 };
    audio.placement = { 0, 48'000, 0 };
    undo.execute (std::make_unique<model::AddClip> ((model::TrackId) 1, audio),
                  project);

    const auto depthBefore = undo.depth();
    const auto before = model::serialise (project);

    auto command = makeSampleToMidiCommand (project, 1, {}, {}, "MIDI");
    REQUIRE (command == nullptr);
    REQUIRE_EQ (undo.depth(), depthBefore);
    REQUIRE_EQ (model::serialise (project), before);
}
