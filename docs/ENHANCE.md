# How the Oxford Limiter "Enhance" works, and how =M= models it

## What Sonnox publishes

The Oxford Limiter has a **Pre-Process** section (Attack, Release, Knee, Enhance)
that runs before the brickwall limiter. The manual describes Enhance like this:

- **0 – 100 %** sets how much programme loudness boost the enhancer adds.
- **100 – 125 %** behaves the same, but pushes harder.
- The enhancement is fully engaged at **100 % and above** in Normal mode.
- At **0 %** the enhancement is removed, and the Pre-Process section works as a
  conventional programme leveller.
- **Safe Mode**: the enhance processing is permanently engaged to control peaks;
  the Enhance control then changes the *law* of the loudness boost. Because
  signals at all levels are processed, the dynamics change slightly even at 0 %.
- It raises perceived loudness and presence by changing the signal's dynamic
  **and harmonic** content, while avoiding conventional sample clipping (so it
  sounds less harsh than clipping into a limiter). Pushed hard it becomes
  audibly aggressive.

Sonnox has never published the actual algorithm, so =M= does not copy it.
=M= is built to behave the same way as described above, so the controls
respond the way an Oxford user expects.

## The =M= model (per band)

```
band in ─► × boost ─► envelope ─► soft-knee leveller ─► soft-saturation ─► × band gain ─► out
            (Enhance)   (Attack/     (Threshold, Knee,     (threshold-
                         Release)     ratio ∞)              normalised curve)
```

1. **Loudness boost.** Enhance adds gain in front of the leveller
   (Normal: up to +6 dB at 100 %, up to +8.5 dB at 125 %).
2. **Leveller.** A peak envelope (Attack/Release) drives a soft-knee,
   infinite-ratio gain computer at the band Threshold. It holds the slow
   envelope at the threshold, so the boost lifts the body and the tails, not
   the peaks.
3. **Shaping instead of clipping.** Fast transients that the envelope cannot
   catch go through a curve normalised to the threshold. It is linear up to
   about −4.4 dB under threshold and then bends smoothly (tanh) towards about
   +1 dB over it. That rounding adds harmonic density instead of a hard clip.
   In Normal mode it is blended in with Enhance 0 → 100 %. At 0 % there is no
   shaping, which matches the manual's "conventional levelling".
4. **Safe Mode.** The shaping is always fully on, and Enhance changes only the
   boost law (gentler curve, up to about +8 dB at 125 %).
5. **Oversampled.** All of this runs at 2× or 4× so the shaping doesn't alias.

The six bands are summed and fed into a **look-ahead, stereo-linked, true-peak
brickwall limiter** (smooth attack ramp, exponential release, oversampled), with
a final sample-peak guard at the ceiling.

## What =M= adds

- **6-band split**: phase-coherent Linkwitz-Riley 24 dB/oct crossovers with
  all-pass compensation. With nothing processing, the bands sum back flat
  (tested to within 0.002 dB).
- **Threshold, Enhance, Gain, Solo, Bypass on each band.**
- **Dry/Wet** with two modes:
  - *Into Limiter* (default): the dry/wet blend feeds the limiter, so the
    ceiling is always respected.
  - *Parallel*: the dry signal is blended after the limiter. This is classic
    parallel processing, so peaks can exceed the ceiling below 100 % wet.

  The dry signal is the sum of the untouched bands, delayed to line up, so
  blending never causes comb filtering.
- **Auto Comp** turns the output down by the input gain, for level-matched A/B.
- **Dither** (TPDF) to 24, 20 or 16 bit.

## Honest limits

This is a model built from the documented behaviour, not a bit-exact clone.
Expect the same type of results (loudness, density, transient rounding, the
same control feel), not a null test against the Oxford. To get closer, A/B them
on the same material and tune these constants in `Source/dsp/BandEnhancer.h`:

- boost law: `6.0f * body + 10.0f * extra`
- shaping curve: `knee = 0.6f`, `ceil = 1.12f`
