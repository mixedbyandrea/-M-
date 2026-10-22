#pragma once

#include <juce_core/juce_core.h>
#include <vector>
#include <cmath>
#include <algorithm>

namespace mdsp
{

/** Fixed-capacity per-channel delay used for latency-matched dry signals. */
class DelayRing
{
public:
    void prepare (int numChannels, int maxDelay)
    {
        size = maxDelay + 1;
        buf.assign ((size_t) numChannels, std::vector<float> ((size_t) size, 0.0f));
        pos = 0;
    }

    void setDelay (int d) { delay = juce::jlimit (0, size - 1, d); reset(); }
    void reset() { for (auto& b : buf) std::fill (b.begin(), b.end(), 0.0f); pos = 0; }

    /** Pushes one frame (all channels) and returns delayed samples in place. */
    inline void processFrame (float* frame, int numCh) noexcept
    {
        int readPos = pos - delay;
        if (readPos < 0) readPos += size;

        for (int c = 0; c < numCh; ++c)
        {
            auto& b = buf[(size_t) c];
            b[(size_t) pos] = frame[c];
            frame[c] = b[(size_t) readPos];
        }

        if (++pos >= size) pos = 0;
    }

private:
    std::vector<std::vector<float>> buf;
    int size = 1, pos = 0, delay = 0;
};

/** Stereo-linked look-ahead brickwall limiter.

    Gain path: required gain -> instant-attack / exponential release ->
    sliding minimum over (L + 1) samples -> moving average over L samples.
    With the audio delayed by L samples this guarantees the applied gain has
    fully reached the required value when the peak arrives, with a smooth
    (no-click) attack ramp of length L. Run it oversampled for true-peak control.
*/
class LookaheadLimiter
{
public:
    void prepare (int numChannels, int maxLookaheadSamples)
    {
        maxL = std::max (1, maxLookaheadSamples);
        audio.prepare (numChannels, maxL);
        holdVals.assign ((size_t) maxL + 2, 1.0f);
        holdIdx.assign ((size_t) maxL + 2, 0);
        boxBuf.assign ((size_t) maxL + 1, 1.0f);
        setLookahead (lookahead);
    }

    void setLookahead (int samples)
    {
        lookahead = juce::jlimit (1, maxL, samples);
        audio.setDelay (lookahead);
        reset();
    }

    int getLookahead() const noexcept { return lookahead; }

    void reset()
    {
        audio.reset();
        std::fill (boxBuf.begin(), boxBuf.end(), 1.0f);
        boxSum = (double) lookahead;
        boxPos = 0;
        dqHead = dqTail = 0;
        sampleIndex = 0;
        rel = 1.0f;
    }

    void setCeilingDb (float db)   { ceiling = juce::Decibels::decibelsToGain (db); }
    void setRelease (float ms, double fs)
    {
        const double t = std::max (0.1, (double) ms) * 0.001;
        relCoef = (float) std::exp (-1.0 / (t * fs));
    }

    /** In-place processing. Returns the minimum gain applied in this block. */
    float process (float* const* ch, int numCh, int numSamples) noexcept
    {
        float minGain = 1.0f;
        float frame[8];
        const int cap = (int) holdVals.size();

        for (int s = 0; s < numSamples; ++s)
        {
            float peak = 0.0f;
            for (int c = 0; c < numCh; ++c)
            {
                frame[c] = ch[c][s];
                peak = std::max (peak, std::abs (frame[c]));
            }

            const float req = peak > ceiling ? ceiling / peak : 1.0f;

            // instant attack, exponential release
            rel = 1.0f - (1.0f - rel) * relCoef;
            rel = std::min (rel, req);

            // sliding minimum over lookahead + 1 samples (monotonic deque):
            // drop expired entries first so the ring never holds more than L + 1
            while (dqHead != dqTail && holdIdx[(size_t) dqHead] <= sampleIndex - (juce::int64) (lookahead + 1))
                dqHead = (dqHead + 1) % cap;

            while (dqTail != dqHead)
            {
                const int last = (dqTail - 1 + cap) % cap;
                if (holdVals[(size_t) last] >= rel) dqTail = last; else break;
            }
            holdVals[(size_t) dqTail] = rel;
            holdIdx[(size_t) dqTail] = sampleIndex;
            dqTail = (dqTail + 1) % cap;

            const float held = holdVals[(size_t) dqHead];

            // moving average over lookahead samples
            boxSum += (double) held - (double) boxBuf[(size_t) boxPos];
            boxBuf[(size_t) boxPos] = held;
            if (++boxPos >= lookahead) boxPos = 0;

            const float g = std::min (1.0f, (float) (boxSum / (double) lookahead));
            minGain = std::min (minGain, g);

            audio.processFrame (frame, numCh);
            for (int c = 0; c < numCh; ++c)
                ch[c][s] = frame[c] * g;

            ++sampleIndex;
        }

        // stop the running sum drifting over long sessions
        if ((sampleIndex & 0xFFFF) < numSamples)
        {
            double sum = 0.0;
            for (int i = 0; i < lookahead; ++i) sum += boxBuf[(size_t) i];
            boxSum = sum;
        }

        return minGain;
    }

private:
    DelayRing audio;
    std::vector<float> holdVals;
    std::vector<juce::int64> holdIdx;
    std::vector<float> boxBuf;
    double boxSum = 1.0;
    int boxPos = 0, dqHead = 0, dqTail = 0;
    juce::int64 sampleIndex = 0;

    int maxL = 1, lookahead = 1;
    float ceiling = 1.0f, relCoef = 0.999f, rel = 1.0f;
};

} // namespace mdsp
