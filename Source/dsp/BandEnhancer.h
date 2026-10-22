#pragma once

#include <juce_core/juce_core.h>
#include <cmath>
#include <algorithm>

namespace mdsp
{

/** One band of the =M= "Pre-Process + Enhance" stage.

    Modelled on the published behaviour of the Oxford Limiter pre-processor
    (see docs/ENHANCE.md):

      1. Enhance adds a programme loudness boost in front of a soft-knee
         leveller. The leveller holds the slow envelope at the threshold, so
         the boost mostly lifts the body of the signal rather than the peaks.
      2. Fast transients that the envelope cannot catch are rounded by a
         threshold-normalised soft-saturation curve instead of being clipped,
         which trades a little harmonic density for loudness.
      3. Normal mode: Enhance 0 % removes the shaping completely, so the band
         is a conventional leveller. 0-100 % fades the shaping in and raises
         the boost; 100-125 % only pushes the boost harder.
      4. Safe mode: the shaping curve is always fully engaged (signals at all
         levels are processed) and Enhance only changes the boost law.

    Runs at the oversampled rate so the shaper does not alias.
*/
class BandEnhancer
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        updateCoefficients();
        reset();
    }

    void reset()
    {
        env = 0.0f;
        curBoost = targetBoost;
        curOutGain = targetOutGain;
        curShapeMix = targetShapeMix;
        maxGrDb = 0.0f;
    }

    void setParameters (float thresholdDb, float enhancePercent, float outGainDb,
                        float attackMs, float releaseMs, float kneeDb, bool safeMode)
    {
        const float e = juce::jlimit (0.0f, 1.25f, enhancePercent * 0.01f);

        float boostDb, shapeMix;

        if (safeMode)
        {
            // Shaping permanently on; Enhance changes the loudness law only.
            boostDb  = 4.0f * e + 2.0f * e * e;     // 0 .. ~8.1 dB
            shapeMix = 1.0f;
        }
        else
        {
            const float body  = std::min (e, 1.0f);
            const float extra = std::max (e - 1.0f, 0.0f); // 0 .. 0.25
            boostDb  = 6.0f * body + 10.0f * extra;          // 0 .. 8.5 dB
            shapeMix = body;
        }

        targetBoost    = juce::Decibels::decibelsToGain (boostDb);
        targetShapeMix = shapeMix;
        targetOutGain  = juce::Decibels::decibelsToGain (outGainDb);

        thrDb  = thresholdDb;
        thrLin = juce::Decibels::decibelsToGain (thresholdDb);
        invThr = 1.0f / thrLin;
        kneeW  = std::max (kneeDb, 0.0f);

        if (! juce::exactlyEqual (attackMs, attMs) || ! juce::exactlyEqual (releaseMs, relMs))
        {
            attMs = attackMs;
            relMs = releaseMs;
            updateCoefficients();
        }
    }

    /** Processes channels in place. Stereo is linked (max of channels). */
    void process (float* const* ch, int numCh, int numSamples) noexcept
    {
        const float inv = 1.0f / (float) std::max (numSamples, 1);
        const float dBoost = (targetBoost - curBoost) * inv;
        const float dOut   = (targetOutGain - curOutGain) * inv;
        const float dMix   = (targetShapeMix - curShapeMix) * inv;

        float worstGain = 1.0f;

        for (int s = 0; s < numSamples; ++s)
        {
            curBoost += dBoost;
            curOutGain += dOut;
            curShapeMix += dMix;

            float peak = 0.0f;
            for (int c = 0; c < numCh; ++c)
                peak = std::max (peak, std::abs (ch[c][s] * curBoost));

            // branching peak envelope
            const float coef = peak > env ? attCoef : relCoef;
            env = coef * env + (1.0f - coef) * peak;

            const float g = computeGain (env);
            worstGain = std::min (worstGain, g);

            for (int c = 0; c < numCh; ++c)
            {
                const float v = ch[c][s] * curBoost * g;
                const float u = v * invThr;
                const float shaped = thrLin * softSat (u);
                ch[c][s] = (v + curShapeMix * (shaped - v)) * curOutGain;
            }
        }

        curBoost = targetBoost;
        curOutGain = targetOutGain;
        curShapeMix = targetShapeMix;

        maxGrDb = -juce::Decibels::gainToDecibels (worstGain, -60.0f);
    }

    /** Gain reduction of the last processed block (positive dB). */
    float getGainReductionDb() const noexcept { return maxGrDb; }

    /** The shaping curve, normalised to threshold = 1. Public for the tests/GUI. */
    static inline float softSat (float u) noexcept
    {
        constexpr float knee = 0.6f;   // shaping starts ~4.4 dB under threshold
        constexpr float ceil = 1.12f;  // asymptote ~+1 dB over threshold
        constexpr float span = ceil - knee;

        const float a = std::abs (u);
        if (a <= knee)
            return u;

        const float y = knee + span * std::tanh ((a - knee) / span);
        return u < 0.0f ? -y : y;
    }

private:
    /** Soft-knee, infinite-ratio leveller (levelling gain from the envelope). */
    inline float computeGain (float level) const noexcept
    {
        if (level < 1.0e-6f)
            return 1.0f;

        const float lvlDb = 20.0f * std::log10 (level);
        const float over = lvlDb - thrDb;
        float grDb;

        if (2.0f * over <= -kneeW)
            return 1.0f;

        if (kneeW > 0.0f && 2.0f * std::abs (over) <= kneeW)
        {
            const float t = over + 0.5f * kneeW;
            grDb = t * t / (2.0f * kneeW);
        }
        else
        {
            grDb = over;
        }

        return std::pow (10.0f, -grDb * 0.05f);
    }

    void updateCoefficients()
    {
        auto timeToCoef = [this] (float ms)
        {
            const double t = std::max (0.01, (double) ms) * 0.001;
            return (float) std::exp (-1.0 / (t * fs));
        };

        attCoef = timeToCoef (attMs);
        relCoef = timeToCoef (relMs);
    }

    double fs = 44100.0;
    float attMs = 1.0f, relMs = 150.0f;
    float attCoef = 0.0f, relCoef = 0.0f;

    float thrDb = 0.0f, thrLin = 1.0f, invThr = 1.0f, kneeW = 6.0f;

    float targetBoost = 1.0f, curBoost = 1.0f;
    float targetOutGain = 1.0f, curOutGain = 1.0f;
    float targetShapeMix = 0.0f, curShapeMix = 0.0f;

    float env = 0.0f;
    float maxGrDb = 0.0f;
};

} // namespace mdsp
