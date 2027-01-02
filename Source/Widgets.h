// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

// What both panels are made of. Everything is drawn here in code: no images and no bundled fonts.
namespace widgets
{
using juce::Colour;
using juce::Graphics;
using juce::Rectangle;

namespace ink
{
const Colour back { 0xff13151a }, card { 0xff1b1f26 }, edge { 0xff2c323c }, text { 0xffece6d6 }, dim { 0xff8d8b82 };
const Colour amber { 0xffffb454 }, teal { 0xff5ad6c9 }, violet { 0xffb9a2ff }, rose { 0xffff8fb0 }, leaf { 0xffa9d977 }, sky { 0xff86b8ff }, straw { 0xfff1e27a }, clay { 0xffe8916b }, orchid { 0xffe08cf0 }, red { 0xffff5d52 };   // filter, chorus, delay, overdrive, saturation, compressor, reverb, phaser, bands, too loud
}

constexpr float pi = juce::MathConstants<float>::pi;

inline juce::Font type (float height, const char* style = "Medium") { return juce::FontOptions ("Avenir Next", style, height); }
inline juce::Font caps() { return type (10.5f, "Demi Bold").withExtraKerningFactor (0.14f); }

inline void write (Graphics& g, const juce::String& text, Rectangle<float> area, Colour colour, const juce::Font& font,
            juce::Justification where = juce::Justification::centred)
{
    g.setColour (colour);
    g.setFont (font);
    g.drawText (text, area, where, false);
}

inline void drawCard (Graphics& g, Rectangle<float> area)
{
    g.setColour (ink::card);
    g.fillRoundedRectangle (area, 10.0f);
    g.setColour (ink::edge);
    g.drawRoundedRectangle (area.reduced (0.5f), 10.0f, 1.0f);
}

struct Look : juce::LookAndFeel_V4
{
    Look()
    {
        setColour (juce::ComboBox::textColourId, ink::text);
        setColour (juce::PopupMenu::backgroundColourId, ink::card);
        setColour (juce::PopupMenu::textColourId, ink::text);
        setColour (juce::PopupMenu::headerTextColourId, ink::dim);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, ink::edge);
        setColour (juce::PopupMenu::highlightedTextColourId, ink::text);
    }

    void drawRotarySlider (Graphics& g, int x, int y, int width, int height, float position,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto area = Rectangle<int> (x, y, width, height).toFloat();
        const float radius = 0.5f * juce::jmin (area.getWidth(), area.getHeight()) - 3.0f, cx = area.getCentreX(), cy = area.getCentreY();
        const float track = juce::jmax (2.5f, 0.075f * radius), arc = radius - 0.5f * track;
        const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);
        const auto angleOf = [=] (float proportion) { return startAngle + proportion * (endAngle - startAngle); };
        const auto stroke = [] (float thickness) { return juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };

        juce::Path whole;
        whole.addCentredArc (cx, cy, arc, arc, 0.0f, startAngle, endAngle, true);
        g.setColour (ink::edge);
        g.strokePath (whole, stroke (track));

        // The lit part runs from where the control does nothing (0 dB, on a scale that has one) to the pointer.
        const bool hasZero = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const float from = angleOf (hasZero ? (float) slider.valueToProportionOfLength (0.0) : 0.0f), to = angleOf (position);
        juce::Path lit;
        lit.addCentredArc (cx, cy, arc, arc, 0.0f, juce::jmin (from, to), juce::jmax (from, to), true);
        g.setColour (accent.withAlpha (0.22f));
        g.strokePath (lit, stroke (3.0f * track));
        g.setColour (accent);
        g.strokePath (lit, stroke (track));

        const float body = radius - 2.6f * track;
        juce::Path disc;
        disc.addEllipse (cx - body, cy - body, 2.0f * body, 2.0f * body);
        juce::DropShadow (juce::Colours::black.withAlpha (0.55f), juce::roundToInt (0.35f * body), { 0, juce::roundToInt (0.12f * body) }).drawForPath (g, disc);
        g.setGradientFill (juce::ColourGradient (Colour (0xff414854), cx, cy - body, Colour (0xff1f232a), cx, cy + body, false));
        g.fillPath (disc);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawEllipse (cx - body + 0.75f, cy - body + 0.75f, 2.0f * body - 1.5f, 2.0f * body - 1.5f, 1.0f);

        juce::Path pointer;
        pointer.addRoundedRectangle (-1.6f, -0.86f * body, 3.2f, 0.42f * body, 1.6f);
        g.setColour (ink::text);
        g.fillPath (pointer, juce::AffineTransform::rotation (to).translated (cx, cy));
    }

    // The switch positions: a key with a lamp that is lit on the one that is in.
    void drawButtonBackground (Graphics& g, juce::Button& button, const Colour&, bool over, bool) override
    {
        const auto area = button.getLocalBounds().toFloat().reduced (1.5f);
        const bool on = button.getToggleState();
        const auto accent = button.findColour (juce::TextButton::buttonOnColourId);
        g.setColour (on ? accent.withAlpha (0.14f) : ink::back.withAlpha (0.55f));
        g.fillRoundedRectangle (area, 6.0f);
        g.setColour (on ? accent : over ? ink::dim : ink::edge);
        g.drawRoundedRectangle (area, 6.0f, on ? 1.5f : 1.0f);

        if (! button.getClickingTogglesState())
            return;   // one to push has no lamp
        const auto lamp = Rectangle<float> (6.0f, 6.0f).withCentre ({ area.getCentreX(), area.getY() + 10.0f });
        if (on)
        {
            g.setColour (accent.withAlpha (0.30f));
            g.fillEllipse (lamp.expanded (3.5f));
        }
        g.setColour (on ? accent : ink::edge);
        g.fillEllipse (lamp);
    }

    void drawButtonText (Graphics& g, juce::TextButton& button, bool, bool) override
    {
        const bool lamp = button.getClickingTogglesState();
        write (g, button.getButtonText(), button.getLocalBounds().toFloat().withTrimmedTop (lamp ? 14.0f : 0.0f),
               button.getToggleState() || ! lamp ? ink::text : ink::dim, type (11.5f, "Demi Bold"));
    }

    juce::Font getTextButtonFont (juce::TextButton&, int) override { return type (11.5f, "Demi Bold"); }

    // A menu's box: a key without a lamp.
    void drawComboBox (Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        const auto area = Rectangle<int> (width, height).toFloat().reduced (1.5f);
        g.setColour (ink::back.withAlpha (0.55f));
        g.fillRoundedRectangle (area, 6.0f);
        g.setColour (box.isMouseOver (true) ? ink::dim : ink::edge);
        g.drawRoundedRectangle (area, 6.0f, 1.0f);
        const auto tip = Rectangle<float> (9.0f, 5.0f).withCentre ({ area.getRight() - 14.0f, area.getCentreY() });
        juce::Path arrow;
        arrow.startNewSubPath (tip.getTopLeft());
        arrow.lineTo (tip.getCentreX(), tip.getBottom());
        arrow.lineTo (tip.getTopRight());
        g.setColour (ink::dim);
        g.strokePath (arrow, juce::PathStrokeType (1.5f));
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return type (13.5f, "Demi Bold"); }
    juce::Font getPopupMenuFont() override { return type (14.0f); }
};

// A rotary control with its name above and its value, in the parameter's own words, below.
struct Knob final : juce::Component
{
    Knob (juce::AudioProcessorValueTreeState& state, const char* id, const char* title, Colour accent, int diameter)
        : parameter (*state.getParameter (id)), name (title), size (diameter), attachment (state, id, slider)
    {
        slider.setComponentID (id);
        slider.setTitle (title);
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setRotaryParameters (1.25f * pi, 2.75f * pi, true);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.onValueChange = [this] { repaint(); };
        addAndMakeVisible (slider);
    }

    void paint (Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        write (g, name, area.removeFromTop (16.0f), ink::dim, caps());
        write (g, text(), area.removeFromBottom (20.0f), ink::text, type (13.5f));
    }

    juce::String text() const
    {
        auto value = says != nullptr ? says() : parameter.getCurrentValueAsText();
        if (says == nullptr && parameter.getLabel().isNotEmpty() && value.containsAnyOf ("0123456789"))
            value << " " << parameter.getLabel();
        return value;
    }

    void resized() override { slider.setBounds (getLocalBounds().withTrimmedTop (18).withTrimmedBottom (22).withSizeKeepingCentre (size, size)); }

    juce::RangedAudioParameter& parameter;
    juce::String name;
    int size;
    std::function<juce::String()> says;   // where the parameter's own words are not what the knob means here
    juce::Slider slider;
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;   // after the slider: it has to go first
};

// A switch: one key per position of a choice parameter.
struct Selector final : juce::Component
{
    Selector (juce::AudioProcessorValueTreeState& state, const char* id, const char* title, const juce::StringArray& labels, Colour accent, int firstPosition = 0)
        : parameter (*state.getParameter (id)), name (title), first (firstPosition), attachment (*state.getParameter (id), [this] (float position) { show (juce::roundToInt (position)); })
    {
        for (int i = 0; i < labels.size(); ++i)
        {
            auto* key = keys.add (new juce::TextButton (labels[i]));
            key->setComponentID (juce::String (id) + juce::String (first + i));
            key->setTitle (juce::String (title) + " " + labels[i]);
            key->setClickingTogglesState (true);
            key->setRadioGroupId (1);
            key->setColour (juce::TextButton::buttonOnColourId, accent);
            key->onClick = [this, i] { if (keys[i]->getToggleState()) attachment.setValueAsCompleteGesture ((float) (first + i)); };
            addAndMakeVisible (key);
        }
        attachment.sendInitialUpdate();
    }

    void show (int position)
    {
        if (auto* key = keys[juce::jlimit (0, keys.size() - 1, position - first)])   // one it has no key for shows as the nearest
            key->setToggleState (true, juce::dontSendNotification);
    }

    void paint (Graphics& g) override { write (g, name, getLocalBounds().toFloat().removeFromTop (16.0f), ink::dim, caps()); }

    void resized() override
    {
        const int gap = 4, width = (getWidth() - 12 - gap * (keys.size() - 1)) / keys.size();
        const int title = getHeight() < 78 && name.isNotEmpty() ? 16 : 0;   // a low one: the keys go under the name instead of in the middle
        auto row = getLocalBounds().withTrimmedTop (title).withSizeKeepingCentre (keys.size() * (width + gap) - gap, 46);
        for (auto* key : keys)
        {
            key->setBounds (row.removeFromLeft (width));
            row.removeFromLeft (gap);
        }
    }

    juce::RangedAudioParameter& parameter;
    juce::String name;
    int first;   // the parameter's position that the first key stands for
    juce::OwnedArray<juce::TextButton> keys;
    juce::ParameterAttachment attachment;   // after the keys: its callback uses them
};

// Output level per side, peak, on a scale from -48 to +12 dB re full scale. Over full scale it turns red and stays so for a moment.
struct Meter : juce::Component
{
    explicit Meter (std::atomic<float> (&largest)[2]) : peaks (largest)
    {
        setComponentID ("meter");
        setInterceptsMouseClicks (false, false);
    }

    void refresh()
    {
        bool changed = false;
        for (int side = 0; side < 2; ++side)
        {
            const float peak = peaks[side].exchange (0.0f);
            const float next = juce::jmax (juce::Decibels::gainToDecibels (peak, floor), level[side] - 1.0f);   // falls 30 dB a second
            const int held = peak > 1.0f ? 45 : juce::jmax (0, over[side] - 1);
            changed = changed || ! juce::exactlyEqual (next, level[side]) || held != over[side];
            level[side] = next;
            over[side] = held;
        }
        if (changed)
            repaint();
    }

    void paint (Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        write (g, "LEVEL", area.removeFromTop (16.0f), ink::dim, caps());
        const auto bars = area.withTrimmedTop (8.0f).withTrimmedBottom (10.0f).withSizeKeepingCentre (20.0f, area.getHeight() - 18.0f);
        const float top = 12.0f;
        const auto yOf = [&] (float db) { return bars.getY() + bars.getHeight() * (top - juce::jlimit (floor, top, db)) / (top - floor); };
        for (int side = 0; side < 2; ++side)
        {
            const auto bar = Rectangle<float> (bars.getX() + 12.0f * (float) side, bars.getY(), 8.0f, bars.getHeight());
            g.setColour (ink::back);
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (over[side] > 0 ? ink::red : ink::text.withAlpha (0.85f));
            g.fillRoundedRectangle (bar.withTop (yOf (level[side])), 3.0f);
        }
        g.setColour (ink::dim);   // full scale
        g.fillRect (bars.getX() - 4.0f, yOf (0.0f), bars.getWidth() + 8.0f, 1.0f);
    }

    static constexpr float floor = -48.0f;
    std::atomic<float> (&peaks)[2];   // written by the audio thread
    float level[2] = { floor, floor };
    int over[2] {};
};
}
