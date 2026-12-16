#pragma once

#include <array>
#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PhlyModule.h"

namespace phly::core
{
//==============================================================================
/** PhlyMeter'in çekirdeği: LUFS / tepe / korrelasyon ölçümü.

    Ses yolunu **değiştirmez** (tam passthrough). K-weightli (ITU-R BS.1770
    yaklaşımı) 400 ms blokları 100 ms adımla ölçer:

      - integrated: -70 LUFS mutlak kapısı + göreli -10 LU kapısı
      - short-term: son 3 s
      - momentary:  son 400 ms
      - peak:       örnek tepe (dBFS)
      - correlation: -1 .. +1 (yaklaşık 300 ms)

    Tek parametre `target`, arayüzde referans çizgisidir; sesi etkilemez.
    Değerler atomik yayınlanır; arayüz kilitsiz okur. */
class MeterModule final : public Module
{
public:
    enum ParamIndex { target = 0 };

    struct Readings
    {
        float integratedLufs = -120.0f;
        float shortTermLufs  = -120.0f;
        float momentaryLufs  = -120.0f;
        float peakDb         = -120.0f;
        float correlation    = 0.0f;
    };

    static const ModuleType& getStaticType();

    MeterModule();
    ~MeterModule() override = default;

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (juce::AudioBuffer<float>& buffer) override;

    Readings getReadings() const noexcept;
    void resetMetering() noexcept;

    struct BiquadCoefficients
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    };

    struct BiquadState
    {
        float z1 = 0.0f, z2 = 0.0f;

        float process (float x, const BiquadCoefficients& c) noexcept
        {
            const auto y = c.b0 * x + z1;
            z1 = c.b1 * x - c.a1 * y + z2;
            z2 = c.b2 * x - c.a2 * y;
            return y;
        }

        void reset() noexcept { z1 = z2 = 0.0f; }
    };

private:
    void clearMetering();
    void finishSegment();
    void updateIntegrated (double blockEnergy);

    double currentSampleRate = 44100.0;
    int segmentLength = 4410;

    BiquadCoefficients shelfCoefficients;
    BiquadCoefficients highPassCoefficients;
    std::array<BiquadState, 2> shelfState;
    std::array<BiquadState, 2> highPassState;

    int segmentCount = 0;
    double segmentLeft = 0.0;
    double segmentRight = 0.0;

    std::array<double, 4> recentSegments { 0.0, 0.0, 0.0, 0.0 };
    int recentIndex = 0;
    int recentCount = 0;

    std::array<double, 30> shortTermEnergies {};
    int shortTermIndex = 0;
    int shortTermCount = 0;

    std::array<double, 700> binEnergy {};
    std::array<int, 700> binCount {};

    double corrLL = 0.0;
    double corrRR = 0.0;
    double corrLR = 0.0;
    float correlationCoefficient = 0.0f;

    std::atomic<bool> resetRequested { false };

    std::atomic<float> publishedIntegrated { -120.0f };
    std::atomic<float> publishedShortTerm { -120.0f };
    std::atomic<float> publishedMomentary { -120.0f };
    std::atomic<float> publishedPeak { -120.0f };
    std::atomic<float> publishedCorrelation { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MeterModule)
};
} // namespace phly::core
