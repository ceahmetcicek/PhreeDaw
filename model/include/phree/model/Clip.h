#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace phree::model
{

/**
    The single clip model (AGENTS.md rule 5 — there is exactly one Clip type).

    A clip is the union of *what* plays (ContentRef), *where and how long* it
    sits on a track (Placement) and *which slice of its content* is used (Loop).
    Every view reads this one type; adding a second clip type is a spec
    violation, not a refactor.

    Threading: the model is message-thread only and may freely allocate.
    The audio thread must never touch Project/Clip directly; the UI layer
    copies the state it needs into a lock-free queue. Nothing in this header
    includes engine headers and nothing here may.

    Time unit: all positions and lengths are in samples at the project sample
    rate. Sample-accurate placement is the whole point: never quantise a clip's
    start in the model.
*/
using ClipId = std::uint64_t;

enum class ContentKind
{
    Pattern,   // internal note pattern (the FL-style building block)
    Audio,     // audio pool entry
    Midi       // external MIDI clip
};

struct ContentRef
{
    ContentKind kind = ContentKind::Pattern;
    std::uint64_t id = 0;          // id into the pattern / audio pool

    friend bool operator== (const ContentRef&, const ContentRef&) = default;
};

struct Placement
{
    std::int64_t start = 0;        // timeline position, in samples
    std::int64_t length = 0;       // visible length, in samples

    /// Content samples skipped at `start` (>= 0). A clip trimmed from the
    /// left or split keeps its content in place by growing this (ADR 0031;
    /// pattern clips since ADR 0038: their cycle starts at start - offset).
    std::int64_t offset = 0;

    friend bool operator== (const Placement&, const Placement&) = default;
};

struct Loop
{
    bool enabled = false;
    std::int64_t start = 0;        // loop start inside the content, in samples
    std::int64_t end = 0;

    /// Pattern clips only: the pattern plays once and the rest of the placement
    /// stays silent, instead of repeating (v24, ADR 0109).
    bool once = false;

    friend bool operator== (const Loop&, const Loop&) = default;
};

/// Per-clip level and fades (ADR 0033). Fades are in samples from each clip
/// edge; playback clamps them to the clip length (a trim never invalidates a
/// clip). Applied to audio clips; pattern clips ignore it for now.
struct ClipMix
{
    double gainDb = 0.0;            // [minClipGainDb, maxClipGainDb]
    std::int64_t fadeIn = 0;        // >= 0
    std::int64_t fadeOut = 0;       // >= 0

    friend bool operator== (const ClipMix&, const ClipMix&) = default;
};

inline constexpr double minClipGainDb = -60.0;
inline constexpr double maxClipGainDb = 12.0;

/**
    One warp anchor (ADR 0094): source sample `source` plays at content sample
    `content`. Markers are strictly increasing in both fields, so the stretch
    between two anchors is `contentSpan / sourceSpan` and the tail after the
    last anchor runs at the clip's base ratio.
*/
struct WarpMarker
{
    std::int64_t source = 0;
    std::int64_t content = 0;

    friend bool operator== (const WarpMarker&, const WarpMarker&) = default;
};

/**
    Offline tempo warp (ADR 0046). `originalBpm` is the tempo the audio was
    recorded at; the app renders the content at `originalBpm / projectTempo`
    so a 120 BPM loop plays at the project tempo without changing pitch.
    Ignored on non-audio clips (a pattern is already beat-based).

    `stretch` is a manual multiplier on top of that ratio (ADR 0094), so a clip
    can be pulled to a speed the project tempo does not imply. `markers` pin
    individual source samples to content positions (piecewise stretch).

    All content positions (placement offset/length, loop, fades, marker
    contents) are in the *warped* content's samples: changing the ratio
    rescales them in one command, so the clip keeps its musical span.
*/
struct ClipWarp
{
    bool enabled = false;
    double originalBpm = 120.0;

    /// Pitch shift in semitones, independent of warp (ADR 0065): the clip
    /// keeps its length. 0 = original pitch. -48..+48.
    double transpose = 0.0;

    /// Manual speed multiplier: 1 = follow the tempo, 0.5 = half speed,
    /// 2 = double speed. Finite in [minWarpStretch, maxWarpStretch].
    double stretch = 1.0;

    /// Source -> content anchors, at most maxWarpMarkers (ADR 0094).
    std::vector<WarpMarker> markers;

    friend bool operator== (const ClipWarp&, const ClipWarp&) = default;
};

inline constexpr double minWarpBpm = 20.0;
inline constexpr double maxWarpBpm = 999.0;

inline constexpr double minWarpStretch = 0.25;
inline constexpr double maxWarpStretch = 4.0;

inline constexpr std::size_t maxWarpMarkers = 32;

/**
    One *inactive* take of a clip (ADR 0077).

    A take is not a clip: it has no id, so it can never appear on the timeline
    or be selected. It keeps everything
    that makes a performance recognisable — which content, where it sits, its
    loop, its level and fades, its warp — and the clip it belongs to holds the
    active one in its own fields. Switching is a swap, so nothing is lost and
    nothing is copied on disk.
*/
struct ClipTake
{
    ContentRef content;
    Placement placement;
    Loop loop;
    ClipMix mix;
    ClipWarp warp;

    friend bool operator== (const ClipTake&, const ClipTake&) = default;
};

/// Bounded so one clip cannot turn a document into a memory hazard; the
/// seventeenth take is refused rather than silently dropping the oldest.
inline constexpr std::size_t maxClipTakes = 16;

/// content.id != 0 and every part valid on its own (ADR 0077).
[[nodiscard]] bool isValid (const ClipTake&) noexcept;

struct Clip
{
    ClipId id = 0;
    ContentRef content;
    Placement placement;
    Loop loop;
    ClipMix mix;
    ClipWarp warp;

    /// The takes this clip is *not* playing right now (ADR 0077). Empty for a
    /// clip that was never comped; the active take is the clip itself.
    std::vector<ClipTake> takes;

    friend bool operator== (const Clip&, const Clip&) = default;
};

/**
    Invariant rules enforced by Project and by persistence. Kept here so the
    whole model agrees on one definition.

    - A clip on a timeline always has positive length and a non-negative start;
      an empty (zero-length) clip is invalid, not "a marker".
    - When a loop is enabled, it must select a non-empty slice of the content
      (0 <= loop.start < loop.end). Disabled loop fields are inert and stored
      verbatim so a project round-trips bit-exactly even if it once held
      nonsense while the loop was off.
    - scene >= -1 (-1 means "not in a session scene").
*/
[[nodiscard]] bool isValid (const Loop&) noexcept;
[[nodiscard]] bool isValid (const Placement&) noexcept;

/// Finite gain in [minClipGainDb, maxClipGainDb], fades >= 0.
[[nodiscard]] bool isValid (const ClipMix&) noexcept;

/// Finite originalBpm in [minWarpBpm, maxWarpBpm], stretch in
/// [minWarpStretch, maxWarpStretch], at most maxWarpMarkers markers with
/// non-negative, strictly increasing source and content samples. The flag
/// itself is free.
[[nodiscard]] bool isValid (const ClipWarp&) noexcept;

} // namespace phree::model
