#pragma once

#include <phree/dsp/SamplerNode.h>

#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace phree::m3
{

/**
    Content bank: maps a model ContentRef::id to the material that plays
    inside clips that reference it.

    Patterns are model objects; the bank is the app-side bridge from their
    content to what the engine plays. The bank is message-thread only and
    lives above the engine: the model still owns *where* a clip sits, the bank
    owns *what* the clip's content sounds like.

    ClipContent::notes are beats relative to the clip start; lengthBeats is
    one full cycle of `notes` (the pattern length). A clip longer than
    lengthBeats repeats the cycle until the clip ends. Every note beat must
    lie in [0, lengthBeats): a note outside the cycle is ignored, never
    wrapped, so the pattern stays a single unambiguous cycle.
*/
struct Note
{
    double beat = 0.0;       // relative to clip start, in beats
    float velocity = 1.0f;
    int pitch = 60;          // MIDI note number; rootNote plays at 1x
};

struct ClipContent
{
    std::vector<Note> notes;      // one cycle, normally sorted by beat
    double lengthBeats = 4.0;     // cycle length, > 0
    std::shared_ptr<const dsp::SampleBuffer> sample;
    int rootNote = 60;            // pitch of the recorded sample
};

class ContentBank
{
public:
    void set (std::uint64_t contentId, ClipContent content)
    {
        byId_[contentId] = std::move (content);
    }

    /// Null if the id is unknown.
    [[nodiscard]] const ClipContent* find (std::uint64_t contentId) const noexcept
    {
        const auto it = byId_.find (contentId);
        return it == byId_.end() ? nullptr : &it->second;
    }

private:
    std::map<std::uint64_t, ClipContent> byId_;
};

/// Deterministic one-shot kit used by the app and the golden render:
/// content 1 = kick, 2 = snare, 3 = hat, 4 = bass. Same samples on every
/// call (integer LCG noise + phase-accumulated sines), so the golden hash
/// is stable across runs on the same platform.
ContentBank makeDefaultContent (double sampleRate);

/// A single-sample pulse (value 1.0 at frame 0, silence after). Handy for
/// exact onset assertions in tests.
std::shared_ptr<const dsp::SampleBuffer> makePulseBuffer (double sampleRate);

} // namespace phree::m3
