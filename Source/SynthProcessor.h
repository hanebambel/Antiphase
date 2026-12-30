// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Five.h"
#include "Mono.h"
#include "Semi.h"
#include "Synth.h"

// The panel's part of saving a preset that comes after the system's dialog. It answers with what there is to tell, if anything.
struct PresetSaver
{
    virtual ~PresetSaver() = default;
    virtual juce::String saveTo (juce::File) = 0;
};

class SynthProcessor : public juce::AudioProcessor
{
public:
    SynthProcessor();

    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 40.0; }   // the longest release, down to where it no longer matters

    // The presets of Presets.h, as the host's list of programs and the panel's menu.
    int getNumPrograms() override;
    int getCurrentProgram() override { return program; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;

    // And the player's own: files in this folder, or in folders in it. The host's list must not change while the plugin
    // is loaded, so only the panel's menu has them; the host goes on seeing the built-in one chosen last.
    juce::File presetFolder { juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Audio/Presets/Antiphase/Antiphase Synth") };
    static constexpr const char* presetEnding = ".antiphase";
    juce::StringArray ownPresets() const;
    bool loadPreset (const juce::String& name);
    bool savePreset (const juce::File&);        // it is the current one after, if it is in the folder

    juce::String presetName() const;            // of the current one, whichever kind
    bool ownIsCurrent() const { const juce::ScopedLock lock (ownLock); return ownName.isNotEmpty(); }
    bool atProgram() const;                     // the panel still stands as that one set it
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keys;               // the panel's keyboard, and what it shows of the host's notes
    std::atomic<float> outputPeak[2] {};        // the largest output sample per side since the panel last looked

private:
    antiphase::SynthParams currentParams() const;
    void midi (const juce::MidiMessage&);

    using Settings = std::vector<std::pair<juce::AudioProcessorParameter*, float>>;   // what a preset sets, and to what
    Settings read (const juce::String& ownPreset) const;
    juce::File fileOf (const juce::String& ownPreset) const { return presetFolder.getChildFile (ownPreset + presetEnding); }
    void nowOwn (const juce::String& name, Settings);

    antiphase::Synth synth;                     // models 1 to 3
    antiphase::Mono mono;                       // model 4
    antiphase::Five five;                       // model 5
    antiphase::Semi semi;                       // model 6. All four hear every key, only the chosen one runs
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;   // only its way down is used
    juce::AudioBuffer<float> scratch;
    antiphase::SynthParams previous;            // the settings the last block ended on
    int maxBlock = 0;
    std::atomic<int> program { 0 };
    std::vector<Settings> programs;             // the built-in ones
    juce::CriticalSection ownLock;              // the panel asks while a host may be loading a project
    juce::String ownName;                       // the player's preset that is current, if one is
    Settings ownSettings;                       // empty when its file is gone
};
