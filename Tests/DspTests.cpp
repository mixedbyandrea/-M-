// Offline checks for the =M= DSP. Build with -DM_BUILD_TESTS=ON and run M_Tests.
#include "PluginProcessor.h"
#include <cstdio>

namespace
{
int failures = 0;

void check (bool ok, const char* what, double value)
{
    std::printf ("[%s] %-58s %10.3f\n", ok ? " OK " : "FAIL", what, value);
    if (! ok) ++failures;
}

void setParam (MAudioProcessor& p, const juce::String& id, float plainValue)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (plainValue));
}

struct RunResult { float peak; double rmsOut; double rmsIn; };

/** Runs a signal through the processor and reports peak + RMS (after a warm-up). */
template <typename Gen>
RunResult run (MAudioProcessor& p, double fs, int block, int seconds, Gen gen)
{
    p.prepareToPlay (fs, block);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    const int total = (int) fs * seconds;
    const int warm = (int) fs / 2;
    float peak = 0.0f;
    double sumOut = 0.0, sumIn = 0.0;
    long count = 0;

    for (int pos = 0; pos < total; pos += block)
    {
        std::vector<float> in ((size_t) block);
        for (int s = 0; s < block; ++s)
        {
            in[(size_t) s] = gen (pos + s);
            buf.setSample (0, s, in[(size_t) s]);
            buf.setSample (1, s, in[(size_t) s]);
        }

        p.processBlock (buf, midi);

        if (pos >= warm)
            for (int s = 0; s < block; ++s)
            {
                const float y = buf.getSample (0, s);
                peak = std::max (peak, std::abs (y));
                sumOut += (double) y * y;
                sumIn += (double) in[(size_t) s] * in[(size_t) s];
                ++count;
            }
    }

    return { peak, std::sqrt (sumOut / (double) count), std::sqrt (sumIn / (double) count) };
}

/** 4x oversampled estimate of the inter-sample peak of a buffer. */
float truePeak (const std::vector<float>& x)
{
    juce::dsp::Oversampling<float> os (1, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
    os.initProcessing (x.size());
    std::vector<float> copy = x;
    float* ch[] = { copy.data() };
    juce::dsp::AudioBlock<float> block (ch, 1, copy.size());
    auto up = os.processSamplesUp (block);
    float pk = 0.0f;
    for (size_t i = 0; i < up.getNumSamples(); ++i)
        pk = std::max (pk, std::abs (up.getSample (0, (int) i)));
    return pk;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;

    // M_Tests --snapshot out.png : renders the editor to an image
    if (argc == 3 && juce::String (argv[1]) == "--snapshot")
    {
        MAudioProcessor p;
        p.prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        ed->setSize (1200, 680);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
        out.deleteFile();
        juce::FileOutputStream os (out);
        juce::PNGImageFormat().writeImageToStream (img, os);
        return 0;
    }
    const double fs = 48000.0;
    juce::Random rng (1234);

    // 1. Transparency: no enhance, thresholds at 0 dB, quiet input -> unity gain.
    //    1x: the crossover alone must be flat (white noise).
    //    2x/4x: noise is low-passed at ~16 kHz first, because the oversampling
    //    filters are meant to roll off the last few kHz before Nyquist.
    for (int osIndex = 0; osIndex < 3; ++osIndex)
    {
        MAudioProcessor p;
        setParam (p, ParamIDs::oversampling, (float) osIndex);
        for (int b = 0; b < 6; ++b) setParam (p, ParamIDs::thresh (b), 0.0f);
        juce::dsp::IIR::Filter<float> lp1, lp2;
        lp1.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (fs, 16000.0);
        lp2.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (fs, 16000.0);
        auto r = run (p, fs, 512, 3, [&] (int)
        {
            const float w = (rng.nextFloat() * 2.0f - 1.0f) * 0.05f;
            return osIndex == 0 ? w : lp2.processSample (lp1.processSample (w));
        });
        const double diffDb = juce::Decibels::gainToDecibels (r.rmsOut / r.rmsIn);
        juce::String label = "Neutral settings keep level, OS " + juce::String (1 << osIndex) + "x (dB)";
        check (std::abs (diffDb) < 0.05, label.toRawUTF8(), diffDb);
    }

    // 2. Ceiling holds with +18 dB of drive on loud noise, every oversampling mode
    for (int osIndex = 0; osIndex < 3; ++osIndex)
    {
        MAudioProcessor p;
        setParam (p, ParamIDs::input, 18.0f);
        setParam (p, ParamIDs::ceiling, -1.0f);
        setParam (p, ParamIDs::oversampling, (float) osIndex);
        for (int b = 0; b < 6; ++b) setParam (p, ParamIDs::enhance (b), 100.0f);
        auto r = run (p, fs, 480, 3, [&] (int) { return (rng.nextFloat() * 2.0f - 1.0f) * 0.7f; });
        const float peakDb = juce::Decibels::gainToDecibels (r.peak);
        juce::String label = "Sample peak <= -1 dBFS ceiling, OS " + juce::String (1 << osIndex) + "x (dBFS)";
        check (peakDb <= -0.999f, label.toRawUTF8(), peakDb);
    }

    // 3. True peak with 4x oversampling on a hot sine sweep
    {
        MAudioProcessor p;
        setParam (p, ParamIDs::input, 12.0f);
        setParam (p, ParamIDs::ceiling, -1.0f);
        setParam (p, ParamIDs::oversampling, 2.0f);
        p.prepareToPlay (fs, 256);
        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer midi;
        std::vector<float> out;
        double phase = 0.0;
        for (int pos = 0; pos < (int) fs * 2; pos += 256)
        {
            for (int s = 0; s < 256; ++s)
            {
                const double f = 2000.0 + 14000.0 * (pos + s) / (fs * 2);
                phase += juce::MathConstants<double>::twoPi * f / fs;
                const float v = 0.9f * (float) std::sin (phase);
                buf.setSample (0, s, v); buf.setSample (1, s, v);
            }
            p.processBlock (buf, midi);
            if (pos > (int) fs / 4)
                out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 256);
        }
        const float tp = juce::Decibels::gainToDecibels (truePeak (out));
        check (tp < -0.5f, "True peak (4x OS) stays near ceiling -1 dBFS (dBTP)", tp);
    }

    // 4. Enhance raises loudness at matched peak level
    {
        auto loudness = [&] (float enhance, bool safe)
        {
            MAudioProcessor p;
            setParam (p, ParamIDs::input, 6.0f);
            setParam (p, ParamIDs::safe, safe ? 1.0f : 0.0f);
            for (int b = 0; b < 6; ++b) setParam (p, ParamIDs::enhance (b), enhance);
            juce::Random r2 (99);
            // drum-like: decaying noise bursts
            auto res = run (p, fs, 512, 4, [&] (int n)
            {
                const float envl = std::exp (-(float) (n % 12000) / 1500.0f);
                return (r2.nextFloat() * 2.0f - 1.0f) * 0.5f * envl;
            });
            return juce::Decibels::gainToDecibels (res.rmsOut);
        };

        const float l0 = loudness (0.0f, false), l100 = loudness (100.0f, false), l125 = loudness (125.0f, false);
        const float s0 = loudness (0.0f, true);
        check (l100 - l0 > 1.5f, "Enhance 100% adds loudness vs 0% (dB RMS)", l100 - l0);
        check (l125 > l100, "Enhance 125% louder than 100% (dB RMS)", l125 - l100);
        check (s0 > l0 - 0.01f, "Safe mode at 0% still processes (dB RMS vs normal)", s0 - l0);
    }

    // 5. Dry/wet: 0% wet in parallel mode returns the (delayed) input level
    {
        MAudioProcessor p;
        setParam (p, ParamIDs::mixMode, 1.0f);
        setParam (p, ParamIDs::mix, 0.0f);
        setParam (p, ParamIDs::input, 0.0f);
        for (int b = 0; b < 6; ++b) setParam (p, ParamIDs::enhance (b), 125.0f);
        setParam (p, ParamIDs::oversampling, 0.0f);
        auto r = run (p, fs, 512, 3, [&] (int) { return (rng.nextFloat() * 2.0f - 1.0f) * 0.3f; });
        const double diffDb = juce::Decibels::gainToDecibels (r.rmsOut / r.rmsIn);
        check (std::abs (diffDb) < 0.05, "Mix 0% (parallel) equals dry level (dB)", diffDb);
    }

    // 6. Latency is reported and consistent with the oversampling setting
    {
        MAudioProcessor p;
        setParam (p, ParamIDs::oversampling, 0.0f);
        p.prepareToPlay (fs, 512);
        const int l1 = p.getLatencySamples();
        setParam (p, ParamIDs::oversampling, 2.0f);
        juce::AudioBuffer<float> buf (2, 512); buf.clear();
        juce::MidiBuffer midi;
        p.processBlock (buf, midi);
        const int l4 = p.getLatencySamples();
        check (l1 > 0 && l4 > l1, "Latency reported (1x samples)", l1);
        check (l4 > l1, "Latency grows with 4x oversampling (samples)", l4);
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
