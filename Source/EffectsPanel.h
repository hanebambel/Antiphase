// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Effects.h"

// The effects' controls and pictures, 1040 by 900. Whoever shows it calls `refresh` some thirty times a second.
struct EffectsPanel : juce::Component
{
    virtual void refresh() = 0;
};
std::unique_ptr<EffectsPanel> makeEffectsPanel (Effects&, const juce::String& title);
