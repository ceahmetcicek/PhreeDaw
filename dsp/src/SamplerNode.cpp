#include "phree/dsp/SamplerNode.h"

#include <algorithm>
#include <cmath>

namespace phree::dsp
{
namespace
{
    /// Rule 7 (denormal flush) plus a hard +/-2.0 clip as a safety net for
    /// stacked voices. NaN compares false everywhere and falls through to 0.
    inline float sanitiseOutput (float x) noexcept
    {
        if (x != x)
            return 0.0f;
        if (x > 2.0f)
            return 2.0f;
        if (x < -2.0f)
            return -2.0f;
        if (x > -1.0e-15f && x < 1.0e-15f)
            return 0.0f;
        return x;
    }
} // namespace

SamplerNode::SamplerNode (size_t eventCapacity)
{
    size_t cap = 16;
    while (cap < eventCapacity)
        cap <<= 1;

    ring_.resize (cap);       // the only allocation: constructor, off the audio thread
    ringMask_ = cap - 1;
}

void SamplerNode::setBuffer (std::shared_ptr<const SampleBuffer> buffer)
{
    // Message thread; see the slot protocol note in the header.
    Slot* const published = published_.load (std::memory_order_acquire);

    // Free slots that can no longer be observed by the audio thread. A slot
    // is only written here when it is unpublished and its readers == 0.
    for (auto& s : slots_)
    {
        if (&s == published)
            continue;
        if (s.readers.load (std::memory_order_acquire) == 0)
            s.buf = nullptr;   // releases the old buffer, on this thread
    }

    for (auto& s : slots_)
    {
        if (&s == published)
            continue;
        if (s.readers.load (std::memory_order_acquire) != 0)
            continue;   // audio thread still finishing with this slot

        // Safe: this slot is unpublished, so the audio thread's re-check of
        // published_ can by definition not succeed for it any more.
        s.buf = std::move (buffer);

        Slot* old = published_.exchange (&s, std::memory_order_acq_rel);
        if (old != nullptr && old->readers.load (std::memory_order_acquire) == 0)
            old->buf = nullptr;   // released on this thread
        return;
    }

    // All slots busy (audio thread stalling): drop the new buffer. Bounded
    // and rare; documented in the header. Never blocks, never allocates.
}

void SamplerNode::scheduleNoteOn (int64_t absoluteSample, float velocity,
                                  double playbackRate) noexcept
{
    const auto w = ringWrite_.load (std::memory_order_relaxed);
    const auto r = ringRead_.load (std::memory_order_acquire);
    if (w - r >= ring_.size())
        return;   // ring full: drop the note; never allocate or block

    if (! std::isfinite (playbackRate) || ! (playbackRate > 0.0))
        playbackRate = 1.0;

    ring_[w & ringMask_] = { absoluteSample, velocity, playbackRate };
    ringWrite_.store (w + 1, std::memory_order_release);
}

void SamplerNode::allNotesOff() noexcept
{
    // Audio thread safe: plain stores on audio-owned state.
    for (auto& v : voices_)
        v.active = false;

    // Also stop events that are scheduled ahead but have not started yet.
    numPending_ = 0;
}

void SamplerNode::setPosition (int64_t absoluteSample) noexcept
{
    position_.store (absoluteSample, std::memory_order_release);
}

void SamplerNode::prepare (double sampleRate, int /*maxBlockSize*/)
{
    if (sampleRate > 0.0)
        sampleRate_ = sampleRate;
    reset();
}

void SamplerNode::reset() noexcept
{
    // Clears voices, pending events and the event queue. Callable on the
    // audio thread; the ring indices are reset to zero, which is only race
    // safe while the scheduling producer is idle or also being reset
    // (transport-stop context). Documented in the header.
    for (auto& v : voices_)
    {
        v.active = false;
        v.seq = 0;
        v.velocity = 0.0f;
        v.playPos = 0.0;
        v.playbackRate = 1.0;
    }
    numPending_ = 0;
    stealSeq_ = 0;

    // Both indices to zero: empty ring, invalidates in-flight events.
    ringRead_.store (0, std::memory_order_relaxed);
    ringWrite_.store (0, std::memory_order_release);
    position_.store (0, std::memory_order_release);
}

void SamplerNode::render (float* outL, float* outR, int firstSample,
                          int numSamples, const SampleBuffer* buf,
                          double rate) noexcept
{
    if (buf == nullptr || rate <= 0.0)
    {
        // No buffer: the port must still be written every sample (frozen
        // contract), so emit clean silence.
        for (int i = 0; i < numSamples; ++i)
        {
            outL[firstSample + i] = 0.0f;
            outR[firstSample + i] = 0.0f;
        }
        return;
    }

    // Equal length is the SampleBuffer contract; fall back to mono duplicates.
    const float* lData = buf->left.data();
    const float* rData = (buf->right.size() == buf->left.size())
                       ? buf->right.data() : buf->left.data();
    const double frames = (double) buf->numSamples();

    // Voice by voice rather than sample by sample: a voice that is not
    // playing costs one test per segment instead of one per sample (most of
    // the 16 are idle most of the time). The output samples are the running
    // sums: each starts at 0.0f and adds the voices in index order, exactly
    // the order of a per-sample sum, so the result is the same to the bit.
    float* const sumL = outL + firstSample;
    float* const sumR = outR + firstSample;
    std::fill_n (sumL, numSamples, 0.0f);
    std::fill_n (sumR, numSamples, 0.0f);

    const int64_t length = buf->numSamples();

    for (auto& v : voices_)
    {
        if (! v.active)
            continue;

        double playPos = v.playPos;
        const double step = rate * v.playbackRate;   // buffer rate * pitch ratio
        const float velocity = v.velocity;

        for (int i = 0; i < numSamples; ++i)
        {
            if (playPos >= frames)
            {
                // Note ran past the buffer end: the voice stops (hard).
                v.active = false;
                break;
            }

            const int64_t idx = (int64_t) playPos;
            const double frac = playPos - (double) idx;
            const int64_t next = idx + 1;

            double fl = (double) lData[idx];
            double fr = (double) rData[idx];
            if (next < length)
            {
                fl += ((double) lData[next] - fl) * frac;   // linear interpolation
                fr += ((double) rData[next] - fr) * frac;
            }

            sumL[i] += (float) fl * velocity;
            sumR[i] += (float) fr * velocity;

            playPos += step;
        }

        v.playPos = playPos;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        sumL[i] = sanitiseOutput (sumL[i]);
        sumR[i] = sanitiseOutput (sumR[i]);
    }
}

void SamplerNode::allocateVoice (int64_t startAbs, float velocity,
                                 double playbackRate) noexcept
{
    Voice* chosen = nullptr;
    for (auto& v : voices_)
    {
        if (! v.active)
        { chosen = &v; break; }
    }

    if (chosen == nullptr)
    {
        // Voice stealing: oldest first, i.e. lowest allocation sequence.
        Voice* oldest = &voices_[0];
        for (auto& v : voices_)
            if (v.seq < oldest->seq)
                oldest = &v;
        chosen = oldest;
    }

    chosen->active = true;
    chosen->seq = ++stealSeq_;
    chosen->velocity = velocity;
    chosen->playPos = 0.0;
    chosen->playbackRate = playbackRate;
    (void) startAbs;   // the caller only allocates once the start is reached
}

void SamplerNode::process (float* const* channels,
                           int /*numChannels*/,
                           int numSamples) noexcept
{
    float* outL = channels[0];
    float* outR = channels[1];

    const int64_t blockStart = position_.load (std::memory_order_relaxed);
    const int64_t blockEnd = blockStart + numSamples;

    // -------------------------------------------------------------
    // Pin the published buffer for this whole block (see header for the
    // protocol and ordering rationale).
    Slot* pin = published_.load (std::memory_order_acquire);
    const SampleBuffer* buf = nullptr;
    if (pin != nullptr)
    {
        pin->readers.fetch_add (1, std::memory_order_acq_rel);
        if (published_.load (std::memory_order_acquire) == pin)
            buf = pin->buf.get();   // shared_ptr object is stable while pinned
        else
            pin->readers.fetch_sub (1, std::memory_order_release);
    }
    // buf is either the successfully pinned buffer or nullptr from here on;
    // it stays valid for this whole process() call while readers > 0.

    const double rate = (buf != nullptr && sampleRate_ > 0.0)
                      ? buf->sampleRate / sampleRate_ : 0.0;
    if (rate <= 0.0)
        buf = nullptr;   // treats "no buffer" and "no rate" uniformly below

    // -------------------------------------------------------------
    // Drain the SPSC ring into the pending list. The ring is only pushed
    // from the single scheduling thread; the consumer index here is ours.
    {
        auto w = ringWrite_.load (std::memory_order_acquire);
        auto r = ringRead_.load (std::memory_order_relaxed);
        while (r != w && numPending_ < maxPending)
            pending_[numPending_++] = ring_[r++ & ringMask_];
        ringRead_.store (r, std::memory_order_release);
    }

    // -------------------------------------------------------------
    // Split the block at every note-start boundary (hard rule 3: never
    // quantise a scheduled event to a block edge).
    int offset = 0;
    while (offset < numSamples)
    {
        const int64_t segStartAbs = blockStart + offset;

        // Consume events already due (scheduled in the past relative to this
        // segment: they fire immediately at the first sample of the segment,
        // which for a normal schedule-ahead producer means block start).
        int64_t nextEventAbs = blockEnd;
        for (int i = 0; i < numPending_; )
        {
            if (pending_[i].absoluteSample <= segStartAbs)
            {
                allocateVoice (pending_[i].absoluteSample, pending_[i].velocity,
                               pending_[i].playbackRate);
                pending_[i] = pending_[numPending_ - 1];
                --numPending_;
                continue;
            }
            if (pending_[i].absoluteSample < nextEventAbs)
                nextEventAbs = pending_[i].absoluteSample;
            ++i;
        }

        const int64_t segEndAbs = std::min (nextEventAbs, blockEnd);
        const int segLen = (int) (segEndAbs - segStartAbs);

        render (outL, outR, offset, segLen, buf, rate);
        offset += segLen;
    }

    // -------------------------------------------------------------
    // Advance the absolute position counter by exactly numSamples. Loaded
    // at block entry and stored unconditionally at block end, so a
    // setPosition() racing inside the block loses and takes effect next
    // block (documented in the header).
    position_.store (blockStart + numSamples, std::memory_order_release);

    if (pin != nullptr)
        pin->readers.fetch_sub (1, std::memory_order_release);
}

} // namespace phree::dsp
