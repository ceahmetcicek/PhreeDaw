#include "Sidechain.h"

#include "DenormalFlush.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace phree::m3
{

namespace
{
    constexpr const char* kIds[] = { "source", "threshold", "ratio", "attack", "release", "makeup" };
}

float sidechainValue (const SidechainSettings& s, SidechainParam p) noexcept
{
    switch (p)
    {
        case SidechainParam::source:    return (float) s.source;
        case SidechainParam::threshold: return s.thresholdDb;
        case SidechainParam::ratio:     return s.ratio;
        case SidechainParam::attack:    return s.attackMs;
        case SidechainParam::release:   return s.releaseMs;
        case SidechainParam::makeup:    return s.makeupDb;
        case SidechainParam::count:     break;
    }

    return 0.0f;
}

void setSidechainValue (SidechainSettings& s, SidechainParam p, float v) noexcept
{
    if (! std::isfinite (v))
        return;

    switch (p)
    {
        case SidechainParam::source:    s.source = std::clamp ((int) std::lround (v), 0, 64); break;
        case SidechainParam::threshold: s.thresholdDb = std::clamp (v, -60.0f, 0.0f); break;
        case SidechainParam::ratio:     s.ratio = std::clamp (v, 1.0f, 20.0f); break;
        case SidechainParam::attack:    s.attackMs = std::clamp (v, 0.1f, 200.0f); break;
        case SidechainParam::release:   s.releaseMs = std::clamp (v, 5.0f, 2000.0f); break;
        case SidechainParam::makeup:    s.makeupDb = std::clamp (v, 0.0f, 24.0f); break;
        case SidechainParam::count:     break;
    }
}

std::string encodeSidechain (const SidechainSettings& s)
{
    std::ostringstream out;

    for (int i = 0; i < (int) SidechainParam::count; ++i)
        out << kIds[i] << "=" << sidechainValue (s, (SidechainParam) i) << "\n";

    return out.str();
}

SidechainSettings decodeSidechain (const std::string& text)
{
    SidechainSettings s;
    std::istringstream in (text);
    std::string line;

    while (std::getline (in, line))
    {
        const auto eq = line.find ('=');

        if (eq == std::string::npos)
            continue;

        const auto id = line.substr (0, eq);

        for (int i = 0; i < (int) SidechainParam::count; ++i)
            if (id == kIds[i])
                setSidechainValue (s, (SidechainParam) i, std::strtof (line.c_str() + eq + 1, nullptr));
    }

    return s;
}

void SidechainControls::store (const SidechainSettings& s) noexcept
{
    for (int i = 0; i < (int) SidechainParam::count; ++i)
        values_[(std::size_t) i].store (sidechainValue (s, (SidechainParam) i), std::memory_order_relaxed);
}

SidechainSettings SidechainControls::load() const noexcept
{
    SidechainSettings s;

    for (int i = 0; i < (int) SidechainParam::count; ++i)
        setSidechainValue (s, (SidechainParam) i, values_[(std::size_t) i].load (std::memory_order_relaxed));

    return s;
}

void SidechainTapNode::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    const int n = std::min (numSamples, capacity_);

    for (int i = 0; i < n; ++i)
    {
        left_[i] = channels[0][i];
        right_[i] = numChannels > 1 ? channels[1][i] : channels[0][i];
    }

    for (int c = 0; c < numChannels; ++c)
        std::fill (channels[c], channels[c] + numSamples, 0.0f);
}

void SidechainCompNode::prepare (double sampleRate, int)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    envelopeDb_ = 0.0f;
}

void SidechainCompNode::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    if (scL_ == nullptr || numChannels < 1 || numSamples <= 0)
        return;   // unbound: pass through

    phree::m3::enableDenormalFlush();   // AGENTS.md rule 7
    const auto s = controls_.load();
    const float attack = std::exp (-1.0f / (0.001f * s.attackMs * (float) sampleRate_));
    const float release = std::exp (-1.0f / (0.001f * s.releaseMs * (float) sampleRate_));
    const float makeup = std::pow (10.0f, s.makeupDb / 20.0f);
    constexpr float knee = 6.0f;
    float maxReduction = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float peak = std::max (std::abs (scL_[i]), std::abs (scR_[i]));
        const float level = 20.0f * std::log10 (std::max (peak, 1.0e-6f));
        const float over = level - s.thresholdDb;
        float target = 0.0f;   // reduction in dB

        if (over > knee * 0.5f)
            target = over * (1.0f - 1.0f / s.ratio);
        else if (over > -knee * 0.5f)
            target = (1.0f - 1.0f / s.ratio) * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);

        const float coeff = target > envelopeDb_ ? attack : release;
        envelopeDb_ = target + coeff * (envelopeDb_ - target);
        maxReduction = std::max (maxReduction, envelopeDb_);

        const float gain = std::pow (10.0f, -envelopeDb_ / 20.0f) * makeup;

        for (int c = 0; c < numChannels; ++c)
            channels[c][i] *= gain;
    }

    reduction_.store (maxReduction, std::memory_order_relaxed);
}

} // namespace phree::m3
