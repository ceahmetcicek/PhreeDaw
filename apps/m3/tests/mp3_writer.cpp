// MP3 export (Media Foundation): the encoder round-trips a tone, keeps the two
// supported rates, honours the bitrate and leaves nothing behind on failure.

#define NOMINMAX 1

#include "Mp3Writer.h"

#include "Test.h"

#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

using namespace phree::m3;

namespace
{
    constexpr double kPi = 3.14159265358979323846;

    /// A file that deletes itself, so a failed REQUIRE never leaves litter.
    struct Scratch
    {
        juce::File file;

        explicit Scratch (const char* label)
        {
            file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile (juce::String ("phreedaw-mp3-") + label + "-"
                                      + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30))
                                      + ".mp3");
            file.deleteFile();
        }

        ~Scratch() { file.deleteFile(); }
    };

    struct Decoded
    {
        bool ok = false;
        int rate = 0;
        int channels = 0;
        std::vector<float> left, right;

        [[nodiscard]] double seconds() const
        {
            return rate > 0 ? (double) left.size() / (double) rate : 0.0;
        }
    };

    [[nodiscard]] juce::String fullPath (const juce::File& file)
    {
        return file.getFullPathName();
    }

    /// Decodes through an IMFSourceReader into PCM, the same way a player would.
    Decoded decodeMp3 (const juce::File& file)
    {
        Decoded decoded;

        const HRESULT comResult = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
        const bool comOwned = SUCCEEDED (comResult);
        const bool mfStarted = SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_LITE));

        const auto finish = [comOwned, mfStarted] (Decoded result)
        {
            if (mfStarted)
                MFShutdown();

            if (comOwned)
                CoUninitialize();

            return result;
        };

        if (! mfStarted)
            return finish (decoded);

        IMFSourceReader* reader = nullptr;

        if (FAILED (MFCreateSourceReaderFromURL (fullPath (file).toWideCharPointer(), nullptr, &reader)))
            return finish (decoded);

        IMFMediaType* native = nullptr;

        if (SUCCEEDED (reader->GetNativeMediaType (MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &native)))
        {
            UINT32 value = 0;

            if (SUCCEEDED (native->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &value)))
                decoded.rate = (int) value;

            if (SUCCEEDED (native->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &value)))
                decoded.channels = (int) value;

            native->Release();
        }

        if (decoded.rate <= 0 || decoded.channels <= 0)
        {
            reader->Release();
            return finish (decoded);
        }

        IMFMediaType* pcm = nullptr;
        HRESULT hr = MFCreateMediaType (&pcm);

        if (SUCCEEDED (hr))
        {
            pcm->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            pcm->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM);
            pcm->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
            pcm->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) decoded.rate);
            pcm->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            hr = reader->SetCurrentMediaType (MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, pcm);
            pcm->Release();
        }

        while (SUCCEEDED (hr))
        {
            DWORD flags = 0;
            LONGLONG timestamp = 0;
            IMFSample* sample = nullptr;

            hr = reader->ReadSample (MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags,
                                     &timestamp, &sample);

            if (FAILED (hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
            {
                if (sample != nullptr)
                    sample->Release();

                break;
            }

            if (sample == nullptr)
                continue;

            IMFMediaBuffer* buffer = nullptr;

            if (SUCCEEDED (sample->ConvertToContiguousBuffer (&buffer)))
            {
                BYTE* data = nullptr;
                DWORD length = 0;

                if (SUCCEEDED (buffer->Lock (&data, nullptr, &length)))
                {
                    const auto* pcmData = reinterpret_cast<const short*> (data);
                    const int frames = (int) (length / 4);

                    for (int i = 0; i < frames; ++i)
                    {
                        decoded.left.push_back ((float) pcmData[(std::size_t) i * 2] / 32768.0f);
                        decoded.right.push_back ((float) pcmData[(std::size_t) i * 2 + 1] / 32768.0f);
                    }

                    buffer->Unlock();
                }

                buffer->Release();
            }

            sample->Release();
        }

        reader->Release();
        decoded.ok = ! decoded.left.empty();
        return finish (decoded);
    }

    [[nodiscard]] std::vector<float> sine (int frames, int rate, double hz, float level)
    {
        std::vector<float> samples ((std::size_t) frames);

        for (int i = 0; i < frames; ++i)
            samples[(std::size_t) i] = level * (float) std::sin (2.0 * kPi * hz * (double) i / (double) rate);

        return samples;
    }

    [[nodiscard]] double rms (const std::vector<float>& samples)
    {
        if (samples.empty())
            return 0.0;

        double sum = 0.0;

        for (const float value : samples)
            sum += (double) value * (double) value;

        return std::sqrt (sum / (double) samples.size());
    }

    /// Normalised energy at one frequency: the peak of this over a range is the
    /// tone, which is what "dominant frequency" means for a decoded MP3.
    [[nodiscard]] double goertzel (const std::vector<float>& samples, int rate, double hz)
    {
        const double w = 2.0 * kPi * hz / (double) rate;
        const double c = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0;

        for (const float value : samples)
        {
            const double s0 = (double) value + c * s1 - s2;
            s2 = s1;
            s1 = s0;
        }

        return s1 * s1 + s2 * s2 - c * s1 * s2;
    }

    [[nodiscard]] double dominantFrequency (const std::vector<float>& samples, int rate)
    {
        double best = 0.0;
        double bestHz = 0.0;

        for (double hz = 380.0; hz <= 500.0; hz += 2.0)
        {
            const double energy = goertzel (samples, rate, hz);

            if (energy > best)
            {
                best = energy;
                bestHz = hz;
            }
        }

        return bestHz;
    }
}

PHREE_TEST (mp3_round_trips_a_tone_at_48k_320)
{
    Scratch scratch ("tone");
    const int rate = 48000;
    const int frames = rate * 2;   // 2 seconds

    const auto left = sine (frames, rate, 440.0, 0.5f);
    const auto right = left;

    const auto error = writeMp3 (scratch.file, left.data(), right.data(), frames, rate, 320);
    REQUIRE_MSG (error.isEmpty(), error);
    REQUIRE (scratch.file.existsAsFile());

    const auto decoded = decodeMp3 (scratch.file);
    REQUIRE_MSG (decoded.ok, "the encoded file did not decode");
    REQUIRE_EQ (decoded.rate, 48000);
    REQUIRE_EQ (decoded.channels, 2);

    // Encoder delay and padding add at most a frame or two.
    REQUIRE (std::abs (decoded.seconds() - 2.0) < 0.1);

    const auto hz = dominantFrequency (decoded.left, decoded.rate);
    REQUIRE_MSG (std::abs (hz - 440.0) <= 4.0, "dominant frequency was " + std::to_string (hz));

    const double inputRms = rms (left);
    const double outputRms = rms (decoded.left);
    REQUIRE (inputRms > 0.0);
    REQUIRE (outputRms > 0.0);

    const double dB = 20.0 * std::log10 (outputRms / inputRms);
    REQUIRE_MSG (std::abs (dB) <= 2.0, "RMS difference was " + std::to_string (dB) + " dB");
}

PHREE_TEST (mp3_128_kbps_writes_a_clearly_smaller_file)
{
    Scratch high ("bitrate-high");
    Scratch low ("bitrate-low");
    const int rate = 48000;
    const int frames = rate;   // 1 second

    const auto samples = sine (frames, rate, 440.0, 0.5f);

    REQUIRE (writeMp3 (high.file, samples.data(), samples.data(), frames, rate, 320).isEmpty());
    REQUIRE (writeMp3 (low.file, samples.data(), samples.data(), frames, rate, 128).isEmpty());

    REQUIRE (high.file.existsAsFile());
    REQUIRE (low.file.existsAsFile());
    REQUIRE (low.file.getSize() > 0);
    REQUIRE (low.file.getSize() < high.file.getSize() * 7 / 10);

    REQUIRE (decodeMp3 (low.file).ok);
}

PHREE_TEST (mp3_maps_requested_rates_to_the_two_supported_ones)
{
    REQUIRE_EQ (mp3SampleRate (44100), 44100);
    REQUIRE_EQ (mp3SampleRate (48000), 48000);
    REQUIRE_EQ (mp3SampleRate (88200), 44100);
    REQUIRE_EQ (mp3SampleRate (96000), 48000);
    REQUIRE_EQ (mp3SampleRate (176400), 44100);
    REQUIRE_EQ (mp3SampleRate (192000), 48000);
    REQUIRE_EQ (mp3SampleRate (0), 48000);

    Scratch high ("rate-96k");
    const int frames = 44100;   // the caller resampled: frames at the target rate
    const auto samples = sine (frames, 48000, 440.0, 0.5f);

    REQUIRE (writeMp3 (high.file, samples.data(), samples.data(), frames, 96000, 192).isEmpty());

    const auto decoded = decodeMp3 (high.file);
    REQUIRE (decoded.ok);
    REQUIRE_EQ (decoded.rate, 48000);

    Scratch low ("rate-88200");
    const auto lowSamples = sine (22050, 44100, 440.0, 0.5f);
    REQUIRE (writeMp3 (low.file, lowSamples.data(), lowSamples.data(), 22050, 88200, 192).isEmpty());

    const auto lowDecoded = decodeMp3 (low.file);
    REQUIRE (lowDecoded.ok);
    REQUIRE_EQ (lowDecoded.rate, 44100);
}

PHREE_TEST (mp3_unwritable_path_reports_an_error_and_writes_nothing)
{
    Scratch scratch ("unwritable");

    // The parent "directory" is a regular file, so no file can be created there.
    scratch.file.replaceWithText ("not a directory");
    const auto blocked = scratch.file.getChildFile ("sub").getChildFile ("export.mp3");

    const auto samples = sine (480, 48000, 440.0, 0.5f);
    const auto error = writeMp3 (blocked, samples.data(), samples.data(),
                                 (int) samples.size(), 48000, 320);
    REQUIRE (error.isNotEmpty());
    REQUIRE (! blocked.existsAsFile());
    REQUIRE (scratch.file.existsAsFile());   // the blocking file itself is untouched
}
