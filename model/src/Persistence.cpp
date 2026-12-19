#include <phree/model/Persistence.h>

#include <phree/model/Clip.h>
#include <phree/model/Project.h>

#include "Json.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <string_view>
#include <vector>

namespace phree::model
{

namespace
{

/// Version 21 adds the root "snapshots" array (named mix snapshots, ADR
/// 0085); version 20 adds the per-track MIDI CC bindings ("midiCC": controller ->
/// automation parameter, ADR 0083); version 19 added the fixed per-track
/// channel strip ("strip": EQ and dynamics, ADR 0082); version 18 added the
/// per-clip inactive "takes"; version 17 adds the root "masterGainDb" (the
/// master fader, ADR 0069); version 16 adds the clip warp "transpose"
/// (semitones, ADR 0065); version 15 added per-track routing ("kind",
/// "output", "sends" — ADR 0047); version 14 adds the per-clip "warp"
/// (offline tempo warp); version 13 added the root "loop" (transport loop);
/// version 12 added the per-track "inserts" chain; version 11 added the root
/// "sampleRate" (v1-v10 files are 48 kHz); version 10 added the per-track
/// "automation" lanes; version 9 added the per-clip "mix" (gainDb, fadeIn,
/// fadeOut); version 8 added the root "audioFiles" pool and the clip
/// placement "offset"; version 7 added the optional per-track "pluginState"
/// (base64 of the chunk a hosted plugin wrote); version 6 added the root
/// "patterns" array and the per-track "instrument" key; version 5 added the
/// "markers" array; version 4 added follow actions to the launch props;
/// version 3 added per-track mixer state ("gainDb", "pan", "mute", "solo");
/// version 2 added "timeSignature". Older files are still read: v1 has no
/// meter (4/4), v2 has no mixer state (unity, centre, unmuted, unsoloed),
/// v1-v3 have no follow action, v1-v4 have no markers, v1-v5 have no patterns
/// and no track instrument, v1-v6 have no plugin state, and v1-v7 have no
/// audio pool and no placement offset (0), v1-v8 clips have a neutral mix,
/// v1-v9 tracks have no automation, v1-v13 clips are not warped, v1-v14 tracks
/// are normal and output straight to the master with no sends, v1-v16
/// projects have a master fader at unity (0 dB), v1-v18 tracks have both
/// channel-strip devices off, v1-v19 tracks have no MIDI CC bindings, and
/// v1-v20 projects have no mix snapshots. Version 23 added the optional
/// per-track "arp" text (ADR 0106); older tracks have the arpeggiator off.
/// Version 24 added "audioTrack" (ADR 0109); older tracks are audio tracks when
/// they have no instrument and hold audio or are named "Audio...". Version 25
/// dropped the clip "launch" object with the Session View; older files keep
/// loading and the key is ignored. Version 26 added the optional per-track
/// "midiFx" chain text; older tracks load with no MIDI effects. Version 27
/// added device groups (ADR 0120): an optional insert "group" id and an
/// optional per-track "insertGroups" text; older chains have no groups.
/// Version 28 added the optional root "master" object (ADR 0123): the master's
/// insert chain, device groups and strip; older projects have none.
/// Version 29 added optional "automation" inside "master" (ADR 0124): the
/// master's own lanes; older projects have none.
/// Version 30 added the optional per-track "freeze" object (ADR 0125): the
/// pool entry a frozen track plays and its start; older tracks are unfrozen.
constexpr std::uint64_t kSchemaVersion = 30;
constexpr std::uint64_t kOldestReadableVersion = 1;

std::string numberStr (double value)
{
    char buffer[64];
    const auto result = std::to_chars (buffer, buffer + sizeof (buffer), value);
    if (result.ec != std::errc())
        return std::to_string (value); // unreachable for a 64-byte buffer

    return std::string (buffer, result.ptr);
}

/// Device groups as text (ADR 0120), base64-wrapped in the document:
///   group <id> <collapsed 0|1> <name, rest of the line>
///   macros <v0> ... <v7>
///   map <macro> <insert> <param> <min> <max>
/// `macros` and `map` lines belong to the group line before them.
std::string encodeInsertGroups (const std::vector<InsertGroup>& groups)
{
    std::string out;

    for (const auto& group : groups)
    {
        auto name = group.name;
        std::replace (name.begin(), name.end(), '\n', ' ');
        std::replace (name.begin(), name.end(), '\r', ' ');
        out += "group " + std::to_string (group.id) + " " + (group.collapsed ? "1" : "0") + " " + name + "\n";
        out += "macros";

        for (const auto value : group.macros)
            out += " " + numberStr (value);

        out += "\n";

        for (const auto& mapping : group.mappings)
            out += "map " + std::to_string (mapping.macro) + " " + std::to_string (mapping.insert) + " "
                 + mapping.param + " " + numberStr (mapping.min) + " " + numberStr (mapping.max) + "\n";
    }

    return out;
}

std::optional<std::vector<InsertGroup>> decodeInsertGroups (const std::string& text)
{
    std::vector<InsertGroup> groups;
    std::size_t start = 0;

    const auto number = [] (const std::string& word, double& out)
    {
        const auto result = std::from_chars (word.data(), word.data() + word.size(), out);
        return result.ec == std::errc() && result.ptr == word.data() + word.size();
    };

    while (start < text.size())
    {
        auto end = text.find ('\n', start);
        if (end == std::string::npos)
            end = text.size();

        const auto line = text.substr (start, end - start);
        start = end + 1;

        if (line.empty())
            continue;

        std::vector<std::string> words;
        std::size_t at = 0;

        // The group name is the rest of its line: split it only into four.
        const std::size_t maxWords = line.rfind ("group ", 0) == 0 ? 4 : 64;

        while (at <= line.size() && words.size() + 1 < maxWords)
        {
            const auto space = line.find (' ', at);
            if (space == std::string::npos)
                break;
            words.push_back (line.substr (at, space - at));
            at = space + 1;
        }

        words.push_back (line.substr (std::min (at, line.size())));

        if (words[0] == "group")
        {
            double id = 0.0, collapsed = 0.0;

            if (words.size() < 3 || ! number (words[1], id) || ! number (words[2], collapsed)
                || id < 1.0 || id > 4294967295.0 || id != std::floor (id))
                return std::nullopt;

            InsertGroup group;
            group.id = (std::uint32_t) id;
            group.collapsed = collapsed != 0.0;
            group.name = words.size() > 3 ? words[3] : std::string();
            groups.push_back (std::move (group));
        }
        else if (words[0] == "macros")
        {
            if (groups.empty() || words.size() != 1 + macrosPerGroup)
                return std::nullopt;

            for (int m = 0; m < macrosPerGroup; ++m)
                if (! number (words[(std::size_t) m + 1], groups.back().macros[(std::size_t) m]))
                    return std::nullopt;
        }
        else if (words[0] == "map")
        {
            double macro = 0.0, insert = 0.0;
            MacroMapping mapping;

            if (groups.empty() || words.size() != 6 || ! number (words[1], macro) || ! number (words[2], insert)
                || ! number (words[4], mapping.min) || ! number (words[5], mapping.max) || insert < 1.0)
                return std::nullopt;

            mapping.macro = (int) macro;
            mapping.insert = (InsertId) insert;
            mapping.param = words[3];
            groups.back().mappings.push_back (std::move (mapping));
        }
        else
        {
            return std::nullopt;
        }
    }

    return groups;
}

const char* kindName (ContentKind kind) noexcept
{
    switch (kind)
    {
        case ContentKind::Pattern: return "pattern";
        case ContentKind::Audio:   return "audio";
        case ContentKind::Midi:    return "midi";
    }
    return "pattern";
}

std::optional<ContentKind> kindFromName (std::string_view name) noexcept
{
    if (name == "pattern") return ContentKind::Pattern;
    if (name == "audio")   return ContentKind::Audio;
    if (name == "midi")    return ContentKind::Midi;
    return std::nullopt;
}

const char* trackKindName (TrackKind kind) noexcept
{
    switch (kind)
    {
        case TrackKind::normal:      return "normal";
        case TrackKind::group:       return "group";
        case TrackKind::returnTrack: return "return";
    }

    return "normal";
}

std::optional<TrackKind> trackKindFromName (std::string_view name) noexcept
{
    if (name == "normal") return TrackKind::normal;
    if (name == "group")  return TrackKind::group;
    if (name == "return") return TrackKind::returnTrack;
    return std::nullopt;
}

// -------------------------------------------------------------- writer

// ------------------------------------------------------------- base64

/// Opaque plugin chunks are arbitrary bytes; JSON strings are UTF-8, so the
/// chunk is stored base64. Standard alphabet with padding, no line breaks.
std::string base64Encode (std::string_view bytes)
{
    static constexpr char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    std::string out;
    out.reserve (((bytes.size() + 2) / 3) * 4);

    std::size_t i = 0;

    for (; i + 2 < bytes.size(); i += 3)
    {
        const auto n = (std::uint32_t) (std::uint8_t) bytes[i] << 16
                     | (std::uint32_t) (std::uint8_t) bytes[i + 1] << 8
                     | (std::uint32_t) (std::uint8_t) bytes[i + 2];

        out += alphabet[(n >> 18) & 63];
        out += alphabet[(n >> 12) & 63];
        out += alphabet[(n >> 6) & 63];
        out += alphabet[n & 63];
    }

    const auto tail = bytes.size() - i;

    if (tail == 1)
    {
        const auto n = (std::uint32_t) (std::uint8_t) bytes[i] << 16;
        out += alphabet[(n >> 18) & 63];
        out += alphabet[(n >> 12) & 63];
        out += "==";
    }
    else if (tail == 2)
    {
        const auto n = (std::uint32_t) (std::uint8_t) bytes[i] << 16
                     | (std::uint32_t) (std::uint8_t) bytes[i + 1] << 8;
        out += alphabet[(n >> 18) & 63];
        out += alphabet[(n >> 12) & 63];
        out += alphabet[(n >> 6) & 63];
        out += '=';
    }

    return out;
}

int base64Value (char c) noexcept
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/// Strict: length multiple of 4, padding only at the end, only the standard
/// alphabet, and the padding bits must be zero (re-encoding must reproduce the
/// input byte for byte). Returns nullopt for anything else.
std::optional<std::string> base64Decode (std::string_view text)
{
    if (text.empty() || text.size() % 4 != 0)
        return std::nullopt;

    std::size_t padding = 0;

    if (text.back() == '=')
        ++padding;
    if (text.size() >= 2 && text[text.size() - 2] == '=')
        ++padding;

    std::string out;
    out.reserve ((text.size() / 4) * 3);

    for (std::size_t i = 0; i < text.size(); i += 4)
    {
        int values[4] = { 0, 0, 0, 0 };

        for (int j = 0; j < 4; ++j)
        {
            const char c = text[i + (std::size_t) j];

            if (c == '=')
            {
                values[j] = 0;
                continue;
            }

            values[j] = base64Value (c);

            if (values[j] < 0)
                return std::nullopt;
        }

        const auto n = (std::uint32_t) values[0] << 18
                     | (std::uint32_t) values[1] << 12
                     | (std::uint32_t) values[2] << 6
                     | (std::uint32_t) values[3];

        out += (char) ((n >> 16) & 0xFF);
        out += (char) ((n >> 8) & 0xFF);
        out += (char) (n & 0xFF);
    }

    out.resize (out.size() - padding);

    if (base64Encode (out) != text)
        return std::nullopt;

    return out;
}

/// Shortest text that reads back to the same float (velocity is a float).
std::string floatStr (float value)
{
    char buffer[32];
    const auto result = std::to_chars (buffer, buffer + sizeof (buffer), value);
    if (result.ec != std::errc())
        return std::to_string (value);

    return std::string (buffer, result.ptr);
}

/// Notes are written compactly as [beat, length, pitch, velocity] so a dense
/// pattern does not dominate the file.
void writePattern (std::string& out, const Pattern& pattern)
{
    out += "    { \"id\": " + std::to_string (pattern.id)
         + ", \"lengthBeats\": " + numberStr (pattern.lengthBeats)
         + ", \"notes\": [";

    for (std::size_t ni = 0; ni < pattern.notes.size(); ++ni)
    {
        const Note& note = pattern.notes[ni];
        out += ni == 0 ? "\n      [" : ",\n      [";
        out += numberStr (note.beat) + ", " + numberStr (note.length) + ", "
             + std::to_string (note.pitch) + ", " + floatStr (note.velocity) + "]";
    }

    out += pattern.notes.empty() ? "] }" : "\n    ] }";
}

/// The warp object both clips and takes write (ADR 0046, 0094).
std::string warpJson (const ClipWarp& warp)
{
    std::string out = "{ \"enabled\": ";
    out += warp.enabled ? "true" : "false";
    out += ", \"originalBpm\": " + numberStr (warp.originalBpm)
         + ", \"transpose\": " + numberStr (warp.transpose)
         + ", \"stretch\": " + numberStr (warp.stretch)
         + ", \"markers\": [";

    for (std::size_t i = 0; i < warp.markers.size(); ++i)
    {
        if (i != 0)
            out += ", ";

        out += "{ \"source\": " + std::to_string (warp.markers[i].source)
             + ", \"content\": " + std::to_string (warp.markers[i].content) + " }";
    }

    return out + "] }";
}

/// One inactive take on a single line: the clip's shape minus its id, because
/// a take is content, not a clip (ADR 0077).
void writeTake (std::string& out, const ClipTake& take)
{
    out += "            { \"content\": { \"kind\": \"";
    out += kindName (take.content.kind);
    out += "\", \"id\": " + std::to_string (take.content.id) + " },";
    out += " \"placement\": { \"start\": " + std::to_string (take.placement.start)
         + ", \"length\": " + std::to_string (take.placement.length)
         + ", \"offset\": " + std::to_string (take.placement.offset) + " },";
    out += " \"loop\": { \"enabled\": ";
    out += take.loop.enabled ? "true" : "false";
    out += ", \"start\": " + std::to_string (take.loop.start)
         + ", \"end\": " + std::to_string (take.loop.end)
         + (take.loop.once ? ", \"once\": true" : "") + " },";
    out += " \"mix\": { \"gainDb\": " + numberStr (take.mix.gainDb)
         + ", \"fadeIn\": " + std::to_string (take.mix.fadeIn)
         + ", \"fadeOut\": " + std::to_string (take.mix.fadeOut) + " },";
    out += " \"warp\": " + warpJson (take.warp);
    out += " }";
}

void writeClip (std::string& out, const Clip& clip)
{
    out += "        {\n";
    out += "          \"id\": " + std::to_string (clip.id) + ",\n";
    out += "          \"content\": { \"kind\": \"";
    out += kindName (clip.content.kind);
    out += "\", \"id\": " + std::to_string (clip.content.id) + " },\n";
    out += "          \"placement\": { \"start\": " + std::to_string (clip.placement.start)
         + ", \"length\": " + std::to_string (clip.placement.length)
         + ", \"offset\": " + std::to_string (clip.placement.offset) + " },\n";
    out += "          \"loop\": { \"enabled\": ";
    out += clip.loop.enabled ? "true" : "false";
    out += ", \"start\": " + std::to_string (clip.loop.start)
         + ", \"end\": " + std::to_string (clip.loop.end)
         + (clip.loop.once ? ", \"once\": true" : "") + " },\n";
    out += "          \"mix\": { \"gainDb\": " + numberStr (clip.mix.gainDb)
         + ", \"fadeIn\": " + std::to_string (clip.mix.fadeIn)
         + ", \"fadeOut\": " + std::to_string (clip.mix.fadeOut) + " },\n";
    out += "          \"warp\": " + warpJson (clip.warp);

    // Only written when there is something to keep: a clip that was never
    // comped stays byte-for-byte the shape it always was (ADR 0077).
    if (clip.takes.empty())
    {
        out += "\n";
    }
    else
    {
        out += ",\n          \"takes\": [\n";

        for (std::size_t ti = 0; ti < clip.takes.size(); ++ti)
        {
            writeTake (out, clip.takes[ti]);
            out += ti + 1 == clip.takes.size() ? "\n" : ",\n";
        }

        out += "          ]\n";
    }

    out += "        }";
}

// -------------------------------------------------------------- reader

/// Small validation helpers for the deserialiser. Each sets `error` and
/// returns false on the first problem — no partial projects.

bool readUint (const json::Value& object, const char* key,
               const std::string& where, std::uint64_t& out, std::string& error)
{
    const json::Value* value = object.find (key);
    if (value == nullptr)
    {
        error = "missing \"" + std::string (key) + "\" in " + where;
        return false;
    }
    if (value->type != json::Type::Number || ! value->isInteger || value->integer < 0)
    {
        error = "\"" + std::string (key) + "\" in " + where + " must be a non-negative integer";
        return false;
    }
    out = static_cast<std::uint64_t> (value->integer);
    return true;
}

bool readInt (const json::Value& object, const char* key,
              const std::string& where, std::int64_t& out, std::string& error)
{
    const json::Value* value = object.find (key);
    if (value == nullptr)
    {
        error = "missing \"" + std::string (key) + "\" in " + where;
        return false;
    }
    if (value->type != json::Type::Number || ! value->isInteger)
    {
        error = "\"" + std::string (key) + "\" in " + where + " must be an integer";
        return false;
    }
    out = value->integer;
    return true;
}

bool readNumber (const json::Value& object, const char* key,
                 const std::string& where, double& out, std::string& error)
{
    const json::Value* value = object.find (key);
    if (value == nullptr)
    {
        error = "missing \"" + std::string (key) + "\" in " + where;
        return false;
    }
    if (value->type != json::Type::Number || ! std::isfinite (value->number))
    {
        error = "\"" + std::string (key) + "\" in " + where
              + " must be a finite number";
        return false;
    }
    out = value->number;
    return true;
}

bool readBool (const json::Value& object, const char* key,
               const std::string& where, bool& out, std::string& error)
{
    const json::Value* value = object.find (key);
    if (value == nullptr)
    {
        error = "missing \"" + std::string (key) + "\" in " + where;
        return false;
    }
    if (value->type != json::Type::Bool)
    {
        error = "\"" + std::string (key) + "\" in " + where + " must be true or false";
        return false;
    }
    out = value->boolean;
    return true;
}

bool readObject (const json::Value& object, const char* key,
                 const std::string& where, const json::Value*& out, std::string& error)
{
    const json::Value* value = object.find (key);
    if (value == nullptr)
    {
        error = "missing \"" + std::string (key) + "\" in " + where;
        return false;
    }
    if (value->type != json::Type::Object)
    {
        error = "\"" + std::string (key) + "\" in " + where + " must be an object";
        return false;
    }
    out = value;
    return true;
}

bool readArray (const json::Value& object, const char* key,
                const std::string& where, const json::Value*& out, std::string& error)
{
    const json::Value* value = object.find (key);
    if (value == nullptr)
    {
        error = "missing \"" + std::string (key) + "\" in " + where;
        return false;
    }
    if (value->type != json::Type::Array)
    {
        error = "\"" + std::string (key) + "\" in " + where + " must be an array";
        return false;
    }
    out = value;
    return true;
}

bool readString (const json::Value& object, const char* key,
                 const std::string& where, std::string& out, std::string& error)
{
    const json::Value* value = object.find (key);
    if (value == nullptr)
    {
        error = "missing \"" + std::string (key) + "\" in " + where;
        return false;
    }
    if (value->type != json::Type::String)
    {
        error = "\"" + std::string (key) + "\" in " + where + " must be a string";
        return false;
    }
    out = value->text;
    return true;
}

/// Missing key is fine (older writers, and tracks without that state); a
/// present key must be a string.
bool readOptionalString (const json::Value& object, const char* key,
                         const std::string& where, std::string& out, std::string& error)
{
    out.clear();

    const json::Value* value = object.find (key);
    if (value == nullptr)
        return true;
    if (value->type != json::Type::String)
    {
        error = "\"" + std::string (key) + "\" in " + where + " must be a string";
        return false;
    }
    out = value->text;
    return true;
}

// The parts a clip and a take share (ADR 0077): one reader each, so a take can
// never parse a placement, loop or mix differently from the clip holding it.

bool readContent (const json::Value& node, const std::string& where,
                  ContentRef& content, std::string& error)
{
    const json::Value* value = nullptr;
    if (! readObject (node, "content", where, value, error))
        return false;

    std::string kind;
    if (! readString (*value, "kind", where + " content", kind, error))
        return false;

    const auto parsed = kindFromName (kind);
    if (! parsed.has_value())
    {
        error = "unknown content kind \"" + kind + "\" in " + where;
        return false;
    }

    std::uint64_t contentId = 0;
    if (! readUint (*value, "id", where + " content", contentId, error))
        return false;

    content = { *parsed, contentId };
    return true;
}

bool readPlacement (const json::Value& node, const std::string& where,
                    std::uint64_t version, Placement& placement, std::string& error)
{
    const json::Value* value = nullptr;
    if (! readObject (node, "placement", where, value, error))
        return false;

    std::int64_t start = 0;
    std::int64_t length = 0;
    std::int64_t offset = 0;

    if (! readInt (*value, "start", where + " placement", start, error)
        || ! readInt (*value, "length", where + " placement", length, error))
        return false;

    // The offset arrived in schemaVersion 8; older clips start at 0.
    if (version >= 8 && ! readInt (*value, "offset", where + " placement", offset, error))
        return false;

    placement = { start, length, offset };

    if (! isValid (placement))
    {
        error = where + " has an invalid placement"
                " (start >= 0, length > 0 and offset >= 0 required)";
        return false;
    }

    return true;
}

bool readLoop (const json::Value& node, const std::string& where,
               Loop& loop, std::string& error)
{
    const json::Value* value = nullptr;
    if (! readObject (node, "loop", where, value, error))
        return false;

    bool enabled = false;
    std::int64_t start = 0;
    std::int64_t end = 0;

    if (! readBool (*value, "enabled", where + " loop", enabled, error)
        || ! readInt (*value, "start", where + " loop", start, error)
        || ! readInt (*value, "end", where + " loop", end, error))
        return false;

    bool once = false;

    if (value->find ("once") != nullptr
        && ! readBool (*value, "once", where + " loop", once, error))
        return false;

    // Disabled loops keep their raw fields verbatim (round-trip fidelity).
    loop = { enabled, start, end, once };

    if (! isValid (loop))
    {
        error = where + " has an invalid enabled loop (need 0 <= start < end)";
        return false;
    }

    return true;
}

bool readMix (const json::Value& node, const std::string& where,
              ClipMix& mix, std::string& error)
{
    const json::Value* value = nullptr;

    if (! readObject (node, "mix", where, value, error)
        || ! readNumber (*value, "gainDb", where + " mix", mix.gainDb, error)
        || ! readInt (*value, "fadeIn", where + " mix", mix.fadeIn, error)
        || ! readInt (*value, "fadeOut", where + " mix", mix.fadeOut, error))
        return false;

    if (! isValid (mix))
    {
        error = where + " has an invalid mix (gain -60..+12 dB, fades >= 0)";
        return false;
    }

    return true;
}

bool readWarp (const json::Value& node, const std::string& where,
               std::uint64_t version, ClipWarp& warp, std::string& error)
{
    const json::Value* value = nullptr;

    if (! readObject (node, "warp", where, value, error)
        || ! readBool (*value, "enabled", where + " warp", warp.enabled, error)
        || ! readNumber (*value, "originalBpm", where + " warp", warp.originalBpm, error))
        return false;

    // Transpose arrived in schemaVersion 16 (ADR 0065).
    if (version >= 16
        && ! readNumber (*value, "transpose", where + " warp", warp.transpose, error))
        return false;

    // Manual stretch and anchors arrived in schemaVersion 22 (ADR 0094).
    if (version >= 22)
    {
        if (! readNumber (*value, "stretch", where + " warp", warp.stretch, error))
            return false;

        const json::Value* markers = nullptr;

        if (! readArray (*value, "markers", where + " warp", markers, error))
            return false;

        for (std::size_t mi = 0; mi < markers->array.size(); ++mi)
        {
            const auto& markerNode = markers->array[mi];
            const std::string markerWhere = where + " warp marker[" + std::to_string (mi) + "]";

            if (markerNode.type != json::Type::Object)
            {
                error = markerWhere + " must be an object";
                return false;
            }

            WarpMarker marker;

            if (! readInt (markerNode, "source", markerWhere, marker.source, error)
                || ! readInt (markerNode, "content", markerWhere, marker.content, error))
                return false;

            warp.markers.push_back (marker);
        }
    }

    if (! isValid (warp))
    {
        error = where + " has an invalid warp (originalBpm 20..999, transpose +-48, "
                        "stretch 0.25..4, up to 32 increasing anchors)";
        return false;
    }

    return true;
}

bool readClip (const json::Value& node, const std::string& where, Clip& clip,
               std::uint64_t version, std::string& error)
{
    if (node.type != json::Type::Object)
    {
        error = where + " must be an object";
        return false;
    }

    std::uint64_t id = 0;
    if (! readUint (node, "id", where, id, error))
        return false;
    if (id == 0)
    {
        error = "clip id must be non-zero in " + where;
        return false;
    }
    clip.id = id;

    if (! readContent (node, where, clip.content, error))
        return false;

    if (! readPlacement (node, where, version, clip.placement, error))
        return false;

    if (! readLoop (node, where, clip.loop, error))
        return false;

    // The clip mix arrived in schemaVersion 9; older clips are neutral.
    if (version >= 9 && ! readMix (node, where, clip.mix, error))
        return false;

    // The clip warp arrived in schemaVersion 14; older clips are unwarped.
    if (version >= 14 && ! readWarp (node, where, version, clip.warp, error))
        return false;

    // Clip takes arrived in schemaVersion 18 (ADR 0077). A file without them
    // simply has no alternates; a wrong shape is an error, never a silent drop.
    if (version >= 18)
    {
        if (const json::Value* takes = node.find ("takes"); takes != nullptr)
        {
            if (takes->type != json::Type::Array)
            {
                error = "\"takes\" in " + where + " must be an array";
                return false;
            }

            if (takes->array.size() > maxClipTakes)
            {
                error = where + " has too many takes (max "
                        + std::to_string (maxClipTakes) + ")";
                return false;
            }

            for (std::size_t ti = 0; ti < takes->array.size(); ++ti)
            {
                const std::string takeWhere = where + " takes[" + std::to_string (ti) + "]";
                const auto& node2 = takes->array[ti];

                if (node2.type != json::Type::Object)
                {
                    error = takeWhere + " must be an object";
                    return false;
                }

                ClipTake take;

                if (! readContent (node2, takeWhere, take.content, error)
                    || ! readPlacement (node2, takeWhere, version, take.placement, error)
                    || ! readLoop (node2, takeWhere, take.loop, error)
                    || ! readMix (node2, takeWhere, take.mix, error)
                    || ! readWarp (node2, takeWhere, version, take.warp, error))
                    return false;

                if (! isValid (take))
                {
                    error = takeWhere + " names no content (id must be non-zero)";
                    return false;
                }

                clip.takes.push_back (take);
            }
        }
    }

    return true;
}

/// The fixed channel strip (v19, ADR 0082) of a track or the master: EQ then
/// dynamics, each { on, state (base64) }.
bool readStrip (const json::Value& owner, const std::string& ownerWhere,
                ChannelStrip& strip, std::string& error)
{
    const json::Value* stripNode = nullptr;

    if (! readObject (owner, "strip", ownerWhere, stripNode, error))
        return false;

    for (const auto slot : { StripSlot::eq, StripSlot::comp })
    {
        const char* name = slot == StripSlot::eq ? "eq" : "comp";
        const json::Value* deviceNode = nullptr;
        const std::string where = ownerWhere + " strip." + name;

        if (! readObject (*stripNode, name, ownerWhere, deviceNode, error))
            return false;

        StripDevice& device = strip.device (slot);
        std::string encoded;

        if (! readBool (*deviceNode, "on", where, device.on, error)
            || ! readString (*deviceNode, "state", where, encoded, error))
            return false;

        auto decoded = encoded.empty() ? std::optional<std::string> (std::string())
                                       : base64Decode (encoded);

        if (! decoded.has_value())
        {
            error = "\"state\" in " + where + " is not valid base64";
            return false;
        }

        if (decoded->size() > maxStripStateBytes)
        {
            error = "\"state\" in " + where + " is too large (max "
                  + std::to_string (maxStripStateBytes) + " bytes)";
            return false;
        }

        device.state = std::move (*decoded);
    }

    return true;
}

/// The insert chain (v12) and its device groups (v27, ADR 0120) of a track or
/// the master. The caller sets them on the project, which validates the ids.
bool readInsertChain (const json::Value& owner, const std::string& ownerWhere,
                      std::uint64_t version, std::vector<Insert>& inserts,
                      std::vector<InsertGroup>& groups, std::string& error)
{
    const json::Value* list = nullptr;

    if (! readArray (owner, "inserts", ownerWhere, list, error))
        return false;

    for (std::size_t ii = 0; ii < list->array.size(); ++ii)
    {
        const auto& node = list->array[ii];
        const std::string where = ownerWhere + " inserts[" + std::to_string (ii) + "]";
        Insert insert;
        std::string encoded;

        if (node.type != json::Type::Object)
        {
            error = where + " must be an object";
            return false;
        }

        if (! readUint (node, "id", where, insert.id, error)
            || ! readString (node, "key", where, insert.key, error)
            || ! readBool (node, "bypass", where, insert.bypass, error)
            || ! readString (node, "state", where, encoded, error))
            return false;

        auto decoded = encoded.empty() ? std::optional<std::string> (std::string())
                                       : base64Decode (encoded);

        if (! decoded.has_value())
        {
            error = "\"state\" in " + where + " is not valid base64";
            return false;
        }

        insert.state = std::move (*decoded);

        if (version >= 27 && node.find ("group") != nullptr)
        {
            std::uint64_t group = 0;

            if (! readUint (node, "group", where, group, error))
                return false;

            if (group > 0xffffffffull)
            {
                error = "\"group\" in " + where + " is out of range";
                return false;
            }

            insert.group = (std::uint32_t) group;
        }

        inserts.push_back (std::move (insert));
    }

    if (version < 27)
        return true;

    std::string encoded;

    if (! readOptionalString (owner, "insertGroups", ownerWhere, encoded, error))
        return false;

    if (encoded.empty())
        return true;

    const auto decoded = base64Decode (encoded);
    auto parsed = decoded.has_value() ? decodeInsertGroups (*decoded)
                                      : std::optional<std::vector<InsertGroup>>();

    if (! parsed.has_value())
    {
        error = "\"insertGroups\" in " + ownerWhere + " is not valid";
        return false;
    }

    groups = std::move (*parsed);
    return true;
}

/// A track's (or the master's) insert chain, device groups and channel strip,
/// one key per line at `indent`, each line ending ",\n".
void writeDevices (std::string& out, const Track& track, const std::string& indent)
{
    // Insert chain (v12): { id, key, bypass, state (base64, may be "") }.
    out += indent + "\"inserts\": [";

    for (std::size_t ii = 0; ii < track.inserts.size(); ++ii)
    {
        const auto& insert = track.inserts[ii];
        out += ii == 0 ? "\n" : ",\n";
        out += indent + "  { \"id\": " + std::to_string (insert.id) + ", \"key\": \""
             + json::escape (insert.key) + "\", \"bypass\": "
             + (insert.bypass ? "true" : "false") + ", \"state\": \""
             + base64Encode (insert.state) + "\""
             + (insert.group != 0 ? ", \"group\": " + std::to_string (insert.group) : std::string())
             + " }";
    }

    out += track.inserts.empty() ? "],\n" : "\n" + indent + "],\n";

    // Device groups (v27, ADR 0120): only a track that has any.
    if (! track.insertGroups.empty())
        out += indent + "\"insertGroups\": \"" + base64Encode (encodeInsertGroups (track.insertGroups)) + "\",\n";

    // Fixed channel strip (v19, ADR 0082): EQ then dynamics, both off
    // by default. State is the same "id=value" text an insert carries,
    // base64-encoded so a device patch stays one JSON string.
    const auto writeStripDevice = [&out, &indent] (const char* name, const StripDevice& device)
    {
        out += indent + "  \"" + name + "\": { \"on\": "
             + (device.on ? "true" : "false") + ", \"state\": \""
             + base64Encode (device.state) + "\" }";
    };

    out += indent + "\"strip\": {\n";
    writeStripDevice ("eq", track.strip.eq);
    out += ",\n";
    writeStripDevice ("comp", track.strip.comp);
    out += "\n" + indent + "},\n";
}

/// `"automation": [...]` at `indent`, ending ",\n": points as [sample,
/// value, 0 = step | 1 = linear]. Tracks (v10) and the master (v29).
void writeAutomation (std::string& out, const std::vector<AutomationLane>& lanes,
                      const std::string& indent)
{
    out += indent + "\"automation\": [";

    for (std::size_t li = 0; li < lanes.size(); ++li)
    {
        const auto& lane = lanes[li];
        out += li == 0 ? "\n" : ",\n";
        out += indent + "  { \"id\": " + std::to_string (lane.id) + ", \"parameter\": \""
             + json::escape (lane.parameter) + "\", \"points\": [";

        for (std::size_t pi = 0; pi < lane.points.size(); ++pi)
        {
            const auto& p = lane.points[pi];
            out += std::string (pi == 0 ? "[" : ", [") + std::to_string (p.sample) + ", "
                 + numberStr (p.value)
                 + (p.interpolation == AutomationInterpolation::Step ? ", 0]" : ", 1]");
        }

        out += "] }";
    }

    out += lanes.empty() ? "],\n" : "\n" + indent + "],\n";
}

/// Reads `owner`'s "automation" array (a track's, or the master's). Each lane
/// comes with its "where" for the caller's refusal message. False with
/// `error` on a malformed lane.
bool readAutomation (const json::Value& owner, const std::string& ownerWhere,
                     std::vector<std::pair<AutomationLane, std::string>>& out, std::string& error)
{
    const json::Value* lanes = nullptr;

    if (! readArray (owner, "automation", ownerWhere, lanes, error))
        return false;

    for (std::size_t li = 0; li < lanes->array.size(); ++li)
    {
        const auto& node = lanes->array[li];
        const std::string where = ownerWhere + " automation[" + std::to_string (li) + "]";
        AutomationLane lane;
        const json::Value* points = nullptr;

        if (node.type != json::Type::Object)
        {
            error = where + " must be an object";
            return false;
        }

        if (! readUint (node, "id", where, lane.id, error)
            || ! readString (node, "parameter", where, lane.parameter, error)
            || ! readArray (node, "points", where, points, error))
            return false;

        if (points->array.size() > maxAutomationPoints)
        {
            error = where + " has too many points";
            return false;
        }

        for (const auto& entry : points->array)
        {
            const bool shapeOk = entry.type == json::Type::Array && entry.array.size() == 3
                && entry.array[0].type == json::Type::Number && entry.array[0].isInteger
                && entry.array[1].type == json::Type::Number
                && entry.array[2].type == json::Type::Number && entry.array[2].isInteger
                && (entry.array[2].integer == 0 || entry.array[2].integer == 1);

            if (! shapeOk)
            {
                error = where + " points must be [sample, value, 0|1]";
                return false;
            }

            lane.points.push_back ({ entry.array[0].integer, entry.array[1].number,
                                     entry.array[2].integer == 0 ? AutomationInterpolation::Step
                                                                 : AutomationInterpolation::Linear });
        }

        out.emplace_back (std::move (lane), where);
    }

    return true;
}

} // namespace

std::string serialise (const Project& project)
{
    std::string out;
    out.reserve (256 * (project.clipCount() + project.tracks().size() + 1));

    // tempo is validated by SetTempo/deserialise, but keep the guard so a
    // broken value can never poison the file with NaN/inf tokens.
    const double tempo = (std::isfinite (project.tempo()) && project.tempo() > 0.0)
                             ? project.tempo()
                             : 120.0;

    const TimeSignature meter = project.timeSignature();

    out += "{\n";
    out += "  \"schemaVersion\": " + std::to_string (kSchemaVersion) + ",\n";
    out += "  \"tempo\": " + numberStr (tempo) + ",\n";
    out += "  \"sampleRate\": " + numberStr (project.sampleRate()) + ",\n";
    out += "  \"masterGainDb\": " + numberStr (project.masterGainDb()) + ",\n";

    // Master devices (v28, ADR 0123) and lanes (v29, ADR 0124): only when
    // there are any, so a project without them keeps the v27 shape apart from
    // the version; "automation" only when the master has lanes.
    if (const Track& master = project.masterTrack();
        ! master.inserts.empty() || ! master.insertGroups.empty() || master.strip != ChannelStrip {}
        || ! master.automationLanes.empty())
    {
        out += "  \"master\": {\n";
        writeDevices (out, master, "    ");

        if (! master.automationLanes.empty())
            writeAutomation (out, master.automationLanes, "    ");

        out.resize (out.size() - 2);   // the last ",\n"
        out += "\n  },\n";
    }

    {
        const auto loop = project.loopRegion();
        out += std::string ("  \"loop\": { \"enabled\": ") + (loop.enabled ? "true" : "false")
             + ", \"start\": " + std::to_string (loop.start)
             + ", \"end\": " + std::to_string (loop.end) + " },\n";
    }
    out += "  \"timeSignature\": { \"numerator\": " + std::to_string (meter.numerator)
         + ", \"denominator\": " + std::to_string (meter.denominator) + " },\n";

    const auto& tracks = project.tracks();
    if (tracks.empty())
    {
        out += "  \"tracks\": [],\n";
    }
    else
    {
        out += "  \"tracks\": [\n";
        for (std::size_t ti = 0; ti < tracks.size(); ++ti)
        {
            const Track& track = tracks[ti];

            out += "    {\n";
            out += "      \"id\": " + std::to_string (track.id) + ",\n";
            out += "      \"name\": \"" + json::escape (track.name) + "\",\n";
            out += "      \"instrument\": \"" + json::escape (track.instrument) + "\",\n";

            // Omitted when empty, so a project without plugins keeps the v6
            // shape (only schemaVersion differs).
            if (! track.arp.empty())
                out += "      \"arp\": \"" + base64Encode (track.arp) + "\",\n";

            if (! track.midiFx.empty())
                out += "      \"midiFx\": \"" + base64Encode (track.midiFx) + "\",\n";

            if (track.audioTrack)
                out += "      \"audioTrack\": true,\n";

            if (! track.pluginState.empty())
                out += "      \"pluginState\": \"" + base64Encode (track.pluginState)
                     + "\",\n";

            if (track.freeze.has_value())
                out += "      \"freeze\": { \"audio\": " + std::to_string (track.freeze->audio)
                     + ", \"start\": " + std::to_string (track.freeze->start) + " },\n";

            out += std::string ("      \"gainDb\": ") + numberStr (track.gainDb) + ",\n";
            out += std::string ("      \"pan\": ") + numberStr (track.pan) + ",\n";
            out += std::string ("      \"mute\": ") + (track.mute ? "true" : "false") + ",\n";
            out += std::string ("      \"solo\": ") + (track.solo ? "true" : "false") + ",\n";

            // Routing (v15): kind, output track id (0 = master) and the
            // post-fader sends sorted by target.
            out += std::string ("      \"kind\": \"") + trackKindName (track.kind) + "\",\n";
            out += "      \"output\": " + std::to_string (track.output) + ",\n";
            out += "      \"sends\": [";

            for (std::size_t si = 0; si < track.sends.size(); ++si)
            {
                const auto& send = track.sends[si];
                out += std::string (si == 0 ? " " : ", ") + "{ \"target\": "
                     + std::to_string (send.target) + ", \"gain\": " + numberStr (send.gain) + " }";
            }

            out += track.sends.empty() ? "],\n" : " ],\n";

            // Automation lanes (v10).
            writeAutomation (out, track.automationLanes, "      ");

            writeDevices (out, track, "      ");

            // MIDI CC bindings (v20, ADR 0083): controller -> lane parameter.
            out += "      \"midiCC\": [";

            for (std::size_t bi = 0; bi < track.midiCCBindings.size(); ++bi)
            {
                const auto& binding = track.midiCCBindings[bi];
                out += std::string (bi == 0 ? " " : ", ") + "{ \"cc\": "
                     + std::to_string (binding.controller) + ", \"parameter\": \""
                     + json::escape (binding.parameter) + "\" }";
            }

            out += track.midiCCBindings.empty() ? "],\n" : " ],\n";

            const auto& order = track.clipOrder;
            if (order.empty())
            {
                out += "      \"clips\": []\n";
            }
            else
            {
                out += "      \"clips\": [\n";
                for (std::size_t ci = 0; ci < order.size(); ++ci)
                {
                    // Invariant: every id in clipOrder has a clip.
                    const Clip& clip = *project.findClip (order[ci]);
                    writeClip (out, clip);
                    out += (ci + 1 < order.size()) ? ",\n" : "\n";
                }
                out += "      ]\n";
            }

            out += (ti + 1 < tracks.size()) ? "    },\n" : "    }\n";
        }
        out += "  ],\n";
    }

    // Mix snapshots (v21, ADR 0085): the mixer state of every track plus the
    // master fader. Clips, instruments and automation are not captured.
    const auto& snapshots = project.snapshots();

    if (snapshots.empty())
    {
        out += "  \"snapshots\": [],\n";
    }
    else
    {
        out += "  \"snapshots\": [\n";

        for (std::size_t si = 0; si < snapshots.size(); ++si)
        {
            const Snapshot& snapshot = snapshots[si];

            out += "    {\n";
            out += "      \"id\": " + std::to_string (snapshot.id) + ",\n";
            out += "      \"name\": \"" + json::escape (snapshot.name) + "\",\n";
            out += "      \"masterGainDb\": " + numberStr (snapshot.masterGainDb) + ",\n";

            if (snapshot.tracks.empty())
            {
                out += "      \"tracks\": []\n";
            }
            else
            {
                out += "      \"tracks\": [\n";

                for (std::size_t ti = 0; ti < snapshot.tracks.size(); ++ti)
                {
                    const TrackSnapshot& track = snapshot.tracks[ti];

                    out += "        {\n";
                    out += "          \"track\": " + std::to_string (track.track) + ",\n";
                    out += "          \"gainDb\": " + numberStr (track.gainDb) + ",\n";
                    out += "          \"pan\": " + numberStr (track.pan) + ",\n";
                    out += std::string ("          \"mute\": ")
                         + (track.mute ? "true" : "false") + ",\n";
                    out += std::string ("          \"solo\": ")
                         + (track.solo ? "true" : "false") + ",\n";
                    out += "          \"output\": " + std::to_string (track.output) + ",\n";

                    out += "          \"sends\": [";

                    for (std::size_t xi = 0; xi < track.sends.size(); ++xi)
                    {
                        const auto& send = track.sends[xi];
                        out += std::string (xi == 0 ? " " : ", ") + "{ \"target\": "
                             + std::to_string (send.target) + ", \"gain\": "
                             + numberStr (send.gain) + " }";
                    }

                    out += track.sends.empty() ? "],\n" : " ],\n";

                    out += "          \"inserts\": [";

                    for (std::size_t ii = 0; ii < track.inserts.size(); ++ii)
                    {
                        const auto& insert = track.inserts[ii];
                        out += ii == 0 ? "\n" : ",\n";
                        out += "            { \"id\": " + std::to_string (insert.id)
                             + ", \"key\": \"" + json::escape (insert.key)
                             + "\", \"bypass\": " + (insert.bypass ? "true" : "false")
                             + ", \"state\": \"" + base64Encode (insert.state) + "\""
                             + (insert.group != 0 ? ", \"group\": " + std::to_string (insert.group) : std::string())
                             + " }";
                    }

                    out += track.inserts.empty() ? "],\n" : "\n          ],\n";

                    const auto writeSnapshotStrip = [&out] (const char* name,
                                                            const StripDevice& device)
                    {
                        out += std::string ("            \"") + name + "\": { \"on\": "
                             + (device.on ? "true" : "false") + ", \"state\": \""
                             + base64Encode (device.state) + "\" }";
                    };

                    out += "          \"strip\": {\n";
                    writeSnapshotStrip ("eq", track.strip.eq);
                    out += ",\n";
                    writeSnapshotStrip ("comp", track.strip.comp);
                    out += "\n          }\n";
                    out += ti + 1 < snapshot.tracks.size() ? "        },\n" : "        }\n";
                }

                out += "      ]\n";
            }

            out += si + 1 < snapshots.size() ? "    },\n" : "    }\n";
        }

        out += "  ],\n";
    }

    const auto& patterns = project.patterns();

    if (patterns.empty())
    {
        out += "  \"patterns\": [],\n";
    }
    else
    {
        out += "  \"patterns\": [\n";

        for (std::size_t pi = 0; pi < patterns.size(); ++pi)
        {
            writePattern (out, patterns[pi]);
            out += (pi + 1 < patterns.size()) ? ",\n" : "\n";
        }

        out += "  ],\n";
    }

    const auto& audioFiles = project.audioFiles();

    if (audioFiles.empty())
    {
        out += "  \"audioFiles\": [],\n";
    }
    else
    {
        out += "  \"audioFiles\": [\n";

        for (std::size_t ai = 0; ai < audioFiles.size(); ++ai)
        {
            const AudioFile& file = audioFiles[ai];
            out += "    { \"id\": " + std::to_string (file.id)
                 + ", \"path\": \"" + json::escape (file.path) + "\""
                 + ", \"lengthSamples\": " + std::to_string (file.lengthSamples)
                 + ", \"sampleRate\": " + numberStr (file.sampleRate)
                 + ", \"channels\": " + std::to_string (file.channels) + " }";
            out += (ai + 1 < audioFiles.size()) ? ",\n" : "\n";
        }

        out += "  ],\n";
    }

    const auto& markers = project.markers();

    if (markers.empty())
    {
        out += "  \"markers\": []\n";
    }
    else
    {
        out += "  \"markers\": [\n";

        for (std::size_t mi = 0; mi < markers.size(); ++mi)
        {
            const Marker& marker = markers[mi];
            out += "    { \"id\": " + std::to_string (marker.id)
                 + ", \"sample\": " + std::to_string (marker.sample)
                 + ", \"name\": \"" + json::escape (marker.name) + "\" }";
            out += (mi + 1 < markers.size()) ? ",\n" : "\n";
        }

        out += "  ]\n";
    }

    out += "}\n";
    return out;
}

std::optional<Project> deserialise (const std::string& document, std::string& error)
{
    error.clear();

    const auto root = json::parse (document, error);
    if (! root.has_value())
        return std::nullopt;

    if (root->type != json::Type::Object)
    {
        error = "root of document must be an object";
        return std::nullopt;
    }

    // --- schemaVersion gate: 22 is current; older versions get defaults ---
    const json::Value* version = root->find ("schemaVersion");
    if (version == nullptr)
    {
        error = "missing \"schemaVersion\" (expected 1 to 10)";
        return std::nullopt;
    }
    if (version->type != json::Type::Number || ! version->isInteger)
    {
        error = "\"schemaVersion\" must be an integer";
        return std::nullopt;
    }
    if (version->integer < static_cast<std::int64_t> (kOldestReadableVersion)
        || version->integer > static_cast<std::int64_t> (kSchemaVersion))
    {
        error = "unsupported schemaVersion " + std::to_string (version->integer)
              + " (this build reads versions " + std::to_string (kOldestReadableVersion)
              + " to " + std::to_string (kSchemaVersion) + ")";
        return std::nullopt;
    }

    // --- tempo ---
    Project project; // default tempo 120
    const json::Value* tempo = root->find ("tempo");
    if (tempo == nullptr || tempo->type != json::Type::Number)
    {
        error = "missing or invalid \"tempo\"";
        return std::nullopt;
    }
    if (! std::isfinite (tempo->number) || ! (tempo->number > 0.0))
    {
        error = "\"tempo\" must be a positive number";
        return std::nullopt;
    }
    project.tempo_ = tempo->number; // validated above; deserialise is a friend

    // --- sampleRate (v11). Earlier files were written at 48 kHz. ---
    if (version->integer >= 11)
    {
        const json::Value* rate = root->find ("sampleRate");

        if (rate == nullptr || rate->type != json::Type::Number
            || ! project.setSampleRate (rate->number))
        {
            error = "missing or invalid \"sampleRate\"";
            return std::nullopt;
        }
    }

    // --- masterGainDb (v17). Earlier files have a master at unity. ---
    if (version->integer >= 17)
    {
        const json::Value* master = root->find ("masterGainDb");

        if (master == nullptr || master->type != json::Type::Number
            || ! project.setMasterGainDb (master->number))
        {
            error = "missing or invalid \"masterGainDb\"";
            return std::nullopt;
        }
    }

    // --- loop (v13). Earlier files had no saved transport loop. ---
    if (version->integer >= 13)
    {
        const json::Value* loopNode = root->find ("loop");
        LoopRegion loop;

        if (loopNode == nullptr || loopNode->type != json::Type::Object
            || ! readBool (*loopNode, "enabled", "loop", loop.enabled, error)
            || ! readInt (*loopNode, "start", "loop", loop.start, error)
            || ! readInt (*loopNode, "end", "loop", loop.end, error)
            || ! project.setLoopRegion (loop))
        {
            if (error.empty())
                error = "missing or invalid \"loop\"";

            return std::nullopt;
        }
    }

    // --- timeSignature (v2). A v1 file had no meter, so it is 4/4. ---
    const json::Value* timeSignature = root->find ("timeSignature");

    if (timeSignature != nullptr)
    {
        if (timeSignature->type != json::Type::Object)
        {
            error = "\"timeSignature\" must be an object";
            return std::nullopt;
        }

        std::uint64_t numerator = 0;
        std::uint64_t denominator = 0;

        if (! readUint (*timeSignature, "numerator", "timeSignature", numerator, error)
            || ! readUint (*timeSignature, "denominator", "timeSignature", denominator, error))
        {
            return std::nullopt;
        }

        if (numerator > 32 || denominator > 32)
        {
            error = "invalid \"timeSignature\" (numerator 1-32, denominator 1/2/4/8/16/32)";
            return std::nullopt;
        }

        const TimeSignature meter { static_cast<int> (numerator), static_cast<int> (denominator) };

        if (! isValid (meter) || ! project.setTimeSignature (meter))
        {
            error = "invalid \"timeSignature\" (numerator 1-32, denominator 1/2/4/8/16/32)";
            return std::nullopt;
        }
    }
    else if (version->integer >= 2)
    {
        error = "missing \"timeSignature\" (required by schemaVersion 2 and later)";
        return std::nullopt;
    }

    // --- tracks ---
    const json::Value* tracks = nullptr;
    if (! readArray (*root, "tracks", "project", tracks, error))
        return std::nullopt;

    for (std::size_t ti = 0; ti < tracks->array.size(); ++ti)
    {
        const json::Value& trackNode = tracks->array[ti];
        const std::string trackWhere = "track[" + std::to_string (ti) + "]";

        if (trackNode.type != json::Type::Object)
        {
            error = trackWhere + " must be an object";
            return std::nullopt;
        }

        Track track;

        std::uint64_t trackId = 0;
        if (! readUint (trackNode, "id", trackWhere, trackId, error))
            return std::nullopt;
        if (trackId == 0)
        {
            error = "track id must be non-zero in " + trackWhere;
            return std::nullopt;
        }
        track.id = trackId;

        if (! readString (trackNode, "name", trackWhere, track.name, error))
            return std::nullopt;

        // Mixer state arrived in schemaVersion 3. Older files default to a
        // unity, centre, unmuted, unsoloed track.
        if (version->integer >= 3)
        {
            if (! readNumber (trackNode, "gainDb", trackWhere, track.gainDb, error)
                || ! readNumber (trackNode, "pan", trackWhere, track.pan, error)
                || ! readBool (trackNode, "mute", trackWhere, track.mute, error)
                || ! readBool (trackNode, "solo", trackWhere, track.solo, error))
            {
                return std::nullopt;
            }

            if (! isValidTrackGainDb (track.gainDb))
            {
                error = "\"gainDb\" in " + trackWhere + " must be between -60 and +6 dB";
                return std::nullopt;
            }

            if (! isValidTrackPan (track.pan))
            {
                error = "\"pan\" in " + trackWhere + " must be between -1 and +1";
                return std::nullopt;
            }
        }

        // Routing arrived in schemaVersion 15. Older files are normal tracks
        // straight to the master with no sends.
        if (version->integer >= 15)
        {
            std::string kindText;

            if (! readString (trackNode, "kind", trackWhere, kindText, error))
                return std::nullopt;

            const auto kind = trackKindFromName (kindText);

            if (! kind.has_value())
            {
                error = "\"kind\" in " + trackWhere + " must be normal, group or return";
                return std::nullopt;
            }

            track.kind = *kind;

            std::uint64_t output = 0;

            if (! readUint (trackNode, "output", trackWhere, output, error))
                return std::nullopt;

            track.output = output;

            const json::Value* sends = nullptr;

            if (! readArray (trackNode, "sends", trackWhere, sends, error))
                return std::nullopt;

            for (std::size_t si = 0; si < sends->array.size(); ++si)
            {
                const auto& node = sends->array[si];
                const std::string where = trackWhere + " sends[" + std::to_string (si) + "]";

                if (node.type != json::Type::Object)
                {
                    error = where + " must be an object";
                    return std::nullopt;
                }

                Send send;
                std::uint64_t target = 0;

                if (! readUint (node, "target", where, target, error)
                    || ! readNumber (node, "gain", where, send.gain, error))
                    return std::nullopt;

                send.target = target;

                if (! isValidSend (send))
                {
                    error = where + " needs a non-zero target and a gain in (0, "
                          + numberStr (maxSendGain) + "]";
                    return std::nullopt;
                }

                track.sends.push_back (send);
            }

            if (track.kind == TrackKind::returnTrack
                && (track.output != 0 || ! track.sends.empty()))
            {
                error = trackWhere + ": a return track outputs to master and has no sends";
                return std::nullopt;
            }
        }

        // The track instrument arrived in schemaVersion 6; older tracks have none.
        if (version->integer >= 6)
        {
            if (! readString (trackNode, "instrument", trackWhere, track.instrument, error))
                return std::nullopt;

            if (track.instrument.size() > maxInstrumentKeyBytes)
            {
                error = "\"instrument\" in " + trackWhere + " is too long";
                return std::nullopt;
            }
        }

        // Track roles arrived in schemaVersion 24 (ADR 0109) and are optional:
        // only an audio track writes the key. Older files are sorted below,
        // once their clips are known.
        if (version->integer >= 24 && trackNode.find ("audioTrack") != nullptr
            && ! readBool (trackNode, "audioTrack", trackWhere, track.audioTrack, error))
            return std::nullopt;

        // The live arpeggiator arrived in schemaVersion 23 (ADR 0106).
        if (version->integer >= 23)
        {
            std::string encoded;

            if (! readOptionalString (trackNode, "arp", trackWhere, encoded, error))
                return std::nullopt;

            if (! encoded.empty())
            {
                auto decoded = base64Decode (encoded);

                if (! decoded.has_value() || decoded->size() > 256)
                {
                    error = "\"arp\" in " + trackWhere + " is not valid";
                    return std::nullopt;
                }

                track.arp = std::move (*decoded);
            }
        }

        // The live MIDI effect chain arrived in schemaVersion 26 and is
        // optional: only a track with devices writes the key.
        if (version->integer >= 26)
        {
            std::string encoded;

            if (! readOptionalString (trackNode, "midiFx", trackWhere, encoded, error))
                return std::nullopt;

            if (! encoded.empty())
            {
                auto decoded = base64Decode (encoded);

                if (! decoded.has_value() || decoded->size() > maxMidiFxBytes)
                {
                    error = "\"midiFx\" in " + trackWhere + " is not valid";
                    return std::nullopt;
                }

                track.midiFx = std::move (*decoded);
            }
        }

        // Plugin state arrived in schemaVersion 7 and is optional even there:
        // a track without a hosted plugin simply has none.
        if (version->integer >= 7)
        {
            std::string encoded;

            if (! readOptionalString (trackNode, "pluginState", trackWhere, encoded, error))
                return std::nullopt;

            if (! encoded.empty())
            {
                auto decoded = base64Decode (encoded);

                if (! decoded.has_value())
                {
                    error = "\"pluginState\" in " + trackWhere + " is not valid base64";
                    return std::nullopt;
                }

                if (decoded->size() > maxTrackPluginStateBytes)
                {
                    error = "\"pluginState\" in " + trackWhere + " is too large (max "
                          + std::to_string (maxTrackPluginStateBytes) + " bytes)";
                    return std::nullopt;
                }

                track.pluginState = std::move (*decoded);
            }
        }

        // Freeze arrived in schemaVersion 30 (ADR 0125) and is optional: only
        // a frozen track writes it. The pool entry is checked once the pool
        // has been read, below.
        if (version->integer >= 30 && trackNode.find ("freeze") != nullptr)
        {
            const json::Value* freezeNode = nullptr;
            TrackFreeze freeze;
            std::uint64_t audio = 0;

            if (! readObject (trackNode, "freeze", trackWhere, freezeNode, error)
                || ! readUint (*freezeNode, "audio", trackWhere + " freeze", audio, error)
                || ! readInt (*freezeNode, "start", trackWhere + " freeze", freeze.start, error))
                return std::nullopt;

            freeze.audio = audio;

            if (freeze.start < 0 || track.kind != TrackKind::normal)
            {
                error = "\"freeze\" in " + trackWhere + " is not valid";
                return std::nullopt;
            }

            track.freeze = freeze;
        }

        const json::Value* clipArray = nullptr;
        if (! readArray (trackNode, "clips", trackWhere, clipArray, error))
            return std::nullopt;

        if (track.kind != TrackKind::normal
            && (! track.instrument.empty() || ! track.pluginState.empty()
                || ! clipArray->array.empty()))
        {
            error = trackWhere + " is a bus and cannot hold an instrument or clips";
            return std::nullopt;
        }

        for (std::size_t si = 1; si < track.sends.size(); ++si)
            if (track.sends[si - 1].target >= track.sends[si].target)
            {
                error = trackWhere + " sends must be sorted by target without duplicates";
                return std::nullopt;
            }

        // The fixed channel strip arrived in schemaVersion 19 (ADR 0082).
        // Older files have both devices off, so they render as before.
        if (version->integer >= 19 && ! readStrip (trackNode, trackWhere, track.strip, error))
            return std::nullopt;

        // MIDI CC bindings arrived in schemaVersion 20 (ADR 0083). Older
        // files have none, so their tracks behave exactly as before.
        if (version->integer >= 20)
        {
            const json::Value* bindings = nullptr;

            if (! readArray (trackNode, "midiCC", trackWhere, bindings, error))
                return std::nullopt;

            for (std::size_t bi = 0; bi < bindings->array.size(); ++bi)
            {
                const auto& node = bindings->array[bi];
                const std::string where = trackWhere + " midiCC[" + std::to_string (bi) + "]";

                if (node.type != json::Type::Object)
                {
                    error = where + " must be an object";
                    return std::nullopt;
                }

                MidiCCBinding binding;
                std::uint64_t controller = 0;

                if (! readUint (node, "cc", where, controller, error)
                    || ! readString (node, "parameter", where, binding.parameter, error))
                    return std::nullopt;

                if (controller > 127)
                {
                    error = "\"cc\" in " + where + " must be 0..127";
                    return std::nullopt;
                }

                binding.controller = (int) controller;
                track.midiCCBindings.push_back (std::move (binding));
            }

            if (! isValid (track.midiCCBindings))
            {
                error = trackWhere + " midiCC must be sorted by controller with unique "
                        "controllers and parameters";
                return std::nullopt;
            }
        }

        if (! project.addTrack (track))
        {
            error = "duplicate track id " + std::to_string (track.id);
            return std::nullopt;
        }

        for (std::size_t ci = 0; ci < clipArray->array.size(); ++ci)
        {
            const std::string clipWhere = trackWhere + " clip[" + std::to_string (ci) + "]";

            Clip clip;
            if (! readClip (clipArray->array[ci], clipWhere, clip,
                            static_cast<std::uint64_t> (version->integer), error))
                return std::nullopt;

            if (project.findClip (clip.id) != nullptr)
            {
                error = "duplicate clip id " + std::to_string (clip.id);
                return std::nullopt;
            }

            // insertClip re-validates and enforces the non-overlap invariant;
            // every other failure mode was already reported above, so a false
            // here means overlapping clips.
            if (! project.insertClip (track.id, clip))
            {
                error = "clip " + std::to_string (clip.id)
                      + " overlaps another clip on track " + std::to_string (track.id);
                return std::nullopt;
            }
        }

        // Automation lanes arrived in schemaVersion 10.
        if (version->integer >= 10)
        {
            std::vector<std::pair<AutomationLane, std::string>> lanes;

            if (! readAutomation (trackNode, trackWhere, lanes, error))
                return std::nullopt;

            for (auto& [lane, where] : lanes)
                if (! project.addAutomationLane (track.id, std::move (lane)))
                {
                    error = where + " is invalid (parameter, order, range or duplicate)";
                    return std::nullopt;
                }
        }

        // Insert chains arrived in schemaVersion 12.
        if (version->integer >= 12)
        {
            std::vector<Insert> inserts;
            std::vector<InsertGroup> groups;

            if (! readInsertChain (trackNode, trackWhere, version->integer, inserts, groups, error))
                return std::nullopt;

            if (! project.setTrackInsertChain (track.id, std::move (inserts), std::move (groups)))
            {
                error = trackWhere + " inserts are invalid (count, id, key or state size)";
                return std::nullopt;
            }
        }
    }

    // --- master devices (v28, ADR 0123): optional, absent = an empty chain
    // and both strip devices off, which is how every older file loads. ---
    if (version->integer >= 28)
        if (const json::Value* masterNode = root->find ("master"))
        {
            ChannelStrip strip;
            std::vector<Insert> inserts;
            std::vector<InsertGroup> groups;

            if (masterNode->type != json::Type::Object)
            {
                error = "\"master\" must be an object";
                return std::nullopt;
            }

            if (! readStrip (*masterNode, "master", strip, error)
                || ! readInsertChain (*masterNode, "master", version->integer, inserts, groups, error))
                return std::nullopt;

            if (! project.setTrackStrip (masterTrackId, std::move (strip))
                || ! project.setTrackInsertChain (masterTrackId, std::move (inserts), std::move (groups)))
            {
                error = "master devices are invalid (insert id, key or state size)";
                return std::nullopt;
            }

            // The master's own lanes (v29, ADR 0124): optional.
            if (version->integer >= 29 && masterNode->find ("automation") != nullptr)
            {
                std::vector<std::pair<AutomationLane, std::string>> lanes;

                if (! readAutomation (*masterNode, "master", lanes, error))
                    return std::nullopt;

                for (auto& [lane, where] : lanes)
                    if (! project.addAutomationLane (masterTrackId, std::move (lane)))
                    {
                        error = where + " is invalid (parameter, order, range or duplicate)";
                        return std::nullopt;
                    }
            }
        }

    // --- mix snapshots (v21, ADR 0085). v1-v20 files have none. ---
    if (version->integer >= 21)
    {
        const json::Value* snapshotArray = nullptr;

        if (! readArray (*root, "snapshots", "document", snapshotArray, error))
            return std::nullopt;

        std::uint64_t lastSnapshotId = 0;

        for (std::size_t si = 0; si < snapshotArray->array.size(); ++si)
        {
            const auto& node = snapshotArray->array[si];
            const std::string where = "snapshot[" + std::to_string (si) + "]";

            if (node.type != json::Type::Object)
            {
                error = where + " must be an object";
                return std::nullopt;
            }

            Snapshot snapshot;
            std::uint64_t snapshotId = 0;

            if (! readUint (node, "id", where, snapshotId, error)
                || ! readString (node, "name", where, snapshot.name, error)
                || ! readNumber (node, "masterGainDb", where, snapshot.masterGainDb, error))
                return std::nullopt;

            snapshot.id = snapshotId;

            const json::Value* trackArray = nullptr;

            if (! readArray (node, "tracks", where, trackArray, error))
                return std::nullopt;

            for (std::size_t ti = 0; ti < trackArray->array.size(); ++ti)
            {
                const auto& trackNode = trackArray->array[ti];
                const std::string trackWhere = where + " track[" + std::to_string (ti) + "]";

                if (trackNode.type != json::Type::Object)
                {
                    error = trackWhere + " must be an object";
                    return std::nullopt;
                }

                TrackSnapshot track;
                std::uint64_t trackId = 0;
                std::uint64_t output = 0;

                if (! readUint (trackNode, "track", trackWhere, trackId, error)
                    || ! readNumber (trackNode, "gainDb", trackWhere, track.gainDb, error)
                    || ! readNumber (trackNode, "pan", trackWhere, track.pan, error)
                    || ! readBool (trackNode, "mute", trackWhere, track.mute, error)
                    || ! readBool (trackNode, "solo", trackWhere, track.solo, error)
                    || ! readUint (trackNode, "output", trackWhere, output, error))
                    return std::nullopt;

                track.track = trackId;
                track.output = output;

                const json::Value* sends = nullptr;

                if (! readArray (trackNode, "sends", trackWhere, sends, error))
                    return std::nullopt;

                for (std::size_t xi = 0; xi < sends->array.size(); ++xi)
                {
                    const auto& sendNode = sends->array[xi];
                    const std::string sendWhere = trackWhere + " sends[" + std::to_string (xi) + "]";

                    if (sendNode.type != json::Type::Object)
                    {
                        error = sendWhere + " must be an object";
                        return std::nullopt;
                    }

                    Send send;
                    std::uint64_t target = 0;

                    if (! readUint (sendNode, "target", sendWhere, target, error)
                        || ! readNumber (sendNode, "gain", sendWhere, send.gain, error))
                        return std::nullopt;

                    send.target = target;

                    if (! isValidSend (send))
                    {
                        error = sendWhere + " needs a non-zero target and a gain in (0, "
                              + numberStr (maxSendGain) + "]";
                        return std::nullopt;
                    }

                    track.sends.push_back (send);
                }

                const json::Value* inserts = nullptr;

                if (! readArray (trackNode, "inserts", trackWhere, inserts, error))
                    return std::nullopt;

                for (std::size_t ii = 0; ii < inserts->array.size(); ++ii)
                {
                    const auto& insertNode = inserts->array[ii];
                    const std::string insertWhere =
                        trackWhere + " inserts[" + std::to_string (ii) + "]";

                    if (insertNode.type != json::Type::Object)
                    {
                        error = insertWhere + " must be an object";
                        return std::nullopt;
                    }

                    Insert insert;
                    std::string encoded;

                    if (! readUint (insertNode, "id", insertWhere, insert.id, error)
                        || ! readString (insertNode, "key", insertWhere, insert.key, error)
                        || ! readBool (insertNode, "bypass", insertWhere, insert.bypass, error)
                        || ! readString (insertNode, "state", insertWhere, encoded, error))
                        return std::nullopt;

                    auto decoded = encoded.empty() ? std::optional<std::string> (std::string())
                                                   : base64Decode (encoded);

                    if (! decoded.has_value())
                    {
                        error = "\"state\" in " + insertWhere + " is not valid base64";
                        return std::nullopt;
                    }

                    if (insert.key.empty() || insert.key.size() > maxInstrumentKeyBytes)
                    {
                        error = "\"key\" in " + insertWhere + " is empty or too long";
                        return std::nullopt;
                    }

                    if (decoded->size() > maxTrackPluginStateBytes)
                    {
                        error = "\"state\" in " + insertWhere + " is too large (max "
                              + std::to_string (maxTrackPluginStateBytes) + " bytes)";
                        return std::nullopt;
                    }

                    insert.state = std::move (*decoded);

                    if (version->integer >= 27 && insertNode.find ("group") != nullptr)
                    {
                        std::uint64_t group = 0;

                        if (! readUint (insertNode, "group", insertWhere, group, error) || group > 0xffffffffull)
                        {
                            error = "\"group\" in " + insertWhere + " is not valid";
                            return std::nullopt;
                        }

                        insert.group = (std::uint32_t) group;
                    }

                    track.inserts.push_back (std::move (insert));
                }

                const json::Value* stripNode = nullptr;

                if (! readObject (trackNode, "strip", trackWhere, stripNode, error))
                    return std::nullopt;

                for (const auto slot : { StripSlot::eq, StripSlot::comp })
                {
                    const char* name = slot == StripSlot::eq ? "eq" : "comp";
                    const json::Value* deviceNode = nullptr;
                    const std::string stripWhere = trackWhere + " strip." + name;

                    if (! readObject (*stripNode, name, trackWhere, deviceNode, error))
                        return std::nullopt;

                    StripDevice& device = track.strip.device (slot);
                    std::string encoded;

                    if (! readBool (*deviceNode, "on", stripWhere, device.on, error)
                        || ! readString (*deviceNode, "state", stripWhere, encoded, error))
                        return std::nullopt;

                    auto decoded = encoded.empty()
                                       ? std::optional<std::string> (std::string())
                                       : base64Decode (encoded);

                    if (! decoded.has_value())
                    {
                        error = "\"state\" in " + stripWhere + " is not valid base64";
                        return std::nullopt;
                    }

                    if (decoded->size() > maxStripStateBytes)
                    {
                        error = "\"state\" in " + stripWhere + " is too large (max "
                              + std::to_string (maxStripStateBytes) + " bytes)";
                        return std::nullopt;
                    }

                    device.state = std::move (*decoded);
                }

                snapshot.tracks.push_back (std::move (track));
            }

            if (! isValid (snapshot))
            {
                error = where + " is invalid (id, name, gain, track order, sends, "
                                "inserts or strip state)";
                return std::nullopt;
            }

            // The writer emits snapshots in id order; a document that does not
            // keeps two meanings for "the first snapshot".
            if (snapshot.id <= lastSnapshotId)
            {
                error = "snapshots must be sorted by id without duplicates";
                return std::nullopt;
            }

            lastSnapshotId = snapshot.id;

            if (! project.addSnapshot (std::move (snapshot)))
            {
                error = where + " has a duplicate name, or there are more than "
                      + std::to_string (maxSnapshots) + " snapshots";
                return std::nullopt;
            }
        }
    }

    // --- patterns (v6). v1-v5 files have none. Clips may still reference
    // ids that are not patterns (pre-v6 content banks); resolving content is
    // the application's job, not the document's. ---
    if (version->integer >= 6)
    {
        const json::Value* patternArray = nullptr;

        if (! readArray (*root, "patterns", "document", patternArray, error))
            return std::nullopt;

        for (std::size_t pi = 0; pi < patternArray->array.size(); ++pi)
        {
            const json::Value& node = patternArray->array[pi];
            const std::string where = "pattern[" + std::to_string (pi) + "]";

            if (node.type != json::Type::Object)
            {
                error = where + " must be an object";
                return std::nullopt;
            }

            Pattern pattern;
            const json::Value* notes = nullptr;

            if (! readUint (node, "id", where, pattern.id, error)
                || ! readNumber (node, "lengthBeats", where, pattern.lengthBeats, error)
                || ! readArray (node, "notes", where, notes, error))
            {
                return std::nullopt;
            }

            if (notes->array.size() > maxPatternNotes)
            {
                error = where + " has too many notes";
                return std::nullopt;
            }

            pattern.notes.reserve (notes->array.size());

            for (std::size_t ni = 0; ni < notes->array.size(); ++ni)
            {
                const json::Value& entry = notes->array[ni];
                const std::string noteWhere = where + " note[" + std::to_string (ni) + "]";

                const bool shapeOk = entry.type == json::Type::Array
                    && entry.array.size() == 4
                    && std::all_of (entry.array.begin(), entry.array.end(),
                                    [] (const json::Value& v)
                                    {
                                        return v.type == json::Type::Number
                                            && std::isfinite (v.number);
                                    })
                    && entry.array[2].isInteger;

                if (! shapeOk)
                {
                    error = noteWhere + " must be [beat, length, pitch, velocity]";
                    return std::nullopt;
                }

                Note note;
                note.beat = entry.array[0].number;
                note.length = entry.array[1].number;
                note.pitch = entry.array[2].integer < 0 || entry.array[2].integer > 127
                                 ? -1 : (int) entry.array[2].integer;
                note.velocity = (float) entry.array[3].number;

                if (! isValid (note) || note.beat >= pattern.lengthBeats)
                {
                    error = noteWhere + " is out of range";
                    return std::nullopt;
                }

                pattern.notes.push_back (note);
            }

            if (! project.addPattern (std::move (pattern)))
            {
                error = where + " has an invalid or duplicate id or length";
                return std::nullopt;
            }
        }
    }

    // --- audio pool (v8). v1-v7 files have none. Like patterns, clips may
    // reference entries that do not resolve; the application decides. ---
    if (version->integer >= 8)
    {
        const json::Value* audioArray = nullptr;

        if (! readArray (*root, "audioFiles", "document", audioArray, error))
            return std::nullopt;

        for (std::size_t ai = 0; ai < audioArray->array.size(); ++ai)
        {
            const json::Value& node = audioArray->array[ai];
            const std::string where = "audioFile[" + std::to_string (ai) + "]";

            if (node.type != json::Type::Object)
            {
                error = where + " must be an object";
                return std::nullopt;
            }

            AudioFile file;
            std::uint64_t channels = 0;

            if (! readUint (node, "id", where, file.id, error)
                || ! readString (node, "path", where, file.path, error)
                || ! readInt (node, "lengthSamples", where, file.lengthSamples, error)
                || ! readNumber (node, "sampleRate", where, file.sampleRate, error)
                || ! readUint (node, "channels", where, channels, error))
            {
                return std::nullopt;
            }

            file.channels = channels > 64 ? 0 : (int) channels;

            if (! project.addAudioFile (std::move (file)))
            {
                error = where + " is invalid or has a duplicate id";
                return std::nullopt;
            }
        }
    }

    // --- markers (v5). v1-v4 files default to no markers. ---
    if (version->integer >= 5)
    {
        const json::Value* markerArray = nullptr;

        if (! readArray (*root, "markers", "document", markerArray, error))
            return std::nullopt;

        for (std::size_t mi = 0; mi < markerArray->array.size(); ++mi)
        {
            const json::Value& node = markerArray->array[mi];
            const std::string where = "marker[" + std::to_string (mi) + "]";

            if (node.type != json::Type::Object)
            {
                error = where + " must be an object";
                return std::nullopt;
            }

            std::uint64_t id = 0;
            std::int64_t sample = 0;
            std::string name;

            if (! readUint (node, "id", where, id, error)
                || ! readInt (node, "sample", where, sample, error)
                || ! readString (node, "name", where, name, error))
            {
                return std::nullopt;
            }

            if (sample < 0)
            {
                error = where + " has a negative sample";
                return std::nullopt;
            }

            Marker marker { id, sample, std::move (name) };

            if (! project.addMarker (std::move (marker)))
            {
                error = where + " has an invalid or duplicate id";
                return std::nullopt;
            }
        }
    }

    if (! project.routingIsValid())
    {
        error = "invalid routing (output must name a group, sends a return track, no cycles)";
        return std::nullopt;
    }

    for (const auto& track : project.tracks_)
        if (track.freeze.has_value() && project.findAudioFile (track.freeze->audio) == nullptr)
        {
            error = "track " + std::to_string (track.id) + " freeze names a missing audio file";
            return std::nullopt;
        }

    if (version->integer < 24)
        for (auto& track : project.tracks_)
        {
            if (track.kind != TrackKind::normal || ! track.instrument.empty())
                continue;

            bool holdsAudio = track.name.rfind ("Audio", 0) == 0;

            for (const auto clipId : track.clipOrder)
                if (const auto* clip = project.findClip (clipId);
                    clip != nullptr && clip->content.kind == ContentKind::Audio)
                    holdsAudio = true;

            track.audioTrack = holdsAudio;
        }

    return project;
}

} // namespace phree::model
