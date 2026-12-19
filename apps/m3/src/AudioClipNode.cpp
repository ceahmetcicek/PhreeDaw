#include "AudioClipNode.h"

#include <algorithm>

namespace phree::m3
{

AudioClipNode::AudioClipNode (std::vector<Segment> segments)
    : segments_ (usable (std::move (segments)))
{
}

std::vector<AudioClipNode::Segment> AudioClipNode::usable (std::vector<Segment> segments)
{
    std::vector<Segment> kept;

    for (auto& segment : segments)
        if (segment.audio != nullptr && segment.length > 0 && segment.offset >= 0
            && segment.audio->numSamples() > 0)
            kept.push_back (std::move (segment));

    std::sort (kept.begin(), kept.end(),
               [] (const Segment& a, const Segment& b) { return a.start < b.start; });
    return kept;
}

void AudioClipNode::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    for (int c = 0; c < numChannels; ++c)
        std::fill (channels[c], channels[c] + numSamples, 0.0f);

    // Parked by a stopped transport: silence, and the position stays where the
    // stop left it so Play resumes on the same sample.
    if (! active_)
        return;

    const std::int64_t blockStart = position_;
    const std::int64_t blockEnd = blockStart + numSamples;

    for (const Segment& segment : segments_)
    {
        if (segment.start >= blockEnd)
            break;   // sorted: nothing later can overlap this block

        const std::int64_t segmentEnd = segment.start + segment.length;

        if (segmentEnd <= blockStart)
            continue;

        const auto& audio = *segment.audio;
        const std::int64_t available = audio.numSamples();
        const bool stereo = (std::int64_t) audio.right.size() == available;
        const float* const audioLeft = audio.left.data();
        const float* const audioRight = stereo ? audio.right.data() : audioLeft;
        float* const out0 = channels[0];
        float* const out1 = numChannels > 1 ? channels[1] : nullptr;

        const auto half = std::max<std::int64_t> (1, segment.length / 2);
        const auto fadeIn = segment.exactEdges ? std::int64_t { 0 }
                          : std::min (std::max<std::int64_t> (segment.fadeIn, fadeSamples),
                                      segment.fadeIn + segment.fadeOut > segment.length
                                          ? half : segment.length);
        const auto fadeOut = segment.exactEdges ? std::int64_t { 0 }
                           : std::min (std::max<std::int64_t> (segment.fadeOut, fadeSamples),
                                       segment.fadeIn + segment.fadeOut > segment.length
                                           ? half : segment.length);

        const std::int64_t from = std::max (blockStart, segment.start);
        const std::int64_t to = std::min (blockEnd, segmentEnd);

        // Loop slice (ADR 0068): the segment plays from `offset` up to
        // loopEnd, then cycles [loopStart, loopEnd) for the rest of the
        // placement. An offset at or past the loop end never reaches it, so
        // that clip plays straight through as it always did.
        const bool hasLoop = segment.loopEnd > segment.loopStart;
        const std::int64_t loopLength = hasLoop ? segment.loopEnd - segment.loopStart : 0;
        const bool wraps = hasLoop && loopLength > 0 && segment.offset <= segment.loopEnd;
        const std::int64_t attack = std::max<std::int64_t> (0, segment.loopEnd - segment.offset);
        // A crossfade needs room inside the slice; loopTail marks where it
        // starts. The ring-out side reads at loopEnd, so audio after the loop
        // end gives the seam something to fade from (silence if the file ends
        // there, which still turns a hard cut into a short fade).
        const std::int64_t crossfade = wraps && loopLength > 2 * fadeSamples
                                           ? fadeSamples : 0;
        const std::int64_t loopTail = loopLength - crossfade;

        // One modulo per block rather than per sample: the phase of the first
        // wrapped sample of this block, or -1 while still in the attack.
        std::int64_t phase = -1;

        if (wraps && from - segment.start >= attack)
            phase = (from - segment.start - attack) % loopLength;

        // Both fade tests only change at the two edge samples, so they are
        // lifted out of the per-sample work: the block is walked in at most
        // three runs, each with its two fade factors known. The gain and the
        // order it is multiplied in are exactly the per-sample version's.
        const std::int64_t fadeInEnd = segment.start + fadeIn;
        const std::int64_t fadeOutStart = segmentEnd - fadeOut;
        const float clipGain = segment.gain;
        std::int64_t edges[4] = { from, to, to, to };
        int edgeCount = 2;

        if (fadeInEnd > from && fadeInEnd < to)
            edges[edgeCount++] = fadeInEnd;

        if (fadeOutStart > from && fadeOutStart < to)
            edges[edgeCount++] = fadeOutStart;

        for (int a = 1; a < edgeCount; ++a)   // at most four values
        {
            const std::int64_t value = edges[a];
            int b = a;

            while (b > 0 && edges[b - 1] > value)
            {
                edges[b] = edges[b - 1];
                --b;
            }

            edges[b] = value;
        }

        for (int e = 0; e + 1 < edgeCount; ++e)
        {
            if (edges[e] >= edges[e + 1])
                continue;   // the two edges coincide: no samples in between

            const bool inFadeIn = edges[e] < fadeInEnd;
            const bool inFadeOut = edges[e + 1] > fadeOutStart;

            for (std::int64_t t = edges[e]; t < edges[e + 1]; ++t)
            {
                const std::int64_t intoClip = t - segment.start;
                float left = 0.0f;
                float right = 0.0f;

                if (phase < 0)
                {
                    const auto source = segment.offset + intoClip;

                    if (source < 0 || source >= available)
                        continue;   // clip runs past the end of its file: silence

                    const auto i = (std::size_t) source;
                    left = audioLeft[i];
                    right = audioRight[i];
                }
                else if (crossfade > 0 && phase >= loopTail)
                {
                    // Seam: the audio just past the loop end rings out while the
                    // slice start comes up, so the wrap is a blend, not a jump.
                    const auto k = phase - loopTail;
                    const auto weight = (float) (k + 1) / (float) (crossfade + 1);
                    const auto tail = segment.loopEnd + k;
                    const auto head = segment.loopStart + k;

                    if (tail >= 0 && tail < available)
                    {
                        const auto i = (std::size_t) tail;
                        left = audioLeft[i] * (1.0f - weight);
                        right = audioRight[i] * (1.0f - weight);
                    }

                    if (head >= 0 && head < available)
                    {
                        const auto i = (std::size_t) head;
                        left += audioLeft[i] * weight;
                        right += audioRight[i] * weight;
                    }
                }
                else
                {
                    const auto source = segment.loopStart + phase;

                    if (source < 0 || source >= available)
                        continue;   // loop slice runs past the file: silence

                    const auto i = (std::size_t) source;
                    left = audioLeft[i];
                    right = audioRight[i];
                }

                // Linear fades at both edges: the clip's own fades, never
                // shorter than the anti-click fade, and together never longer
                // than the clip.
                float gain = clipGain;

                if (inFadeIn)
                    gain *= (float) (intoClip + 1) / (float) (fadeIn + 1);

                if (inFadeOut)
                    gain *= (float) (segmentEnd - t) / (float) (fadeOut + 1);

                const auto at = (std::size_t) (t - blockStart);

                out0[at] += left * gain;

                if (out1 != nullptr)
                    out1[at] += right * gain;

                if (phase >= 0)
                {
                    if (++phase >= loopLength)
                        phase = 0;
                }
                else if (wraps && intoClip + 1 >= attack)
                {
                    phase = 0;   // reached the loop end: start the first cycle
                }
            }
        }
    }

    position_ = blockEnd;
}

} // namespace phree::m3
