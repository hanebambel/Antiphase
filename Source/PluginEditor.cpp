// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#include "EffectsPanel.h"
#include "PluginProcessor.h"

namespace
{
struct Editor final : juce::AudioProcessorEditor, juce::Timer
{
    explicit Editor (AntiphaseProcessor& p) : AudioProcessorEditor (p), panel (makeEffectsPanel (p, "ANTIPHASE"))
    {
        addAndMakeVisible (*panel);
        setSize (panel->getWidth(), panel->getHeight());
        startTimerHz (30);
    }

    void timerCallback() override { panel->refresh(); }

    std::unique_ptr<EffectsPanel> panel;
};
}

juce::AudioProcessorEditor* AntiphaseProcessor::createEditor()
{
    return new Editor (*this);
}
