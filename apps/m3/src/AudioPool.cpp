#include "AudioPool.h"
#include "ProjectMedia.h"

#include <algorithm>
#include <cmath>

namespace phree::m3
{

AudioPool::AudioPool()
{
    formats_.registerBasicFormats();
}

std::optional<model::AudioFile> AudioPool::probe (const juce::File& file, juce::String& error)
{
    error.clear();
    std::unique_ptr<juce::AudioFormatReader> reader (formats_.createReaderFor (file));

    if (reader == nullptr)
    {
        error = file.getFileName() + ": unsupported or unreadable audio file";
        return std::nullopt;
    }

    model::AudioFile entry;
    entry.path = file.getFullPathName().toStdString();
    entry.lengthSamples = (std::int64_t) reader->lengthInSamples;
    entry.sampleRate = reader->sampleRate;
    entry.channels = (int) reader->numChannels;

    if (! model::isValid (model::AudioFile { 1, entry.path, entry.lengthSamples,
                                             entry.sampleRate, entry.channels }))
    {
        error = file.getFileName() + ": empty or unsupported audio format";
        return std::nullopt;
    }

    return entry;
}

namespace
{
    /// Whole-file decode to stereo float at `targetRate`.
    std::shared_ptr<dsp::SampleBuffer> decode (juce::AudioFormatReader& reader, double targetRate,
                                               double maxSeconds = 0.0)
    {
        auto frames = reader.lengthInSamples;

        if (maxSeconds > 0.0)
            frames = std::min<juce::int64> (frames, (juce::int64) (maxSeconds * reader.sampleRate));

        const auto length = (int) std::min<juce::int64> (frames,
                                                         std::numeric_limits<int>::max() / 2);
        juce::AudioBuffer<float> source (2, std::max (1, length));
        source.clear();
        reader.read (&source, 0, length, 0, true, true);   // mono fills both sides

        auto buffer = std::make_shared<dsp::SampleBuffer>();
        buffer->sampleRate = targetRate;

        const double ratio = reader.sampleRate / targetRate;   // source samples per output sample

        if (std::abs (ratio - 1.0) < 1.0e-9)
        {
            buffer->left.assign (source.getReadPointer (0), source.getReadPointer (0) + length);
            buffer->right.assign (source.getReadPointer (1), source.getReadPointer (1) + length);
            return buffer;
        }

        const auto outLength = (int) std::floor ((double) length / ratio);
        buffer->left.resize ((std::size_t) std::max (0, outLength));
        buffer->right.resize ((std::size_t) std::max (0, outLength));

        for (int channel = 0; channel < 2; ++channel)
        {
            juce::LagrangeInterpolator interpolator;
            auto& out = channel == 0 ? buffer->left : buffer->right;
            interpolator.process (ratio, source.getReadPointer (channel), out.data(), outLength,
                                  length, 0);
        }

        return buffer;
    }

    AudioPool::StereoPeaks peaksOf (const dsp::SampleBuffer& buffer, int samplesPerPeak)
    {
        AudioPool::StereoPeaks peaks;
        const auto n = buffer.numSamples();
        const auto count = (std::size_t) (n / samplesPerPeak + 1);
        peaks.left.reserve (count);
        peaks.right.reserve (count);

        for (std::int64_t i = 0; i < n; i += samplesPerPeak)
        {
            float left = 0.0f;
            float right = 0.0f;
            const auto end = std::min<std::int64_t> (n, i + samplesPerPeak);

            for (auto j = i; j < end; ++j)
            {
                left = std::max (left, std::abs (buffer.left[(std::size_t) j]));
                right = std::max (right, std::abs (buffer.right[(std::size_t) j]));
            }

            peaks.left.push_back (std::min (left, 1.0f));
            peaks.right.push_back (std::min (right, 1.0f));
        }

        return peaks;
    }

    std::vector<float> mergedPeaks (const std::vector<float>& left,
                                    const std::vector<float>& right)
    {
        if (right.size() != left.size())
            return left;

        std::vector<float> peaks (left.size());

        for (std::size_t i = 0; i < peaks.size(); ++i)
            peaks[i] = std::max (left[i], right[i]);

        return peaks;
    }

    std::vector<float> mergedPeaks (const AudioPool::StereoPeaks& stereo)
    {
        return mergedPeaks (stereo.left, stereo.right);
    }
} // namespace

juce::StringArray AudioPool::sync (const model::Project& project, double sampleRate,
                                   const juce::File& projectFile)
{
    juce::StringArray missing;

    // Forget entries that left the pool (or whose path changed).
    for (auto it = entries_.begin(); it != entries_.end();)
    {
        const auto* file = project.findAudioFile (it->first);

        if (file == nullptr || file->path != it->second.path)
        {
            bank_.erase (it->first);
            it = entries_.erase (it);
        }
        else
        {
            ++it;
        }
    }

    for (const auto& file : project.audioFiles())
    {
        if (const auto it = entries_.find (file.id);
            it != entries_.end() && std::abs (it->second.sampleRate - sampleRate) < 1.0e-6)
            continue;

        const auto stored = juce::String::fromUTF8 (file.path.c_str());
        const auto source = projectFile == juce::File() ? juce::File (stored)
                                                        : resolveProjectPath (projectFile, stored);
        std::unique_ptr<juce::AudioFormatReader> reader (formats_.createReaderFor (source));

        if (reader == nullptr)
        {
            missing.add (source.getFileName());
            bank_.erase (file.id);
            entries_.erase (file.id);
            continue;
        }

        auto buffer = decode (*reader, sampleRate);
        Entry entry;
        entry.path = file.path;
        entry.sampleRate = sampleRate;
        entry.stereo = peaksOf (*buffer, samplesPerPeak);

        // The decoder always produces two sides (mono fills both), so the
        // source file's channel count is what says whether this is mono.
        if (file.channels <= 1)
            entry.stereo.right.clear();

        entry.peaks = mergedPeaks (entry.stereo);
        entries_[file.id] = std::move (entry);
        bank_[file.id] = std::move (buffer);
    }

    syncWarps (project, sampleRate);
    return missing;
}

void AudioPool::syncWarps (const model::Project& project, double sampleRate)
{
    WarpBank wanted;

    for (const auto& track : project.tracks())
        for (const auto clipId : track.clipOrder)
        {
            const auto* clip = project.findClip (clipId);

            if (clip == nullptr)
                continue;

            const auto key = warpKeyFor (*clip, project.tempo());

            if (! key.has_value())
                continue;

            if (const auto cached = warps_.find (*key); cached != warps_.end())
            {
                wanted.emplace (*key, cached->second);
                continue;
            }

            const auto plain = bank_.find (key->file);

            if (plain == bank_.end())
                continue;   // file missing: the clip is silent anyway

            const double ratio = clip->warp.enabled ? warpRatio (*clip, project.tempo()) : 1.0;

            const std::vector<model::WarpMarker> markers = clip->warp.enabled
                ? clip->warp.markers : std::vector<model::WarpMarker> {};

            if (auto stretched = warpBuffer (*plain->second, ratio, sampleRate,
                                             clip->warp.transpose, markers))
            {
                WarpEntry entry;
                entry.buffer = std::move (stretched);
                auto stereo = peaksOf (*entry.buffer, samplesPerPeak);

                if (const auto* sourceFile = project.findAudioFile (key->file);
                    sourceFile != nullptr && sourceFile->channels <= 1)
                    stereo.right.clear();

                entry.leftPeaks = std::move (stereo.left);
                entry.rightPeaks = std::move (stereo.right);
                entry.peaks = mergedPeaks (entry.leftPeaks, entry.rightPeaks);
                wanted.emplace (*key, std::move (entry));
            }
        }

    warps_ = std::move (wanted);
}

std::shared_ptr<const dsp::SampleBuffer> AudioPool::decodePreview (const juce::File& file,
                                                                   double sampleRate,
                                                                   double maxSeconds)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats_.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return nullptr;

    return decode (*reader, sampleRate, maxSeconds);
}

const std::vector<float>* AudioPool::peaks (model::AudioFileId id) const noexcept
{
    const auto it = entries_.find (id);
    return it == entries_.end() ? nullptr : &it->second.peaks;
}

const AudioPool::StereoPeaks* AudioPool::stereoPeaks (model::AudioFileId id) const noexcept
{
    const auto it = entries_.find (id);
    return it == entries_.end() ? nullptr : &it->second.stereo;
}

juce::StringArray AudioPool::extensions() const
{
    juce::StringArray result;

    for (auto* format : formats_)
        for (const auto& ext : format->getFileExtensions())
            result.addIfNotAlreadyThere (ext.toLowerCase());

    return result;
}

} // namespace phree::m3
