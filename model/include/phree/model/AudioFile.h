#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace phree::model
{

using AudioFileId = std::uint64_t;

/**
    One entry of the project's audio pool (ADR 0031). Audio clips reference it
    through ContentRef { Audio, id }; the samples themselves stay in the file
    on disk. The app stores a project-relative path for user audio (ADR 0104),
    and accepts absolute paths from older projects.

    `lengthSamples`, `sampleRate` and `channels` describe the file as it was
    when it was imported, at the file's own rate. They let the timeline lay a
    clip out before (or without) reading the audio, and let the app notice
    that a file changed or went missing.
*/
struct AudioFile
{
    AudioFileId id = 0;
    std::string path;            // absolute or project-relative, UTF-8
    std::int64_t lengthSamples = 0;
    double sampleRate = 48000.0;
    int channels = 2;

    friend bool operator== (const AudioFile&, const AudioFile&) = default;
};

inline constexpr std::size_t maxAudioPathBytes = 4096;

/// id != 0, path non-empty and at most maxAudioPathBytes, lengthSamples > 0,
/// sampleRate finite in [1000, 768000], channels 1..32.
[[nodiscard]] bool isValid (const AudioFile&) noexcept;

} // namespace phree::model
