#pragma once

#include <array>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

namespace phly::core
{
//==============================================================================
/**
    SpectrumTap — ses iş parçacığından arayüze örnek taşıyan kilitsiz kanal.

    İşlemci her blokta sinyalin (ör. PhlyNest'te rack girişi/çıkışı, PhlyEQ8'de
    EQ girişi/çıkışı) mono toplamını `push` ile yazar; editör (açıksa) `pull`
    ile okur ve spektrumu hesaplar (bkz. SpectrumAnalyzer). Tek üretici (ses) + tek tüketici (mesaj iş parçacığı):
    `juce::AbstractFifo` yeterli.

    Ses tarafı ASLA bellek ayırmaz ve beklemez: FIFO doluysa (editör kapalı
    ya da yavaş) yeni örnekler sessizce atlanır.
*/
class SpectrumTap
{
public:
    static constexpr int capacity = 16384;

    SpectrumTap() : storage ((size_t) capacity, 0.0f) {}

    /** Ses iş parçacığı: kanalların ortalamasını FIFO'ya yazar. */
    void push (const juce::AudioBuffer<float>& buffer) noexcept
    {
        const int numChannels = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();

        if (numChannels <= 0)
            return;

        const auto scale = 1.0f / (float) numChannels;
        std::array<float, 256> mono {};

        for (int offset = 0; offset < numSamples; offset += (int) mono.size())
        {
            const int count = juce::jmin ((int) mono.size(), numSamples - offset);

            for (int i = 0; i < count; ++i)
            {
                float sum = 0.0f;

                for (int ch = 0; ch < numChannels; ++ch)
                    sum += buffer.getReadPointer (ch)[offset + i];

                mono[(size_t) i] = sum * scale;
            }

            const auto scope = fifo.write (juce::jmin (count, fifo.getFreeSpace()));

            if (scope.blockSize1 > 0)
                std::copy (mono.begin(), mono.begin() + scope.blockSize1, storage.begin() + scope.startIndex1);

            if (scope.blockSize2 > 0)
                std::copy (mono.begin() + scope.blockSize1, mono.begin() + scope.blockSize1 + scope.blockSize2,
                           storage.begin() + scope.startIndex2);
        }
    }

    /** Mesaj iş parçacığı: en fazla `maxSamples` örnek okur; okunan sayıyı döndürür. */
    int pull (float* destination, int maxSamples) noexcept
    {
        const auto scope = fifo.read (juce::jmin (maxSamples, fifo.getNumReady()));

        if (scope.blockSize1 > 0)
            std::copy (storage.begin() + scope.startIndex1,
                       storage.begin() + scope.startIndex1 + scope.blockSize1, destination);

        if (scope.blockSize2 > 0)
            std::copy (storage.begin() + scope.startIndex2,
                       storage.begin() + scope.startIndex2 + scope.blockSize2, destination + scope.blockSize1);

        return scope.blockSize1 + scope.blockSize2;
    }

private:
    juce::AbstractFifo fifo { capacity };
    std::vector<float> storage;

    JUCE_DECLARE_NON_COPYABLE (SpectrumTap)
};
} // namespace phly::core
