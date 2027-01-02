// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#include "PluginProcessor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    auto all = Effects::parameters();
    return { all.begin(), all.end() };
}

AntiphaseProcessor::AntiphaseProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      Effects (apvts),
      apvts (*this, nullptr, "state", layout())
{
}

// Mono or stereo out; in the same, or mono into stereo.
bool AntiphaseProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const int in = layouts.getMainInputChannels(), out = layouts.getMainOutputChannels();
    return (out == 1 || out == 2) && (in == out || in == 1);
}

void AntiphaseProcessor::prepareToPlay (double sampleRate, int blockSize) { setLatencySamples (prepare (sampleRate, blockSize)); }

void AntiphaseProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    process (buffer, getTotalNumInputChannels(), getTotalNumOutputChannels(), getPlayHead());
}

void AntiphaseProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    bypass (buffer, getTotalNumInputChannels(), getTotalNumOutputChannels());
}

void AntiphaseProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void AntiphaseProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AntiphaseProcessor();
}
