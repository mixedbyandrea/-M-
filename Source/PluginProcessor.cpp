#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

namespace
{
    constexpr float maxLookaheadMs = 5.0f;
    const std::array<float, 5> defaultXovers { 80.0f, 250.0f, 1000.0f, 4000.0f, 10000.0f };

    juce::NormalisableRange<float> freqRange()
    {
        juce::NormalisableRange<float> r (20.0f, 20000.0f, 1.0f);
        r.setSkewForCentre (1000.0f);
        return r;
    }

    juce::NormalisableRange<float> timeRange (float lo, float hi, float centre)
    {
        juce::NormalisableRange<float> r (lo, hi, 0.01f);
        r.setSkewForCentre (centre);
        return r;
    }

    juce::String dbText (float v, int) { return juce::String (v, 1) + " dB"; }
    juce::String msText (float v, int) { return v < 10.0f ? juce::String (v, 2) + " ms" : juce::String (v, 0) + " ms"; }
    juce::String pctText (float v, int) { return juce::String (juce::roundToInt (v)) + " %"; }
    juce::String hzText (float v, int) { return v >= 1000.0f ? juce::String (v / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; }
}

//==============================================================================
MAudioProcessor::MAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MState", createParameterLayout())
{
    auto get = [this] (const juce::String& id) { return apvts.getRawParameterValue (id); };

    p.input = get (ParamIDs::input);           p.ceiling = get (ParamIDs::ceiling);
    p.limRelease = get (ParamIDs::limRelease); p.lookahead = get (ParamIDs::lookahead);
    p.mix = get (ParamIDs::mix);               p.mixMode = get (ParamIDs::mixMode);
    p.output = get (ParamIDs::output);         p.autoComp = get (ParamIDs::autoComp);
    p.attack = get (ParamIDs::attack);         p.release = get (ParamIDs::release);
    p.knee = get (ParamIDs::knee);             p.safe = get (ParamIDs::safe);
    p.oversampling = get (ParamIDs::oversampling);
    p.dither = get (ParamIDs::dither);

    for (int i = 0; i < numSplits; ++i)
        p.xover[(size_t) i] = get (ParamIDs::xover (i));

    for (int b = 0; b < numBands; ++b)
    {
        p.thresh[(size_t) b]  = get (ParamIDs::thresh (b));
        p.enhance[(size_t) b] = get (ParamIDs::enhance (b));
        p.gain[(size_t) b]    = get (ParamIDs::gain (b));
        p.solo[(size_t) b]    = get (ParamIDs::solo (b));
        p.bypass[(size_t) b]  = get (ParamIDs::bypass (b));
        bandGrDb[(size_t) b].store (0.0f);
    }
}

APVTS::ParameterLayout MAudioProcessor::createParameterLayout()
{
    using namespace juce;
    APVTS::ParameterLayout layout;

    auto addFloat = [&layout] (const String& id, const String& name, NormalisableRange<float> range,
                               float def, std::function<String (float, int)> toText)
    {
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { id, 1 }, name, range, def,
            AudioParameterFloatAttributes().withStringFromValueFunction (std::move (toText))));
    };

    auto addBool = [&layout] (const String& id, const String& name, bool def)
    {
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
    };

    // Limiter / global
    addFloat (ParamIDs::input,      "Input",           { -12.0f, 24.0f, 0.01f }, 0.0f, dbText);
    addFloat (ParamIDs::ceiling,    "Ceiling",         { -12.0f, 0.0f, 0.01f }, -0.3f, dbText);
    addFloat (ParamIDs::limRelease, "Limiter Release", timeRange (1.0f, 1000.0f, 80.0f), 80.0f, msText);
    addFloat (ParamIDs::lookahead,  "Lookahead",       timeRange (0.25f, maxLookaheadMs, 1.5f), 1.5f, msText);
    addFloat (ParamIDs::mix,        "Dry/Wet",         { 0.0f, 100.0f, 0.1f }, 100.0f, pctText);
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::mixMode, 1 }, "Mix Mode",
                                                        StringArray { "Into Limiter", "Parallel" }, 0));
    addFloat (ParamIDs::output,     "Output",          { -24.0f, 12.0f, 0.01f }, 0.0f, dbText);
    addBool  (ParamIDs::autoComp,   "Auto Comp", false);

    // Pre-process (shared by all bands)
    addFloat (ParamIDs::attack,  "Attack",  timeRange (0.05f, 50.0f, 2.0f), 1.0f, msText);
    addFloat (ParamIDs::release, "Release", timeRange (5.0f, 2000.0f, 150.0f), 150.0f, msText);
    addFloat (ParamIDs::knee,    "Knee",    { 0.0f, 12.0f, 0.01f }, 6.0f, dbText);
    addBool  (ParamIDs::safe,    "Safe Mode", false);

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::oversampling, 1 }, "Oversampling",
                                                        StringArray { "1x", "2x", "4x" }, 1));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::dither, 1 }, "Dither",
                                                        StringArray { "Off", "24 bit", "20 bit", "16 bit" }, 0));

    for (int i = 0; i < numSplits; ++i)
        addFloat (ParamIDs::xover (i), "Crossover " + String (i + 1), freqRange(), defaultXovers[(size_t) i], hzText);

    for (int b = 0; b < numBands; ++b)
    {
        const auto n = " " + String (b + 1);
        addFloat (ParamIDs::thresh (b),  "Threshold" + n, { -36.0f, 0.0f, 0.01f }, -3.0f, dbText);
        addFloat (ParamIDs::enhance (b), "Enhance" + n,   { 0.0f, 125.0f, 0.1f }, 0.0f, pctText);
        addFloat (ParamIDs::gain (b),    "Gain" + n,      { -12.0f, 12.0f, 0.01f }, 0.0f, dbText);
        addBool  (ParamIDs::solo (b),    "Solo" + n, false);
        addBool  (ParamIDs::bypass (b),  "Bypass" + n, false);
    }

    return layout;
}

//==============================================================================
bool MAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void MAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    hostRate = sampleRate;
    maxBlock = std::max (1, samplesPerBlock);
    numChannels = juce::jlimit (1, 2, getTotalNumOutputChannels());

    for (size_t i = 0; i < oversamplers.size(); ++i)
    {
        oversamplers[i] = std::make_unique<juce::dsp::Oversampling<float>> (
            (size_t) numChannels, i, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        oversamplers[i]->initProcessing ((size_t) maxBlock);
    }

    const int maxOsBlock = maxBlock * 4;
    for (auto& b : bandBuffers)
        b.setSize (numChannels, maxOsBlock, false, true, false);
    dryBuffer.setSize (numChannels, maxOsBlock, false, true, false);

    const int maxL = 4 * ((int) std::ceil (maxLookaheadMs * 0.001 * hostRate) + 1);
    limiter.prepare (numChannels, maxL);
    dryDelay.prepare (numChannels, maxL);

    lastInGain = juce::Decibels::decibelsToGain (p.input->load());
    lastMix = p.mix->load() * 0.01f;
    lastOutGain = 1.0f;

    currentOs = -1;
    currentLookaheadMs = -1.0f;
    configureOversampling (juce::jlimit (0, 2, (int) p.oversampling->load()));
}

int MAudioProcessor::lookaheadSamplesFor (float ms) const
{
    // Whole host samples, so the reported latency is exact.
    const int hostSamples = std::max (1, (int) std::round (ms * 0.001 * hostRate));
    return hostSamples * osFactor;
}

void MAudioProcessor::configureOversampling (int index)
{
    currentOs = index;
    osFactor = 1 << index;
    const double rate = hostRate * osFactor;

    oversamplers[(size_t) index]->reset();
    crossover.prepare (rate, numChannels);
    for (auto& b : bands)
        b.prepare (rate);

    limiter.setRelease (p.limRelease->load(), rate);
    currentLookaheadMs = p.lookahead->load();
    const int L = lookaheadSamplesFor (currentLookaheadMs);
    limiter.setLookahead (L);
    dryDelay.setDelay (L);

    updateLatency();
}

void MAudioProcessor::updateLatency()
{
    const int osLatency = (int) std::round (oversamplers[(size_t) currentOs]->getLatencyInSamples());
    setLatencySamples (osLatency + limiter.getLookahead() / osFactor);
}

//==============================================================================
void MAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn = getTotalNumInputChannels();
    for (int c = numIn; c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, buffer.getNumSamples());

    const int nCh = std::min (numChannels, buffer.getNumChannels());
    const int total = buffer.getNumSamples();
    if (nCh == 0 || total == 0)
        return;

    // ---- parameter updates (block rate) --------------------------------------
    const int osIndex = juce::jlimit (0, 2, (int) p.oversampling->load());
    if (osIndex != currentOs)
        configureOversampling (osIndex);

    const double osRate = hostRate * osFactor;

    if (! juce::exactlyEqual (p.lookahead->load(), currentLookaheadMs))
    {
        currentLookaheadMs = p.lookahead->load();
        const int L = lookaheadSamplesFor (currentLookaheadMs);
        if (L != limiter.getLookahead())
        {
            limiter.setLookahead (L);
            dryDelay.setDelay (L);
            updateLatency();
        }
    }

    std::array<float, numSplits> xf {};
    for (int i = 0; i < numSplits; ++i)
        xf[(size_t) i] = p.xover[(size_t) i]->load();
    crossover.setFrequencies (xf);

    const bool safe = p.safe->load() > 0.5f;
    const float attack = p.attack->load(), release = p.release->load(), knee = p.knee->load();

    bool anySolo = false;
    std::array<bool, numBands> solo {}, bypass {};
    for (int b = 0; b < numBands; ++b)
    {
        solo[(size_t) b] = p.solo[(size_t) b]->load() > 0.5f;
        bypass[(size_t) b] = p.bypass[(size_t) b]->load() > 0.5f;
        anySolo = anySolo || solo[(size_t) b];

        bands[(size_t) b].setParameters (p.thresh[(size_t) b]->load(), p.enhance[(size_t) b]->load(),
                                         p.gain[(size_t) b]->load(), attack, release, knee, safe);
    }

    limiter.setCeilingDb (p.ceiling->load());
    limiter.setRelease (p.limRelease->load(), osRate);
    dither.setBits (std::array<int, 4> { 0, 24, 20, 16 }[(size_t) juce::jlimit (0, 3, (int) p.dither->load())]);

    const bool parallel = (int) p.mixMode->load() == 1;
    const float inDb = p.input->load();
    const float inGain = juce::Decibels::decibelsToGain (inDb);
    const float outGain = juce::Decibels::decibelsToGain (p.output->load() - (p.autoComp->load() > 0.5f ? inDb : 0.0f));
    const float mixTarget = anySolo ? 1.0f : p.mix->load() * 0.01f;
    const float ceilingLin = juce::Decibels::decibelsToGain (p.ceiling->load());

    // ---- input gain + metering ---------------------------------------------
    buffer.applyGainRamp (0, total, lastInGain, inGain);
    lastInGain = inGain;
    float inPeak = 0.0f;
    for (int c = 0; c < nCh; ++c)
        inPeak = std::max (inPeak, buffer.getMagnitude (c, 0, total));

    float limMinGain = 1.0f;
    std::array<float, numBands> bandGr {};

    auto& os = *oversamplers[(size_t) currentOs];

    // ---- oversampled processing, in chunks of at most maxBlock --------------
    for (int start = 0; start < total; start += maxBlock)
    {
        const int n = std::min (maxBlock, total - start);
        juce::dsp::AudioBlock<float> hostBlock (buffer.getArrayOfWritePointers(), (size_t) nCh, (size_t) start, (size_t) n);

        auto osBlock = os.processSamplesUp (juce::dsp::AudioBlock<const float> (hostBlock));
        const int N = (int) osBlock.getNumSamples();

        float* io[2] = { osBlock.getChannelPointer (0), nCh > 1 ? osBlock.getChannelPointer (1) : nullptr };
        float* dry[2] = { dryBuffer.getWritePointer (0), nCh > 1 ? dryBuffer.getWritePointer (1) : nullptr };

        // split into bands; the dry path is the sum of the untouched bands
        // (phase-matched to the wet path, so dry/wet never comb-filters)
        std::array<float, numBands> split {};
        for (int c = 0; c < nCh; ++c)
        {
            for (int s = 0; s < N; ++s)
            {
                crossover.processSample (c, io[c][s], split);
                float sum = 0.0f;
                for (int b = 0; b < numBands; ++b)
                {
                    bandBuffers[(size_t) b].setSample (c, s, split[(size_t) b]);
                    sum += split[(size_t) b];
                }
                dry[c][s] = sum;
            }
        }
        crossover.snapToZero();

        // per-band pre-process + enhance, then wet sum
        for (int c = 0; c < nCh; ++c)
            juce::FloatVectorOperations::clear (io[c], N);

        for (int b = 0; b < numBands; ++b)
        {
            auto& bb = bandBuffers[(size_t) b];
            float* bp[2] = { bb.getWritePointer (0), nCh > 1 ? bb.getWritePointer (1) : nullptr };

            if (! bypass[(size_t) b])
            {
                bands[(size_t) b].process (bp, nCh, N);
                bandGr[(size_t) b] = std::max (bandGr[(size_t) b], bands[(size_t) b].getGainReductionDb());
            }

            if (! anySolo || solo[(size_t) b])
                for (int c = 0; c < nCh; ++c)
                    juce::FloatVectorOperations::add (io[c], bp[c], N);
        }

        // dry/wet + limiter
        const float mixStep = (mixTarget - lastMix) / (float) N;

        if (! parallel)
        {
            float m = lastMix;
            for (int s = 0; s < N; ++s)
            {
                m += mixStep;
                for (int c = 0; c < nCh; ++c)
                    io[c][s] = dry[c][s] + m * (io[c][s] - dry[c][s]);
            }
            limMinGain = std::min (limMinGain, limiter.process (io, nCh, N));
        }
        else
        {
            limMinGain = std::min (limMinGain, limiter.process (io, nCh, N));

            float m = lastMix;
            float frame[2];
            for (int s = 0; s < N; ++s)
            {
                m += mixStep;
                for (int c = 0; c < nCh; ++c) frame[c] = dry[c][s];
                dryDelay.processFrame (frame, nCh);
                for (int c = 0; c < nCh; ++c)
                    io[c][s] = frame[c] + m * (io[c][s] - frame[c]);
            }
        }
        lastMix = mixTarget;

        os.processSamplesDown (hostBlock);

        // sample-peak safety after the downsampling filter
        if (! parallel || mixTarget >= 0.999f)
            for (int c = 0; c < nCh; ++c)
                juce::FloatVectorOperations::clip (hostBlock.getChannelPointer ((size_t) c),
                                                   hostBlock.getChannelPointer ((size_t) c), -ceilingLin, ceilingLin, n);
    }

    // ---- output gain, dither, metering --------------------------------------
    buffer.applyGainRamp (0, total, lastOutGain, outGain);
    lastOutGain = outGain;
    dither.process (buffer.getArrayOfWritePointers(), nCh, total);

    float outPeak = 0.0f;
    for (int c = 0; c < nCh; ++c)
        outPeak = std::max (outPeak, buffer.getMagnitude (c, 0, total));

    inputPeakDb.store (juce::Decibels::gainToDecibels (inPeak, -100.0f));
    outputPeakDb.store (juce::Decibels::gainToDecibels (outPeak, -100.0f));
    limiterGrDb.store (-juce::Decibels::gainToDecibels (limMinGain, -60.0f));
    for (int b = 0; b < numBands; ++b)
        bandGrDb[(size_t) b].store (bypass[(size_t) b] ? 0.0f : bandGr[(size_t) b]);
}

//==============================================================================
void MAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void MAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* MAudioProcessor::createEditor()
{
    return new MAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MAudioProcessor();
}
