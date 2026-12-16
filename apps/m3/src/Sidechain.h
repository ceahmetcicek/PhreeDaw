#pragma once

#include <phree/engine/AudioNode.h>

#include <array>
#include <atomic>
#include <string>

namespace phree::m3
{

/// Insert key of the sidechain compressor (ADR 0058).
inline constexpr const char* sidechainKey = "phree:sidechain";

/// Settings, stored in Insert::state as "id=value" lines. `source` is the
/// 1-based position of the track whose signal drives the detector (0 = none).
struct SidechainSettings
{
    int source = 0;
    float thresholdDb = -24.0f;
    float ratio = 4.0f;
    float attackMs = 5.0f;
    float releaseMs = 150.0f;
    float makeupDb = 0.0f;

    friend bool operator== (const SidechainSettings&, const SidechainSettings&) = default;
};

enum class SidechainParam { source, threshold, ratio, attack, release, makeup, count };

[[nodiscard]] float sidechainValue (const SidechainSettings&, SidechainParam) noexcept;
void setSidechainValue (SidechainSettings&, SidechainParam, float) noexcept;   // clamps
[[nodiscard]] std::string encodeSidechain (const SidechainSettings&);
[[nodiscard]] SidechainSettings decodeSidechain (const std::string&);

/// Live knob values (message thread writes, audio thread reads).
class SidechainControls
{
public:
    void store (const SidechainSettings&) noexcept;
    [[nodiscard]] SidechainSettings load() const noexcept;

private:
    std::array<std::atomic<float>, (std::size_t) SidechainParam::count> values_ {};
};

/**
    Copies its input (a source track's post-fader signal) into a buffer the
    player owns and outputs silence. Its silent output is wired into the
    compressor so the graph runs the tap first (no change to AudioNode).
*/
class SidechainTapNode final : public engine::AudioNode
{
public:
    SidechainTapNode (float* left, float* right, int capacity) noexcept
        : left_ (left), right_ (right), capacity_ (capacity) {}

    void prepare (double, int) override {}
    void reset() noexcept override {}
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    const char* name() const noexcept override { return "SidechainTapNode"; }

private:
    float* left_;
    float* right_;
    int capacity_;
};

/**
    Feed-forward compressor whose detector listens to the bound sidechain
    buffer (stereo-linked peak, soft knee 6 dB); unbound, it passes audio
    through unchanged.
*/
class SidechainCompNode final : public engine::AudioNode
{
public:
    explicit SidechainCompNode (const SidechainControls& controls) noexcept : controls_ (controls) {}

    /// Message thread, while building. Null pointers unbind.
    void bind (const float* left, const float* right) noexcept { scL_ = left; scR_ = right; }
    [[nodiscard]] int source() const noexcept { return controls_.load().source; }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override { envelopeDb_ = 0.0f; }
    void process (float* const* channels, int numChannels, int numSamples) noexcept override;
    const char* name() const noexcept override { return "SidechainCompNode"; }

    /// Gain reduction in dB (>= 0) of the last block, for meters.
    [[nodiscard]] float reductionDb() const noexcept { return reduction_.load (std::memory_order_relaxed); }

private:
    const SidechainControls& controls_;
    const float* scL_ = nullptr;
    const float* scR_ = nullptr;
    double sampleRate_ = 48000.0;
    float envelopeDb_ = 0.0f;   // smoothed reduction, dB >= 0
    std::atomic<float> reduction_ { 0.0f };
};

} // namespace phree::m3
