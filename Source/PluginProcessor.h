#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <memory>

#include "dsp/Crossover.h"
#include "dsp/BandEnhancer.h"
#include "dsp/LookaheadLimiter.h"
#include "dsp/Dither.h"

namespace ParamIDs
{
    inline constexpr const char* input        = "input";
    inline constexpr const char* ceiling      = "ceiling";
    inline constexpr const char* limRelease   = "limRelease";
    inline constexpr const char* lookahead    = "lookahead";
    inline constexpr const char* mix          = "mix";
    inline constexpr const char* mixMode      = "mixMode";
    inline constexpr const char* output       = "output";
    inline constexpr const char* autoComp     = "autoComp";
    inline constexpr const char* attack       = "attack";
    inline constexpr const char* release      = "release";
    inline constexpr const char* knee         = "knee";
    inline constexpr const char* safe         = "safe";
    inline constexpr const char* oversampling = "oversampling";
    inline constexpr const char* dither       = "dither";

    inline juce::String xover (int i)   { return "xover"   + juce::String (i + 1); } // 0..4
    inline juce::String thresh (int b)  { return "thresh"  + juce::String (b + 1); } // 0..5
    inline juce::String enhance (int b) { return "enhance" + juce::String (b + 1); }
    inline juce::String gain (int b)    { return "gain"    + juce::String (b + 1); }
    inline juce::String solo (int b)    { return "solo"    + juce::String (b + 1); }
    inline juce::String bypass (int b)  { return "bypass"  + juce::String (b + 1); }
}

class MAudioProcessor : public juce::AudioProcessor
{
public:
    static constexpr int numBands = mdsp::Crossover6::numBands;
    static constexpr int numSplits = mdsp::Crossover6::numSplits;

    MAudioProcessor();
    ~MAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "=M="; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::AudioProcessorValueTreeState apvts;

    // Meter values written by the audio thread, read by the GUI.
    std::atomic<float> inputPeakDb { -100.0f };
    std::atomic<float> outputPeakDb { -100.0f };
    std::atomic<float> limiterGrDb { 0.0f };
    std::array<std::atomic<float>, numBands> bandGrDb {};

private:
    void configureOversampling (int index);
    void updateLatency();
    int lookaheadSamplesFor (float ms) const;

    struct Params
    {
        std::atomic<float>* input; std::atomic<float>* ceiling; std::atomic<float>* limRelease;
        std::atomic<float>* lookahead; std::atomic<float>* mix; std::atomic<float>* mixMode;
        std::atomic<float>* output; std::atomic<float>* autoComp; std::atomic<float>* attack;
        std::atomic<float>* release; std::atomic<float>* knee; std::atomic<float>* safe;
        std::atomic<float>* oversampling; std::atomic<float>* dither;
        std::array<std::atomic<float>*, numSplits> xover;
        std::array<std::atomic<float>*, numBands> thresh, enhance, gain, solo, bypass;
    } p;

    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 3> oversamplers;
    int currentOs = -1;
    int osFactor = 1;
    double hostRate = 44100.0;
    int maxBlock = 512;
    int numChannels = 2;
    float currentLookaheadMs = -1.0f;

    mdsp::Crossover6 crossover;
    std::array<mdsp::BandEnhancer, numBands> bands;
    mdsp::LookaheadLimiter limiter;
    mdsp::DelayRing dryDelay;
    mdsp::Dither dither;

    std::array<juce::AudioBuffer<float>, numBands> bandBuffers;
    juce::AudioBuffer<float> dryBuffer;

    float lastInGain = 1.0f, lastOutGain = 1.0f, lastMix = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MAudioProcessor)
};
