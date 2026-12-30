// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#include "Presets.h"
#include "SynthProcessor.h"
#include "Widgets.h"

// The synth's panel: three rows of blocks in the order of the signal, and a keyboard. The last three models have blocks of their own.
namespace
{
using namespace widgets;

struct Editor final : juce::AudioProcessorEditor, juce::Timer, PresetSaver
{
    explicit Editor (SynthProcessor& p)
        : AudioProcessorEditor (p), synth (p), modelNow (*p.apvts.getRawParameterValue ("model")),
          model (p.apvts, "model", "", { "MK 1", "MK 2", "MK 3", "MK 4", "MK 5", "MK 6" }, ink::text),
          lfoRate (p.apvts, "lfoRate", "RATE", ink::violet, 60),
          lfoDelay (p.apvts, "lfoDelay", "DELAY", ink::violet, 60),
          range (p.apvts, "range", "RANGE", { "16'", "8'", "4'" }, ink::rose),
          saw (p.apvts, "saw", "SAW", { "OFF", "ON" }, ink::rose),
          pulse (p.apvts, "pulse", "PULSE", { "OFF", "ON" }, ink::rose),
          pwm (p.apvts, "pwm", "WIDTH", ink::rose, 60),
          pwmSource (p.apvts, "pwmSource", "WIDTH FROM", { "LFO", "MAN", "ENV" }, ink::rose),
          pitchLfo (p.apvts, "pitchLfo", "LFO", ink::rose, 60),
          sub (p.apvts, "sub", "SUB", ink::rose, 60),
          noise (p.apvts, "noise", "NOISE", ink::rose, 60),
          hpf (p.apvts, "hpfSlide", "CORNER", ink::amber, 60),
          hpfSecond (p.apvts, "hpf", "CORNER", { "FLAT", "235 Hz", "515 Hz", "1.1 k" }, ink::amber, 1),
          hpfThird (p.apvts, "hpf", "CORNER", { "BASS +", "FLAT", "225 Hz", "720 Hz" }, ink::amber),
          cutoff (p.apvts, "cutoff", "FREQUENCY", ink::amber, 80),
          resonance (p.apvts, "resonance", "RESONANCE", ink::amber, 70),
          envToCutoff (p.apvts, "envToCutoff", "ENV", ink::amber, 60),
          envInverted (p.apvts, "envInverted", "POLARITY", { "+", "-" }, ink::amber),
          lfoToCutoff (p.apvts, "lfoToCutoff", "LFO", ink::amber, 60),
          keyToCutoff (p.apvts, "keyToCutoff", "KEYS", ink::amber, 60),
          gate (p.apvts, "gate", "FOLLOWS", { "ENV", "GATE" }, ink::text),
          level (p.apvts, "level", "LEVEL", ink::text, 60),
          attack (p.apvts, "attack", "ATTACK", ink::leaf, 60),
          decay (p.apvts, "decay", "DECAY", ink::leaf, 60),
          sustain (p.apvts, "sustain", "SUSTAIN", ink::leaf, 60),
          release (p.apvts, "release", "RELEASE", ink::leaf, 60),
          chorus (p.apvts, "chorus", "MODE", { "OFF", "I", "II", "I+II" }, ink::teal),
          bendSemitones (p.apvts, "bendSemitones", "PITCH", ink::violet, 60),
          bendToCutoff (p.apvts, "bendToCutoff", "FILTER", ink::violet, 60),
          osc1Range (p.apvts, "osc1Range", "RANGE", feet, ink::rose),
          osc2Range (p.apvts, "osc2Range", "RANGE", feet, ink::rose),
          osc3Range (p.apvts, "osc3Range", "RANGE", feet, ink::rose),
          osc1Wave (p.apvts, "osc1Wave", "WAVE", { "Triangle", "Triangle-saw", "Saw", "Square", "Wide pulse", "Narrow pulse" }, ink::rose),
          osc2Wave (p.apvts, "osc2Wave", "WAVE", { "Triangle", "Triangle-saw", "Saw", "Square", "Wide pulse", "Narrow pulse" }, ink::rose),
          osc3Wave (p.apvts, "osc3Wave", "WAVE", { "Triangle", "Rising saw", "Saw", "Square", "Wide pulse", "Narrow pulse" }, ink::rose),
          osc2Tune (p.apvts, "osc2Tune", "TUNE", ink::rose, 60),
          osc3Tune (p.apvts, "osc3Tune", "TUNE", ink::rose, 60),
          osc3Control (p.apvts, "osc3Control", "KEYS", { "OFF", "ON" }, ink::rose),
          osc1Level (p.apvts, "osc1Level", "OSC 1", ink::text, 56),
          osc2Level (p.apvts, "osc2Level", "OSC 2", ink::text, 56),
          osc3Level (p.apvts, "osc3Level", "OSC 3", ink::text, 56),
          monoNoise (p.apvts, "monoNoise", "NOISE", ink::text, 56),
          feedback (p.apvts, "feedback", "FEEDBACK", ink::text, 56),
          noiseColour (p.apvts, "noiseColour", "NOISE", { "WHITE", "PINK" }, ink::text),
          monoCutoff (p.apvts, "monoCutoff", "CUTOFF", ink::amber, 80),
          emphasis (p.apvts, "emphasis", "EMPHASIS", ink::amber, 66),
          contour (p.apvts, "contour", "CONTOUR", ink::amber, 60),
          follow (p.apvts, "follow", "KEYS", { "OFF", "1/3", "2/3", "FULL" }, ink::amber),
          filterAttack (p.apvts, "filterAttack", "ATTACK", ink::amber, 60),
          filterDecay (p.apvts, "filterDecay", "DECAY", ink::amber, 60),
          filterSustain (p.apvts, "filterSustain", "SUSTAIN", ink::amber, 60),
          loudAttack (p.apvts, "loudAttack", "ATTACK", ink::leaf, 60),
          loudDecay (p.apvts, "loudDecay", "DECAY", ink::leaf, 60),
          loudSustain (p.apvts, "loudSustain", "SUSTAIN", ink::leaf, 60),
          monoRelease (p.apvts, "monoRelease", "RELEASE", { "OFF", "ON" }, ink::leaf),
          modMix (p.apvts, "modMix", "OSC3/NOISE", ink::violet, 56),
          modDepth (p.apvts, "modDepth", "DEPTH", ink::violet, 56),
          oscMod (p.apvts, "oscMod", "TO PITCH", { "OFF", "ON" }, ink::violet),
          filterMod (p.apvts, "filterMod", "TO FILTER", { "OFF", "ON" }, ink::violet),
          osc1Pitch (p.apvts, "osc1Pitch", "FREQUENCY", ink::rose, 66),
          osc2Pitch (p.apvts, "osc2Pitch", "FREQUENCY", ink::rose, 66),
          osc2Fine (p.apvts, "osc2Fine", "FINE", ink::rose, 60),
          osc1Width (p.apvts, "osc1Width", "WIDTH", ink::rose, 60),
          osc2Width (p.apvts, "osc2Width", "WIDTH", ink::rose, 60),
          sync (p.apvts, "sync", "SYNC TO 2", { "OFF", "ON" }, ink::rose),
          osc2Saw (p.apvts, "osc2Saw", "SAW", { "OFF", "ON" }, ink::rose),
          osc2Triangle (p.apvts, "osc2Triangle", "TRIANGLE", { "OFF", "ON" }, ink::rose),
          osc2Pulse (p.apvts, "osc2Pulse", "PULSE", { "OFF", "ON" }, ink::rose),
          osc2Low (p.apvts, "osc2Low", "LOW", { "OFF", "ON" }, ink::rose),
          osc2Keys (p.apvts, "osc2Keys", "KEYS", { "OFF", "ON" }, ink::rose),
          filterRelease (p.apvts, "filterRelease", "RELEASE", ink::amber, 60),
          polyEnv (p.apvts, "polyEnv", "FILT ENV", ink::teal, 60),
          polyOsc (p.apvts, "polyOsc", "OSC 2", ink::teal, 60),
          polyPitch (p.apvts, "polyPitch", "TO PITCH 1", { "OFF", "ON" }, ink::teal),
          polyWidth (p.apvts, "polyWidth", "TO WIDTH 1", { "OFF", "ON" }, ink::teal),
          polyFilter (p.apvts, "polyFilter", "TO FILTER", { "OFF", "ON" }, ink::teal),
          lfoSaw (p.apvts, "lfoSaw", "SAW", { "OFF", "ON" }, ink::violet),
          lfoTriangle (p.apvts, "lfoTriangle", "TRIANGLE", { "OFF", "ON" }, ink::violet),
          lfoSquare (p.apvts, "lfoSquare", "SQUARE", { "OFF", "ON" }, ink::violet),
          wheelPitch (p.apvts, "wheelPitch", "TO PITCH", { "OFF", "1", "2", "1+2" }, ink::violet),
          wheelWidth (p.apvts, "wheelWidth", "TO WIDTH", { "OFF", "1", "2", "1+2" }, ink::violet),
          unison (p.apvts, "unison", "UNISON", { "OFF", "ON" }, ink::violet),
          osc1Form (p.apvts, "osc1Form", "WAVE", { "TRI", "SAW", "PULSE", "NOISE" }, ink::rose),
          osc1Feet (p.apvts, "osc1Feet", "RANGE", { "32'", "16'", "8'", "4'" }, ink::rose),
          osc2Form (p.apvts, "osc2Form", "WAVE", { "SAW", "SQUARE", "NARROW", "RING" }, ink::rose),
          osc2Feet (p.apvts, "osc2Feet", "RANGE", { "16'", "8'", "4'", "2'" }, ink::rose),
          pulseWidth (p.apvts, "pulseWidth", "WIDTH", ink::rose, 66),
          osc2Interval (p.apvts, "osc2Interval", "INTERVAL", ink::rose, 66),
          hpCutoff (p.apvts, "hpCutoff", "FREQUENCY", ink::teal, 80),
          hpResonance (p.apvts, "hpResonance", "RESONANCE", ink::teal, 70),
          lfoToHp (p.apvts, "lfoToHp", "LFO", ink::teal, 60),
          envToHp (p.apvts, "envToHp", "ENV", ink::teal, 60),
          lfoShape (p.apvts, "lfoShape", "SHAPE", ink::violet, 60),
          pitchDelay (p.apvts, "pitchDelay", "DELAY", ink::rose, 60),
          pitchAttack (p.apvts, "pitchAttack", "ATTACK", ink::rose, 60),
          pitchRelease (p.apvts, "pitchRelease", "RELEASE", ink::rose, 60),
          pitchEnv (p.apvts, "pitchEnv", "DEPTH", ink::rose, 60),
          hold (p.apvts, "hold", "HOLD", ink::leaf, 60),
          glide (p.apvts, "glide", "GLIDE", ink::violet, 60),
          tune (p.apvts, "tune", "TUNE", ink::text, 60),
          volume (p.apvts, "volume", "VOLUME", ink::text, 60),
          meter (p.outputPeak),
          keyboard (p.keys, juce::MidiKeyboardComponent::horizontalKeyboard)
    {
        setLookAndFeel (&look);
        for (auto* part : std::initializer_list<juce::Component*> { &model, &lfoRate, &lfoDelay, &range, &saw, &pulse, &pwm, &pwmSource, &pitchLfo, &sub, &noise,
                                                                     &hpf, &hpfSecond, &hpfThird, &cutoff, &resonance, &envToCutoff, &envInverted, &lfoToCutoff, &keyToCutoff,
                                                                     &gate, &level, &attack, &decay, &sustain, &release, &chorus, &bendSemitones, &bendToCutoff,
                                                                     &osc1Range, &osc2Range, &osc3Range, &osc1Wave, &osc2Wave, &osc3Wave, &osc2Tune, &osc3Tune, &osc3Control,
                                                                     &osc1Level, &osc2Level, &osc3Level, &monoNoise, &feedback, &noiseColour, &monoCutoff, &emphasis, &contour, &follow,
                                                                     &filterAttack, &filterDecay, &filterSustain, &loudAttack, &loudDecay, &loudSustain, &monoRelease,
                                                                     &modMix, &modDepth, &oscMod, &filterMod, &osc1Pitch, &osc2Pitch, &osc2Fine, &osc1Width, &osc2Width, &sync, &osc2Saw, &osc2Triangle, &osc2Pulse, &osc2Low, &osc2Keys,
                                                                     &filterRelease, &polyEnv, &polyOsc, &polyPitch, &polyWidth, &polyFilter, &lfoSaw, &lfoTriangle, &lfoSquare, &wheelPitch, &wheelWidth, &unison,
                                                                     &osc1Form, &osc1Feet, &osc2Form, &osc2Feet, &pulseWidth, &osc2Interval, &hpCutoff, &hpResonance, &lfoToHp, &envToHp, &lfoShape, &pitchDelay, &pitchAttack, &pitchRelease, &pitchEnv, &hold, &glide, &tune, &volume, &meter, &keyboard })
            addAndMakeVisible (part);
        for (auto* waves : { &osc1Wave, &osc2Wave, &osc3Wave })   // their keys show the wave instead of its name
            for (auto* key : waves->keys)
                key->setButtonText ({});
        preset.setComponentID ("preset");
        preset.setTitle ("PRESET");
        preset.beforeOpening = [this] { fillPresets(); };   // another instance may have saved one
        preset.onChange = [this] { choosePreset (preset.getSelectedId()); };
        addAndMakeVisible (preset);
        savePreset.setComponentID ("savePreset");
        savePreset.setTitle ("SAVE PRESET");
        savePreset.onClick = [this] { askWhereToSave(); };
        addAndMakeVisible (savePreset);
        fillPresets();
        using Keys = juce::MidiKeyboardComponent;
        keyboard.setAvailableRange (36, 96);
        keyboard.setScrollButtonsVisible (false);
        keyboard.setWantsKeyboardFocus (false);   // the host's own typing keys stay the host's
        keyboard.setColour (Keys::whiteNoteColourId, ink::text);
        keyboard.setColour (Keys::blackNoteColourId, ink::card);
        keyboard.setColour (Keys::keySeparatorLineColourId, ink::edge);
        keyboard.setColour (Keys::keyDownOverlayColourId, ink::teal);
        keyboard.setColour (Keys::mouseOverKeyOverlayColourId, ink::teal.withAlpha (0.3f));
        keyboard.setColour (Keys::shadowColourId, juce::Colours::transparentBlack);
        keyboard.setColour (Keys::textLabelColourId, ink::dim);
        setSize (1040, 684);
        timerCallback();
        startTimerHz (30);
    }

    ~Editor() override
    {
        stopTimer();
        setLookAndFeel (nullptr);
    }

    static void allow (juce::Component& part, bool yes)
    {
        part.setEnabled (yes);
        part.setAlpha (yes ? 1.0f : 0.3f);
    }

    void fillPresets()
    {
        preset.clear (juce::dontSendNotification);
        for (int i = 0; i < synth.getNumPrograms(); ++i)
        {
            if (i > 0 && (i == 1 || std::strcmp (presets[i].model, presets[i - 1].model) != 0))
                preset.addSectionHeading (juce::String (presets[i].model).toUpperCase());
            preset.addItem (presets[i].name, i + 1);
        }
        own = synth.ownPresets();
        if (! own.isEmpty())
        {
            preset.addSectionHeading ("YOURS");
            preset.addItemList (own, firstOwn);
            preset.addSeparator();
            preset.addItem ("Show yours in Finder", showFolder);   // where they are renamed and thrown away
        }
        showPreset();
    }

    // A sound that was changed has a star, and no entry is chosen: so its own can be again.
    void showPreset()
    {
        const auto name = nameShown = synth.presetName();
        cleanShown = synth.atProgram();
        const int id = ! synth.ownIsCurrent() ? synth.getCurrentProgram() + 1 : own.contains (name, true) ? firstOwn + own.indexOf (name, true) : 0;
        if (cleanShown && id != 0)
            preset.setSelectedId (id, juce::dontSendNotification);
        else
            preset.setText (name + (cleanShown ? "" : " *"), juce::dontSendNotification);
    }

    void choosePreset (int id)
    {
        if (id == showFolder)
            synth.presetFolder.revealToUser();
        else if (id >= firstOwn)
        {
            if (! synth.loadPreset (own[id - firstOwn]))
                say ("This preset cannot be read: " + own[id - firstOwn]);
        }
        else if (id > 0)
        {
            synth.setCurrentProgram (id - 1);
            synth.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));   // the host did not choose it
        }
        if (id > 0)
            showPreset();
    }

    // The system's own dialog: it takes the typing away from the host's keys, and asks before it writes over anything.
    void askWhereToSave()
    {
        synth.presetFolder.createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Save preset", synth.presetFolder.getChildFile (synth.presetName() + SynthProcessor::presetEnding), juce::String ("*") + SynthProcessor::presetEnding);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& c)
        {
            say (saveTo (c.getResult()));
        });
    }

    juce::String saveTo (juce::File file) override
    {
        if (file == juce::File())
            return {};
        if (! file.hasFileExtension (SynthProcessor::presetEnding))
            file = file.getParentDirectory().getNonexistentChildFile (file.getFileName(), SynthProcessor::presetEnding);
        const bool saved = synth.savePreset (file);
        fillPresets();
        return ! saved ? "The preset was not saved. It could not be written to " + file.getFullPathName()
             : file.isAChildOf (synth.presetFolder) ? juce::String()
             : "Saved, but the menu lists only the presets in " + synth.presetFolder.getFullPathName();
    }

    void say (const juce::String& what)
    {
        if (what.isNotEmpty())
            juce::NativeMessageBox::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Presets", what, this);
    }

    void timerCallback() override
    {
        meter.refresh();
        // Only what is new: a choice in the menu takes a moment to arrive, and would be undone here.
        if (! preset.isPopupActive() && (synth.presetName() != nameShown || synth.atProgram() != cleanShown))
            showPreset();
        const int now = juce::roundToInt (modelNow.load());
        if (now == shown)
            return;
        const bool other = juce::jmax (now, 2) != juce::jmax (shown, 2) || shown < 0;   // the first three share a panel
        shown = now;
        if (other)
        {
            resized();
            repaint();
        }
        if (now >= 3)
            return;
        // What the chosen instrument does not have is dimmed; the high-pass is another control on each.
        hpf.setVisible (now == 0);
        hpfSecond.setVisible (now == 1);
        hpfThird.setVisible (now == 2);
        allow (level, now > 0);
        allow (*pwmSource.keys[2], now < 2);
        allow (*chorus.keys[3], now < 2);
    }

    void paint (Graphics& g) override
    {
        const auto all = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient (Colour (0xff191c22), 0.0f, 0.0f, ink::back, 0.0f, all.getBottom(), false));
        g.fillAll();
        const auto header = all.reduced (22.0f, 0.0f).withHeight (64.0f);
        write (g, "ANTIPHASE SYNTH", header, ink::text, type (21.0f, "Demi Bold").withExtraKerningFactor (0.26f), juce::Justification::centredLeft);
        write (g, JucePlugin_VersionString, header.translated (0.0f, 2.0f), ink::dim, type (12.5f), juce::Justification::centredRight);
        for (const auto& [title, area] : cards)
        {
            drawCard (g, area.toFloat());
            write (g, title, area.toFloat().reduced (14.0f, 8.0f).removeFromTop (14.0f), ink::text, caps(), juce::Justification::centredLeft);
        }
    }

    // The waves on their keys, as the engine has them.
    void paintOverChildren (Graphics& g) override
    {
        for (const auto* waves : { &osc1Wave, &osc2Wave, &osc3Wave })
            for (int i = 0; i < waves->keys.size() && waves->isVisible(); ++i)
            {
                const auto& w = antiphase::mono::waves[waves == &osc3Wave && i == 1 ? 6 : i];
                const auto area = getLocalArea (waves->keys[i], waves->keys[i]->getLocalBounds()).toFloat().withTrimmedTop (19.0f).withTrimmedBottom (9.0f).reduced (7.0f, 0.0f);
                const double most = std::max ({ w.a, w.b, w.c, w.d }), least = std::min ({ w.a, w.b, w.c, w.d });
                const auto at = [&] (double x, double volts) { return area.getRelativePoint ((float) x, (float) ((most - volts) / (most - least))); };
                juce::Path line;
                line.startNewSubPath (at (0.0, w.d));   // the reset, then the two pieces
                line.lineTo (at (0.0, w.a));
                line.lineTo (at (w.bend, w.b));
                line.lineTo (at (w.bend, w.c));
                line.lineTo (at (1.0, w.d));
                g.setColour (waves->keys[i]->getToggleState() ? ink::text : ink::dim);
                g.strokePath (line, juce::PathStrokeType (1.5f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
            }
    }

    void resized() override
    {
        for (auto* part : getChildren())   // the cards below bring back what they hold
            part->setVisible (part == &model || part == &preset || part == &savePreset || part == &keyboard);
        preset.setBounds (296, 18, 266, 30);
        savePreset.setBounds (568, 18, 58, 30);
        model.setBounds (getWidth() - 72 - 330, 4, 330, 56);
        auto area = getLocalBounds().reduced (20, 0).withTrimmedTop (64).withTrimmedBottom (20);
        keyboard.setBounds (area.removeFromBottom (90));
        keyboard.setKeyWidth ((float) keyboard.getWidth() / 36.0f);   // five octaves and a key
        cards.clear();
        using Parts = std::vector<std::pair<juce::Component*, int>>;
        const auto card = [this] (Rectangle<int>& row, const char* title, const Parts& parts, int width)
        {
            const auto whole = row.removeFromLeft (width);
            row.removeFromLeft (12);
            cards.push_back ({ title, whole });
            int sum = 0;
            for (const auto& part : parts) sum += part.second;
            auto inside = whole.withTrimmedTop (24).withTrimmedBottom (8).withSizeKeepingCentre (sum, whole.getHeight() - 32);
            for (const auto& [part, w] : parts)
                part->setBounds (inside.removeFromLeft (w)), part->setVisible (true);
        };
        const auto row = [&area] { auto r = area.removeFromTop (156); area.removeFromTop (12); return r; };
        auto first = row(), second = row(), third = row();
        bendSemitones.name = shown >= 3 ? "BEND" : "PITCH";   // there it stands under BENDER
        modMix.name = shown == 4 ? "LFO/NOISE" : "OSC3/NOISE";
        pitchLfo.name = shown == 5 ? "TO PITCH" : "LFO";
        const auto under = [] (Selector& upper, Selector& lower)   // two switches in the place of one
        {
            auto whole = upper.getBounds();
            upper.setBounds (whole.removeFromTop (whole.getHeight() / 2));
            lower.setBounds (whole);
            lower.setVisible (true);
        };
        if (shown == 5)
        {
            card (first, "OSCILLATOR 1", { { &osc1Form, 240 }, { &pulseWidth, 84 } }, 340);
            card (first, "OSCILLATOR 2", { { &osc2Form, 240 }, { &osc2Interval, 84 } }, 340);
            under (osc1Form, osc1Feet);
            under (osc2Form, osc2Feet);
            card (first, "MIXER", { { &osc1Level, 74 }, { &osc2Level, 74 } }, 172);
            card (first, "KEYS", { { &glide, 80 } }, 112);
            card (second, "HIGH-PASS", { { &hpCutoff, 100 }, { &hpResonance, 92 }, { &lfoToHp, 78 }, { &envToHp, 78 } }, 380);
            card (second, "LOW-PASS", { { &cutoff, 100 }, { &resonance, 92 }, { &lfoToCutoff, 78 }, { &envToCutoff, 78 } }, 380);
            card (second, "LFO", { { &lfoRate, 66 }, { &lfoShape, 66 }, { &pitchLfo, 68 } }, 216);
            card (third, "PITCH ENVELOPE", { { &pitchDelay, 64 }, { &pitchAttack, 64 }, { &pitchRelease, 64 }, { &pitchEnv, 64 } }, 280);
            card (third, "FILTER AND AMPLIFIER ENVELOPE", { { &hold, 78 }, { &attack, 78 }, { &decay, 78 }, { &sustain, 78 }, { &release, 78 } }, 436);
            card (third, "OUTPUT", { { &bendSemitones, 66 }, { &tune, 66 }, { &volume, 66 }, { &meter, 42 } }, 260);
            return;
        }
        if (shown == 4)
        {
            card (first, "OSCILLATOR 1", { { &osc1Pitch, 86 }, { &saw, 80 }, { &osc1Width, 70 }, { &sync, 80 } }, 328);
            card (first, "OSCILLATOR 2", { { &osc2Pitch, 86 }, { &osc2Fine, 68 }, { &osc2Saw, 80 }, { &osc2Pulse, 80 }, { &osc2Width, 70 }, { &osc2Keys, 80 } }, 476);
            card (first, "KEYBOARD", { { &unison, 80 }, { &glide, 72 } }, 172);
            under (saw, pulse);
            under (osc2Saw, osc2Triangle);
            under (osc2Keys, osc2Low);
            card (second, "MIXER", { { &osc1Level, 60 }, { &osc2Level, 60 }, { &monoNoise, 60 } }, 188);
            card (second, "FILTER", { { &cutoff, 86 }, { &resonance, 78 }, { &envToCutoff, 62 }, { &keyToCutoff, 62 } }, 296);
            card (second, "FILTER ENVELOPE", { { &filterAttack, 61 }, { &filterDecay, 61 }, { &filterSustain, 61 }, { &filterRelease, 61 } }, 252);
            card (second, "OUTPUT", { { &bendSemitones, 60 }, { &tune, 60 }, { &volume, 60 }, { &meter, 40 } }, 228);
            card (third, "AMPLIFIER ENVELOPE", { { &attack, 61 }, { &decay, 61 }, { &sustain, 61 }, { &release, 61 } }, 252);
            card (third, "MODULATION IN EACH VOICE", { { &polyEnv, 62 }, { &polyOsc, 62 }, { &polyPitch, 76 }, { &polyFilter, 76 } }, 284);
            under (polyPitch, polyWidth);
            card (third, "LFO AND WHEEL", { { &lfoRate, 60 }, { &lfoSaw, 66 }, { &lfoSquare, 66 }, { &modMix, 68 }, { &modDepth, 60 }, { &wheelPitch, 112 } }, 440);
            under (lfoSaw, lfoTriangle);
            under (lfoSquare, filterMod);
            under (wheelPitch, wheelWidth);
            return;
        }
        if (shown == 3)
        {
            card (first, "OSCILLATOR 1", { { &osc1Range, 224 } }, 236);
            card (first, "OSCILLATOR 2", { { &osc2Range, 224 }, { &osc2Tune, 80 } }, 318);
            card (first, "OSCILLATOR 3", { { &osc3Range, 224 }, { &osc3Tune, 80 }, { &osc3Control, 96 } }, 422);
            under (osc1Range, osc1Wave);
            under (osc2Range, osc2Wave);
            under (osc3Range, osc3Wave);
            card (second, "MIXER", { { &osc1Level, 68 }, { &osc2Level, 68 }, { &osc3Level, 68 }, { &monoNoise, 68 }, { &noiseColour, 108 }, { &feedback, 72 } }, 470);
            card (second, "FILTER", { { &monoCutoff, 96 }, { &emphasis, 82 }, { &contour, 74 }, { &follow, 148 } }, 414);
            card (second, "KEYBOARD", { { &glide, 80 } }, 92);
            card (third, "FILTER CONTOUR", { { &filterAttack, 66 }, { &filterDecay, 66 }, { &filterSustain, 66 } }, 206);
            card (third, "LOUDNESS CONTOUR", { { &loudAttack, 66 }, { &loudDecay, 66 }, { &loudSustain, 66 }, { &monoRelease, 78 } }, 284);
            card (third, "MODULATION", { { &modMix, 76 }, { &modDepth, 62 }, { &oscMod, 78 } }, 224);
            under (oscMod, filterMod);
            card (third, "OUTPUT", { { &bendSemitones, 62 }, { &tune, 62 }, { &volume, 62 }, { &meter, 42 } }, 250);
            return;
        }
        card (first, "LFO", { { &lfoRate, 80 }, { &lfoDelay, 80 } }, 180);
        card (first, "OSCILLATOR", { { &range, 128 }, { &saw, 88 }, { &pulse, 88 }, { &pwm, 80 }, { &pwmSource, 140 }, { &pitchLfo, 80 }, { &sub, 80 }, { &noise, 80 } }, 808);
        card (second, "HIGH-PASS", { { &hpfThird, 220 } }, 228);
        hpfThird.setVisible (shown == 2);
        hpfSecond.setBounds (hpfThird.getBounds());
        hpf.setBounds (hpfThird.getBounds());
        card (second, "FILTER", { { &cutoff, 106 }, { &resonance, 92 }, { &envToCutoff, 78 }, { &envInverted, 88 }, { &lfoToCutoff, 78 }, { &keyToCutoff, 78 } }, 548);
        card (second, "AMPLIFIER", { { &gate, 110 }, { &level, 80 } }, 200);
        card (third, "ENVELOPE", { { &attack, 84 }, { &decay, 84 }, { &sustain, 84 }, { &release, 84 } }, 358);
        card (third, "CHORUS", { { &chorus, 192 } }, 204);
        card (third, "BENDER", { { &bendSemitones, 80 }, { &bendToCutoff, 80 } }, 176);
        card (third, "OUTPUT", { { &tune, 80 }, { &volume, 80 }, { &meter, 42 } }, 226);
    }

    Look look;   // first, so that it outlives everything drawn with it
    SynthProcessor& synth;
    std::atomic<float>& modelNow;
    struct Menu final : juce::ComboBox
    {
        void showPopup() override { beforeOpening(); ComboBox::showPopup(); }
        std::function<void()> beforeOpening;
    } preset;
    juce::TextButton savePreset { "SAVE" };
    juce::String nameShown;
    bool cleanShown = true;
    juce::StringArray own;                          // the player's presets, as the menu has them
    std::unique_ptr<juce::FileChooser> chooser;     // the save dialog, while it is open
    static constexpr int firstOwn = 1001, showFolder = 1000;
    int shown = -1;
    Selector model;
    Knob lfoRate, lfoDelay;
    Selector range, saw, pulse;
    Knob pwm;
    Selector pwmSource;
    Knob pitchLfo, sub, noise, hpf;
    Selector hpfSecond, hpfThird;
    Knob cutoff, resonance, envToCutoff;
    Selector envInverted;
    Knob lfoToCutoff, keyToCutoff;
    Selector gate;
    Knob level, attack, decay, sustain, release;
    Selector chorus;
    Knob bendSemitones, bendToCutoff;
    const juce::StringArray feet { "LO", "32'", "16'", "8'", "4'", "2'" };
    Selector osc1Range, osc2Range, osc3Range, osc1Wave, osc2Wave, osc3Wave;
    Knob osc2Tune, osc3Tune;
    Selector osc3Control;
    Knob osc1Level, osc2Level, osc3Level, monoNoise, feedback;
    Selector noiseColour;
    Knob monoCutoff, emphasis, contour;
    Selector follow;
    Knob filterAttack, filterDecay, filterSustain, loudAttack, loudDecay, loudSustain;
    Selector monoRelease;
    Knob modMix, modDepth;
    Selector oscMod, filterMod;
    Knob osc1Pitch, osc2Pitch, osc2Fine, osc1Width, osc2Width;
    Selector sync, osc2Saw, osc2Triangle, osc2Pulse, osc2Low, osc2Keys;
    Knob filterRelease, polyEnv, polyOsc;
    Selector polyPitch, polyWidth, polyFilter, lfoSaw, lfoTriangle, lfoSquare, wheelPitch, wheelWidth, unison;
    Selector osc1Form, osc1Feet, osc2Form, osc2Feet;
    Knob pulseWidth, osc2Interval, hpCutoff, hpResonance, lfoToHp, envToHp, lfoShape, pitchDelay, pitchAttack, pitchRelease, pitchEnv, hold;
    Knob glide, tune, volume;
    Meter meter;
    juce::MidiKeyboardComponent keyboard;
    std::vector<std::pair<const char*, Rectangle<int>>> cards;
};
}

juce::AudioProcessorEditor* SynthProcessor::createEditor()
{
    return new Editor (*this);
}
