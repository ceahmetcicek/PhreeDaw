#pragma once

#include <juce_core/juce_core.h>

namespace phree::m3
{

/**
    The rates Media Foundation's MP3 encoder accepts here. A wanted rate that
    is a multiple of 44100 becomes 44100 (88.2 and 176.4 kHz included);
    everything else becomes 48000.

    Export keeps working at the device rate and only converts the file, so the
    caller resamples to this rate before handing the samples over (ADR 0091).
*/
[[nodiscard]] int mp3SampleRate (int wanted) noexcept;

/// The bitrate the encoder is asked for; anything else becomes 320 kbps.
[[nodiscard]] int mp3Bitrate (int kbps) noexcept;

/**
    Encodes stereo float audio as MP3 through Media Foundation's built-in
    encoder (an IMFSinkWriter created from the file URL, fed 16-bit PCM).

    `left` and `right` hold `frames` samples each at `sampleRate`; `kbps` is
    the target bitrate. Returns an empty string on success, otherwise a
    readable error, and leaves no file behind when it fails — including a
    Windows N edition whose Media Feature Pack (and so the MP3 encoder) is
    missing.

    Message thread only: it starts Media Foundation and COM, allocates and
    writes a file. Never call it from the audio thread.
*/
[[nodiscard]] juce::String writeMp3 (const juce::File& file,
                                     const float* left, const float* right,
                                     int frames, int sampleRate, int kbps);

} // namespace phree::m3
