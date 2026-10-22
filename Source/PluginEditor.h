#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "gui/MLookAndFeel.h"

namespace mgui
{
using APVTS = juce::AudioProcessorValueTreeState;

/** Rotary knob with a name above and the value below. */
class Knob : public juce::Component
{
public:
    Knob (APVTS& state, const juce::String& paramId, const juce::String& name);
    void resized() override;
    void paint (juce::Graphics&) override;

    juce::Slider slider;

private:
    juce::String title;
    std::unique_ptr<APVTS::SliderAttachment> attachment;
};

class Toggle : public juce::TextButton
{
public:
    Toggle (APVTS& state, const juce::String& paramId, const juce::String& label);

private:
    std::unique_ptr<APVTS::ButtonAttachment> attachment;
};

class Choice : public juce::ComboBox
{
public:
    Choice (APVTS& state, const juce::String& paramId);

private:
    std::unique_ptr<APVTS::ComboBoxAttachment> attachment;
};

/** Frequency display with six bands, draggable crossover points
    and live gain reduction per band. */
class CrossoverDisplay : public juce::Component
{
public:
    explicit CrossoverDisplay (MAudioProcessor&);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void tick();

private:
    float freqToX (float f) const;
    float xToFreq (float x) const;
    int hitTestSplit (float x) const;
    float splitFreq (int i) const;

    MAudioProcessor& proc;
    std::array<juce::RangedAudioParameter*, MAudioProcessor::numSplits> splitParams {};
    std::array<float, MAudioProcessor::numBands> grDisplay {};
    int hovered = -1, dragging = -1;
};

/** One band's controls. */
class BandStrip : public juce::Component
{
public:
    BandStrip (MAudioProcessor&, int bandIndex);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    MAudioProcessor& proc;
    int band;
    Knob thresh, enhance, gain;
    Toggle solo, bypass;
};

class VerticalMeter : public juce::Component
{
public:
    VerticalMeter (juce::String label, bool isGainReduction) : name (std::move (label)), gr (isGainReduction) {}
    void setLevel (float db);
    void paint (juce::Graphics&) override;

private:
    juce::String name;
    bool gr;
    float shown = -100.0f, peakHold = -100.0f;
    int holdCounter = 0;
};

/** The whole interface at its design size; the editor scales it. */
class MainView : public juce::Component
{
public:
    static constexpr int designW = 1200, designH = 680;

    explicit MainView (MAudioProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

private:
    void drawSection (juce::Graphics&, juce::Rectangle<int>, const juce::String& title);

    MAudioProcessor& proc;
    CrossoverDisplay display;
    juce::OwnedArray<BandStrip> strips;

    Knob attack, release, knee;
    Toggle safe;
    Knob input, ceiling, limRelease, lookahead;
    Choice oversampling;
    Knob mix, output;
    Toggle autoComp;
    Choice mixMode, dither;
    VerticalMeter inMeter { "IN", false }, grMeter { "GR", true }, outMeter { "OUT", false };

    juce::Rectangle<int> preArea, limArea, outArea;
};
} // namespace mgui

class MAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MAudioProcessorEditor (MAudioProcessor&);
    ~MAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    MLookAndFeel lnf;
    mgui::MainView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MAudioProcessorEditor)
};
