#pragma once

#include "ArrangementPlayer.h"

#include <phree/model/Project.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <map>
#include <optional>
#include <vector>

namespace phree::m3
{

/**
    Decoded audio for the project's audio pool (ADR 0031). Message thread.

    Files are decoded whole into memory and converted to the engine sample
    rate once (Lagrange interpolation), so the audio thread only ever reads
    ready, immutable buffers. Each entry also keeps a peak overview for the
    timeline waveform. Entries are decoded on demand by sync() and dropped when
    they leave the pool.
*/
class AudioPool
{
public:
    /// One peak (max |sample| over both channels) per this many engine samples.
    static constexpr int samplesPerPeak = 256;

    /// Left/right peak overviews of a decoded entry. `right` is empty when
    /// the source file is mono, so the caller can choose one centred envelope
    /// or two channel envelopes without re-reading the model.
    struct StereoPeaks
    {
        std::vector<float> left;
        std::vector<float> right;
    };

    AudioPool();

    /// Reads a file's header: the pool entry it would become (id 0, caller
    /// assigns). Nullopt with `error` for unreadable/unsupported files.
    [[nodiscard]] std::optional<model::AudioFile> probe (const juce::File&,
                                                         juce::String& error);

    /// Decodes every pool entry that is not loaded at `sampleRate` yet, and
    /// forgets entries no longer in the pool. A relative entry path resolves
    /// against `projectFile`'s folder (ADR 0104). Returns the names of files
    /// that could not be read (missing/changed), empty when all are available.
    juce::StringArray sync (const model::Project&, double sampleRate,
                            const juce::File& projectFile = {});

    /// What ArrangementPlayer::build() takes.
    [[nodiscard]] const ArrangementPlayer::AudioBank& bank() const noexcept { return bank_; }

    /// Warped renders for the clips that ask for one (ADR 0046). Rebuilt by
    /// sync() from the project's tempo and each clip's originalBpm; entries
    /// that are no longer needed are dropped so memory tracks the project.
    [[nodiscard]] const WarpBank& warpBank() const noexcept { return warps_; }

    /// Combined peak overview (max of both channels) of a decoded entry, for
    /// thumbnails. Null when the entry is not loaded.
    [[nodiscard]] const std::vector<float>* peaks (model::AudioFileId) const noexcept;

    /// Per-channel overview of a decoded entry. `right` is empty for mono.
    [[nodiscard]] const StereoPeaks* stereoPeaks (model::AudioFileId) const noexcept;

    /// The first `maxSeconds` of a file at `sampleRate`, for browser preview.
    /// Null when unreadable. Not cached.
    [[nodiscard]] std::shared_ptr<const dsp::SampleBuffer> decodePreview (
        const juce::File&, double sampleRate, double maxSeconds);

    /// "wav;aif;aiff;flac;..." style list of readable extensions (lower case,
    /// with the dot), for drop targets and file choosers.
    [[nodiscard]] juce::StringArray extensions() const;

private:
    struct Entry
    {
        std::string path;
        double sampleRate = 0.0;
        StereoPeaks stereo;
        std::vector<float> peaks;   // combined, for thumbnails
    };

    void syncWarps (const model::Project&, double sampleRate);

    juce::AudioFormatManager formats_;
    ArrangementPlayer::AudioBank bank_;
    WarpBank warps_;
    std::map<model::AudioFileId, Entry> entries_;
};

} // namespace phree::m3
