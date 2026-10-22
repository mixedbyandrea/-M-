#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>

namespace mdsp
{

/** 6-band, phase-coherent Linkwitz-Riley (24 dB/oct) crossover.

    Tree layout: the signal is split at f1, the high side is split at f2, and so on.
    Each lower band gets all-pass filters for the crossover points it never went
    through, so the six bands sum back to a flat magnitude response (an all-pass
    of the input). This keeps the plugin transparent when nothing is processing.
*/
class Crossover6
{
public:
    static constexpr int numBands = 6;
    static constexpr int numSplits = numBands - 1;

    void prepare (double sampleRate, int numChannels)
    {
        juce::dsp::ProcessSpec spec { sampleRate, 1, (juce::uint32) numChannels };

        for (auto& f : splits)
        {
            f.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
            f.prepare (spec);
        }

        for (auto& row : allpass)
            for (auto& f : row)
            {
                f.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
                f.prepare (spec);
            }

        fs = sampleRate;
        setFrequencies (freqs);
        reset();
    }

    void reset()
    {
        for (auto& f : splits) f.reset();
        for (auto& row : allpass) for (auto& f : row) f.reset();
    }

    /** Frequencies are clamped so they stay ascending and below Nyquist. */
    void setFrequencies (const std::array<float, numSplits>& newFreqs)
    {
        const auto maxF = (float) (fs * 0.45);
        float prev = 10.0f;

        for (int i = 0; i < numSplits; ++i)
        {
            auto f = juce::jlimit (prev * 1.05f, maxF, newFreqs[(size_t) i]);
            freqs[(size_t) i] = f;
            prev = f;
            splits[(size_t) i].setCutoffFrequency (f);
        }

        // band k (0..3) needs all-pass at splits k+1 .. 4 (0-based)
        for (int k = 0; k < numSplits - 1; ++k)
            for (int j = k + 1; j < numSplits; ++j)
                allpass[(size_t) k][(size_t) (j - k - 1)].setCutoffFrequency (freqs[(size_t) j]);
    }

    const std::array<float, numSplits>& getFrequencies() const noexcept { return freqs; }

    /** Splits one sample of one channel into the six bands. */
    inline void processSample (int channel, float x, std::array<float, numBands>& out) noexcept
    {
        float rest = x;

        for (int i = 0; i < numSplits; ++i)
        {
            float lo, hi;
            splits[(size_t) i].processSample (channel, rest, lo, hi);
            out[(size_t) i] = lo;
            rest = hi;
        }

        out[numBands - 1] = rest;

        for (int k = 0; k < numSplits - 1; ++k)
            for (int j = 0; j < numSplits - 1 - k; ++j)
                out[(size_t) k] = allpass[(size_t) k][(size_t) j].processSample (channel, out[(size_t) k]);
    }

    void snapToZero() noexcept
    {
        for (auto& f : splits) f.snapToZero();
        for (auto& row : allpass) for (auto& f : row) f.snapToZero();
    }

private:
    double fs = 44100.0;
    std::array<float, numSplits> freqs { 80.0f, 250.0f, 1000.0f, 4000.0f, 10000.0f };
    std::array<juce::dsp::LinkwitzRileyFilter<float>, numSplits> splits;
    std::array<std::array<juce::dsp::LinkwitzRileyFilter<float>, numSplits - 1>, numSplits - 1> allpass;
};

} // namespace mdsp
