#include "PluginEditor.h"

namespace mgui
{
namespace
{
    juce::Font font (float size, bool bold = false)
    {
        return juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain);
    }

    juce::String formatHz (float f)
    {
        return f >= 1000.0f ? juce::String (f / 1000.0f, f >= 10000.0f ? 1 : 2) + "k"
                            : juce::String (juce::roundToInt (f));
    }

    constexpr float minF = 20.0f, maxF = 20000.0f;
}

//==============================================================================
Knob::Knob (APVTS& state, const juce::String& paramId, const juce::String& name) : title (name)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.setColour (juce::Slider::textBoxTextColourId, Palette::text);
    addAndMakeVisible (slider);
    attachment = std::make_unique<APVTS::SliderAttachment> (state, paramId, slider);

    if (auto* param = state.getParameter (paramId))
        slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
}

void Knob::resized()
{
    slider.setBounds (getLocalBounds().withTrimmedTop (15).withTrimmedBottom (4));
}

void Knob::paint (juce::Graphics& g)
{
    g.setColour (Palette::textDim);
    g.setFont (font (11.0f, true));
    g.drawText (title.toUpperCase(), getLocalBounds().removeFromTop (14), juce::Justification::centred);
}

Toggle::Toggle (APVTS& state, const juce::String& paramId, const juce::String& label)
{
    setButtonText (label);
    setClickingTogglesState (true);
    attachment = std::make_unique<APVTS::ButtonAttachment> (state, paramId, *this);
}

Choice::Choice (APVTS& state, const juce::String& paramId)
{
    if (auto* param = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (paramId)))
        addItemList (param->choices, 1);
    attachment = std::make_unique<APVTS::ComboBoxAttachment> (state, paramId, *this);
}

//==============================================================================
CrossoverDisplay::CrossoverDisplay (MAudioProcessor& p) : proc (p)
{
    for (int i = 0; i < MAudioProcessor::numSplits; ++i)
        splitParams[(size_t) i] = proc.apvts.getParameter (ParamIDs::xover (i));
}

float CrossoverDisplay::freqToX (float f) const
{
    const float norm = std::log (f / minF) / std::log (maxF / minF);
    return (float) getWidth() * juce::jlimit (0.0f, 1.0f, norm);
}

float CrossoverDisplay::xToFreq (float x) const
{
    const float norm = juce::jlimit (0.0f, 1.0f, x / (float) std::max (1, getWidth()));
    return minF * std::pow (maxF / minF, norm);
}

float CrossoverDisplay::splitFreq (int i) const
{
    auto* prm = splitParams[(size_t) i];
    return prm->convertFrom0to1 (prm->getValue());
}

int CrossoverDisplay::hitTestSplit (float x) const
{
    int best = -1;
    float bestDist = 8.0f;
    for (int i = 0; i < MAudioProcessor::numSplits; ++i)
    {
        const float d = std::abs (freqToX (splitFreq (i)) - x);
        if (d < bestDist) { bestDist = d; best = i; }
    }
    return best;
}

void CrossoverDisplay::tick()
{
    for (int b = 0; b < MAudioProcessor::numBands; ++b)
    {
        const float target = proc.bandGrDb[(size_t) b].load();
        auto& v = grDisplay[(size_t) b];
        v = target > v ? target : v + (target - v) * 0.15f;
    }
    repaint();
}

void CrossoverDisplay::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Palette::panel);
    g.fillRoundedRectangle (r, 6.0f);

    const float h = r.getHeight();
    const float labelH = 16.0f;
    const float plotH = h - labelH;

    // grid
    g.setFont (font (10.0f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = freqToX (f);
        g.setColour (Palette::outline.withAlpha (0.6f));
        g.drawVerticalLine (juce::roundToInt (x), 0.0f, plotH);
        g.setColour (Palette::textDim);
        g.drawText (formatHz (f), juce::Rectangle<float> (x - 20.0f, plotH, 40.0f, labelH), juce::Justification::centred);
    }

    // bands
    std::array<float, MAudioProcessor::numBands + 1> edges {};
    edges[0] = 0.0f;
    for (int i = 0; i < MAudioProcessor::numSplits; ++i)
        edges[(size_t) i + 1] = freqToX (splitFreq (i));
    edges[MAudioProcessor::numBands] = r.getWidth();

    bool anySolo = false;
    for (int b = 0; b < MAudioProcessor::numBands; ++b)
        anySolo = anySolo || proc.apvts.getRawParameterValue (ParamIDs::solo (b))->load() > 0.5f;

    for (int b = 0; b < MAudioProcessor::numBands; ++b)
    {
        const float x0 = edges[(size_t) b], x1 = edges[(size_t) b + 1];
        juce::Rectangle<float> band (x0, 0.0f, std::max (0.0f, x1 - x0), plotH);

        const bool bypassed = proc.apvts.getRawParameterValue (ParamIDs::bypass (b))->load() > 0.5f;
        const bool soloed = proc.apvts.getRawParameterValue (ParamIDs::solo (b))->load() > 0.5f;
        const bool muted = anySolo && ! soloed;
        const float enh = proc.apvts.getRawParameterValue (ParamIDs::enhance (b))->load() / 125.0f;

        g.setColour ((b % 2 == 0 ? Palette::panelLight : Palette::panel).withAlpha (muted ? 0.4f : 1.0f));
        g.fillRect (band);

        // enhance amount: gold glow rising from the floor
        if (! bypassed && enh > 0.0f)
        {
            auto glow = band.withTop (plotH - plotH * 0.8f * enh);
            g.setGradientFill (juce::ColourGradient (Palette::accent.withAlpha (0.0f), 0.0f, glow.getY(),
                                                     Palette::accent.withAlpha (muted ? 0.12f : 0.35f), 0.0f, plotH, false));
            g.fillRect (glow);
        }

        // gain reduction: copper bar hanging from the top (0..12 dB)
        const float gr = juce::jlimit (0.0f, 12.0f, grDisplay[(size_t) b]);
        if (gr > 0.05f)
        {
            g.setColour (Palette::accent2.withAlpha (0.85f));
            g.fillRect (band.withHeight (plotH * gr / 12.0f).reduced (6.0f, 0.0f));
        }

        g.setColour (bypassed ? Palette::textDim : (soloed ? Palette::accent : Palette::text));
        g.setFont (font (12.0f, true));
        g.drawText (juce::String (b + 1) + (bypassed ? " (BYP)" : ""), band.withTrimmedTop (plotH * 0.35f).withHeight (16.0f),
                    juce::Justification::centred);
    }

    // crossover handles
    for (int i = 0; i < MAudioProcessor::numSplits; ++i)
    {
        const float x = edges[(size_t) i + 1];
        const bool active = (i == hovered || i == dragging);
        g.setColour (active ? Palette::accent : Palette::accentDim);
        g.fillRect (x - (active ? 1.5f : 1.0f), 0.0f, active ? 3.0f : 2.0f, plotH);
        g.fillEllipse (x - 6.0f, plotH * 0.5f - 6.0f, 12.0f, 12.0f);

        if (active)
        {
            g.setColour (Palette::text);
            g.setFont (font (11.0f, true));
            g.drawText (formatHz (splitFreq (i)) + " Hz", juce::Rectangle<float> (x - 40.0f, 4.0f, 80.0f, 14.0f),
                        juce::Justification::centred);
        }
    }

    g.setColour (Palette::outline);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
}

void CrossoverDisplay::mouseMove (const juce::MouseEvent& e)
{
    const int h = hitTestSplit ((float) e.x);
    if (h != hovered) { hovered = h; repaint(); }
    setMouseCursor (h >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void CrossoverDisplay::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

void CrossoverDisplay::mouseDown (const juce::MouseEvent& e)
{
    dragging = hitTestSplit ((float) e.x);
    if (dragging >= 0)
        splitParams[(size_t) dragging]->beginChangeGesture();
}

void CrossoverDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0)
        return;

    // keep the crossovers in order
    float lo = dragging > 0 ? splitFreq (dragging - 1) * 1.1f : minF;
    float hi = dragging < MAudioProcessor::numSplits - 1 ? splitFreq (dragging + 1) / 1.1f : maxF;
    const float f = juce::jlimit (lo, std::max (lo, hi), xToFreq ((float) e.x));

    auto* prm = splitParams[(size_t) dragging];
    prm->setValueNotifyingHost (prm->convertTo0to1 (f));
    repaint();
}

void CrossoverDisplay::mouseUp (const juce::MouseEvent&)
{
    if (dragging >= 0)
        splitParams[(size_t) dragging]->endChangeGesture();
    dragging = -1;
}

void CrossoverDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int i = hitTestSplit ((float) e.x);
    if (i < 0)
        return;
    auto* prm = splitParams[(size_t) i];
    prm->beginChangeGesture();
    prm->setValueNotifyingHost (prm->getDefaultValue());
    prm->endChangeGesture();
}

//==============================================================================
BandStrip::BandStrip (MAudioProcessor& p, int b)
    : proc (p), band (b),
      thresh  (p.apvts, ParamIDs::thresh (b),  "Threshold"),
      enhance (p.apvts, ParamIDs::enhance (b), "Enhance"),
      gain    (p.apvts, ParamIDs::gain (b),    "Gain"),
      solo    (p.apvts, ParamIDs::solo (b),    "S"),
      bypass  (p.apvts, ParamIDs::bypass (b),  "BYP")
{
    for (auto* c : std::initializer_list<juce::Component*> { &thresh, &enhance, &gain, &solo, &bypass })
        addAndMakeVisible (c);
    solo.setTooltip ("Solo band");
    bypass.setTooltip ("Bypass band processing");
}

void BandStrip::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Palette::panel);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (Palette::outline);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);

    auto header = getLocalBounds().removeFromTop (36);
    g.setColour (Palette::accent);
    g.setFont (font (13.0f, true));
    g.drawText ("BAND " + juce::String (band + 1), header.removeFromTop (20), juce::Justification::centredBottom);

    auto freq = [this] (int i) { return proc.apvts.getRawParameterValue (ParamIDs::xover (i))->load(); };
    const juce::String lo = band == 0 ? "20" : formatHz (freq (band - 1));
    const juce::String hi = band == MAudioProcessor::numBands - 1 ? "20k" : formatHz (freq (band));
    g.setColour (Palette::textDim);
    g.setFont (font (11.0f));
    g.drawText (lo + " - " + hi + " Hz", header, juce::Justification::centredTop);
}

void BandStrip::resized()
{
    auto r = getLocalBounds().reduced (6);
    r.removeFromTop (32);
    auto buttons = r.removeFromBottom (26);
    r.removeFromBottom (6);

    const int knobH = r.getHeight() / 3;
    thresh.setBounds (r.removeFromTop (knobH));
    enhance.setBounds (r.removeFromTop (knobH));
    gain.setBounds (r);

    const int half = buttons.getWidth() / 2;
    solo.setBounds (buttons.removeFromLeft (half).reduced (3, 0));
    bypass.setBounds (buttons.reduced (3, 0));
}

//==============================================================================
void VerticalMeter::setLevel (float db)
{
    if (gr)
    {
        shown = db > shown ? db : shown + (db - shown) * 0.2f;
    }
    else
    {
        shown = db > shown ? db : std::max (db, shown - 1.2f);
        if (db >= peakHold) { peakHold = db; holdCounter = 45; }
        else if (--holdCounter < 0) peakHold = std::max (db, peakHold - 0.8f);
    }
    repaint();
}

void VerticalMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    auto label = r.removeFromBottom (16.0f);
    auto value = r.removeFromTop (16.0f);

    g.setColour (Palette::textDim);
    g.setFont (font (10.0f, true));
    g.drawText (name, label, juce::Justification::centred);
    g.setFont (font (9.0f, true));

    g.setColour (Palette::panel);
    g.fillRoundedRectangle (r, 3.0f);

    if (gr)
    {
        const float norm = juce::jlimit (0.0f, 1.0f, shown / 12.0f);
        g.setColour (Palette::accent2);
        g.fillRoundedRectangle (r.withHeight (r.getHeight() * norm), 3.0f);
        g.setColour (Palette::text);
        g.drawText (juce::String (shown < 0.05f ? 0.0f : -shown, 1), value, juce::Justification::centred);
    }
    else
    {
        auto toNorm = [] (float db) { return juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f); };
        auto bar = r.withTop (r.getBottom() - r.getHeight() * toNorm (shown));
        g.setGradientFill (juce::ColourGradient (Palette::meterHigh, 0.0f, r.getY(),
                                                 Palette::meterLow, 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (bar, 3.0f);

        const float py = r.getBottom() - r.getHeight() * toNorm (peakHold);
        g.setColour (Palette::text);
        g.fillRect (r.getX(), py - 1.0f, r.getWidth(), 2.0f);
        g.drawText (peakHold <= -99.0f ? "-inf" : juce::String (peakHold, 1), value, juce::Justification::centred);
    }

    // dB ticks
    g.setColour (Palette::background.withAlpha (0.6f));
    for (int db = 3; db < 48; db += 3)
    {
        const float y = gr ? r.getY() + r.getHeight() * (float) db / 12.0f
                           : r.getBottom() - r.getHeight() * (48.0f - (float) db) / 48.0f;
        if (y > r.getY() && y < r.getBottom())
            g.drawHorizontalLine (juce::roundToInt (y), r.getX(), r.getRight());
    }
}

//==============================================================================
MainView::MainView (MAudioProcessor& p)
    : proc (p), display (p),
      attack (p.apvts, ParamIDs::attack, "Attack"),
      release (p.apvts, ParamIDs::release, "Release"),
      knee (p.apvts, ParamIDs::knee, "Knee"),
      safe (p.apvts, ParamIDs::safe, "SAFE MODE"),
      input (p.apvts, ParamIDs::input, "Input"),
      ceiling (p.apvts, ParamIDs::ceiling, "Ceiling"),
      limRelease (p.apvts, ParamIDs::limRelease, "Release"),
      lookahead (p.apvts, ParamIDs::lookahead, "Lookahead"),
      oversampling (p.apvts, ParamIDs::oversampling),
      mix (p.apvts, ParamIDs::mix, "Dry / Wet"),
      output (p.apvts, ParamIDs::output, "Output"),
      autoComp (p.apvts, ParamIDs::autoComp, "AUTO COMP"),
      mixMode (p.apvts, ParamIDs::mixMode),
      dither (p.apvts, ParamIDs::dither)
{
    addAndMakeVisible (display);
    for (int b = 0; b < MAudioProcessor::numBands; ++b)
        addAndMakeVisible (strips.add (new BandStrip (p, b)));

    for (auto* c : std::initializer_list<juce::Component*> { &attack, &release, &knee, &safe, &input, &ceiling,
                                                             &limRelease, &lookahead, &oversampling, &mix, &output,
                                                             &autoComp, &mixMode, &dither, &inMeter, &grMeter, &outMeter })
        addAndMakeVisible (c);

    safe.setTooltip ("Enhance shaping permanently engaged; Enhance changes the loudness law");
    autoComp.setTooltip ("Turns the output down by the input gain for level-matched comparison");
    mixMode.setTooltip ("Into Limiter: dry/wet blend feeds the limiter (safe ceiling). Parallel: dry is blended after the limiter");
}

void MainView::drawSection (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title)
{
    g.setColour (Palette::panel);
    g.fillRoundedRectangle (area.toFloat(), 6.0f);
    g.setColour (Palette::outline);
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 6.0f, 1.0f);
    g.setColour (Palette::accent);
    g.setFont (font (12.0f, true));
    g.drawText (title, area.withHeight (24).reduced (10, 0), juce::Justification::centredLeft);
}

void MainView::paint (juce::Graphics& g)
{
    g.fillAll (Palette::background);

    // header: =M= mark
    auto header = getLocalBounds().removeFromTop (64).reduced (16, 8);
    g.setColour (Palette::accent);
    g.setFont (font (40.0f, true));
    g.drawText ("=M=", header.removeFromLeft (110), juce::Justification::centredLeft);

    g.setColour (Palette::text);
    g.setFont (font (13.0f, true));
    g.drawText ("6-BAND ENHANCE LIMITER", juce::Rectangle<int> (126, 14, 300, 18), juce::Justification::centredLeft);
    g.setColour (Palette::textDim);
    g.setFont (font (11.0f));
    g.drawText ("pre-process  /  enhance  /  true-peak limiting",
                juce::Rectangle<int> (126, 33, 300, 16), juce::Justification::centredLeft);

    g.setColour (Palette::accent);
    g.setFont (font (16.0f, true));
    g.drawText ("#mixedbyandrea", header, juce::Justification::centredRight);

    g.setColour (Palette::accent.withAlpha (0.5f));
    g.fillRect (16, 64, getWidth() - 32, 1);

    drawSection (g, preArea, "PRE-PROCESS");
    drawSection (g, limArea, "LIMITER");
    drawSection (g, outArea, "OUTPUT");

    g.setColour (Palette::textDim);
    g.setFont (font (10.0f, true));
    g.drawText ("OVERSAMPLING", limArea.getX() + 10, limArea.getBottom() - 34, 100, 26, juce::Justification::centredLeft);
    g.drawText ("MIX MODE", outArea.getX() + 10, outArea.getBottom() - 70, 100, 26, juce::Justification::centredLeft);
    g.drawText ("DITHER", outArea.getX() + 10, outArea.getBottom() - 36, 100, 26, juce::Justification::centredLeft);
}

void MainView::resized()
{
    const int top = 76, bottom = designH - 16;
    auto left = juce::Rectangle<int> (16, top, 780, bottom - top);

    display.setBounds (left.removeFromTop (160));
    left.removeFromTop (12);
    const int stripW = left.getWidth() / MAudioProcessor::numBands;
    for (auto* s : strips)
        s->setBounds (left.removeFromLeft (stripW).reduced (3, 0));

    auto right = juce::Rectangle<int> (808, top, 296, bottom - top);
    preArea = right.removeFromTop (172);
    right.removeFromTop (12);
    limArea = right.removeFromTop (172);
    right.removeFromTop (12);
    outArea = right;

    {
        auto r = preArea.reduced (8).withTrimmedTop (18);
        safe.setBounds (r.removeFromBottom (26).reduced (60, 0));
        r.removeFromBottom (4);
        const int w = r.getWidth() / 3;
        attack.setBounds (r.removeFromLeft (w));
        release.setBounds (r.removeFromLeft (w));
        knee.setBounds (r);
    }
    {
        auto r = limArea.reduced (8).withTrimmedTop (18);
        oversampling.setBounds (r.removeFromBottom (26).withTrimmedLeft (100));
        r.removeFromBottom (4);
        const int w = r.getWidth() / 4;
        input.setBounds (r.removeFromLeft (w));
        ceiling.setBounds (r.removeFromLeft (w));
        limRelease.setBounds (r.removeFromLeft (w));
        lookahead.setBounds (r);
    }
    {
        auto r = outArea.reduced (8).withTrimmedTop (18);
        dither.setBounds (r.removeFromBottom (26).withTrimmedLeft (100));
        r.removeFromBottom (8);
        mixMode.setBounds (r.removeFromBottom (26).withTrimmedLeft (100));
        r.removeFromBottom (8);
        autoComp.setBounds (r.removeFromBottom (26).reduced (60, 0));
        r.removeFromBottom (4);
        const int w = r.getWidth() / 2;
        mix.setBounds (r.removeFromLeft (w));
        output.setBounds (r);
    }

    auto meters = juce::Rectangle<int> (1112, top, 76, bottom - top);
    const int mw = meters.getWidth() / 3;
    inMeter.setBounds (meters.removeFromLeft (mw).reduced (2, 0));
    grMeter.setBounds (meters.removeFromLeft (mw).reduced (2, 0));
    outMeter.setBounds (meters.reduced (2, 0));
}

void MainView::tick()
{
    display.tick();
    for (auto* s : strips)
        s->repaint (0, 0, s->getWidth(), 36);
    inMeter.setLevel (proc.inputPeakDb.load());
    grMeter.setLevel (proc.limiterGrDb.load());
    outMeter.setLevel (proc.outputPeakDb.load());
}

} // namespace mgui

//==============================================================================
MAudioProcessorEditor::MAudioProcessorEditor (MAudioProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (view);
    view.setBounds (0, 0, mgui::MainView::designW, mgui::MainView::designH);

    setResizable (true, true);
    setResizeLimits (mgui::MainView::designW / 2, mgui::MainView::designH / 2,
                     mgui::MainView::designW * 2, mgui::MainView::designH * 2);
    getConstrainer()->setFixedAspectRatio ((double) mgui::MainView::designW / mgui::MainView::designH);
    setSize (mgui::MainView::designW * 85 / 100, mgui::MainView::designH * 85 / 100);

    startTimerHz (30);
}

MAudioProcessorEditor::~MAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void MAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Palette::background);
}

void MAudioProcessorEditor::resized()
{
    const float scale = (float) getWidth() / (float) mgui::MainView::designW;
    view.setTransform (juce::AffineTransform::scale (scale));
}

void MAudioProcessorEditor::timerCallback()
{
    view.tick();
}
