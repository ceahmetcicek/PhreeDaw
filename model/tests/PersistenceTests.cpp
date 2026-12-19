// Persistence tests: round-trips, schemaVersion gate, malformed input.

#include "Helpers.h"
#include "Test.h"

#include <phree/model/Persistence.h>

#include <string>
#include <vector>

using namespace phree;
using namespace phree::model;
using namespace phree::test;

PHREE_TEST (round_trip_preserves_every_field)
{
    Project project;
    UndoStack stack;

    stack.execute (std::make_unique<SetTempo> (133.5), project);
    stack.execute (std::make_unique<SetTimeSignature> (TimeSignature { 7, 8 }), project);
    addTrack (project, stack, 1, "drums");

    // The fixed channel strip (v19): one device on with a patch, one off.
    // The state text is opaque to the model and must survive verbatim.
    ChannelStrip strip;
    strip.eq.on = true;
    strip.eq.state = "lowGain=3.5\nmidGain=-2\n";
    strip.comp.state = "threshold=-18\nratio=4\n";
    stack.execute (std::make_unique<SetTrackStrip> (1, strip), project);

    // Clip covering: Pattern kind, enabled loop, all-off launch, scene -1.
    Clip a = makeClip (1, 0, 48'000);
    a.content = { ContentKind::Pattern, 7 };
    a.loop = { true, 1'200, 46'000 };
    addClip (project, stack, 1, a);

    // Audio kind, disabled loop with non-zero fields (must survive verbatim),
    // legato, quarter quantize, scene 0.
    Clip b = makeClip (2, 96'000, 24'000);
    b.content = { ContentKind::Audio, 42 };
    b.loop = { false, 999, 1'999 }; // inert but must round-trip byte-exactly
    b.warp = { true, 128.5 };       // v14: tempo warp on an audio clip
    addClip (project, stack, 1, b);

    // Midi kind, every remaining quantize covered across clips, big sample
    // counts that would break a float64 JSON path (> 2^32).
    Clip c = makeClip (3, 5'000'000'000LL, 2'400'000'000LL);
    c.content = { ContentKind::Midi, 3 };
    c.loop = { true, 10, 1'000'000 };
    addClip (project, stack, 1, c);

    // Track with a name that stresses the string escaper, plus one clip that
    // uses Half / TwoBars.
    addTrack (project, stack, 2, "kítar\n\"lead\"\t/mix");
    Clip d = makeClip (4, 0, 12'345);
    d.content = { ContentKind::Pattern, 1 };
    addClip (project, stack, 2, d);

    Clip e = makeClip (5, 100'000, 50'000);
    e.content = { ContentKind::Audio, 99 };
    e.loop = { true, 0, 49'999 };
    addClip (project, stack, 2, e);

    // An empty third track: emptiness must survive too.
    addTrack (project, stack, 3, "empty");

    REQUIRE_EQ (project.clipCount(), std::size_t { 5 });
    REQUIRE_EQ (project.tracks().size(), std::size_t { 3 });

    const std::string bytes = serialise (project);

    std::string error;
    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), "deserialise failed: " << error);

    REQUIRE (*reloaded == project);                       // every field, compared structurally
    REQUIRE_EQ (serialise (*reloaded), bytes);            // and byte-identical re-serialisation
}

PHREE_TEST (time_signature_is_versioned_and_validated)
{
    std::string error;

    // v2 stores the meter and round-trips it.
    const auto v2 = deserialise (R"({
        "schemaVersion": 2,
        "tempo": 120,
        "timeSignature": { "numerator": 7, "denominator": 8 },
        "tracks": []
    })", error);
    REQUIRE_MSG (v2.has_value(), "v2 with 7/8 must load: " << error);
    REQUIRE (v2->timeSignature() == (TimeSignature { 7, 8 }));

    const std::string bytes = serialise (*v2);
    REQUIRE_MSG (bytes.find ("\"schemaVersion\": 30") != std::string::npos,
                 "v28 is the current writer version");
    REQUIRE_MSG (bytes.find ("\"timeSignature\"") != std::string::npos,
                 "the meter must be written");

    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), "v2 round-trip must load: " << error);
    REQUIRE (*reloaded == *v2);

    // v1 had no meter; it loads as 4/4 and is re-written as v4.
    const auto v1 = deserialise (R"({ "schemaVersion": 1, "tempo": 120, "tracks": [] })", error);
    REQUIRE_MSG (v1.has_value(), "v1 must still load: " << error);
    REQUIRE (v1->timeSignature() == (TimeSignature { 4, 4 }));
    REQUIRE (serialise (*v1).find ("\"schemaVersion\": 30") != std::string::npos);

    // v2 requires the field; v1 may carry an explicit valid meter.
    const auto missing = deserialise (
        R"({ "schemaVersion": 2, "tempo": 120, "tracks": [] })", error);
    REQUIRE_MSG (! missing.has_value(), "v2 without a meter must be rejected");
    REQUIRE_MSG (error.find ("timeSignature") != std::string::npos,
                 "error should name timeSignature: " << error);

    const auto v1Explicit = deserialise (
        R"({ "schemaVersion": 1, "tempo": 120,
             "timeSignature": { "numerator": 3, "denominator": 4 },
             "tracks": [] })", error);
    REQUIRE_MSG (v1Explicit.has_value(), "v1 with a valid meter must load: " << error);
    REQUIRE (v1Explicit->timeSignature() == (TimeSignature { 3, 4 }));

    const std::vector<std::string> badMeters = {
        R"({ "schemaVersion": 2, "tempo": 120, "timeSignature": { "numerator": 0, "denominator": 4 }, "tracks": [] })",
        R"({ "schemaVersion": 2, "tempo": 120, "timeSignature": { "numerator": 4, "denominator": 3 }, "tracks": [] })",
        R"({ "schemaVersion": 2, "tempo": 120, "timeSignature": { "numerator": 33, "denominator": 8 }, "tracks": [] })",
        R"({ "schemaVersion": 2, "tempo": 120, "timeSignature": { "numerator": 4, "denominator": 64 }, "tracks": [] })",
        R"({ "schemaVersion": 2, "tempo": 120, "timeSignature": { "numerator": 4 }, "tracks": [] })",
        R"({ "schemaVersion": 2, "tempo": 120, "timeSignature": 4, "tracks": [] })",
        R"({ "schemaVersion": 2, "tempo": 120, "timeSignature": { "numerator": -4, "denominator": 4 }, "tracks": [] })",
    };

    for (const std::string& document : badMeters)
    {
        const auto result = deserialise (document, error);
        REQUIRE_MSG (! result.has_value(), "invalid meter must be rejected: " << document);
        REQUIRE_MSG (! error.empty(), "invalid meter must produce an error: " << document);
    }
}

PHREE_TEST (track_mixer_is_versioned_and_validated)
{
    std::string error;

    // v2 has no mixer state: every track defaults to unity, centre, unmuted.
    const auto v2 = deserialise (R"({
        "schemaVersion": 2,
        "tempo": 120,
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "tracks": [
            { "id": 1, "name": "kick", "clips": [] }
        ]
    })", error);
    REQUIRE_MSG (v2.has_value(), "v2 track without mixer fields must load: " << error);
    REQUIRE_EQ (v2->tracks().size(), std::size_t { 1 });
    REQUIRE (v2->tracks()[0].gainDb == 0.0);
    REQUIRE (v2->tracks()[0].pan == 0.0);
    REQUIRE (! v2->tracks()[0].mute);
    REQUIRE (! v2->tracks()[0].solo);

    // v3 stores all four fields and round-trips them exactly.
    const auto v3 = deserialise (R"({
        "schemaVersion": 3,
        "tempo": 120,
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "tracks": [
            { "id": 1, "name": "kick", "gainDb": -6.5, "pan": -0.25,
              "mute": true, "solo": false, "clips": [] }
        ]
    })", error);
    REQUIRE_MSG (v3.has_value(), "v3 mixer state must load: " << error);
    REQUIRE (v3->tracks()[0].gainDb == -6.5);
    REQUIRE (v3->tracks()[0].pan == -0.25);
    REQUIRE (v3->tracks()[0].mute);
    REQUIRE (! v3->tracks()[0].solo);

    const auto bytes = serialise (*v3);
    REQUIRE_MSG (bytes.find ("\"gainDb\"") != std::string::npos, "gain is written");
    REQUIRE_MSG (bytes.find ("\"pan\"") != std::string::npos, "pan is written");
    REQUIRE_MSG (bytes.find ("\"mute\": true") != std::string::npos, "mute is written");
    REQUIRE_MSG (bytes.find ("\"solo\": false") != std::string::npos, "solo is written");

    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), "v3 mixer round-trip must load: " << error);
    REQUIRE (*reloaded == *v3);

    // v3 requires the fields and rejects out-of-range values.
    const std::vector<std::string> badTracks = {
        R"({ "schemaVersion": 3, "tempo": 120, "timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [ { "id": 1, "name": "kick", "clips": [] } ] })",
        R"({ "schemaVersion": 3, "tempo": 120, "timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [ { "id": 1, "name": "kick", "gainDb": 7, "pan": 0, "mute": false, "solo": false, "clips": [] } ] })",
        R"({ "schemaVersion": 3, "tempo": 120, "timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [ { "id": 1, "name": "kick", "gainDb": 0, "pan": 1.5, "mute": false, "solo": false, "clips": [] } ] })",
        R"({ "schemaVersion": 3, "tempo": 120, "timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [ { "id": 1, "name": "kick", "gainDb": 0, "pan": 0, "mute": 1, "solo": false, "clips": [] } ] })",
    };

    for (const auto& document : badTracks)
    {
        const auto result = deserialise (document, error);
        REQUIRE_MSG (! result.has_value(), "invalid v3 mixer field must be rejected");
        REQUIRE_MSG (! error.empty(), "invalid v3 mixer field must explain itself");
    }
}

PHREE_TEST (empty_project_round_trips)
{
    const Project empty;

    const std::string bytes = serialise (empty);

    std::string error;
    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), "deserialise failed: " << error);
    REQUIRE (*reloaded == empty);
    REQUIRE (reloaded->empty());
    REQUIRE (reloaded->tracks().empty());
}

PHREE_TEST (newer_schema_version_is_rejected)
{
    std::string error;

    const auto future = deserialise (
        R"({ "schemaVersion": 99, "tempo": 120, "tracks": [] })", error);
    REQUIRE_MSG (! future.has_value(), "schemaVersion 99 must be rejected");
    REQUIRE (! error.empty());
    REQUIRE_MSG (error.find ("schemaVersion") != std::string::npos,
                 "error should name schemaVersion: " << error);

    const auto missing = deserialise (
        R"({ "tempo": 120, "tracks": [] })", error);
    REQUIRE_MSG (! missing.has_value(), "missing schemaVersion must be rejected");
    REQUIRE_MSG (error.find ("schemaVersion") != std::string::npos,
                 "error should name schemaVersion: " << error);

    const auto zero = deserialise (
        R"({ "schemaVersion": 0, "tempo": 120, "tracks": [] })", error);
    REQUIRE_MSG (! zero.has_value(), "schemaVersion 0 must be rejected");
}

PHREE_TEST (malformed_documents_fail_without_crashing)
{
    const std::vector<std::string> bad = {
        "",                                              // empty
        "not json",                                      // not JSON at all
        "{",                                             // truncated object
        "[",                                             // truncated array
        R"({ "schemaVersion": })",                       // missing value
        R"({ "schemaVersion": 1, "tempo": 1e999, "tracks": [] })", // number overflow
        R"({ "schemaVersion": 1, "tempo": 1, "tracks": [})",        // truncated array
        R"({ "schemaVersion": 1, "tempo": 1, "tracks": [] } }x)",   // trailing garbage
        R"({ "schemaVersion": 1, "schemaVersion": 1, "tempo": 1, "tracks": [] })", // duplicate key
        "\"\\uZZZZ\"",                                   // bad unicode escape
        std::string (80, '[') + std::string (80, ']'),   // nesting bomb
        std::string ("{\"schemaVersion\": 1, \"tempo\": ") + std::string (10'000, '9'),
                                                         // giant number token
        R"({ "schemaVersion": 1, "tempo": "fast", "tracks": [] })", // wrong type
    };

    for (const std::string& document : bad)
    {
        std::string error;
        const auto result = deserialise (document, error);
        REQUIRE_MSG (! result.has_value(), "must reject: " << document);
        REQUIRE_MSG (! error.empty(), "must produce an error message for: " << document);
    }
}

PHREE_TEST (deserialise_rejects_semantic_errors)
{
    std::string error;

    // Overlapping clips on one track.
    const auto overlapping = deserialise (R"({
        "schemaVersion": 1,
        "tempo": 120,
        "tracks": [ { "id": 1, "name": "t", "clips": [
            { "id": 1, "content": { "kind": "pattern", "id": 1 },
              "placement": { "start": 0, "length": 100 },
              "loop": { "enabled": false, "start": 0, "end": 0 },
              "launch": { "quantize": "bar", "legato": false, "scene": -1 } },
            { "id": 2, "content": { "kind": "pattern", "id": 2 },
              "placement": { "start": 50, "length": 100 },
              "loop": { "enabled": false, "start": 0, "end": 0 },
              "launch": { "quantize": "bar", "legato": false, "scene": -1 } }
        ] } ]
    })", error);
    REQUIRE_MSG (! overlapping.has_value(), "overlapping clips must be rejected");
    REQUIRE_MSG (error.find ("overlap") != std::string::npos,
                 "error should mention overlap: " << error);

    // Duplicate clip id across tracks.
    const auto duplicate = deserialise (R"({
        "schemaVersion": 1,
        "tempo": 120,
        "tracks": [
            { "id": 1, "name": "a", "clips": [
                { "id": 1, "content": { "kind": "midi", "id": 1 },
                  "placement": { "start": 0, "length": 10 },
                  "loop": { "enabled": false, "start": 0, "end": 0 },
                  "launch": { "quantize": "bar", "legato": false, "scene": -1 } } ] },
            { "id": 2, "name": "b", "clips": [
                { "id": 1, "content": { "kind": "midi", "id": 2 },
                  "placement": { "start": 0, "length": 10 },
                  "loop": { "enabled": false, "start": 0, "end": 0 },
                  "launch": { "quantize": "bar", "legato": false, "scene": -1 } } ] }
        ]
    })", error);
    REQUIRE_MSG (! duplicate.has_value(), "duplicate clip ids must be rejected");
    REQUIRE_MSG (error.find ("duplicate") != std::string::npos,
                 "error should mention duplicate: " << error);

    // Unknown enum string.
    const auto badKind = deserialise (R"({
        "schemaVersion": 1,
        "tempo": 120,
        "tracks": [ { "id": 1, "name": "t", "clips": [
            { "id": 1, "content": { "kind": "drums", "id": 1 },
              "placement": { "start": 0, "length": 10 },
              "loop": { "enabled": false, "start": 0, "end": 0 },
              "launch": { "quantize": "bar", "legato": false, "scene": -1 } }
        ] } ]
    })", error);
    REQUIRE_MSG (! badKind.has_value(), "unknown content kind must be rejected");
    REQUIRE_MSG (error.find ("kind") != std::string::npos,
                 "error should mention kind: " << error);

    // Zero-length clip.
    const auto zeroLength = deserialise (R"({
        "schemaVersion": 1,
        "tempo": 120,
        "tracks": [ { "id": 1, "name": "t", "clips": [
            { "id": 1, "content": { "kind": "pattern", "id": 1 },
              "placement": { "start": 0, "length": 0 },
              "loop": { "enabled": false, "start": 0, "end": 0 },
              "launch": { "quantize": "bar", "legato": false, "scene": -1 } }
        ] } ]
    })", error);
    REQUIRE_MSG (! zeroLength.has_value(), "zero-length clip must be rejected");
}

PHREE_TEST (markers_are_schema_v5_and_round_trip)
{
    std::string error;

    // v4 had no markers: the field is absent and the project opens empty.
    const auto v4 = deserialise (R"({ "schemaVersion": 4, "tempo": 120,
        "timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [] })", error);
    REQUIRE_MSG (v4.has_value(), "v4 without markers must load: " << error);
    REQUIRE (v4->markers().empty());

    Project project;
    UndoStack stack;
    stack.execute (std::make_unique<AddMarker> (Marker { 2, 96'000, "chorus" }), project);
    stack.execute (std::make_unique<AddMarker> (Marker { 1, 0, "intro" }), project);

    // Markers are ordered by sample, not by insertion order.
    REQUIRE_EQ (project.markers().size(), std::size_t { 2 });
    REQUIRE_EQ (project.markers()[0].name, std::string ("intro"));
    REQUIRE_EQ (project.markers()[1].id, MarkerId { 2 });

    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"schemaVersion\": 30") != std::string::npos);
    REQUIRE (bytes.find ("\"markers\"") != std::string::npos);

    const auto loaded = deserialise (bytes, error);
    REQUIRE_MSG (loaded.has_value(), "v5 with markers must load: " << error);
    REQUIRE (*loaded == project);

    const auto withMarkers = [] (const std::string& markers)
    {
        return std::string (R"({ "schemaVersion": 5, "tempo": 120, )")
             + R"("timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [], )"
             + "\"markers\": " + markers + " }";
    };

    const std::string invalid[] = {
        // v5 must carry the array even when it is empty.
        std::string (R"({ "schemaVersion": 5, "tempo": 120, )")
            + R"("timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [] })",
        // id 0 is reserved, duplicates make RemoveMarker ambiguous, a
        // negative sample is off the timeline, over-long names are rejected.
        withMarkers (R"([ { "id": 0, "sample": 0, "name": "x" } ])"),
        withMarkers (R"([ { "id": 1, "sample": 0, "name": "a" },
                          { "id": 1, "sample": 10, "name": "b" } ])"),
        withMarkers (R"([ { "id": 1, "sample": -1, "name": "a" } ])"),
        withMarkers ("[ { \"id\": 1, \"sample\": 0, \"name\": \""
                     + std::string (121, 'x') + "\" } ]"),
        withMarkers (R"([ { "id": 1, "name": "a" } ])"),
        withMarkers (R"({ "id": 1, "sample": 0, "name": "a" })")
    };

    for (const auto& document : invalid)
    {
        const auto result = deserialise (document, error);
        REQUIRE_MSG (! result.has_value(), "invalid marker must be rejected");
        REQUIRE_MSG (! error.empty(), "invalid marker must explain itself");
    }
}

PHREE_TEST (patterns_and_instruments_are_schema_v6_and_round_trip)
{
    using namespace phree::test;

    std::string error;

    // v5 had neither: tracks open without an instrument, no patterns.
    const auto v5 = deserialise (R"({ "schemaVersion": 5, "tempo": 120,
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "tracks": [ { "id": 1, "name": "A", "gainDb": 0, "pan": 0,
                      "mute": false, "solo": false, "clips": [] } ],
        "markers": [] })", error);
    REQUIRE_MSG (v5.has_value(), "v5 must load: " << error);
    REQUIRE (v5->patterns().empty());
    REQUIRE (v5->tracks()[0].instrument.empty());

    Project project = projectWithEmptyTrack();
    UndoStack stack;
    stack.execute (std::make_unique<SetTrackInstrument> (1, "kick"), project);

    Pattern pattern;
    pattern.id = 7;
    pattern.lengthBeats = 4.0;
    // Entered out of order: the model stores canonical order.
    pattern.notes = { { 2.0, 0.5, 40, 0.85f }, { 0.0, 0.25, 36, 1.0f },
                      { 0.0, 0.25, 30, 0.5f } };
    stack.execute (std::make_unique<AddPattern> (pattern), project);
    REQUIRE (project.findPattern (7) != nullptr);
    REQUIRE_EQ (project.findPattern (7)->notes.front().pitch, 30);

    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"instrument\": \"kick\"") != std::string::npos);
    REQUIRE (bytes.find ("[2, 0.5, 40, 0.85]") != std::string::npos);

    const auto loaded = deserialise (bytes, error);
    REQUIRE_MSG (loaded.has_value(), "v6 must load: " << error);
    REQUIRE (*loaded == project);
    REQUIRE_EQ (serialise (*loaded), bytes);

    const auto withPatterns = [] (const std::string& patterns)
    {
        return std::string (R"({ "schemaVersion": 6, "tempo": 120, )")
             + R"("timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [], )"
             + "\"patterns\": " + patterns + R"(, "markers": [] })";
    };

    REQUIRE (deserialise (withPatterns ("[]"), error).has_value());

    const std::string invalid[] = {
        // v6 requires the patterns array and the track instrument.
        std::string (R"({ "schemaVersion": 6, "tempo": 120, )")
            + R"("timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [], "markers": [] })",
        std::string (R"({ "schemaVersion": 6, "tempo": 120, )")
            + R"("timeSignature": { "numerator": 4, "denominator": 4 }, )"
            + R"("tracks": [ { "id": 1, "name": "A", "gainDb": 0, "pan": 0, )"
            + R"("mute": false, "solo": false, "clips": [] } ], "patterns": [], "markers": [] })",
        withPatterns (R"([ { "id": 0, "lengthBeats": 4, "notes": [] } ])"),
        withPatterns (R"([ { "id": 1, "lengthBeats": 0, "notes": [] } ])"),
        withPatterns (R"([ { "id": 1, "lengthBeats": 4, "notes": [] },
                           { "id": 1, "lengthBeats": 4, "notes": [] } ])"),
        withPatterns (R"([ { "id": 1, "lengthBeats": 4, "notes": [ [4, 1, 60, 1] ] } ])"),
        withPatterns (R"([ { "id": 1, "lengthBeats": 4, "notes": [ [0, 0, 60, 1] ] } ])"),
        withPatterns (R"([ { "id": 1, "lengthBeats": 4, "notes": [ [0, 1, 128, 1] ] } ])"),
        withPatterns (R"([ { "id": 1, "lengthBeats": 4, "notes": [ [0, 1, 60, 0] ] } ])"),
        withPatterns (R"([ { "id": 1, "lengthBeats": 4, "notes": [ [0, 1, 60.5, 1] ] } ])"),
        withPatterns (R"([ { "id": 1, "lengthBeats": 4, "notes": [ [0, 1, 60] ] } ])"),
    };

    for (const auto& document : invalid)
        REQUIRE_MSG (! deserialise (document, error).has_value(),
                     "must reject: " << document);
}

PHREE_TEST (plugin_state_is_schema_v7_and_round_trips)
{
    using namespace phree::test;

    std::string error;
    Project project = projectWithEmptyTrack();
    UndoStack stack;

    stack.execute (std::make_unique<SetTrackInstrument> (1, "vst3:Serum"), project);

    // Arbitrary binary: NUL, every byte value, quotes/backslashes and a long
    // run. Base64 must survive all of it without a UTF-8 round-trip.
    std::string state;
    state.push_back ('\0');

    for (int i = 1; i < 256; ++i)
        state.push_back ((char) (unsigned char) i);

    state += std::string (1000, '\xAB');

    stack.execute (std::make_unique<SetTrackPluginState> (1, state), project);
    REQUIRE (project.findTrack (1)->pluginState == state);

    const auto bytes = serialise (project);
    REQUIRE_MSG (bytes.find ("\"schemaVersion\": 30") != std::string::npos, bytes);
    REQUIRE (bytes.find ("\"pluginState\"") != std::string::npos);

    const auto loaded = deserialise (bytes, error);
    REQUIRE_MSG (loaded.has_value(), "v7 must load: " << error);
    REQUIRE (loaded->findTrack (1)->pluginState == state);
    REQUIRE (*loaded == project);
    REQUIRE_EQ (serialise (*loaded), bytes);

    // A track without state omits the key entirely, so empty is the default
    // for every older file too.
    Project plain = projectWithEmptyTrack();
    UndoStack plainStack;
    plainStack.execute (std::make_unique<SetTrackInstrument> (1, "vst3:Serum"), plain);
    REQUIRE (serialise (plain).find ("\"pluginState\"") == std::string::npos);

    // v6 had the instrument but no state.
    const auto v6 = deserialise (R"({
        "schemaVersion": 6,
        "tempo": 120,
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "tracks": [ { "id": 1, "name": "A", "instrument": "vst3:Serum",
                      "gainDb": 0, "pan": 0, "mute": false, "solo": false,
                      "clips": [] } ],
        "patterns": [],
        "markers": []
    })", error);
    REQUIRE_MSG (v6.has_value(), "v6 must load: " << error);
    REQUIRE (v6->tracks()[0].pluginState.empty());

    const auto withState = [] (const std::string& field)
    {
        return std::string ("{ \"schemaVersion\": 7, \"tempo\": 120, "
                            "\"timeSignature\": { \"numerator\": 4, \"denominator\": 4 }, "
                            "\"tracks\": [ { \"id\": 1, \"name\": \"A\", "
                            "\"instrument\": \"vst3:x\", ")
             + field
             + " \"gainDb\": 0, \"pan\": 0, \"mute\": false, \"solo\": false, "
               "\"clips\": [] } ], \"patterns\": [], \"markers\": [] }";
    };

    REQUIRE (deserialise (withState ("\"pluginState\": \"\","), error).has_value());

    const std::string badState[] = {
        "\"pluginState\": \"not base64!!\",",       // alphabet
        "\"pluginState\": \"AAA\",",                // length
        "\"pluginState\": \"A===\",",               // padding
        "\"pluginState\": \"AA=A\",",               // padding inside
        "\"pluginState\": 12,",                      // wrong type
    };

    for (const auto& field : badState)
    {
        const auto result = deserialise (withState (field), error);
        REQUIRE_MSG (! result.has_value(), "must reject: " << field);
        REQUIRE_MSG (error.find ("pluginState") != std::string::npos,
                     "error should name pluginState: " << error);
    }
}

PHREE_TEST (audio_pool_and_offset_are_schema_v8_and_round_trip)
{
    using namespace phree::test;

    std::string error;

    // v7 had neither: an empty pool and offset 0.
    const auto v7 = deserialise (R"({ "schemaVersion": 7, "tempo": 120,
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "tracks": [ { "id": 1, "name": "A", "instrument": "", "gainDb": 0, "pan": 0,
                      "mute": false, "solo": false, "clips": [
            { "id": 1, "content": { "kind": "audio", "id": 3 },
              "placement": { "start": 10, "length": 20 },
              "loop": { "enabled": false, "start": 0, "end": 0 },
              "launch": { "quantize": "bar", "legato": false, "scene": -1,
                          "followAction": "none", "followAfterBeats": 4 } } ] } ],
        "patterns": [], "markers": [] })", error);
    REQUIRE_MSG (v7.has_value(), "v7 must load: " << error);
    REQUIRE (v7->audioFiles().empty());
    REQUIRE_EQ (v7->findClip (1)->placement.offset, (std::int64_t) 0);

    Project project = projectWithEmptyTrack();
    UndoStack stack;
    stack.execute (std::make_unique<AddAudioFile> (
        AudioFile { 3, "C:\\Samples\\Br\u00fcder \"loop\".wav", 96'000, 44'100.0, 2 }), project);
    REQUIRE (project.findAudioFile (3) != nullptr);

    Clip clip = makeClip (1, 1000, 500);
    clip.content = { ContentKind::Audio, 3 };
    clip.placement.offset = 250;
    stack.execute (std::make_unique<AddClip> (1, clip), project);
    REQUIRE_EQ (project.audioFileUseCount (3), std::size_t { 1 });

    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"audioFiles\"") != std::string::npos);
    REQUIRE (bytes.find ("\"offset\": 250") != std::string::npos);

    const auto loaded = deserialise (bytes, error);
    REQUIRE_MSG (loaded.has_value(), "v8 must load: " << error);
    REQUIRE (*loaded == project);
    REQUIRE_EQ (loaded->findAudioFile (3)->path, project.findAudioFile (3)->path);
    REQUIRE_EQ (serialise (*loaded), bytes);

    const auto withPool = [] (const std::string& pool)
    {
        return std::string (R"({ "schemaVersion": 8, "tempo": 120, )")
             + R"("timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [], )"
             + R"("patterns": [], "audioFiles": )" + pool + R"(, "markers": [] })";
    };

    REQUIRE (deserialise (withPool ("[]"), error).has_value());

    const std::string invalid[] = {
        // v8 requires the pool array.
        std::string (R"({ "schemaVersion": 8, "tempo": 120, )")
            + R"("timeSignature": { "numerator": 4, "denominator": 4 }, "tracks": [], "patterns": [], "markers": [] })",
        withPool (R"([ { "id": 0, "path": "a.wav", "lengthSamples": 1, "sampleRate": 48000, "channels": 2 } ])"),
        withPool (R"([ { "id": 1, "path": "", "lengthSamples": 1, "sampleRate": 48000, "channels": 2 } ])"),
        withPool (R"([ { "id": 1, "path": "a.wav", "lengthSamples": 0, "sampleRate": 48000, "channels": 2 } ])"),
        withPool (R"([ { "id": 1, "path": "a.wav", "lengthSamples": 1, "sampleRate": 10, "channels": 2 } ])"),
        withPool (R"([ { "id": 1, "path": "a.wav", "lengthSamples": 1, "sampleRate": 48000, "channels": 0 } ])"),
        withPool (R"([ { "id": 1, "path": "a.wav", "lengthSamples": 1, "sampleRate": 48000, "channels": 2 },
                       { "id": 1, "path": "b.wav", "lengthSamples": 1, "sampleRate": 48000, "channels": 2 } ])"),
    };

    for (const auto& document : invalid)
        REQUIRE_MSG (! deserialise (document, error).has_value(), "must reject: " << document);

    // A negative offset is not a placement.
    auto broken = bytes;
    broken.replace (broken.find ("\"offset\": 250"), 13, "\"offset\": -1");
    REQUIRE (! deserialise (broken, error).has_value());
}

PHREE_TEST (clip_mix_is_schema_v9_and_round_trips)
{
    using namespace phree::test;

    Project project = projectWithEmptyTrack();
    UndoStack stack;
    stack.execute (std::make_unique<AddClip> (1, makeClip (1, 0, 1000)), project);
    const auto neutral = serialise (project);

    stack.execute (std::make_unique<SetClipMix> (1, ClipMix { -6.5, 100, 250 }), project);
    stack.execute (std::make_unique<SetClipMix> (1, ClipMix { 30.0, 0, 0 }), project);    // too loud
    stack.execute (std::make_unique<SetClipMix> (1, ClipMix { 0.0, -1, 0 }), project);    // negative fade
    stack.execute (std::make_unique<SetClipMix> (99, ClipMix {}), project);               // unknown clip
    REQUIRE_EQ (stack.depth(), std::size_t { 2 });
    REQUIRE_EQ (project.findClip (1)->mix.gainDb, -6.5);

    std::string error;
    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"mix\": { \"gainDb\": -6.5, \"fadeIn\": 100, \"fadeOut\": 250 }") != std::string::npos);
    const auto loaded = deserialise (bytes, error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE (*loaded == project);

    auto broken = bytes;
    broken.replace (broken.find ("\"fadeIn\": 100"), 13, "\"fadeIn\": -5");
    REQUIRE (! deserialise (broken, error).has_value());

    REQUIRE (stack.undo (project));
    REQUIRE (serialise (project) == neutral);
}

PHREE_TEST (clip_content_can_be_repointed_and_undone)
{
    using namespace phree::test;

    Project project = projectWithEmptyTrack();
    UndoStack stack;
    stack.execute (std::make_unique<AddAudioFile> (
        AudioFile { 1, "a.wav", 1000, 48'000.0, 2 }), project);
    stack.execute (std::make_unique<AddAudioFile> (
        AudioFile { 2, "b.wav", 1000, 48'000.0, 2 }), project);

    Clip clip = makeClip (1, 0, 1000);
    clip.content = { ContentKind::Audio, 1 };
    stack.execute (std::make_unique<AddClip> (1, clip), project);
    const auto before = serialise (project);

    stack.execute (std::make_unique<SetClipContent> (1, ContentRef { ContentKind::Audio, 2 }), project);
    stack.execute (std::make_unique<SetClipContent> (1, ContentRef { ContentKind::Audio, 0 }), project);
    stack.execute (std::make_unique<SetClipContent> (99, ContentRef { ContentKind::Audio, 2 }), project);
    REQUIRE_EQ (stack.depth(), std::size_t { 4 });
    REQUIRE_EQ (project.findClip (1)->content.id, std::uint64_t { 2 });

    REQUIRE (stack.undo (project));
    REQUIRE_EQ (project.findClip (1)->content.id, std::uint64_t { 1 });
    REQUIRE (serialise (project) == before);

    REQUIRE (stack.redo (project));
    REQUIRE_EQ (project.findClip (1)->content.id, std::uint64_t { 2 });
}

PHREE_TEST (clip_warp_is_schema_v14_validated_and_undoable)
{
    using namespace phree::test;

    std::string error;

    // v13 had no warp: it loads unwarped and is re-written as v14.
    const auto v13 = deserialise (R"({
        "schemaVersion": 13, "tempo": 120, "sampleRate": 48000,
        "loop": { "enabled": false, "start": 0, "end": 0 },
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "tracks": [ { "id": 1, "name": "A", "instrument": "", "gainDb": 0, "pan": 0,
                      "mute": false, "solo": false, "inserts": [], "automation": [], "clips": [
            { "id": 1, "content": { "kind": "audio", "id": 3 },
              "placement": { "start": 10, "length": 20, "offset": 0 },
              "loop": { "enabled": false, "start": 0, "end": 0 },
              "launch": { "quantize": "bar", "legato": false, "scene": -1,
                          "followAction": "none", "followAfterBeats": 4 },
              "mix": { "gainDb": 0, "fadeIn": 0, "fadeOut": 0 } } ] } ],
        "patterns": [], "markers": [], "audioFiles": [] })", error);
    REQUIRE_MSG (v13.has_value(), "v13 must load: " << error);
    REQUIRE (v13->findClip (1)->warp == ClipWarp {});
    REQUIRE (serialise (*v13).find ("\"schemaVersion\": 30") != std::string::npos);

    Project project = projectWithEmptyTrack();
    UndoStack stack;
    stack.execute (std::make_unique<AddClip> (1, makeClip (1, 0, 1000)), project);
    const auto neutral = serialise (project);

    stack.execute (std::make_unique<SetClipWarp> (1, ClipWarp { true, 128.5 }), project);
    stack.execute (std::make_unique<SetClipWarp> (1, ClipWarp { true, 10.0 }), project);   // too slow
    stack.execute (std::make_unique<SetClipWarp> (1, ClipWarp { false, 1.0e9 }), project); // too fast
    stack.execute (std::make_unique<SetClipWarp> (99, ClipWarp {}), project);              // unknown clip
    REQUIRE_EQ (stack.depth(), std::size_t { 2 });
    REQUIRE (project.findClip (1)->warp == (ClipWarp { true, 128.5 }));

    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"warp\": { \"enabled\": true, \"originalBpm\": 128.5, "
                        "\"transpose\": 0, \"stretch\": 1, \"markers\": [] }")
             != std::string::npos);

    const auto loaded = deserialise (bytes, error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE (*loaded == project);

    auto broken = bytes;
    broken.replace (broken.find ("\"originalBpm\": 128.5"), 20, "\"originalBpm\": 5000");
    REQUIRE (! deserialise (broken, error).has_value());

    REQUIRE (stack.undo (project));
    REQUIRE (serialise (project) == neutral);
}

PHREE_TEST (warp_stretch_and_markers_are_schema_v22_and_round_trip)
{
    using namespace phree::test;

    // Validation: the multiplier has bounds and anchors only move forward.
    REQUIRE (isValid (ClipWarp { true, 120.0 }));
    REQUIRE (! isValid (ClipWarp { true, 120.0, 0.0, 0.1, {} }));
    REQUIRE (! isValid (ClipWarp { true, 120.0, 0.0, 4.5, {} }));
    REQUIRE (isValid (ClipWarp { true, 120.0, 0.0, 1.0, { { 0, 0 }, { 1000, 1500 } } }));
    REQUIRE (! isValid (ClipWarp { true, 120.0, 0.0, 1.0, { { 2000, 3000 }, { 1000, 4000 } } }));
    REQUIRE (! isValid (ClipWarp { true, 120.0, 0.0, 1.0, { { 1000, 3000 }, { 2000, 2000 } } }));

    std::string error;
    Project project = projectWithEmptyTrack();
    UndoStack stack;
    stack.execute (std::make_unique<AddClip> (1, makeClip (1, 0, 1000)), project);

    const ClipWarp warp { true, 128.5, 0.0, 1.5, { { 1000, 1200 }, { 4000, 5000 } } };
    stack.execute (std::make_unique<SetClipWarp> (1, warp), project);
    REQUIRE (project.findClip (1)->warp == warp);

    const auto bytes = serialise (project);
    REQUIRE_MSG (bytes.find ("\"stretch\": 1.5") != std::string::npos, bytes);
    REQUIRE_MSG (bytes.find ("\"markers\": [{ \"source\": 1000, \"content\": 1200 }, "
                             "{ \"source\": 4000, \"content\": 5000 }]")
                     != std::string::npos, bytes);

    const auto loaded = deserialise (bytes, error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE (*loaded == project);

    // A marker that moves backwards is refused by the reader, not clamped.
    auto broken = bytes;
    broken.replace (broken.find ("\"source\": 4000"), 15, "\"source\": 500");
    REQUIRE (! deserialise (broken, error).has_value());

    // v1-v21 files have no stretch or markers; the reader defaults them to
    // x1 with no anchors (the older schema tests load such documents).
    REQUIRE (ClipWarp {} == (ClipWarp { false, 120.0, 0.0, 1.0, {} }));
}

PHREE_TEST (automation_is_schema_v10_validated_and_undoable)
{
    using namespace phree::test;

    Project project = projectWithEmptyTrack();
    UndoStack stack;
    const auto empty = serialise (project);

    AutomationLane volume { 1, "volume", { { 0, -12.0, AutomationInterpolation::Linear },
                                           { 48'000, 0.0, AutomationInterpolation::Step },
                                           { 96'000, -6.0, AutomationInterpolation::Linear } } };
    stack.execute (std::make_unique<AddAutomationLane> (1, volume), project);
    REQUIRE_EQ (project.findTrack (1)->automationLanes.size(), std::size_t { 1 });

    // Rejected: second volume lane, duplicate id, bad parameter, unsorted,
    // out-of-range value, unknown track.
    stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 2, "volume", {} }), project);
    stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 1, "pan", {} }), project);
    stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 3, "tempo", {} }), project);
    stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 4, "pan",
        { { 10, 0.0 }, { 5, 0.0 } } }), project);
    stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 5, "pan", { { 0, 2.0 } } }), project);
    stack.execute (std::make_unique<AddAutomationLane> (9, AutomationLane { 6, "pan", {} }), project);
    REQUIRE_EQ (stack.depth(), std::size_t { 1 });

    auto edited = volume;
    edited.points.pop_back();
    stack.execute (std::make_unique<SetAutomationLane> (1, edited), project);
    REQUIRE_EQ (project.findTrack (1)->automationLanes[0].points.size(), std::size_t { 2 });

    std::string error;
    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"parameter\": \"volume\", \"points\": [[0, -12, 1], [48000, 0, 0]]") != std::string::npos);
    const auto loaded = deserialise (bytes, error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE (*loaded == project);

    auto broken = bytes;
    broken.replace (broken.find ("[48000, 0, 0]"), 13, "[48000, 0, 7]");
    REQUIRE (! deserialise (broken, error).has_value());

    stack.execute (std::make_unique<RemoveAutomationLane> (1, 1), project);
    REQUIRE (project.findTrack (1)->automationLanes.empty());
    while (stack.undo (project)) {}
    REQUIRE (serialise (project) == empty);
}

PHREE_TEST (sample_rate_is_versioned_validated_and_undoable)
{
    std::string error;

    // Before v11 every file was written at 48 kHz.
    const auto v10 = deserialise (R"({ "schemaVersion": 10, "tempo": 120, "timeSignature": { "numerator": 4, "denominator": 4 }, "markers": [], "patterns": [], "audioFiles": [], "tracks": [] })", error);
    REQUIRE_MSG (v10.has_value(), "v10 must load: " << error);
    REQUIRE_EQ (v10->sampleRate(), 48000.0);

    Project project;
    UndoStack stack;
    stack.execute (std::make_unique<SetSampleRate> (44100.0), project);
    REQUIRE_EQ (project.sampleRate(), 44100.0);

    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"sampleRate\": 44100") != std::string::npos);
    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE (*reloaded == project);

    // Out of range is rejected and leaves the rate alone.
    const auto depth = stack.depth();
    stack.execute (std::make_unique<SetSampleRate> (0.0), project);
    stack.execute (std::make_unique<SetSampleRate> (1.0e7), project);
    REQUIRE_EQ (stack.depth(), depth);
    REQUIRE_EQ (project.sampleRate(), 44100.0);

    REQUIRE (stack.undo (project));
    REQUIRE_EQ (project.sampleRate(), 48000.0);

    // v11 requires the field.
    std::string v11 = bytes;
    v11.erase (v11.find ("  \"sampleRate\""), std::string ("  \"sampleRate\": 44100,\n").size());
    REQUIRE (! deserialise (v11, error).has_value());
    REQUIRE (error.find ("sampleRate") != std::string::npos);
}

PHREE_TEST (insert_chain_round_trips_and_is_validated)
{
    Project project;
    UndoStack stack;
    Track track;
    track.id = 1;
    track.name = "Lead";
    stack.execute (std::make_unique<AddTrack> (track), project);
    track.id = 2;
    stack.execute (std::make_unique<AddTrack> (track), project);

    const std::string chunk ("\0\x01binary\xff", 9);
    std::vector<Insert> chain { { 7, "vst3:abc", false, chunk }, { 8, "vst3:def", true, "" } };
    stack.execute (std::make_unique<SetTrackInserts> (1, chain), project);
    REQUIRE (project.findTrack (1)->inserts == chain);

    std::string error;
    const auto reloaded = deserialise (serialise (project), error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE (*reloaded == project);
    REQUIRE (reloaded->findTrack (1)->inserts[0].state == chunk);

    // Ids are unique across tracks; empty keys fail. There is no chain-depth
    // cap (ADR 0097).
    const auto depth = stack.depth();
    stack.execute (std::make_unique<SetTrackInserts> (2, std::vector<Insert> { { 7, "vst3:x", false, "" } }), project);
    stack.execute (std::make_unique<SetTrackInserts> (2, std::vector<Insert> { { 9, "", false, "" } }), project);
    REQUIRE_EQ (stack.depth(), depth);

    REQUIRE (stack.undo (project));
    REQUIRE (project.findTrack (1)->inserts.empty());

    // A long chain round-trips: 20 inserts on one track, ids unique.
    std::vector<Insert> longChain;

    for (int i = 0; i < 20; ++i)
        longChain.push_back ({ (InsertId) (100 + i), "vst3:long", false, "" });

    stack.execute (std::make_unique<SetTrackInserts> (1, longChain), project);
    REQUIRE_EQ (project.findTrack (1)->inserts.size(), std::size_t { 20 });

    const auto many = deserialise (serialise (project), error);
    REQUIRE_MSG (many.has_value(), error);
    REQUIRE_EQ (many->findTrack (1)->inserts.size(), std::size_t { 20 });
}

PHREE_TEST (track_rename_is_validated_persisted_and_undoable)
{
    Project project;
    UndoStack stack;
    Track track;
    track.id = 1;
    track.name = "Kick";
    stack.execute (std::make_unique<AddTrack> (track), project);

    stack.execute (std::make_unique<SetTrackName> (1, "Drums"), project);
    REQUIRE_EQ (project.findTrack (1)->name, std::string ("Drums"));

    const auto depth = stack.depth();
    stack.execute (std::make_unique<SetTrackName> (1, ""), project);
    stack.execute (std::make_unique<SetTrackName> (1, std::string (maxTrackNameBytes + 1, 'x')), project);
    stack.execute (std::make_unique<SetTrackName> (9, "Nope"), project);
    REQUIRE_EQ (stack.depth(), depth);

    std::string error;
    const auto reloaded = deserialise (serialise (project), error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE_EQ (reloaded->findTrack (1)->name, std::string ("Drums"));

    REQUIRE (stack.undo (project));
    REQUIRE_EQ (project.findTrack (1)->name, std::string ("Kick"));
}

PHREE_TEST (loop_region_and_marker_edits_persist_and_undo)
{
    Project project;
    UndoStack stack;

    stack.execute (std::make_unique<SetLoopRegion> (LoopRegion { true, 1000, 5000 }), project);
    REQUIRE (project.loopRegion() == (LoopRegion { true, 1000, 5000 }));

    const auto depth = stack.depth();
    stack.execute (std::make_unique<SetLoopRegion> (LoopRegion { true, 5000, 5000 }), project);
    stack.execute (std::make_unique<SetLoopRegion> (LoopRegion { false, -1, 10 }), project);
    REQUIRE_EQ (stack.depth(), depth);

    stack.execute (std::make_unique<AddMarker> (Marker { 1, 2000, "Verse" }), project);
    stack.execute (std::make_unique<AddMarker> (Marker { 2, 8000, "Drop" }), project);
    stack.execute (std::make_unique<SetMarker> (Marker { 1, 9000, "Outro" }), project);
    REQUIRE_EQ (project.markers().back().name, std::string ("Outro"));   // re-sorted
    REQUIRE_EQ (project.markers().back().sample, (std::int64_t) 9000);

    const auto before = project.markers();
    stack.execute (std::make_unique<SetMarker> (Marker { 7, 100, "Nope" }), project);
    stack.execute (std::make_unique<SetMarker> (Marker { 2, -5, "Bad" }), project);
    REQUIRE (project.markers() == before);

    std::string error;
    const auto reloaded = deserialise (serialise (project), error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE (*reloaded == project);

    REQUIRE (stack.undo (project));   // SetMarker
    REQUIRE_EQ (project.markers().front().name, std::string ("Verse"));
    while (stack.undo (project)) {}
    REQUIRE (project.loopRegion() == LoopRegion {});
}

PHREE_TEST (routing_is_schema_v15_and_round_trips)
{
    std::string error;

    // v14 has no routing fields: every track is normal, straight to master,
    // with no sends.
    const auto v14 = deserialise (R"({
        "schemaVersion": 14,
        "tempo": 120,
        "sampleRate": 48000,
        "loop": { "enabled": false, "start": 0, "end": 0 },
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "markers": [],
        "patterns": [],
        "audioFiles": [],
        "tracks": [
            { "id": 1, "name": "kick", "instrument": "", "gainDb": 0, "pan": 0,
              "mute": false, "solo": false, "automation": [], "inserts": [], "clips": [] }
        ]
    })", error);
    REQUIRE_MSG (v14.has_value(), "v14 track without routing must load: " << error);
    REQUIRE (v14->tracks()[0].kind == TrackKind::normal);
    REQUIRE_EQ (v14->tracks()[0].output, TrackId { 0 });
    REQUIRE (v14->tracks()[0].sends.empty());

    // A v15 project with a group, a return, group output and both kinds of
    // send round-trips byte-exactly.
    const auto track = [] (TrackId id, const std::string& kind, TrackId output,
                           const std::string& sends)
    {
        return std::string ("{ \"id\": ") + std::to_string (id)
             + ", \"name\": \"t" + std::to_string (id) + "\", "
             + "\"instrument\": \"\", \"gainDb\": 0, \"pan\": 0, "
             + "\"mute\": false, \"solo\": false, \"kind\": \"" + kind + "\", "
             + "\"output\": " + std::to_string (output) + ", \"sends\": " + sends + ", "
             + "\"automation\": [], \"inserts\": [], \"clips\": [] }";
    };

    const auto document = [&] (std::initializer_list<std::string> tracks)
    {
        std::string out = "{ \"schemaVersion\": 15, \"tempo\": 120, "
                          "\"sampleRate\": 48000, "
                          "\"loop\": { \"enabled\": false, \"start\": 0, \"end\": 0 }, "
                          "\"timeSignature\": { \"numerator\": 4, \"denominator\": 4 }, "
                          "\"markers\": [], \"patterns\": [], \"audioFiles\": [], "
                          "\"tracks\": [";
        bool first = true;

        for (const auto& entry : tracks)
        {
            if (! first)
                out += ", ";

            out += entry;
            first = false;
        }

        out += "] }";
        return out;
    };

    const auto routed = deserialise (document ({
        track (1, "normal", 5, "[ { \"target\": 10, \"gain\": 0.5 } ]"),
        track (2, "normal", 5, "[]"),
        track (5, "group", 0, "[ { \"target\": 10, \"gain\": 1.25 } ]"),
        track (10, "return", 0, "[]")
    }), error);

    REQUIRE_MSG (routed.has_value(), "v15 routing must load: " << error);
    REQUIRE_EQ (routed->tracks().size(), std::size_t { 4 });
    REQUIRE_EQ (routed->normalTrackCount(), std::size_t { 2 });
    REQUIRE (routed->tracks()[2].kind == TrackKind::group);
    REQUIRE (routed->tracks()[3].kind == TrackKind::returnTrack);
    REQUIRE_EQ (routed->findTrack (1)->output, TrackId { 5 });
    REQUIRE_EQ (routed->findTrack (1)->sends.size(), std::size_t { 1 });
    REQUIRE (routed->findTrack (1)->sends[0].gain == 0.5);
    REQUIRE (routed->findTrack (5)->sends[0].gain == 1.25);

    const auto bytes = serialise (*routed);
    REQUIRE (bytes.find ("\"kind\": \"normal\"") != std::string::npos);
    REQUIRE (bytes.find ("\"kind\": \"group\"") != std::string::npos);
    REQUIRE (bytes.find ("\"kind\": \"return\"") != std::string::npos);
    REQUIRE (bytes.find ("\"output\": 5") != std::string::npos);
    REQUIRE (bytes.find ("{ \"target\": 10, \"gain\": 1.25 }") != std::string::npos);

    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), "v15 routing round-trip must load: " << error);
    REQUIRE (*reloaded == *routed);
    REQUIRE_EQ (serialise (*reloaded), bytes);

    // Invalid routing is rejected with an explanation.
    const std::vector<std::string> bad = {
        // A send must target a return track.
        document ({ track (1, "normal", 0, "[ { \"target\": 2, \"gain\": 0.5 } ]"),
                    track (2, "normal", 0, "[]") }),
        // An output must target a group.
        document ({ track (1, "normal", 2, "[]"), track (2, "normal", 0, "[]") }),
        // A group cycle.
        document ({ track (1, "normal", 5, "[]"), track (5, "group", 6, "[]"),
                    track (6, "group", 5, "[]") }),
        // A return always outputs to master.
        document ({ track (1, "normal", 0, "[]"), track (10, "return", 1, "[]") }),
        // A return has no sends.
        document ({ track (1, "normal", 0, "[]"),
                    track (10, "return", 0, "[ { \"target\": 11, \"gain\": 0.5 } ]"),
                    track (11, "return", 0, "[]") }),
        // Unknown kind.
        document ({ track (1, "aux", 0, "[]") }),
        // A zero send is not stored.
        document ({ track (1, "normal", 0, "[ { \"target\": 10, \"gain\": 0 } ]"),
                    track (10, "return", 0, "[]") }),
        // Sends above maxSendGain are invalid.
        document ({ track (1, "normal", 0, "[ { \"target\": 10, \"gain\": 3 } ]"),
                    track (10, "return", 0, "[]") }),
        // Sends must be sorted by target and unique.
        document ({ track (1, "normal", 0,
                           "[ { \"target\": 11, \"gain\": 0.5 }, { \"target\": 10, \"gain\": 0.5 } ]"),
                    track (10, "return", 0, "[]"), track (11, "return", 0, "[]") }),
    };

    for (const auto& documentText : bad)
    {
        const auto result = deserialise (documentText, error);
        REQUIRE_MSG (! result.has_value(), "invalid routing must be rejected");
        REQUIRE_MSG (! error.empty(), "invalid routing must explain itself");
    }

    // A bus cannot hold an instrument or clips.
    const std::string busWithInstrument = document ({ track (5, "group", 0, "[]") });
    std::string patched = busWithInstrument;
    patched.replace (patched.find ("\"instrument\": \"\""), 16, "\"instrument\": \"kick\"");
    REQUIRE (! deserialise (patched, error).has_value());
    REQUIRE (error.find ("bus") != std::string::npos);

    std::string busWithClip = document ({ track (5, "group", 0, "[]") });
    busWithClip.replace (busWithClip.find ("\"clips\": []"), 11,
                         "\"clips\": [ { \"id\": 1, "
                         "\"content\": { \"kind\": \"pattern\", \"id\": 1 }, "
                         "\"placement\": { \"start\": 0, \"length\": 100, \"offset\": 0 }, "
                         "\"loop\": { \"enabled\": false, \"start\": 0, \"end\": 0 }, "
                         "\"launch\": { \"quantize\": \"bar\", \"legato\": false, \"scene\": -1, "
                         "\"followAction\": \"none\", \"followAfterBeats\": 4 } } ]");
    REQUIRE (! deserialise (busWithClip, error).has_value());
    REQUIRE (error.find ("bus") != std::string::npos);
}

PHREE_TEST (device_parameter_lanes_are_normalised_and_persist)
{
    Project project;
    UndoStack stack;
    Track track;
    track.id = 1;
    track.name = "Lead";
    stack.execute (std::make_unique<AddTrack> (track), project);

    AutomationLane cutoff { 1, "insert:7:cutoff", { { 0, 0.2, AutomationInterpolation::Linear },
                                                    { 1000, 0.9, AutomationInterpolation::Linear } } };
    AutomationLane sampler { 2, "sampler:attack", { { 0, 0.0, AutomationInterpolation::Step } } };
    stack.execute (std::make_unique<AddAutomationLane> (1, cutoff), project);
    stack.execute (std::make_unique<AddAutomationLane> (1, sampler), project);
    REQUIRE_EQ (project.findTrack (1)->automationLanes.size(), (std::size_t) 2);

    // Out of 0..1 or an unknown family is rejected.
    const auto depth = stack.depth();
    stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 3, "insert:7:gain", { { 0, 1.5, AutomationInterpolation::Linear } } }), project);
    stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 4, "mystery", { { 0, 0.5, AutomationInterpolation::Linear } } }), project);
    REQUIRE_EQ (stack.depth(), depth);

    std::string error;
    const auto reloaded = deserialise (serialise (project), error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE (*reloaded == project);
}

PHREE_TEST (instrument_parameter_lanes_are_normalised_and_persist)
{
    Project project;
    UndoStack stack;
    Track track;
    track.id = 1;
    track.name = "Lead";
    stack.execute (std::make_unique<AddTrack> (track), project);

    // ADR 0073: the track's own hosted VST3 instrument, keyed by the plugin's
    // own parameter order. Free text as before, so the schema did not move.
    AutomationLane cutoff { 1, "plugin:3", { { 0, 0.25, AutomationInterpolation::Linear },
                                            { 2000, 0.75, AutomationInterpolation::Step } } };
    stack.execute (std::make_unique<AddAutomationLane> (1, cutoff), project);
    REQUIRE_EQ (project.findTrack (1)->automationLanes.size(), (std::size_t) 1);

    // 0..1 still holds for this family, and a bare prefix is not a parameter.
    const auto depth = stack.depth();
    stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 2, "plugin:3", { { 0, 1.5, AutomationInterpolation::Linear } } }), project);
    stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 3, "plugin:", { { 0, 0.5, AutomationInterpolation::Linear } } }), project);
    REQUIRE_EQ (stack.depth(), depth);

    std::string error;
    const auto reloaded = deserialise (serialise (project), error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE (*reloaded == project);
}

PHREE_TEST (clip_transpose_is_schema_v16_and_validated)
{
    ClipWarp warp;
    warp.transpose = 7.0;
    REQUIRE (isValid (warp));
    warp.transpose = 60.0;
    REQUIRE (! isValid (warp));
}

PHREE_TEST (channel_strip_is_schema_v19_and_validated)
{
    std::string error;

    // v18 has no strip: both devices load off, so an old project renders
    // exactly as it did before the strip existed.
    const auto v18 = deserialise (R"({
        "schemaVersion": 18, "tempo": 120, "sampleRate": 48000,
        "masterGainDb": 0,
        "loop": { "enabled": false, "start": 0, "end": 0 },
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "markers": [], "patterns": [], "audioFiles": [],
        "tracks": [
            { "id": 1, "name": "kick", "instrument": "", "gainDb": 0, "pan": 0,
              "mute": false, "solo": false, "kind": "normal", "output": 0,
              "sends": [], "automation": [], "inserts": [], "clips": [] }
        ]
    })", error);
    REQUIRE_MSG (v18.has_value(), "v18 track without a strip must load: " << error);
    REQUIRE (! v18->tracks()[0].strip.eq.on);
    REQUIRE (! v18->tracks()[0].strip.comp.on);
    REQUIRE (v18->tracks()[0].strip.eq.state.empty());
    REQUIRE (serialise (*v18).find ("\"schemaVersion\": 30") != std::string::npos);

    // v19 writes and reads both devices: on flags and opaque state.
    Project project;
    UndoStack stack;
    Track track;
    track.id = 1;
    track.name = "kick";
    stack.execute (std::make_unique<AddTrack> (track), project);

    ChannelStrip strip;
    strip.eq.on = true;
    strip.eq.state = "lowGain=3.5\nhighFreq=9000\n";
    strip.comp.on = true;
    strip.comp.state = "threshold=-24\nratio=8\n";
    stack.execute (std::make_unique<SetTrackStrip> (1, strip), project);

    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"strip\": {") != std::string::npos);

    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), "v19 strip round-trip must load: " << error);
    REQUIRE (*reloaded == project);
    REQUIRE_EQ (serialise (*reloaded), bytes);

    // A v19 track without the strip object is a broken document, not a
    // silent default: the version promised the key.
    auto missing = bytes;
    missing.replace (missing.find ("\"eq\": {"), 7, "\"eqx\": {");
    REQUIRE (! deserialise (missing, error).has_value());
    REQUIRE (error.find ("eq") != std::string::npos);

    // The reader enforces maxStripStateBytes too. "eHh4" decodes to "xxx",
    // so this is a valid base64 string of 65,538 bytes.
    std::string hugeState;

    for (std::size_t i = 0; i <= maxStripStateBytes / 3; ++i)
        hugeState += "eHh4";

    std::string document = R"({
        "schemaVersion": 19, "tempo": 120, "sampleRate": 48000,
        "masterGainDb": 0,
        "loop": { "enabled": false, "start": 0, "end": 0 },
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "markers": [], "patterns": [], "audioFiles": [],
        "tracks": [
            { "id": 1, "name": "kick", "instrument": "", "gainDb": 0, "pan": 0,
              "mute": false, "solo": false, "kind": "normal", "output": 0,
              "sends": [], "automation": [], "inserts": [], "clips": [],
              "strip": { "eq": { "on": true, "state": ")" + hugeState + R"(" },
                         "comp": { "on": false, "state": "" } } }
        ]
    })";
    REQUIRE (! deserialise (document, error).has_value());
    REQUIRE (error.find ("too large") != std::string::npos);

    // The model rejects the same oversized state before it can be written.
    ChannelStrip over;
    over.eq.state.assign (maxStripStateBytes + 1, 'x');
    const auto depth = stack.depth();
    stack.execute (std::make_unique<SetTrackStrip> (1, over), project);
    REQUIRE_EQ (stack.depth(), depth);
    REQUIRE (project.findTrack (1)->strip == strip);
}

PHREE_TEST (midi_cc_bindings_are_schema_v20_and_validated)
{
    std::string error;

    // v19 has no "midiCC": the track loads with no bindings and writes v20,
    // so an old project behaves exactly as it did before the bindings.
    const auto v19 = deserialise (R"({
        "schemaVersion": 19, "tempo": 120, "sampleRate": 48000,
        "masterGainDb": 0,
        "loop": { "enabled": false, "start": 0, "end": 0 },
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "markers": [], "patterns": [], "audioFiles": [],
        "tracks": [
            { "id": 1, "name": "lead", "instrument": "", "gainDb": 0, "pan": 0,
              "mute": false, "solo": false, "kind": "normal", "output": 0,
              "sends": [], "automation": [], "inserts": [], "clips": [],
              "strip": { "eq": { "on": false, "state": "" },
                         "comp": { "on": false, "state": "" } } }
        ]
    })", error);
    REQUIRE_MSG (v19.has_value(), "v19 track without midiCC must load: " << error);
    REQUIRE (v19->tracks()[0].midiCCBindings.empty());
    REQUIRE (serialise (*v19).find ("\"schemaVersion\": 30") != std::string::npos);

    // v20 writes and reads the list: controller -> lane parameter.
    Project project;
    UndoStack stack;
    Track track;
    track.id = 1;
    track.name = "lead";
    stack.execute (std::make_unique<AddTrack> (track), project);

    const std::vector<MidiCCBinding> bindings { { 7, "volume" }, { 74, "sampler:cutoff" } };
    stack.execute (std::make_unique<SetTrackMidiCCBindings> (1, bindings), project);

    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"midiCC\": [") != std::string::npos);
    REQUIRE (bytes.find ("\"cc\": 74") != std::string::npos);

    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), "v20 midiCC round-trip must load: " << error);
    REQUIRE (*reloaded == project);
    REQUIRE_EQ (serialise (*reloaded), bytes);

    // The reader enforces the model invariant: sorted by controller, no
    // duplicate controller or parameter, a known lane parameter, 0..127.
    auto outOfOrder = bytes;
    outOfOrder.replace (outOfOrder.find ("\"cc\": 7"), 7, "\"cc\": 99");
    REQUIRE (! deserialise (outOfOrder, error).has_value());
    REQUIRE (error.find ("sorted") != std::string::npos);

    auto duplicate = bytes;
    duplicate.replace (duplicate.find ("\"cc\": 74"), 8, "\"cc\": 7 ");
    REQUIRE (! deserialise (duplicate, error).has_value());
    REQUIRE (error.find ("sorted") != std::string::npos);

    auto unknown = bytes;
    unknown.replace (unknown.find ("sampler:cutoff"), 14, "bogus");
    REQUIRE (! deserialise (unknown, error).has_value());
    REQUIRE (error.find ("sorted") != std::string::npos);

    auto tooBig = bytes;
    tooBig.replace (tooBig.find ("\"cc\": 7"), 7, "\"cc\": 200");
    REQUIRE (! deserialise (tooBig, error).has_value());
    REQUIRE (error.find ("0..127") != std::string::npos);

    // A v20 track without the key is a broken document, not a silent default.
    auto missing = bytes;
    missing.replace (missing.find ("\"midiCC\": ["), 11, "\"midiCCx\": [");
    REQUIRE (! deserialise (missing, error).has_value());
    REQUIRE (error.find ("midiCC") != std::string::npos);
}

PHREE_TEST (snapshot_is_schema_v21_and_validated)
{
    using namespace phree::test;

    std::string error;

    // v20 has no "snapshots": the project loads with none and writes v21, so
    // an old file behaves exactly as it did before snapshots existed.
    const auto v20 = deserialise (R"({
        "schemaVersion": 20, "tempo": 120, "sampleRate": 48000,
        "masterGainDb": 0,
        "loop": { "enabled": false, "start": 0, "end": 0 },
        "timeSignature": { "numerator": 4, "denominator": 4 },
        "markers": [], "patterns": [], "audioFiles": [],
        "tracks": [
            { "id": 1, "name": "lead", "instrument": "", "gainDb": 0, "pan": 0,
              "mute": false, "solo": false, "kind": "normal", "output": 0,
              "sends": [], "automation": [], "inserts": [], "clips": [],
              "strip": { "eq": { "on": false, "state": "" },
                         "comp": { "on": false, "state": "" } },
              "midiCC": [] }
        ]
    })", error);
    REQUIRE_MSG (v20.has_value(), "v20 without snapshots must load: " << error);
    REQUIRE (v20->snapshots().empty());
    REQUIRE (serialise (*v20).find ("\"schemaVersion\": 30") != std::string::npos);
    REQUIRE (serialise (*v20).find ("\"snapshots\": []") != std::string::npos);

    // v21 writes and reads snapshots: master fader, routing, sends, the insert
    // chain (ids and plugin state) and both channel-strip devices.
    Project project = projectWithEmptyTrack (1, "lead");
    UndoStack stack;

    Track group;
    group.id = 2;
    group.name = "Bus";
    group.kind = TrackKind::group;
    stack.execute (std::make_unique<AddTrack> (std::move (group)), project);

    Track returnTrack;
    returnTrack.id = 3;
    returnTrack.name = "Verb";
    returnTrack.kind = TrackKind::returnTrack;
    stack.execute (std::make_unique<AddTrack> (returnTrack), project);

    stack.execute (std::make_unique<SetTrackGain> (1, -6.0), project);
    stack.execute (std::make_unique<SetTrackPan> (1, 0.25), project);
    stack.execute (std::make_unique<SetTrackMute> (1, true), project);
    stack.execute (std::make_unique<SetTrackOutput> (1, 2), project);
    stack.execute (std::make_unique<SetTrackSend> (1, 3, 0.5), project);
    stack.execute (std::make_unique<SetTrackInserts> (
        1, std::vector<Insert> { { 7, "vst3:eq", true, std::string ("chunk") } }), project);

    ChannelStrip strip;
    strip.eq.on = true;
    strip.eq.state = "lowGain=3.5\n";
    strip.comp.state = "threshold=-12\n";
    stack.execute (std::make_unique<SetTrackStrip> (1, strip), project);
    stack.execute (std::make_unique<SetMasterGain> (-2.0), project);

    stack.execute (std::make_unique<CaptureSnapshot> (1, "Mix A"), project);
    stack.execute (std::make_unique<SetTrackGain> (1, 1.5), project);
    stack.execute (std::make_unique<SetMasterGain> (0.5), project);
    stack.execute (std::make_unique<CaptureSnapshot> (2, "Mix B"), project);

    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"snapshots\": [") != std::string::npos);
    REQUIRE (bytes.find ("\"name\": \"Mix B\"") != std::string::npos);

    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), "v21 snapshot round-trip must load: " << error);
    REQUIRE (*reloaded == project);
    REQUIRE_EQ (serialise (*reloaded), bytes);

    // The key is required at v21: a missing array is a broken document, not
    // an empty snapshot list.
    auto missing = bytes;
    missing.replace (missing.find ("\"snapshots\""), 11, "\"snapshotsx\"");
    REQUIRE (! deserialise (missing, error).has_value());
    REQUIRE (error.find ("snapshots") != std::string::npos);

    // Hand-written v21 documents, one snapshot each, exercise the reader's
    // validation without going through the writer.
    const auto withSnapshot = [] (const std::string& snapshot)
    {
        return std::string (R"({
            "schemaVersion": 21, "tempo": 120, "sampleRate": 48000,
            "masterGainDb": 0,
            "loop": { "enabled": false, "start": 0, "end": 0 },
            "timeSignature": { "numerator": 4, "denominator": 4 },
            "markers": [], "patterns": [], "audioFiles": [], "tracks": [],
            "snapshots": [ )") + snapshot + "] }";
    };

    const auto capturedTrack = [] (const std::string& trackId,
                                   const std::string& sends = "[]",
                                   const std::string& inserts = "[]",
                                   const std::string& stripState = "")
    {
        return std::string ("{ \"track\": ") + trackId
             + ", \"gainDb\": 0, \"pan\": 0, \"mute\": false, \"solo\": false,"
               " \"output\": 0, \"sends\": " + sends + ", \"inserts\": " + inserts
             + ", \"strip\": { \"eq\": { \"on\": false, \"state\": \""
             + stripState + "\" }, \"comp\": { \"on\": false, \"state\": \"\" } } }";
    };

    const auto capturedSnapshot = [] (const std::string& id,
                                      const std::string& name,
                                      const std::string& tracks)
    {
        return std::string ("{ \"id\": ") + id + ", \"name\": \"" + name
             + "\", \"masterGainDb\": 0, \"tracks\": [" + tracks + "] }";
    };

    const auto rejects = [&withSnapshot, &error] (const std::string& snapshot,
                                                  const char* needle)
    {
        const auto result = deserialise (withSnapshot (snapshot), error);
        REQUIRE_MSG (! result.has_value(), "must reject snapshot: " << snapshot);
        REQUIRE_MSG (error.find (needle) != std::string::npos,
                     "error should contain " << needle << ": " << error);
    };

    // Sanity: the hand-written shape is valid before the negatives.
    REQUIRE (deserialise (
        withSnapshot (capturedSnapshot ("1", "Mix", capturedTrack ("1"))), error)
                 .has_value());

    // Snapshot ids start at 1 and track ids are sorted without duplicates.
    rejects (capturedSnapshot ("0", "Mix", capturedTrack ("1")), "invalid");
    rejects (capturedSnapshot ("1", "Mix", capturedTrack ("2") + "," + capturedTrack ("1")),
             "invalid");
    rejects (capturedSnapshot ("1", "Mix", capturedTrack ("1") + "," + capturedTrack ("1")),
             "invalid");

    // Names are 1..maxSnapshotNameBytes UTF-8 bytes and unique.
    rejects (capturedSnapshot ("1", "", capturedTrack ("1")), "invalid");
    rejects (capturedSnapshot ("1", std::string (maxSnapshotNameBytes + 1, 'x'),
                               capturedTrack ("1")), "invalid");
    rejects (capturedSnapshot ("1", "Mix", capturedTrack ("1")) + ","
                 + capturedSnapshot ("2", "Mix", capturedTrack ("1")),
             "duplicate name");

    // Snapshot ids are sorted too (the writer emits them that way).
    rejects (capturedSnapshot ("2", "B", capturedTrack ("1")) + ","
                 + capturedSnapshot ("1", "A", capturedTrack ("1")),
             "sorted by id");

    // The strip and insert state bounds are the track/strip limits, checked
    // before the model sees the snapshot. "eHh4" decodes to three bytes.
    std::string hugeStrip;

    for (std::size_t i = 0; i <= maxStripStateBytes / 3; ++i)
        hugeStrip += "eHh4";

    rejects (capturedSnapshot ("1", "Mix",
                               capturedTrack ("1", "[]", "[]", hugeStrip)),
             "too large");

    std::string hugeInsert;

    for (std::size_t i = 0; i <= maxTrackPluginStateBytes / 3; ++i)
        hugeInsert += "eHh4";

    const std::string insert = "{ \"id\": 7, \"key\": \"vst3:x\", \"bypass\": false,"
                               " \"state\": \"" + hugeInsert + "\" }";

    rejects (capturedSnapshot ("1", "Mix",
                               capturedTrack ("1", "[]", "[" + insert + "]")),
             "too large");

    // A negative id is not a valid insert either.
    rejects (capturedSnapshot ("1", "Mix",
                               capturedTrack ("1", "[]",
                                              "[{ \"id\": 0, \"key\": \"vst3:x\","
                                              " \"bypass\": false, \"state\": \"\" }]")),
             "invalid");
}

PHREE_TEST (track_arp_is_schema_v23_and_undoable)
{
    Project project = projectWithEmptyTrack();
    UndoStack stack;
    stack.execute (std::make_unique<SetTrackArp> (1, std::string ("mode=up\n")), project);
    REQUIRE_EQ (project.findTrack (1)->arp, std::string ("mode=up\n"));

    std::string error;
    const auto loaded = deserialise (serialise (project), error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE_EQ (loaded->findTrack (1)->arp, std::string ("mode=up\n"));

    REQUIRE (stack.undo (project));
    REQUIRE (project.findTrack (1)->arp.empty());
}

PHREE_TEST (track_midi_fx_is_schema_v26_and_undoable)
{
    Project project = projectWithEmptyTrack();
    UndoStack stack;
    const std::string chain = "chord|0|4,7,0,0\necho|1|2,3,70,0\n";
    stack.execute (std::make_unique<SetTrackMidiFx> (1, chain), project);
    REQUIRE_EQ (project.findTrack (1)->midiFx, chain);

    std::string error;
    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"schemaVersion\": 30") != std::string::npos);
    const auto loaded = deserialise (bytes, error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE_EQ (loaded->findTrack (1)->midiFx, chain);

    // Text over the cap is rejected, and the chain is still one undo step.
    stack.execute (std::make_unique<SetTrackMidiFx> (1, std::string (maxMidiFxBytes + 1, 'x')),
                   project);
    REQUIRE_EQ (project.findTrack (1)->midiFx, chain);

    REQUIRE (stack.undo (project));
    REQUIRE (project.findTrack (1)->midiFx.empty());
    REQUIRE (stack.redo (project));
    REQUIRE_EQ (project.findTrack (1)->midiFx, chain);
}

PHREE_TEST (audio_track_role_is_schema_v24)
{
    Project project = projectWithEmptyTrack();
    Track audio;
    audio.id = 2;
    audio.name = "Vocals";
    audio.audioTrack = true;
    UndoStack stack;
    stack.execute (std::make_unique<AddTrack> (audio), project);

    std::string error;
    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"schemaVersion\": 30") != std::string::npos);
    const auto loaded = deserialise (bytes, error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE (loaded->findTrack (2)->audioTrack);
    REQUIRE (! loaded->findTrack (1)->audioTrack);

    // A v23 file sorts its tracks when it loads: no instrument and named Audio.
    auto old = bytes;
    old.replace (old.find ("\"schemaVersion\": 30"), 19, "\"schemaVersion\": 23");
    old.erase (old.find ("      \"audioTrack\": true,\n"), 27);
    const auto auto_named = old.find ("\"Vocals\"");
    old.replace (auto_named, 8, "\"Audio 1\"");
    const auto upgraded = deserialise (old, error);
    REQUIRE_MSG (upgraded.has_value(), error);
    REQUIRE (upgraded->findTrack (2)->audioTrack);
}

PHREE_TEST (clip_play_once_round_trips)
{
    Loop loop;
    loop.once = true;
    Clip clip;
    clip.id = 7;
    clip.content = { ContentKind::Pattern, 1 };
    clip.placement = { 0, 1000, 0 };
    clip.loop = loop;

    Project project = projectWithEmptyTrack();
    UndoStack stack;
    Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 4.0;
    stack.execute (std::make_unique<AddPattern> (pattern), project);
    stack.execute (std::make_unique<AddClip> (1, clip), project);

    std::string error;
    const auto loaded = deserialise (serialise (project), error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE (loaded->findClip (7)->loop.once);
}

PHREE_TEST (old_clip_launch_key_is_ignored_and_not_written_back)
{
    Project project = projectWithEmptyTrack();
    UndoStack stack;
    Pattern pattern;
    pattern.id = 1;
    pattern.lengthBeats = 4.0;
    stack.execute (std::make_unique<AddPattern> (pattern), project);
    Clip clip;
    clip.id = 1;
    clip.content = { ContentKind::Pattern, 1 };
    clip.placement = { 0, 100, 0 };
    stack.execute (std::make_unique<AddClip> (1, clip), project);

    // The clip as a v24 file wrote it, launch props and all.
    auto old = serialise (project);
    old.replace (old.find ("\"schemaVersion\": 30"), 19, "\"schemaVersion\": 24");
    const auto loop = old.find ("\"loop\": { \"enabled\"", old.find ("\"placement\""));
    old.insert (loop, "\"launch\": { \"quantize\": \"bar\", \"legato\": false, \"scene\": 2, "
                      "\"followAction\": \"next\", \"followAfterBeats\": 4.0 },\n");

    std::string error;
    const auto loaded = deserialise (old, error);
    REQUIRE_MSG (loaded.has_value(), error);
    REQUIRE (loaded->findClip (1) != nullptr);
    REQUIRE (serialise (*loaded).find ("launch") == std::string::npos);
}

// Device groups (ADR 0120): saved and loaded with their name, fold state,
// macros and mappings; removing a member prunes its mappings (and an empty
// group), and undo brings both back; a mapping to a non-member is refused.
PHREE_TEST (insert_groups_round_trip_prune_and_undo)
{
    Project project;
    UndoStack stack;
    Track track;
    track.id = 1;
    track.name = "Keys";
    stack.execute (std::make_unique<AddTrack> (track), project);

    std::vector<Insert> chain { { 10, "phly:eq3", false, "", 1 }, { 11, "phly:comp", false, "", 1 },
                                { 12, "phly:reverb", false, "", 0 } };
    InsertGroup group;
    group.id = 1;
    group.name = "Tone and level";
    group.collapsed = true;
    group.macros[2] = 0.25;
    group.mappings = { { 2, 11, "threshold", -40.0, -6.0 }, { 0, 10, "lowGain", -12.0, 12.0 } };

    stack.execute (std::make_unique<SetTrackInsertChain> (1, chain, std::vector<InsertGroup> { group }), project);
    REQUIRE_EQ (project.findTrack (1)->insertGroups.size(), (std::size_t) 1);

    std::string error;
    const auto bytes = serialise (project);
    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE (*reloaded == project);
    REQUIRE (reloaded->findTrack (1)->insertGroups[0] == group);

    // Removing the comp drops its mapping; the group stays with the eq.
    stack.execute (std::make_unique<SetTrackInserts> (1, std::vector<Insert> { chain[0], chain[2] }), project);
    REQUIRE_EQ (project.findTrack (1)->insertGroups[0].mappings.size(), (std::size_t) 1);

    // Removing the eq too leaves no member: the group goes.
    stack.execute (std::make_unique<SetTrackInserts> (1, std::vector<Insert> { chain[2] }), project);
    REQUIRE (project.findTrack (1)->insertGroups.empty());

    REQUIRE (stack.undo (project));
    REQUIRE (stack.undo (project));
    REQUIRE (project.findTrack (1)->insertGroups[0] == group);
    REQUIRE (project.findTrack (1)->inserts == chain);

    // A mapping must name a member of its group.
    auto stray = group;
    stray.mappings.push_back ({ 1, 12, "mix", 0.0, 100.0 });
    const auto depth = stack.depth();
    stack.execute (std::make_unique<SetTrackInsertChain> (1, chain, std::vector<InsertGroup> { stray }), project);
    REQUIRE_EQ (stack.depth(), depth);
}

PHREE_TEST (master_devices_are_schema_v28_undoable_and_unique)
{
    // ADR 0123: the master's chain and strip go through the same commands as
    // a track's, addressed by masterTrackId, and the master is never listed.
    Project project;
    UndoStack stack;
    Track track;
    track.id = 1;
    track.name = "kick";
    stack.execute (std::make_unique<AddTrack> (track), project);
    stack.execute (std::make_unique<SetTrackInserts> (1, std::vector<Insert> { { 5, "phly:eq3", false, "low=1\n" } }), project);

    REQUIRE (project.findTrack (masterTrackId) == &project.masterTrack());
    REQUIRE_EQ (project.tracks().size(), (std::size_t) 1);

    // Nothing on the master: no "master" key, so an old reader sees v27's shape.
    REQUIRE (serialise (project).find ("\"master\"") == std::string::npos);

    // Insert ids stay unique across the tracks and the master, both ways.
    const auto depth = stack.depth();
    stack.execute (std::make_unique<SetTrackInserts> (masterTrackId, std::vector<Insert> { { 5, "phly:limiter", false, {} } }), project);
    REQUIRE_EQ (stack.depth(), depth);

    const std::vector<Insert> chain { { 6, "phly:eq3", false, "high=1\n" },
                                      { 7, "phly:limiter", true, "ceiling=-0.3\n" } };
    stack.execute (std::make_unique<SetTrackInserts> (masterTrackId, chain), project);
    REQUIRE (project.masterTrack().inserts == chain);

    stack.execute (std::make_unique<SetTrackInserts> (1, std::vector<Insert> { { 7, "phly:eq3", false, {} } }), project);
    REQUIRE_EQ (project.findTrack (1)->inserts.size(), (std::size_t) 1);
    REQUIRE_EQ (project.findTrack (1)->inserts[0].id, (InsertId) 5);

    ChannelStrip strip;
    strip.comp.on = true;
    strip.comp.state = "threshold=-10\n";
    stack.execute (std::make_unique<SetTrackStrip> (masterTrackId, strip), project);
    REQUIRE (project.masterTrack().strip == strip);

    // Saved and reloaded exactly.
    std::string error;
    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"master\": {") != std::string::npos);
    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE (*reloaded == project);
    REQUIRE_EQ (serialise (*reloaded), bytes);

    // A project track can never take the master's id.
    Track impostor;
    impostor.id = masterTrackId;
    impostor.name = "x";
    const auto before = stack.depth();
    stack.execute (std::make_unique<AddTrack> (impostor), project);
    REQUIRE_EQ (stack.depth(), before);

    // Undo walks the master back to empty.
    REQUIRE (stack.undo (project));
    REQUIRE (stack.undo (project));
    REQUIRE (project.masterTrack().inserts.empty());
    REQUIRE (! project.masterTrack().strip.comp.on);

    // A v27 file has no master key and loads with an empty master; a "master"
    // that is not an object is a broken v28 document.
    auto v27 = bytes;
    v27.replace (v27.find ("\"schemaVersion\": 30"), 19, "\"schemaVersion\": 27");
    const auto old = deserialise (v27, error);
    REQUIRE_MSG (old.has_value(), error);
    REQUIRE (old->masterTrack().inserts.empty());

    auto broken = bytes;
    broken.replace (broken.find ("\"master\": {"), 11, "\"master\": 3, \"x\": {");
    REQUIRE (! deserialise (broken, error).has_value());
}

PHREE_TEST (master_automation_is_schema_v29_undoable_and_restricted)
{
    // ADR 0124: the master's lanes go through the track lane commands on
    // masterTrackId, live inside the root "master" object, and only "volume"
    // and the master's device parameters are allowed there.
    Project project;
    UndoStack stack;
    Track track;
    track.id = 1;
    track.name = "kick";
    stack.execute (std::make_unique<AddTrack> (track), project);
    stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 3, "pan", { { 0, 0.5, AutomationInterpolation::Linear } } }), project);

    // No master lanes: no "automation" in the master, no master key at all.
    REQUIRE (serialise (project).find ("\"master\"") == std::string::npos);

    const AutomationLane volume { 4, "volume", { { 0, 0.0, AutomationInterpolation::Linear },
                                                 { 48000, -12.0, AutomationInterpolation::Step } } };
    stack.execute (std::make_unique<AddAutomationLane> (masterTrackId, volume), project);
    REQUIRE_EQ (project.masterTrack().automationLanes.size(), (std::size_t) 1);
    REQUIRE (project.masterTrack().automationLanes.front() == volume);
    REQUIRE_EQ (project.tracks().size(), (std::size_t) 1);

    // Refused on the master: pan, sampler, instrument parameters, a duplicate
    // parameter and a lane id a track already uses.
    for (const auto& refused : { AutomationLane { 5, "pan", {} },
                                 AutomationLane { 5, "sampler:start", {} },
                                 AutomationLane { 5, "plugin:3", {} },
                                 AutomationLane { 5, "volume", {} },
                                 AutomationLane { 3, "insert:9:mix", {} } })
    {
        const auto depth = stack.depth();
        stack.execute (std::make_unique<AddAutomationLane> (masterTrackId, refused), project);
        REQUIRE_MSG (stack.depth() == depth, refused.parameter);
    }

    // ...and a track cannot take a master lane's id either.
    {
        const auto depth = stack.depth();
        stack.execute (std::make_unique<AddAutomationLane> (1, AutomationLane { 4, "volume", {} }), project);
        REQUIRE_EQ (stack.depth(), depth);
    }

    const AutomationLane device { 6, "insert:9:mix", { { 100, 0.25, AutomationInterpolation::Linear } } };
    stack.execute (std::make_unique<AddAutomationLane> (masterTrackId, device), project);
    REQUIRE_EQ (project.masterTrack().automationLanes.size(), (std::size_t) 2);

    auto moved = volume;
    moved.points.back().value = -24.0;
    stack.execute (std::make_unique<SetAutomationLane> (masterTrackId, moved), project);
    REQUIRE (project.masterTrack().automationLanes.front() == moved);

    // Saved inside "master" and reloaded exactly, with no devices on it.
    std::string error;
    const auto bytes = serialise (project);
    const auto masterAt = bytes.find ("\"master\": {");
    REQUIRE (masterAt != std::string::npos);
    REQUIRE (bytes.find ("\"automation\"", masterAt) < bytes.find ("\"loop\"", masterAt));
    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE (*reloaded == project);
    REQUIRE_EQ (serialise (*reloaded), bytes);

    // A v28 reader's file: master lanes are not part of v28, so they are not
    // read (the key was not defined then), and the devices still load.
    auto v28 = bytes;
    v28.replace (v28.find ("\"schemaVersion\": 30"), 19, "\"schemaVersion\": 28");
    const auto old = deserialise (v28, error);
    REQUIRE_MSG (old.has_value(), error);
    REQUIRE (old->masterTrack().automationLanes.empty());

    // A broken master lane (pan) in a v29 file is refused, not dropped.
    auto broken = bytes;
    broken.replace (broken.find ("\"parameter\": \"volume\""), 22, "\"parameter\": \"pan\"    ");
    REQUIRE (! deserialise (broken, error).has_value());

    // Undo walks the master's lanes back to none; the track's lane stays.
    REQUIRE (stack.undo (project));
    REQUIRE (stack.undo (project));
    REQUIRE (stack.undo (project));
    REQUIRE (project.masterTrack().automationLanes.empty());
    REQUIRE_EQ (project.findTrack (1)->automationLanes.size(), (std::size_t) 1);
    REQUIRE (serialise (project).find ("\"master\"") == std::string::npos);

    // Remove goes through the same command.
    stack.execute (std::make_unique<AddAutomationLane> (masterTrackId, volume), project);
    stack.execute (std::make_unique<RemoveAutomationLane> (masterTrackId, 4), project);
    REQUIRE (project.masterTrack().automationLanes.empty());
}

PHREE_TEST (track_freeze_is_schema_v30_undoable_and_guards_frozen_content)
{
    // ADR 0125: a freeze names a pool entry and a start; it is saved as an
    // optional "freeze" object, undoable, and while it is set the undo stack
    // refuses edits to what the file stands for.
    Project project;
    UndoStack stack;
    std::vector<std::string> refused;
    stack.onFrozenEdit = [&refused] (const std::string& name) { refused.push_back (name); };

    Track midi;
    midi.id = 1;
    midi.name = "keys";
    midi.instrument = "bass";
    stack.execute (std::make_unique<AddTrack> (midi), project);

    Track other;
    other.id = 2;
    other.name = "other";
    stack.execute (std::make_unique<AddTrack> (other), project);

    Track bus;
    bus.id = 3;
    bus.name = "bus";
    bus.kind = TrackKind::group;
    stack.execute (std::make_unique<AddTrack> (bus), project);

    Pattern pattern;
    pattern.id = 10;
    pattern.lengthBeats = 4.0;
    pattern.notes.push_back ({ 0.0, 1.0, 60, 0.8f });
    stack.execute (std::make_unique<AddPattern> (pattern), project);
    stack.execute (std::make_unique<AddClip> (1, phree::test::makeClip (1, 0, 48000)), project);
    stack.execute (std::make_unique<AddClip> (2, phree::test::makeClip (2, 0, 48000)), project);
    REQUIRE_EQ (project.clipCount(), (std::size_t) 2);

    const AudioFile file { 7, "keys Media/Freeze/keys freeze.wav", 96000, 48000.0, 2 };

    // Refused: no such pool entry, a bus, a negative start.
    {
        const auto depth = stack.depth();
        stack.execute (std::make_unique<SetTrackFreeze> (1, TrackFreeze { 7, 0 }), project);
        REQUIRE_EQ (stack.depth(), depth);
    }

    stack.execute (std::make_unique<AddAudioFile> (file), project);

    for (const auto& [track, freeze] : { std::pair<TrackId, TrackFreeze> { 3, { 7, 0 } },
                                         std::pair<TrackId, TrackFreeze> { 1, { 7, -1 } },
                                         std::pair<TrackId, TrackFreeze> { masterTrackId, { 7, 0 } } })
    {
        const auto depth = stack.depth();
        stack.execute (std::make_unique<SetTrackFreeze> (track, freeze), project);
        REQUIRE_EQ (stack.depth(), depth);
    }

    const auto unfrozenBytes = serialise (project);
    REQUIRE (unfrozenBytes.find ("\"freeze\"") == std::string::npos);

    stack.execute (std::make_unique<SetTrackFreeze> (1, TrackFreeze { 7, 480 }), project);
    REQUIRE ((project.findTrack (1)->freeze == TrackFreeze { 7, 480 }));

    // The frozen track uses the file: the pool entry cannot go.
    REQUIRE_EQ (project.audioFileUseCount (7), (std::size_t) 1);
    {
        const auto depth = stack.depth();
        stack.execute (std::make_unique<RemoveAudioFile> (7), project);
        REQUIRE_EQ (stack.depth(), depth);
    }

    // Saved and reloaded exactly.
    std::string error;
    const auto bytes = serialise (project);
    REQUIRE (bytes.find ("\"schemaVersion\": 30") != std::string::npos);
    REQUIRE (bytes.find ("\"freeze\": { \"audio\": 7, \"start\": 480 }") != std::string::npos);
    const auto reloaded = deserialise (bytes, error);
    REQUIRE_MSG (reloaded.has_value(), error);
    REQUIRE (*reloaded == project);
    REQUIRE_EQ (serialise (*reloaded), bytes);

    // A v29 reader never knew the key: it opens unfrozen.
    {
        auto v29 = bytes;
        v29.replace (v29.find ("\"schemaVersion\": 30"), 19, "\"schemaVersion\": 29");
        const auto old = deserialise (v29, error);
        REQUIRE_MSG (old.has_value(), error);
        REQUIRE (! old->findTrack (1)->freeze.has_value());
    }

    // A freeze naming an entry the pool does not have is refused, not dropped.
    {
        auto broken = bytes;
        broken.replace (broken.find ("\"audio\": 7"), 10, "\"audio\": 8");
        REQUIRE (! deserialise (broken, error).has_value());
    }

    // Refused while frozen: devices, clips, notes, device lanes, tempo.
    const auto refusedNow = [&] (std::unique_ptr<Command> command)
    {
        const auto before = serialise (project);
        const auto depth = stack.depth();
        const auto count = refused.size();
        stack.execute (std::move (command), project);
        return stack.depth() == depth && refused.size() == count + 1 && serialise (project) == before;
    };

    REQUIRE (refusedNow (std::make_unique<SetTrackInserts> (1, std::vector<Insert> { { 50, "phly:verb", false, "" } })));
    REQUIRE (refusedNow (std::make_unique<SetTrackInstrument> (1, "kick")));
    REQUIRE (refusedNow (std::make_unique<MoveClip> (1, 960)));
    REQUIRE (refusedNow (std::make_unique<RemoveClip> (1)));
    REQUIRE (refusedNow (std::make_unique<AddClip> (1, phree::test::makeClip (3, 96000, 1000))));
    auto edited = pattern;
    edited.notes.front().pitch = 62;
    REQUIRE (refusedNow (std::make_unique<SetPattern> (edited)));
    REQUIRE (refusedNow (std::make_unique<AddAutomationLane> (1, AutomationLane { 20, "insert:50:mix", {} })));
    REQUIRE_EQ (refused.front(), std::string ("SetTrackInserts"));

    // Live on a frozen track: name, mixer, volume/pan lanes, routing.
    const auto allowed = [&] (std::unique_ptr<Command> command)
    {
        const auto depth = stack.depth();
        stack.execute (std::move (command), project);
        return stack.depth() == depth + 1;
    };

    REQUIRE (allowed (std::make_unique<SetTrackName> (1, "frozen keys")));
    REQUIRE (allowed (std::make_unique<SetTrackGain> (1, -6.0)));
    REQUIRE (allowed (std::make_unique<SetTrackPan> (1, 0.5)));
    REQUIRE (allowed (std::make_unique<SetTrackMute> (1, true)));
    REQUIRE (allowed (std::make_unique<AddAutomationLane> (1, AutomationLane { 21, "volume", { { 0, -3.0, AutomationInterpolation::Linear } } })));
    REQUIRE (allowed (std::make_unique<SetTrackOutput> (1, 3)));

    // Other tracks are not frozen: their clips still move.
    REQUIRE (allowed (std::make_unique<MoveClip> (2, 960)));

    // The sample rate rescales everything at once, freeze start included.
    std::vector<std::unique_ptr<Command>> rate;
    rate.push_back (std::make_unique<SetSampleRate> (96000.0));
    rate.push_back (std::make_unique<SetPlacement> (1, Placement { 0, 96000, 0 }));
    rate.push_back (std::make_unique<SetTrackFreeze> (1, TrackFreeze { 7, 960 }));
    REQUIRE (allowed (std::make_unique<CommandGroup> ("SetSampleRate", std::move (rate))));
    REQUIRE ((project.findTrack (1)->freeze == TrackFreeze { 7, 960 }));
    REQUIRE (stack.undo (project));
    REQUIRE ((project.findTrack (1)->freeze == TrackFreeze { 7, 480 }));

    // Unfreezing in the same step as an edit is allowed: the freeze changed.
    std::vector<std::unique_ptr<Command>> both;
    both.push_back (std::make_unique<SetTrackFreeze> (1, std::nullopt));
    both.push_back (std::make_unique<RemoveAudioFile> (7));
    both.push_back (std::make_unique<SetTrackInstrument> (1, "kick"));
    REQUIRE (allowed (std::make_unique<CommandGroup> ("UnfreezeTrack", std::move (both))));
    REQUIRE (! project.findTrack (1)->freeze.has_value());
    REQUIRE (project.findAudioFile (7) == nullptr);

    // Undo brings the freeze and its pool entry back; the guard holds again.
    REQUIRE (stack.undo (project));
    REQUIRE ((project.findTrack (1)->freeze == TrackFreeze { 7, 480 }));
    REQUIRE (project.findAudioFile (7) != nullptr);
    REQUIRE (refusedNow (std::make_unique<SetTrackInstrument> (1, "kick")));

    // A deleted frozen track takes its freeze along; undo restores both.
    REQUIRE (allowed (std::make_unique<RemoveTrack> (1)));
    REQUIRE_EQ (project.audioFileUseCount (7), (std::size_t) 0);
    REQUIRE (stack.undo (project));
    REQUIRE ((project.findTrack (1)->freeze == TrackFreeze { 7, 480 }));

    // sameFrozenContent ignores the mixer and the freeze, not the notes.
    Project copy = project;
    UndoStack scratch;
    scratch.execute (std::make_unique<SetTrackFreeze> (1, std::nullopt), copy);
    scratch.execute (std::make_unique<SetTrackGain> (1, 3.0), copy);
    REQUIRE (sameFrozenContent (project, copy, 1));
    scratch.execute (std::make_unique<SetPattern> (edited), copy);
    REQUIRE (! sameFrozenContent (project, copy, 1));
    REQUIRE (! sameFrozenContent (project, copy, 99));

    // Undone to the start: unfrozen, byte for byte.
    while (stack.undo (project)) {}
    REQUIRE (project.tracks().empty());
}
