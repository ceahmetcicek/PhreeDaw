// MP3 export through Windows Media Foundation (no third-party encoder): the
// sink writer owns the file, so every failure path releases the COM objects
// and deletes what it created.

#define NOMINMAX 1

#include "Mp3Writer.h"

#include <windows.h>

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace phree::m3
{

namespace
{
    /// Owning COM pointer: the only handle type here, so no path can leak.
    template <typename T>
    struct ComPtr
    {
        T* value = nullptr;

        ComPtr() = default;
        ComPtr (const ComPtr&) = delete;
        ComPtr& operator= (const ComPtr&) = delete;

        ~ComPtr() { reset(); }

        void reset() noexcept
        {
            if (value != nullptr)
            {
                value->Release();
                value = nullptr;
            }
        }

        T** out() noexcept { return &value; }
        T* operator->() const noexcept { return value; }
        operator T*() const noexcept { return value; }
    };

    juce::String hresultText (HRESULT hr, const juce::String& what)
    {
        return what + " (0x" + juce::String::toHexString ((int) hr).paddedLeft ('0', 8) + ")";
    }

    /// 16-bit PCM from a float sample, clamped: Media Foundation wants integers.
    short pcm16 (float value) noexcept
    {
        const float clamped = (std::max) (-1.0f, (std::min) (1.0f, value));
        return (short) std::lround ((double) clamped * 32767.0);
    }

    /// The message a missing encoder gets on a Windows N edition.
    juce::String encoderUnavailable (HRESULT hr)
    {
        return hresultText (hr, "the MP3 encoder is not available on this Windows installation "
                                "(a Media Feature Pack may be needed)");
    }
}

int mp3SampleRate (int wanted) noexcept
{
    if (wanted > 0 && wanted % 44100 == 0)
        return 44100;

    return 48000;
}

int mp3Bitrate (int kbps) noexcept
{
    switch (kbps)
    {
        case 128:
        case 192:
        case 256:
        case 320:
            return kbps;

        default:
            return 320;
    }
}

juce::String writeMp3 (const juce::File& file, const float* left, const float* right,
                       int frames, int sampleRate, int kbps)
{
    if (file == juce::File())
        return "no output file";

    // The sink writer creates the file, so the folder has to exist first; an
    // unwritable path is reported before anything is started.
    if (! file.getParentDirectory().createDirectory())
        return "cannot create " + file.getParentDirectory().getFullPathName();

    if (left == nullptr || right == nullptr || frames <= 0)
        return "nothing to encode";

    const int rate = mp3SampleRate (sampleRate);
    const int bitrate = mp3Bitrate (kbps);

    // An already-initialised apartment (S_FALSE) or another mode (MTA, as a
    // JUCE audio device or a plugin host may have set up) is fine: the sink
    // writer only needs COM to exist.
    const HRESULT comResult = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
    const bool comOwned = SUCCEEDED (comResult);

    if (FAILED (comResult) && comResult != RPC_E_CHANGED_MODE)
        return hresultText (comResult, "COM is not available");

    const HRESULT mfResult = MFStartup (MF_VERSION, MFSTARTUP_LITE);
    const bool mfOwned = SUCCEEDED (mfResult);

    struct Cleanup
    {
        bool mf = false;
        bool com = false;

        ~Cleanup()
        {
            if (mf)
                MFShutdown();

            if (com)
                CoUninitialize();
        }
    } cleanup { mfOwned, comOwned };

    if (! mfOwned)
        return hresultText (mfResult, "Media Foundation is not available");

    ComPtr<IMFSinkWriter> writer;
    bool fileCreated = false;

    const auto stop = [&writer, &file, &fileCreated] (const juce::String& message)
    {
        writer.reset();

        if (fileCreated)
            file.deleteFile();   // a failed encode must not leave a broken file

        return message;
    };

    // The sink writer opens (and truncates) the target itself, which is why it
    // is handed a temporary name that keeps the .mp3 extension.
    HRESULT hr = MFCreateSinkWriterFromURL (file.getFullPathName().toWideCharPointer(),
                                            nullptr, nullptr, writer.out());

    if (FAILED (hr))
        return stop (encoderUnavailable (hr));

    fileCreated = true;

    // Output: MP3, stereo, the chosen bitrate. The encoder picks the frame
    // size from these values, so 44.1 and 48 kHz are the only safe rates.
    ComPtr<IMFMediaType> outputType;

    if (FAILED (hr = MFCreateMediaType (outputType.out())))
        return stop (hresultText (hr, "cannot create the MP3 media type"));

    outputType->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    outputType->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_MP3);
    outputType->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
    outputType->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) rate);
    // An encoded type has no bit depth; setting one makes the encoder reject
    // the type with MF_E_INVALIDMEDIATYPE.
    outputType->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) (bitrate * 1000 / 8));

    DWORD streamIndex = 0;

    // A Windows N edition without the Media Feature Pack fails here: there is
    // no MP3 encoder to build the pipeline with.
    if (FAILED (hr = writer->AddStream (outputType, &streamIndex)))
        return stop (encoderUnavailable (hr));

    // Input: the interleaved 16-bit PCM the export path produces.
    ComPtr<IMFMediaType> inputType;

    if (FAILED (hr = MFCreateMediaType (inputType.out())))
        return stop (hresultText (hr, "cannot create the PCM media type"));

    inputType->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    inputType->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM);
    inputType->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
    inputType->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) rate);
    inputType->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    inputType->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    inputType->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) rate * 4);

    if (FAILED (hr = writer->SetInputMediaType (streamIndex, inputType, nullptr)))
        return stop (encoderUnavailable (hr));

    if (FAILED (hr = writer->BeginWriting()))
        return stop (hresultText (hr, "cannot start the MP3 encoder"));

    constexpr int chunkFrames = 8192;
    constexpr LONGLONG hnsPerSecond = 10000000;

    std::vector<short> interleaved ((std::size_t) chunkFrames * 2);
    LONGLONG timestamp = 0;

    for (int start = 0; start < frames; start += chunkFrames)
    {
        const int count = (std::min) (chunkFrames, frames - start);

        for (int i = 0; i < count; ++i)
        {
            interleaved[(std::size_t) i * 2] = pcm16 (left[start + i]);
            interleaved[(std::size_t) i * 2 + 1] = pcm16 (right[start + i]);
        }

        const DWORD bytes = (DWORD) count * 4;
        const LONGLONG duration = (LONGLONG) ((std::int64_t) count * hnsPerSecond / rate);

        ComPtr<IMFMediaBuffer> buffer;

        if (FAILED (hr = MFCreateMemoryBuffer (bytes, buffer.out())))
            return stop (hresultText (hr, "cannot allocate an MP3 buffer"));

        BYTE* data = nullptr;

        if (FAILED (hr = buffer->Lock (&data, nullptr, nullptr)))
            return stop (hresultText (hr, "cannot lock an MP3 buffer"));

        std::memcpy (data, interleaved.data(), bytes);
        const HRESULT unlockResult = buffer->Unlock();

        if (FAILED (unlockResult))
            return stop (hresultText (unlockResult, "cannot unlock an MP3 buffer"));

        if (FAILED (hr = buffer->SetCurrentLength (bytes)))
            return stop (hresultText (hr, "cannot size an MP3 buffer"));

        ComPtr<IMFSample> sample;

        if (FAILED (hr = MFCreateSample (sample.out())))
            return stop (hresultText (hr, "cannot create an MP3 sample"));

        if (FAILED (hr = sample->AddBuffer (buffer))
            || FAILED (hr = sample->SetSampleTime (timestamp))
            || FAILED (hr = sample->SetSampleDuration (duration))
            || FAILED (hr = writer->WriteSample (streamIndex, sample)))
            return stop (hresultText (hr, "cannot write MP3 audio"));

        timestamp += duration;
    }

    if (FAILED (hr = writer->Finalize()))
        return stop (hresultText (hr, "cannot finish the MP3 file"));

    writer.reset();
    return {};
}

} // namespace phree::m3
