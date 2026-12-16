// Project media (ADR 0103, 0112): a project is a folder, its files live in
// `<project> Media/` under relative paths, and Collect All and Save copies
// every referenced file into the destination bundle.

#include "AudioPool.h"
#include "ProjectMedia.h"
#include "SessionContent.h"

#include "Test.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <phree/model/Commands.h>
#include <phree/model/Persistence.h>
#include <phree/model/UndoStack.h>

#include <memory>

using namespace phree;
using namespace phree::m3;

namespace
{
    juce::File makeScratchFolder()
    {
        // The build tree is writable from the test process; %TEMP% is not in
        // this checkout's sandbox. Existing device tests use the same folder.
        auto root = juce::File::getCurrentWorkingDirectory()
                        .getNonexistentChildFile ("phree-project-media", "");

        const auto created = root.createDirectory();
        REQUIRE_MSG (created.wasOk(), created.getErrorMessage() + "  |  " + root.getFullPathName());
        return root;
    }

    juce::File makeFile (const juce::File& root, const juce::String& relative,
                         const juce::String& contents)
    {
        const auto file = root.getChildFile (relative);
        REQUIRE_MSG (file.getParentDirectory().createDirectory(),
                     "cannot create " + file.getParentDirectory().getFullPathName());
        REQUIRE_MSG (file.replaceWithText (contents), "cannot write " + file.getFullPathName());
        return file;
    }
} // namespace

PHREE_TEST (project_media_collects_and_resolves_relative_paths)
{
    const auto root = makeScratchFolder();
    const auto project = root.getChildFile ("Song.phd");
    const auto source = root.getChildFile ("downloaded.wav");

    REQUIRE (source.replaceWithText ("ir bytes"));

    juce::String error;
    const auto stored = collectProjectMedia (project, source, "Impulse Responses", error);

    REQUIRE (error.isEmpty());
    REQUIRE_EQ (stored, juce::String ("Song Media/Impulse Responses/downloaded.wav"));

    const auto copied = root.getChildFile ("Song Media/Impulse Responses/downloaded.wav");
    REQUIRE (copied.existsAsFile());
    REQUIRE_EQ (copied.loadFileAsString(), juce::String ("ir bytes"));

    // Loading the same bytes again reuses the existing copy, and a file that
    // already lives in the media folder is used in place.
    REQUIRE_EQ (collectProjectMedia (project, source, "Impulse Responses", error), stored);
    REQUIRE_EQ (collectProjectMedia (project, copied, "Impulse Responses", error), stored);

    // Same name, different bytes: a new name, the first copy untouched.
    const auto other = root.getChildFile ("other").getChildFile ("downloaded.wav");
    REQUIRE (other.getParentDirectory().createDirectory());
    REQUIRE (other.replaceWithText ("different"));

    const auto second = collectProjectMedia (project, other, "Impulse Responses", error);
    REQUIRE_EQ (second, juce::String ("Song Media/Impulse Responses/downloaded (2).wav"));
    REQUIRE_EQ (copied.loadFileAsString(), juce::String ("ir bytes"));
    REQUIRE_EQ (root.getChildFile (second).loadFileAsString(), juce::String ("different"));

    // Relative paths root at the project folder; absolute paths pass through.
    REQUIRE_EQ (resolveProjectPath (project, stored).getFullPathName(),
                root.getChildFile (stored).getFullPathName());
    REQUIRE_EQ (resolveProjectPath (project, source.getFullPathName()).getFullPathName(),
                source.getFullPathName());
    REQUIRE (resolveProjectPath (project, {}).getFullPathName().isEmpty());

    root.deleteRecursively();
}

PHREE_TEST (project_bundle_paths_are_folders)
{
    const auto root = makeScratchFolder();

    // A chosen file name becomes a bundle: `Song/Song.phd`.
    const auto chosen = root.getChildFile ("My Song.phd");
    const auto bundle = root.getChildFile ("My Song").getChildFile ("My Song.phd");

    REQUIRE_EQ (projectFileForSave (chosen).getFullPathName(), bundle.getFullPathName());

    // Already inside its own folder: not nested again.
    REQUIRE_EQ (projectFileForSave (bundle).getFullPathName(), bundle.getFullPathName());

    // A picked folder is the bundle itself.
    REQUIRE (bundle.getParentDirectory().createDirectory());
    REQUIRE_EQ (projectFileForSave (bundle.getParentDirectory()).getFullPathName(),
                bundle.getFullPathName());

    REQUIRE (bundle.replaceWithText ("{}"));

    // Open: `<folder>/<folder>.phd` wins, and a lone `.phd` under another name
    // is accepted.
    REQUIRE_EQ (projectFileInFolder (bundle.getParentDirectory()).getFullPathName(),
                bundle.getFullPathName());

    const auto solo = root.getChildFile ("Solo");
    REQUIRE (solo.createDirectory());
    REQUIRE (solo.getChildFile ("take.phd").replaceWithText ("{}"));
    REQUIRE_EQ (projectFileInFolder (solo).getFullPathName(),
                solo.getChildFile ("take.phd").getFullPathName());

    // Two candidates are ambiguous: say nothing rather than guess.
    const auto two = root.getChildFile ("Two");
    REQUIRE (two.createDirectory());
    REQUIRE (two.getChildFile ("a.phd").replaceWithText ("{}"));
    REQUIRE (two.getChildFile ("b.phd").replaceWithText ("{}"));
    REQUIRE (projectFileInFolder (two) == juce::File());

    // A plain file is not a bundle folder.
    REQUIRE (projectFileInFolder (bundle) == juce::File());
    REQUIRE (projectFileForSave ({}) == juce::File());

    root.deleteRecursively();
}

PHREE_TEST (audio_pool_resolves_paths_beside_the_project)
{
    const auto root = makeScratchFolder();
    const auto projectFile = root.getChildFile ("Song.phd");
    const auto media = root.getChildFile ("Song Media/Audio");
    REQUIRE (media.createDirectory().wasOk());

    const auto wav = media.getChildFile ("hit.wav");

    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = wav.createOutputStream();
        REQUIRE (stream != nullptr);

        auto writer = format.createWriterFor (stream, juce::AudioFormatWriter::Options {}
                                                         .withSampleRate (48000.0)
                                                         .withNumChannels (2)
                                                         .withBitsPerSample (24));
        REQUIRE (writer != nullptr);

        juce::AudioBuffer<float> buffer (2, 256);
        buffer.clear();
        buffer.setSample (0, 0, 0.5f);
        REQUIRE (writer->writeFromAudioSampleBuffer (buffer, 0, 256));
    }

    model::AudioFile entry;
    entry.id = 1;
    entry.path = "Song Media/Audio/hit.wav";
    entry.lengthSamples = 256;
    entry.sampleRate = 48000.0;
    entry.channels = 2;

    model::Project project;
    model::UndoStack undo;
    undo.execute (std::make_unique<model::AddAudioFile> (entry), project);
    REQUIRE_EQ (project.audioFiles().size(), (std::size_t) 1);

    AudioPool pool;
    REQUIRE (pool.sync (project, 48000.0, projectFile).isEmpty());
    REQUIRE (pool.peaks (1) != nullptr);

    model::Project missingProject;
    model::UndoStack missingUndo;
    entry.path = "Song Media/Audio/missing.wav";
    missingUndo.execute (std::make_unique<model::AddAudioFile> (entry), missingProject);
    REQUIRE_EQ (missingProject.audioFiles().size(), (std::size_t) 1);

    AudioPool missingPool;
    const auto missing = missingPool.sync (missingProject, 48000.0, projectFile);
    REQUIRE_EQ (missing.size(), 1);
    REQUIRE_EQ (missing[0], juce::String ("missing.wav"));

    root.deleteRecursively();
}

PHREE_TEST (collect_all_copies_every_referenced_file)
{
    const auto root = makeScratchFolder();
    const auto source = root.getChildFile ("Song");
    const auto sourceFile = source.getChildFile ("Song.phd");

    // The current bundle's files. The same sample is named by two `sample:`
    // instruments on purpose: one copy serves both.
    makeFile (root, "Song/Song Media/Audio/loop.wav", "loop");
    makeFile (root, "Song/Song Media/Audio/vox.wav", "vox");
    makeFile (root, "Song/Song Media/Audio/pad.wav", "pad");
    makeFile (root, "Song/Song Media/Audio/zone.wav", "zone");
    makeFile (root, "Song/Song Media/Impulse Responses/room.wav", "ir");

    // Installed factory content stays where it is (ADR 0104).
    const auto factory = root.getChildFile ("Factory");
    const auto kick = makeFile (root, "Factory/kick.wav", "kick");

    // Referenced but gone; the save must keep the absolute path and say so.
    const auto gone = root.getChildFile ("gone.wav");
    REQUIRE (! gone.existsAsFile());

    auto session = makeEmptyProject (48000.0);
    auto& project = session.project;
    model::UndoStack undo;

    undo.execute (std::make_unique<model::AddAudioFile> (
                      model::AudioFile { 1, "Song Media/Audio/loop.wav", 100, 48000.0, 2 }),
                  project);
    undo.execute (std::make_unique<model::AddAudioFile> (
                      model::AudioFile { 2, kick.getFullPathName().toStdString(), 100, 48000.0, 2 }),
                  project);
    undo.execute (std::make_unique<model::AddAudioFile> (
                      model::AudioFile { 3, gone.getFullPathName().toStdString(), 100, 48000.0, 2 }),
                  project);

    REQUIRE_EQ (project.tracks().size(), (std::size_t) 2);
    const auto sampleTrack = project.tracks()[0].id;
    const auto secondTrack = project.tracks()[1].id;

    model::Track drum;
    drum.id = 3;
    drum.name = "Drums";
    undo.execute (std::make_unique<model::AddTrack> (std::move (drum)), project);

    model::Track zones;
    zones.id = 4;
    zones.name = "Zones";
    undo.execute (std::make_unique<model::AddTrack> (std::move (zones)), project);

    undo.execute (std::make_unique<model::SetTrackInstrument> (
                      sampleTrack, "sample:Song Media/Audio/vox.wav"), project);
    undo.execute (std::make_unique<model::SetTrackInstrument> (
                      secondTrack, "sample:Song Media/Audio/vox.wav"), project);
    undo.execute (std::make_unique<model::SetTrackInstrument> (3, "drumrack"), project);
    undo.execute (std::make_unique<model::SetTrackPluginState> (
                      3, "pad0.path=Song Media/Audio/pad.wav\npad0.tune=0\npad1.path=\n"),
                  project);
    undo.execute (std::make_unique<model::SetTrackInstrument> (4, "multisample"), project);
    undo.execute (std::make_unique<model::SetTrackPluginState> (
                      4, "zone0.path=Song Media/Audio/zone.wav\nzone0.root=60\n"),
                  project);

    model::Insert convolve;
    convolve.id = 9;
    convolve.key = "phly:convolve";
    convolve.state = "mix=50\nir=Song Media/Impulse Responses/room.wav";
    undo.execute (std::make_unique<model::SetTrackInserts> (
                      sampleTrack, std::vector<model::Insert> { convolve }),
                  project);

    const auto before = model::serialise (project);
    const auto target = root.getChildFile ("Copy").getChildFile ("Copy.phd");
    const auto collected = collectAllProjectMedia (project, sourceFile, target, factory);

    // loop, vox (shared), pad, zone, IR: the factory and missing files are not
    // copied.
    REQUIRE_EQ (collected.report.files, 5);
    REQUIRE (collected.report.failed.isEmpty());
    REQUIRE_EQ (collected.report.missing.size(), 1);
    REQUIRE_EQ (collected.report.missing[0], gone.getFullPathName());

    // The pool points into the new bundle, except for the factory sample and
    // the file that is gone (absolute, so it still opens on this machine).
    REQUIRE_EQ (collected.project.audioFiles().size(), (std::size_t) 3);
    REQUIRE_EQ (juce::String (collected.project.audioFiles()[0].path),
                juce::String ("Copy Media/Audio/loop.wav"));
    REQUIRE_EQ (juce::String (collected.project.audioFiles()[1].path),
                kick.getFullPathName());
    REQUIRE_EQ (juce::String (collected.project.audioFiles()[2].path),
                gone.getFullPathName());

    const auto* sample = collected.project.findTrack (sampleTrack);
    const auto* second = collected.project.findTrack (secondTrack);
    const auto* drumTrack = collected.project.findTrack (3);
    const auto* zoneTrack = collected.project.findTrack (4);

    REQUIRE (sample != nullptr);
    REQUIRE (second != nullptr);
    REQUIRE (drumTrack != nullptr);
    REQUIRE (zoneTrack != nullptr);

    REQUIRE_EQ (juce::String (sample->instrument), juce::String ("sample:Copy Media/Audio/vox.wav"));
    REQUIRE_EQ (juce::String (second->instrument), juce::String ("sample:Copy Media/Audio/vox.wav"));

    const auto drumState = juce::String (drumTrack->pluginState);
    REQUIRE (drumState.contains ("pad0.path=Copy Media/Audio/pad.wav"));
    REQUIRE (drumState.contains ("pad1.path="));
    REQUIRE (! drumState.contains ("pad1.path=Copy"));

    const auto zoneState = juce::String (zoneTrack->pluginState);
    REQUIRE (zoneState.contains ("zone0.path=Copy Media/Audio/zone.wav"));
    REQUIRE (zoneState.contains ("zone0.root=60"));

    const auto irState = juce::String (sample->inserts.front().state);
    REQUIRE (irState.contains ("mix=50"));
    REQUIRE (irState.contains ("ir=Copy Media/Impulse Responses/room.wav"));

    // The copies exist where the rewritten paths say, and the factory sample
    // was not duplicated into the bundle.
    REQUIRE (root.getChildFile ("Copy/Copy Media/Audio/loop.wav").existsAsFile());
    REQUIRE (root.getChildFile ("Copy/Copy Media/Audio/vox.wav").existsAsFile());
    REQUIRE (root.getChildFile ("Copy/Copy Media/Audio/pad.wav").existsAsFile());
    REQUIRE (root.getChildFile ("Copy/Copy Media/Audio/zone.wav").existsAsFile());
    REQUIRE (root.getChildFile ("Copy/Copy Media/Impulse Responses/room.wav").existsAsFile());
    REQUIRE (! root.getChildFile ("Copy/Copy Media/Audio/kick.wav").existsAsFile());

    // The model handed in is untouched, and the rewritten one round-trips.
    REQUIRE_EQ (model::serialise (project), before);

    std::string error;
    REQUIRE_MSG (model::deserialise (model::serialise (collected.project), error).has_value(),
                 error);

    root.deleteRecursively();
}

PHREE_TEST (template_copy_makes_media_paths_absolute)
{
    const auto root = makeScratchFolder();
    const auto projectFile = root.getChildFile ("Song.phd");

    auto session = makeEmptyProject (48000.0);
    auto& project = session.project;
    REQUIRE (! project.tracks().empty());

    model::UndoStack undo;
    undo.execute (std::make_unique<model::AddAudioFile> (
                      model::AudioFile { 1, "Song Media/Audio/a.wav", 100, 48000.0, 2 }),
                  project);

    const auto trackId = project.tracks().front().id;
    undo.execute (std::make_unique<model::SetTrackInstrument> (
                      trackId, "sample:Song Media/Audio/s.wav"),
                  project);

    model::Track second;
    second.id = 3;
    second.name = "Second";
    undo.execute (std::make_unique<model::AddTrack> (std::move (second)), project);
    undo.execute (std::make_unique<model::SetTrackInstrument> (
                      3, "sample:Song Media/Audio/g.wav"),
                  project);

    model::Track drum;
    drum.id = 4;
    drum.name = "Drums";
    undo.execute (std::make_unique<model::AddTrack> (std::move (drum)), project);
    undo.execute (std::make_unique<model::SetTrackInstrument> (4, "drumrack"), project);
    undo.execute (std::make_unique<model::SetTrackPluginState> (
                      4, "pad0.path=Song Media/Audio/p.wav\n"),
                  project);

    model::Insert convolve;
    convolve.id = 7;
    convolve.key = "phly:convolve";
    convolve.state = "mix=50\nir=Song Media/Impulse Responses/r.wav";
    undo.execute (std::make_unique<model::SetTrackInserts> (
                      trackId, std::vector<model::Insert> { convolve }),
                  project);

    const auto before = model::serialise (project);
    const auto copy = projectWithAbsoluteMedia (project, projectFile);

    REQUIRE_EQ (juce::String (copy.audioFiles().front().path),
                root.getChildFile ("Song Media/Audio/a.wav").getFullPathName());
    REQUIRE_EQ (juce::String (copy.tracks().front().instrument),
                "sample:" + root.getChildFile ("Song Media/Audio/s.wav").getFullPathName());

    const auto* secondTrack = copy.findTrack (3);
    REQUIRE (secondTrack != nullptr);
    REQUIRE_EQ (juce::String (secondTrack->instrument),
                "sample:" + root.getChildFile ("Song Media/Audio/g.wav").getFullPathName());

    const auto* drumTrack = copy.findTrack (4);
    REQUIRE (drumTrack != nullptr);
    REQUIRE (juce::String (drumTrack->pluginState)
                 .contains ("pad0.path=" + root.getChildFile ("Song Media/Audio/p.wav")
                                               .getFullPathName()));

    const auto state = juce::String (copy.tracks().front().inserts.front().state);
    REQUIRE (state.contains ("mix=50"));
    REQUIRE (state.contains ("ir=" + root.getChildFile ("Song Media/Impulse Responses/r.wav")
                                         .getFullPathName()));

    // The written template loads again, and the live project did not change.
    std::string error;
    REQUIRE_MSG (model::deserialise (model::serialise (copy), error).has_value(), error);
    REQUIRE_EQ (model::serialise (project), before);

    root.deleteRecursively();
}
