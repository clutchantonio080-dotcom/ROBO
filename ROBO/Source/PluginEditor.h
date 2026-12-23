#pragma once
#include <deque>
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

namespace roboui
{
inline const juce::Colour bgTop   { 0xff0a0506 };
inline const juce::Colour bgBot   { 0xff1c0b0f };
inline const juce::Colour card    { 0xff150a0d };
inline const juce::Colour edge    { 0xff3d1b22 };
inline const juce::Colour mint    { 0xffff3b52 };
inline const juce::Colour mintDim { 0xff5e1119 };
inline const juce::Colour coral   { 0xffffd9de };
inline const juce::Colour ice     { 0xffe9c6cc };
inline const juce::Colour textHi  { 0xfffff1f3 };
inline const juce::Colour dim     { 0xff8c5b64 };
inline const juce::Colour keyOff  { 0xff2a1419 };

juce::String noteName (int midi);
}

class RoboLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RoboLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
};

// Circular pitch display: 12 notes around the ring, a glowing dot for your voice, and the pull to the target.
class PitchRing : public juce::Component
{
public:
    explicit PitchRing (RoboProcessor& p) : proc (p) {}
    void tick();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Point<float> pointAt (float angle, float radius) const;
    RoboProcessor& proc;
    float shownMidi = 60.0f, shownTarget = 60.0f, presence = 0.0f;
    bool wasVoiced = false;
    std::deque<float> trail;
};

// One-octave keyboard: click or drag to allow / disallow notes.
class NoteKeyboard : public juce::Component
{
public:
    explicit NoteKeyboard (RoboProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { lastTouched = -1; }

private:
    int noteAt (juce::Point<float>) const;
    juce::Rectangle<float> keyRect (int pc) const;
    void setNote (int pc, bool on);
    RoboProcessor& proc;
    bool paintTo = true;
    int lastTouched = -1;
};

class RoboEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit RoboEditor (RoboProcessor&);
    ~RoboEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void setupKnob (juce::Slider&, juce::Label&, const juce::String& name, const juce::String& id,
                    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>&);
    void applyPreset();
    void syncPresetBoxes();
    void setParamValue (const juce::String& id, float value);

    RoboProcessor& proc;
    RoboLookAndFeel laf;

    PitchRing ring;
    NoteKeyboard keys;

    juce::Slider speed, tolerance, amount, mix, ref;
    juce::Label speedL, toleranceL, amountL, mixL, refL;
    juce::ComboBox keyBox, scaleBox;
    juce::Label keyL, scaleL, keysHint;
    juce::TextButton chipHard { "HARD" }, chipTight { "TIGHT" }, chipNatural { "NATURAL" }, chipLight { "LIGHT" };

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SliderAtt> speedAtt, toleranceAtt, amountAtt, mixAtt, refAtt;

    juce::Rectangle<int> ringCard, knobCard, keysCard;
    int tickCount = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoboEditor)
};
