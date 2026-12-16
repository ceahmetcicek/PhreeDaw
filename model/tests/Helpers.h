#pragma once

// Shared builders for the stream 4 test suite.

#include "Test.h"

#include <phree/model/Clip.h>
#include <phree/model/Commands.h>
#include <phree/model/Persistence.h>
#include <phree/model/Project.h>
#include <phree/model/UndoStack.h>

#include <memory>
#include <string>
#include <utility>

namespace phree::test
{

/// A pattern clip with the default loop; override fields after calling.
inline phree::model::Clip makeClip (phree::model::ClipId id,
                                    std::int64_t start,
                                    std::int64_t length)
{
    using namespace phree::model;

    Clip clip;
    clip.id = id;
    clip.content = { ContentKind::Pattern, id * 10 };
    clip.placement.start = start;
    clip.placement.length = length;
    return clip;
}

/// Project whose only track exists from the start, loaded through the real
/// parser. Keeps the undo history clean: track setup is not one of the
/// commands under test.
inline phree::model::Project projectWithEmptyTrack (phree::model::TrackId track = 1,
                                                    std::string name = "track")
{
    using namespace phree::model;

    const std::string document =
        "{\n"
        "  \"schemaVersion\": 1,\n"
        "  \"tempo\": 120,\n"
        "  \"tracks\": [ { \"id\": " + std::to_string (track) +
        ", \"name\": \"" + name + "\", \"clips\": [] } ]\n"
        "}\n";

    std::string error;
    auto project = deserialise (document, error);
    if (! project.has_value())
        throw Failure { "test helper could not build a project: " + error };

    return *project;
}

inline void addTrack (phree::model::Project& project,
                      phree::model::UndoStack& stack,
                      phree::model::TrackId id,
                      std::string name)
{
    phree::model::Track track;
    track.id = id;
    track.name = std::move (name);
    stack.execute (std::make_unique<phree::model::AddTrack> (std::move (track)), project);
}

inline void addClip (phree::model::Project& project,
                     phree::model::UndoStack& stack,
                     phree::model::TrackId track,
                     phree::model::Clip clip)
{
    stack.execute (std::make_unique<phree::model::AddClip> (track, std::move (clip)), project);
}

} // namespace phree::test
