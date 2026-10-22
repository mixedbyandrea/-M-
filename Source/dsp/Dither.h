#pragma once

#include <juce_core/juce_core.h>
#include <cmath>

namespace mdsp
{

/** TPDF dither + quantisation to a target word length (0 = off). */
class Dither
{
public:
    void setBits (int newBits)
    {
        bits = newBits;
        if (bits > 0)
        {
            q = 1.0f / (float) (1 << (bits - 1));
            invQ = 1.0f / q;
        }
    }

    void process (float* const* ch, int numCh, int numSamples) noexcept
    {
        if (bits <= 0)
            return;

        for (int c = 0; c < numCh; ++c)
            for (int s = 0; s < numSamples; ++s)
            {
                const float d = (rng.nextFloat() - rng.nextFloat()) * q;
                ch[c][s] = std::round ((ch[c][s] + d) * invQ) * q;
            }
    }

private:
    juce::Random rng { 0x4d4d };
    int bits = 0;
    float q = 0.0f, invQ = 0.0f;
};

} // namespace mdsp
