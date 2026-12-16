#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace phree::m3
{

/**
    Offline, monophonic pitch correction for a decoded clip buffer (ADR 0102).

    The caller selects a range; this follows the pitch frame by frame, snaps
    each steady note to the nearest semitone and renders the correction with
    the same Signalsmith stretch pass the warp uses. It works on the message
    thread and allocates freely; nothing here touches the audio thread.

    This is not an insert and it is not polyphonic: a chord reads as one
    unstable pitch and is left mostly alone, and the source clip is replaced
    by a new 32-bit file exactly like Denoise / Declick (ADR 0099). Real-time
    correction is still a future insert.
*/

enum class PitchScale
{
    chromatic,        // nearest semitone, any pitch class
    major,            // the selected root's major scale
    naturalMinor,     // natural minor (Aeolian)
    harmonicMinor,    // raised seventh
    melodicMinor,     // ascending melodic minor (raised sixth and seventh)
    pentatonicMajor,  // 1 2 3 5 6
    pentatonicMinor,  // 1 b3 4 5 b7
    dorian,
    phrygian,
    lydian,
    mixolydian,
    locrian
};

[[nodiscard]] const char* pitchScaleName (PitchScale) noexcept;
[[nodiscard]] const char* pitchScaleLabel (PitchScale) noexcept;

/// Nearest MIDI note to `midi` that belongs to `scale` over `root` (0 = C).
/// The search covers one octave either side, so a note near a scale boundary
/// lands on the closest allowed note instead of the root.
[[nodiscard]] int nearestPitchTarget (double midi, PitchScale scale, int root) noexcept;

struct PitchCorrectionReport
{
    bool applied = false;
    int analysedFrames = 0;
    int segments = 0;
    int correctedSegments = 0;
    /// Median size of the applied corrections, in cents.
    double medianCents = 0.0;
    /// Why nothing was changed, for the status line.
    std::string why;
};

/// Corrects `from .. to` (whole buffer when the range is empty) to the nearest
/// allowed pitch: a semitone for `chromatic`, or the notes of `root` (0 = C)
/// in `scale`, which includes the church modes, harmonic/melodic minor and the
/// two pentatonic scales. `strength` scales the applied correction (1 = full
/// snap, 0.5 = half way); 0 leaves the buffer untouched. A mono buffer has an
/// empty `right`; both channels always keep their length.
[[nodiscard]] PitchCorrectionReport correctPitch (std::vector<float>& left,
                                                  std::vector<float>& right,
                                                  double sampleRate,
                                                  std::int64_t from,
                                                  std::int64_t to,
                                                  PitchScale scale = PitchScale::chromatic,
                                                  int root = 0,
                                                  double strength = 1.0);

} // namespace phree::m3
