#include "PluginEditor.h"

using namespace roboui;

static const char* kNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static bool isBlack (int pc) { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }

juce::String roboui::noteName (int midi)
{
    const int pc = ((midi % 12) + 12) % 12;
    return juce::String (kNames[pc]) + juce::String (midi / 12 - 1);
}

//==============================================================================
RoboLookAndFeel::RoboLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, card);
    setColour (juce::ComboBox::textColourId, textHi);
    setColour (juce::ComboBox::outlineColourId, edge);
    setColour (juce::ComboBox::arrowColourId, mint);
    setColour (juce::PopupMenu::backgroundColourId, card);
    setColour (juce::PopupMenu::textColourId, textHi);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, mintDim);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::Label::textColourId, ice);
    setColour (juce::TextButton::buttonColourId, card);
    setColour (juce::TextButton::textColourOffId, ice);
    setColour (juce::TextButton::textColourOnId, mint);
}

void RoboLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                        float startAngle, float endAngle, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (6.0f);
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);
    const float thick = juce::jmax (4.0f, r * 0.09f);

    juce::Path track;
    track.addCentredArc (c.x, c.y, r, r, 0.0f, startAngle, endAngle, true);
    g.setColour (edge);
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path val;
    val.addCentredArc (c.x, c.y, r, r, 0.0f, startAngle, angle, true);
    g.setColour (mint.withAlpha (0.22f));
    g.strokePath (val, juce::PathStrokeType (thick + 6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (mint);
    g.strokePath (val, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float kr = r - thick - 5.0f;
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a1218), c.x, c.y - kr, juce::Colour (0xff0d0507), c.x, c.y + kr, false));
    g.fillEllipse (c.x - kr, c.y - kr, kr * 2.0f, kr * 2.0f);
    g.setColour (edge);
    g.drawEllipse (c.x - kr, c.y - kr, kr * 2.0f, kr * 2.0f, 1.0f);

    // pointer notch
    juce::Path p;
    p.addRoundedRectangle (-1.5f, -kr + 4.0f, 3.0f, kr * 0.28f, 1.5f);
    g.setColour (mint);
    g.fillPath (p, juce::AffineTransform::rotation (angle).translated (c.x, c.y));

    // value text
    g.setColour (textHi);
    g.setFont (juce::FontOptions (juce::jmax (12.0f, kr * 0.34f), juce::Font::bold));
    g.drawText (s.getTextFromValue (s.getValue()), juce::Rectangle<float> (c.x - kr, c.y - 2.0f, kr * 2.0f, kr * 0.7f),
                juce::Justification::centred);
}

void RoboLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    g.setColour (down ? mintDim : (on ? mintDim.withAlpha (0.55f) : (over ? edge : card)));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (on ? mint : (over ? mint.withAlpha (0.7f) : edge));
    g.drawRoundedRectangle (r, 8.0f, 1.0f);
}

//==============================================================================
static float angleOfMidi (float midi)
{
    float pc = std::fmod (midi, 12.0f);
    if (pc < 0.0f) pc += 12.0f;
    return pc * juce::MathConstants<float>::twoPi / 12.0f;   // 0 = top (C), clockwise
}

juce::Point<float> PitchRing::pointAt (float angle, float radius) const
{
    const auto c = getLocalBounds().toFloat().getCentre();
    return { c.x + radius * std::sin (angle), c.y - radius * std::cos (angle) };
}

void PitchRing::tick()
{
    const bool voiced = proc.isVoiced();
    if (voiced)
    {
        const float m = proc.getDetectedMidi();
        if (! wasVoiced) { shownMidi = m; trail.clear(); }
        shownMidi += (m - shownMidi) * 0.4f;
        shownTarget = proc.getTargetMidi();
        trail.push_back (shownMidi);
        if (trail.size() > 26) trail.pop_front();
    }
    else if (! trail.empty()) trail.pop_front();

    presence += ((voiced ? 1.0f : 0.0f) - presence) * 0.18f;
    wasVoiced = voiced;
    repaint();
}

void PitchRing::mouseDown (const juce::MouseEvent& e)
{
    const float R = juce::jmin (getWidth(), getHeight()) * 0.5f - 26.0f;
    for (int pc = 0; pc < 12; ++pc)
    {
        const auto p = pointAt ((float) pc * juce::MathConstants<float>::twoPi / 12.0f, R);
        if (p.getDistanceFrom (e.position) < 20.0f)
        {
            const unsigned m = proc.getMask() ^ (1u << pc);
            proc.setMask (m);
            return;
        }
    }
}

void PitchRing::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto c = bounds.getCentre();
    const float R = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 26.0f;
    const float Ri = R - 44.0f;
    const unsigned mask = proc.getMask();
    const float twoPi = juce::MathConstants<float>::twoPi;

    // soft backdrop glow
    g.setGradientFill (juce::ColourGradient (mint.withAlpha (0.07f), c.x, c.y, juce::Colours::transparentBlack, c.x, c.y - R - 20.0f, true));
    g.fillEllipse (c.x - R - 20.0f, c.y - R - 20.0f, (R + 20.0f) * 2.0f, (R + 20.0f) * 2.0f);

    g.setColour (edge);
    g.drawEllipse (c.x - R, c.y - R, R * 2.0f, R * 2.0f, 1.5f);
    g.setColour (edge.withAlpha (0.6f));
    g.drawEllipse (c.x - Ri, c.y - Ri, Ri * 2.0f, Ri * 2.0f, 1.0f);

    // fine ticks every 10 cents between notes
    for (int i = 0; i < 120; ++i)
    {
        const float a = (float) i * twoPi / 120.0f;
        const bool major = (i % 10) == 0;
        g.setColour (edge.withAlpha (major ? 0.9f : 0.45f));
        g.drawLine ({ pointAt (a, Ri - (major ? 8.0f : 4.0f)), pointAt (a, Ri) }, 1.0f);
    }

    // notes on the outer ring
    for (int pc = 0; pc < 12; ++pc)
    {
        const bool on = (mask >> pc) & 1u;
        const auto p = pointAt ((float) pc * twoPi / 12.0f, R);
        const float nr = 15.0f;
        if (on)
        {
            g.setColour (mint.withAlpha (0.25f));
            g.fillEllipse (p.x - nr - 4.0f, p.y - nr - 4.0f, (nr + 4.0f) * 2.0f, (nr + 4.0f) * 2.0f);
            g.setColour (mint);
        }
        else g.setColour (card);
        g.fillEllipse (p.x - nr, p.y - nr, nr * 2.0f, nr * 2.0f);
        g.setColour (on ? mint : edge);
        g.drawEllipse (p.x - nr, p.y - nr, nr * 2.0f, nr * 2.0f, 1.5f);
        g.setColour (on ? juce::Colour (0xff2a0509) : dim);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (kNames[pc], juce::Rectangle<float> (p.x - nr, p.y - nr, nr * 2.0f, nr * 2.0f), juce::Justification::centred);
    }

    // pull from detected pitch to target note
    if (presence > 0.03f)
    {
        const float aD = angleOfMidi (shownMidi);
        const float aT = angleOfMidi (shownTarget);
        float d = aT - aD;
        while (d > juce::MathConstants<float>::pi) d -= twoPi;
        while (d < -juce::MathConstants<float>::pi) d += twoPi;

        juce::Path arc;
        arc.addCentredArc (c.x, c.y, Ri, Ri, 0.0f, std::min (aD, aD + d), std::max (aD, aD + d), true);
        g.setColour (coral.withAlpha (0.9f * presence));
        g.strokePath (arc, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // trail
        for (size_t i = 0; i < trail.size(); ++i)
        {
            const float f = (float) (i + 1) / (float) trail.size();
            const auto p = pointAt (angleOfMidi (trail[i]), Ri);
            g.setColour (mint.withAlpha (0.35f * f * presence));
            g.fillEllipse (p.x - 3.0f * f, p.y - 3.0f * f, 6.0f * f, 6.0f * f);
        }

        // target marker
        const auto pt = pointAt (aT, Ri);
        g.setColour (coral.withAlpha (presence));
        g.drawEllipse (pt.x - 9.0f, pt.y - 9.0f, 18.0f, 18.0f, 2.0f);

        // your voice
        const auto pd = pointAt (aD, Ri);
        g.setGradientFill (juce::ColourGradient (mint.withAlpha (0.55f * presence), pd.x, pd.y, juce::Colours::transparentBlack, pd.x + 24.0f, pd.y, true));
        g.fillEllipse (pd.x - 24.0f, pd.y - 24.0f, 48.0f, 48.0f);
        g.setColour (juce::Colours::white.withAlpha (presence));
        g.fillEllipse (pd.x - 6.0f, pd.y - 6.0f, 12.0f, 12.0f);
    }

    // centre read-out
    auto centre = juce::Rectangle<float> (c.x - Ri + 18.0f, c.y - 52.0f, (Ri - 18.0f) * 2.0f, 104.0f);
    if (presence > 0.3f)
    {
        const int tMidi = (int) std::lround (shownTarget);
        const float cents = (shownMidi - shownTarget) * 100.0f;
        g.setColour (textHi);
        g.setFont (juce::FontOptions (54.0f, juce::Font::bold));
        g.drawText (noteName (tMidi), centre.removeFromTop (62.0f), juce::Justification::centred);

        g.setColour (std::fabs (cents) < 12.0f ? mint : coral);
        g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        g.drawText ((cents >= 0 ? "+" : "") + juce::String ((int) std::lround (cents)) + " cents", centre.removeFromTop (22.0f), juce::Justification::centred);

        g.setColour (dim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (juce::String (robo::midiToHz (shownMidi, proc.getRefHz()), 1) + " Hz", centre, juce::Justification::centred);
    }
    else
    {
        g.setColour (dim);
        g.setFont (juce::FontOptions (30.0f, juce::Font::bold));
        g.drawText ("--", centre.removeFromTop (56.0f), juce::Justification::centred);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("listening", centre.removeFromTop (22.0f), juce::Justification::centred);
    }
}

//==============================================================================
juce::Rectangle<float> NoteKeyboard::keyRect (int pc) const
{
    const auto b = getLocalBounds().toFloat();
    const float ww = b.getWidth() / 7.0f;
    const float bw = ww * 0.62f;
    static const int whiteIndex[12] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
    if (! isBlack (pc))
        return { b.getX() + (float) whiteIndex[pc] * ww, b.getY(), ww, b.getHeight() };
    // black key sits on the boundary after the white key below it
    const int below = whiteIndex[pc - 1];
    return { b.getX() + (float) (below + 1) * ww - bw * 0.5f, b.getY(), bw, b.getHeight() * 0.6f };
}

int NoteKeyboard::noteAt (juce::Point<float> p) const
{
    for (int pc = 0; pc < 12; ++pc)
        if (isBlack (pc) && keyRect (pc).contains (p)) return pc;
    for (int pc = 0; pc < 12; ++pc)
        if (! isBlack (pc) && keyRect (pc).contains (p)) return pc;
    return -1;
}

void NoteKeyboard::setNote (int pc, bool on)
{
    unsigned m = proc.getMask();
    m = on ? (m | (1u << pc)) : (m & ~(1u << pc));
    proc.setMask (m);
}

void NoteKeyboard::mouseDown (const juce::MouseEvent& e)
{
    const int pc = noteAt (e.position);
    if (pc < 0) return;
    paintTo = ! ((proc.getMask() >> pc) & 1u);
    lastTouched = pc;
    setNote (pc, paintTo);
}

void NoteKeyboard::mouseDrag (const juce::MouseEvent& e)
{
    const int pc = noteAt (e.position);
    if (pc < 0 || pc == lastTouched) return;
    lastTouched = pc;
    setNote (pc, paintTo);
}

void NoteKeyboard::paint (juce::Graphics& g)
{
    const unsigned mask = proc.getMask();

    for (int pass = 0; pass < 2; ++pass)
        for (int pc = 0; pc < 12; ++pc)
        {
            if (isBlack (pc) != (pass == 1)) continue;
            const bool on = (mask >> pc) & 1u;
            auto r = keyRect (pc);

            if (! isBlack (pc))
            {
                r = r.reduced (2.0f, 0.0f);
                g.setGradientFill (on ? juce::ColourGradient (mint, 0.0f, r.getY(), juce::Colour (0xffc21e35), 0.0f, r.getBottom(), false)
                                      : juce::ColourGradient (juce::Colour (0xff3a1c23), 0.0f, r.getY(), keyOff, 0.0f, r.getBottom(), false));
                g.fillRoundedRectangle (r, 7.0f);
                g.setColour (on ? juce::Colours::white.withAlpha (0.35f) : edge);
                g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.0f);
                g.setColour (on ? juce::Colour (0xff2a0509) : dim);
                g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
                g.drawText (kNames[pc], r.withTrimmedBottom (8.0f), juce::Justification::centredBottom);
            }
            else
            {
                g.setColour (juce::Colour (0xff050203));
                g.fillRoundedRectangle (r.expanded (2.0f, 0.0f), 6.0f);
                g.setGradientFill (on ? juce::ColourGradient (juce::Colour (0xffe0243c), 0.0f, r.getY(), juce::Colour (0xff8a1423), 0.0f, r.getBottom(), false)
                                      : juce::ColourGradient (juce::Colour (0xff2a1218), 0.0f, r.getY(), juce::Colour (0xff0e0608), 0.0f, r.getBottom(), false));
                g.fillRoundedRectangle (r, 5.0f);
                g.setColour (on ? juce::Colour (0xff2a0509) : dim);
                g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
                g.drawText (kNames[pc], r.withTrimmedBottom (6.0f), juce::Justification::centredBottom);
            }
        }
}

//==============================================================================
RoboEditor::RoboEditor (RoboProcessor& p)
    : juce::AudioProcessorEditor (&p), proc (p), ring (p), keys (p)
{
    setLookAndFeel (&laf);
    setSize (860, 610);

    setupKnob (speed, speedL, "SPEED", "speed", speedAtt);
    setupKnob (tolerance, toleranceL, "TOLERANCE", "tolerance", toleranceAtt);
    setupKnob (amount, amountL, "AMOUNT", "amount", amountAtt);
    setupKnob (mix, mixL, "MIX", "mix", mixAtt);
    setupKnob (ref, refL, "A4 TUNING", "ref", refAtt);

    speed.textFromValueFunction = [] (double v) { return v < 0.5 ? juce::String ("HARD") : juce::String ((int) std::lround (v)) + " ms"; };
    tolerance.textFromValueFunction = [] (double v) { return juce::String ((int) std::lround (v)) + " ct"; };
    amount.textFromValueFunction = mix.textFromValueFunction = [] (double v) { return juce::String ((int) std::lround (v)) + "%"; };
    ref.textFromValueFunction = [] (double v) { return juce::String (v, 1); };
    for (auto* s : { &speed, &tolerance, &amount, &mix, &ref }) s->updateText();

    addAndMakeVisible (ring);
    addAndMakeVisible (keys);

    for (int i = 0; i < robo::Scales::count; ++i) scaleBox.addItem (robo::Scales::name (i), i + 1);
    scaleBox.addItem ("Custom", 100);
    static const char* keyNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < 12; ++i) keyBox.addItem (keyNames[i], i + 1);
    keyBox.setSelectedId (1, juce::dontSendNotification);
    scaleBox.setSelectedId (1, juce::dontSendNotification);
    keyBox.onChange = [this] { applyPreset(); };
    scaleBox.onChange = [this] { applyPreset(); };
    addAndMakeVisible (keyBox);
    addAndMakeVisible (scaleBox);

    for (auto* l : { &keyL, &scaleL, &keysHint })
    {
        l->setColour (juce::Label::textColourId, dim);
        l->setFont (juce::FontOptions (11.0f, juce::Font::bold));
        l->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (l);
    }
    keyL.setText ("KEY", juce::dontSendNotification);
    scaleL.setText ("SCALE", juce::dontSendNotification);
    keysHint.setText ("NOTES  -  click or drag keys (or the ring) to allow / block a note", juce::dontSendNotification);
    keysHint.setJustificationType (juce::Justification::centredLeft);

    chipHard.onClick = [this] { setParamValue ("speed", 0.0f); };
    chipTight.onClick = [this] { setParamValue ("speed", 12.0f); };
    chipNatural.onClick = [this] { setParamValue ("speed", 40.0f); };
    chipLight.onClick = [this] { setParamValue ("speed", 110.0f); };
    for (auto* b : { &chipHard, &chipTight, &chipNatural, &chipLight }) addAndMakeVisible (b);

    syncPresetBoxes();
    startTimerHz (60);
}

RoboEditor::~RoboEditor() { setLookAndFeel (nullptr); }

void RoboEditor::setupKnob (juce::Slider& s, juce::Label& l, const juce::String& name, const juce::String& id,
                            std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& att)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    s.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    addAndMakeVisible (s);
    att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, s);

    l.setText (name, juce::dontSendNotification);
    l.setJustificationType (juce::Justification::centred);
    l.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    l.setColour (juce::Label::textColourId, ice);
    l.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (l);
}

void RoboEditor::setParamValue (const juce::String& id, float value)
{
    if (auto* prm = proc.apvts.getParameter (id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
        prm->endChangeGesture();
    }
}

void RoboEditor::applyPreset()
{
    const int s = scaleBox.getSelectedId();
    if (s < 1 || s > robo::Scales::count) return; // "Custom"
    proc.setMask (robo::Scales::absoluteMask (keyBox.getSelectedId() - 1, s - 1));
}

void RoboEditor::syncPresetBoxes()
{
    const unsigned mask = proc.getMask();
    const int k = keyBox.getSelectedId() - 1;
    const int s = scaleBox.getSelectedId() - 1;
    if (k >= 0 && s >= 0 && s < robo::Scales::count && robo::Scales::absoluteMask (k, s) == mask) return;

    for (int sc = 0; sc < robo::Scales::count; ++sc)
        for (int key = 0; key < 12; ++key)
            if (robo::Scales::absoluteMask (key, sc) == mask)
            {
                keyBox.setSelectedId (key + 1, juce::dontSendNotification);
                scaleBox.setSelectedId (sc + 1, juce::dontSendNotification);
                return;
            }
    scaleBox.setSelectedId (100, juce::dontSendNotification);
}

void RoboEditor::timerCallback()
{
    ring.tick();
    if ((++tickCount & 3) == 0)
    {
        keys.repaint();
        repaint (210, 22, 140, 30);
        const double sp = speed.getValue();
        chipHard.setToggleState (sp < 0.5, juce::dontSendNotification);
        chipTight.setToggleState (std::fabs (sp - 12.0) < 0.5, juce::dontSendNotification);
        chipNatural.setToggleState (std::fabs (sp - 40.0) < 0.5, juce::dontSendNotification);
        chipLight.setToggleState (std::fabs (sp - 110.0) < 0.5, juce::dontSendNotification);
    }
    if ((tickCount & 15) == 0) syncPresetBoxes();
}

void RoboEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBot, 0.0f, (float) getHeight(), false));
    g.fillAll();

    for (const auto& r : { ringCard, knobCard, keysCard })
    {
        g.setColour (card);
        g.fillRoundedRectangle (r.toFloat(), 16.0f);
        g.setColour (edge);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 16.0f, 1.0f);
    }

    // wordmark
    g.setColour (mint);
    g.setFont (juce::FontOptions (38.0f, juce::Font::bold));
    g.drawText ("ROBO", 28, 14, 180, 44, juce::Justification::centredLeft);
    g.setColour (dim);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("PITCH CORRECTION", 30, 54, 200, 14, juce::Justification::centredLeft);

    // tracking LED
    const bool live = proc.isVoiced();
    const juce::Rectangle<float> led (222.0f, 33.0f, 10.0f, 10.0f);
    if (live)
    {
        g.setColour (mint.withAlpha (0.25f));
        g.fillEllipse (led.expanded (5.0f));
    }
    g.setColour (live ? mint : edge);
    g.fillEllipse (led);
    g.setColour (live ? mint : dim);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText (live ? "TRACKING" : "IDLE", 242, 31, 100, 14, juce::Justification::centredLeft);
}

void RoboEditor::resized()
{
    auto r = getLocalBounds().reduced (24, 0);

    auto header = r.removeFromTop (78);
    auto combos = header.removeFromRight (330).withTrimmedTop (30).withTrimmedBottom (14);
    auto keyCol = combos.removeFromLeft (84);
    combos.removeFromLeft (10);
    keyL.setBounds (keyCol.getX(), keyCol.getY() - 16, 60, 14);
    scaleL.setBounds (combos.getX(), combos.getY() - 16, 80, 14);
    keyBox.setBounds (keyCol);
    scaleBox.setBounds (combos);

    auto body = r.removeFromTop (384);
    ringCard = body.removeFromLeft (384);
    body.removeFromLeft (16);
    knobCard = body;
    ring.setBounds (ringCard.reduced (4));

    // knobs
    auto kc = knobCard.reduced (14, 12);
    auto row1 = kc.removeFromTop (178);
    const int cw = row1.getWidth() / 3;
    for (auto pr : { std::make_pair (&speed, &speedL), std::make_pair (&tolerance, &toleranceL), std::make_pair (&amount, &amountL) })
    {
        auto col = row1.removeFromLeft (cw);
        pr.second->setBounds (col.removeFromBottom (20));
        pr.first->setBounds (col.reduced (4));
    }

    kc.removeFromTop (6);
    auto chips = kc.removeFromTop (30);
    const int chipW = (chips.getWidth() - 3 * 8) / 4;
    for (auto* b : { &chipHard, &chipTight, &chipNatural, &chipLight })
    {
        b->setBounds (chips.removeFromLeft (chipW));
        chips.removeFromLeft (8);
    }

    kc.removeFromTop (8);
    auto row2 = kc;
    auto left = row2.removeFromLeft (row2.getWidth() / 2);
    mixL.setBounds (left.removeFromBottom (20));
    mix.setBounds (left.withSizeKeepingCentre (108, 108));
    refL.setBounds (row2.removeFromBottom (20));
    ref.setBounds (row2.withSizeKeepingCentre (108, 108));

    r.removeFromTop (16);
    keysCard = r.removeFromTop (118);
    auto kb = keysCard.reduced (14, 10);
    keysHint.setBounds (kb.removeFromTop (16));
    kb.removeFromTop (4);
    keys.setBounds (kb);
}
