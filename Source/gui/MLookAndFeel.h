#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

class MLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MLookAndFeel()
    {
        using namespace juce;
        setColour (ResizableWindow::backgroundColourId, Palette::background);
        setColour (Slider::textBoxTextColourId, Palette::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Slider::textBoxHighlightColourId, Palette::accentDim);
        setColour (Label::textColourId, Palette::text);
        setColour (ComboBox::backgroundColourId, Palette::panelLight);
        setColour (ComboBox::outlineColourId, Palette::outline);
        setColour (ComboBox::textColourId, Palette::text);
        setColour (ComboBox::arrowColourId, Palette::accent);
        setColour (PopupMenu::backgroundColourId, Palette::panel);
        setColour (PopupMenu::textColourId, Palette::text);
        setColour (PopupMenu::highlightedBackgroundColourId, Palette::accentDim);
        setColour (PopupMenu::highlightedTextColourId, Palette::text);
        setColour (TextEditor::backgroundColourId, Palette::panelLight);
        setColour (TextEditor::textColourId, Palette::text);
        setColour (TextEditor::highlightColourId, Palette::accentDim);
        setColour (CaretComponent::caretColourId, Palette::accent);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        using namespace juce;
        auto bounds = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
        const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float trackW = jmax (2.5f, radius * 0.12f);
        const float arcR = radius - trackW * 0.5f;
        const float angle = startAngle + pos * (endAngle - startAngle);
        const auto accent = Palette::accent;

        Path track;
        track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (Palette::panelLight);
        g.strokePath (track, PathStrokeType (trackW, PathStrokeType::curved, PathStrokeType::rounded));

        // bipolar parameters (e.g. gain) draw their arc from the centre
        const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const float from = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle)
                                   : startAngle;
        Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, jmin (from, angle), jmax (from, angle), true);
        g.setColour (slider.isEnabled() ? accent : Palette::textDim);
        g.strokePath (value, PathStrokeType (trackW, PathStrokeType::curved, PathStrokeType::rounded));

        const float knobR = arcR - trackW * 1.4f;
        g.setGradientFill (ColourGradient (Palette::panelLight.brighter (0.15f), centre.x, centre.y - knobR,
                                           Palette::panel, centre.x, centre.y + knobR, false));
        g.fillEllipse (Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (centre));
        g.setColour (Palette::outline);
        g.drawEllipse (Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (centre), 1.0f);

        Path pointer;
        pointer.addRoundedRectangle (-1.5f, -knobR + 3.0f, 3.0f, knobR * 0.45f, 1.5f);
        g.setColour (Palette::text);
        g.fillPath (pointer, AffineTransform::rotation (angle).translated (centre));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const bool on = b.getToggleState();
        g.setColour (on ? Palette::accent : (highlighted || down ? Palette::panelLight.brighter (0.1f) : Palette::panelLight));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (on ? Palette::accent : Palette::outline);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        g.setColour (b.getToggleState() ? Palette::background : Palette::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, 1);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::FontOptions (13.0f); }
    juce::Font getPopupMenuFont() override { return juce::FontOptions (14.0f); }

    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (juce::FontOptions (12.0f));
        l->setColour (juce::Label::textColourId, Palette::text);
        l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        return l;
    }
};
