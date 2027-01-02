// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Five.h"
#include "Gated.h"
#include "Mono.h"
#include "PresetBank.h"
#include "Semi.h"
#include "Synth.h"

class SynthProcessor : public juce::AudioProcessor, public PresetBank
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

    // The presets of Presets.h, as the host's list of programs.
    int getNumPrograms() override { return numPresets(); }
    int getCurrentProgram() override { return chosen(); }
    void setCurrentProgram (int index) override { choose (index); }
    const juce::String getProgramName (int index) override { return juce::isPositiveAndBelow (index, numPresets()) ? preset (index).name : ""; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keys;               // the panel's keyboard, and what it shows of the host's notes
    std::atomic<float> outputPeak[2] {};        // the largest output sample per side since the panel last looked

private:
    antiphase::SynthParams currentParams() const;
    void midi (const juce::MidiMessage&);

    antiphase::Synth synth;                     // models 1 to 3
    antiphase::Mono mono;                       // model 4
    antiphase::Five five;                       // model 5
    antiphase::Semi semi;                       // model 6
    antiphase::Gated gated;                     // model 7. All five hear every key, only the chosen one runs
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;   // only its way down is used
    juce::AudioBuffer<float> scratch;
    antiphase::SynthParams previous;            // the settings the last block ended on
    int maxBlock = 0;
};
