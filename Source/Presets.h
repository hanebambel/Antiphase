// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <juce_core/juce_core.h>

// The synth's own presets. `settings` are the panel's controls by their parameter names and as the panel reads them,
// knobs from 0 to 10; what a preset does not name stands as it does in a fresh synth. The first is that fresh synth.
// Where a sound comes from stands in docs/presets.md. In the order of the models, which is the menu's.
struct Preset
{
    const char* name;
    const char* model;
    int key;                // where it is meant to be played: the tests play it there
    const char* settings;
};

inline const Preset presets[] = {
    { "Init", "Mk 3", 60, "" },
    { "Evening pad", "Mk 1", 60, "sub 7; pitchLfo 0.5; lfoRate 3; cutoff 8; resonance 2; envToCutoff 3; envInverted -; lfoToCutoff 1; attack 7.5; decay 9; sustain 8; release 6; chorus I+II; volume -1.5" },
    { "Hollow strings", "Mk 1", 60, "pulse On; pwm 6; pwmSource LFO; lfoRate 5; hpfSlide 3; cutoff 6.5; keyToCutoff 5; attack 6.5; release 5; chorus I; volume -6" },
    { "Rubber bass", "Mk 1", 36, "saw Off; pulse On; pwm 3; sub 5; cutoff 3; resonance 4; envToCutoff 5; keyToCutoff 4; decay 4; sustain 2; release 2; volume 5.5" },
    { "Glass keys", "Mk 1", 72, "range 4'; saw Off; pulse On; cutoff 3.5; resonance 6; envToCutoff 4; keyToCutoff 8; decay 6; sustain 0; release 6; chorus II; volume 2" },
    { "Slow dawn pad", "Mk 2", 60, "pulse On; pwm 4; pwmSource LFO; lfoRate 3; sub 2; cutoff 5; envToCutoff 1; keyToCutoff 5; attack 7; decay 5; sustain 8; release 6; chorus I; volume -8.5" },
    { "Steel pan solo", "Mk 2", 79, "saw Off; pulse On; hpf Low; cutoff 3.5; resonance 6; envToCutoff 3; keyToCutoff 10; bendToCutoff 7; bendSemitones 0; decay 4; sustain 0; release 3; chorus I; volume 7" },
    { "Bouncing riff", "Mk 2", 69, "pulse On; pwm 1; sub 5; hpf Low; cutoff 4; resonance 2.5; envToCutoff 6; keyToCutoff 7; decay 4.5; sustain 1.5; release 3; chorus I; volume -1" },
    { "Rising strings", "Mk 2", 72, "pulse On; pwm 5; pwmSource LFO; lfoRate 5; hpf Middle; cutoff 7; envToCutoff 1; keyToCutoff 5; attack 6; decay 5; sustain 9; release 5; chorus II; volume -8.5" },
    { "Breaking wave", "Mk 2", 60, "saw Off; noise 10; hpf Low; cutoff 2; resonance 3.5; envToCutoff 7; attack 8; decay 7; sustain 5; release 7; chorus I+II; volume 1.5" },
    { "Fanfare brass", "Mk 2", 60, "pulse On; pwm 3; sub 3; cutoff 4; resonance 1; envToCutoff 6; keyToCutoff 5; attack 4.5; decay 5; sustain 6.5; release 3; chorus I; volume -8" },
    { "Ticking sequence", "Mk 2", 72, "saw Off; pulse On; pwm 5; hpf Middle; cutoff 5; resonance 3; envToCutoff 4; keyToCutoff 7; decay 3; sustain 1; release 3; chorus I; volume 3" },
    { "Snowfall strings", "Mk 2", 74, "pulse On; pwm 5; pwmSource LFO; lfoRate 5.8; hpf Low; cutoff 7.5; attack 5; decay 6; sustain 3; release 5; chorus II; volume -7" },
    { "Skating organ", "Mk 2", 60, "saw Off; pulse On; sub 7; hpf Low; cutoff 4; resonance 2.5; envToCutoff 2; keyToCutoff 7; decay 4; sustain 7; release 1; chorus I; volume -1" },
    { "Frost bells", "Mk 2", 72, "range 4'; saw Off; pulse On; pwm 1; hpf Middle; cutoff 3; resonance 2; envToCutoff 4; keyToCutoff 8; decay 6; sustain 0; release 6; chorus I" },
    { "Elastic bass", "Mk 2", 43, "pulse On; pwm 3; sub 6; cutoff 3; resonance 3; envToCutoff 5; keyToCutoff 3; decay 4; sustain 3; release 1; chorus I; volume -1.5" },
    { "Warehouse bass", "Mk 2", 48, "saw Off; pulse On; sub 2; cutoff 1.5; resonance 1.5; envToCutoff 7; keyToCutoff 4; decay 4.5; sustain 0; release 3; chorus I; volume 2.5" },
    { "Warehouse chords", "Mk 2", 60, "saw Off; pulse On; pwm 4; pwmSource LFO; lfoRate 2; sub 4; cutoff 4.5; resonance 1; envToCutoff 1; keyToCutoff 5; attack 5; decay 5; sustain 8; release 5; chorus I; volume -4.5" },
    { "Rain sequence", "Mk 2", 62, "pulse On; pwm 5; sub 2; hpf Low; cutoff 3.5; resonance 1.5; envToCutoff 4; keyToCutoff 6; decay 4.5; sustain 0.5; release 6; chorus I; volume -1.5" },
    { "Muted sunrise pad", "Mk 3", 60, "pulse On; pwm 4; pwmSource LFO; lfoRate 2; sub 3; cutoff 4; envToCutoff 1; keyToCutoff 3; attack 3; decay 5; sustain 8; release 6; chorus II; volume -4" },
    { "Restless line", "Mk 3", 58, "pulse On; pwm 4; sub 3; lfoRate 2; cutoff 4; resonance 5; envToCutoff 3; lfoToCutoff 3; keyToCutoff 5; bendToCutoff 6; decay 4; sustain 4; release 2; chorus I; volume -0.5" },
    { "Slow-motion brass", "Mk 3", 60, "pulse On; pwm 3; sub 2.5; hpf Low; cutoff 0; envToCutoff 10; attack 5; decay 8; sustain 3; release 5; chorus II; volume -8" },
    { "Wobbling chords", "Mk 3", 60, "sub 6; lfoRate 5; cutoff 5; resonance 1; lfoToCutoff 3; bendToCutoff 5; release 3; chorus II; volume -1.5" },
    { "Night train chords", "Mk 3", 70, "sub 2; noise 2; cutoff 1; envToCutoff 8; keyToCutoff 5; decay 5; sustain 4; release 5; chorus II; volume -2" },
    { "Gated growl bass", "Mk 3", 40, "sub 5; cutoff 2; resonance 3; envToCutoff 6; decay 5; sustain 0; release 4; gate Gate; chorus I" },
    { "Funk slide bass", "Mk 4", 48, "osc1Range 32'; osc1Level 10; osc2Range 16'; osc2Level 8; osc2Tune 0.05; monoCutoff -2; emphasis 5.5; contour 5.5; follow Full; filterDecay 3.7; filterSustain 0; loudDecay 4; glide 1.5; volume 8" },
    { "Swooping growl", "Mk 4", 52, "osc1Range 32'; osc1Level 10; osc2Range 32'; osc2Level 10; osc2Tune -0.1; osc3Range 16'; osc3Level 8; feedback 2.5; monoCutoff -2; emphasis 3; contour 4; follow Full; filterAttack 1.9; filterDecay 7.2; filterSustain 5; loudDecay 5; monoRelease On; glide 7.5; volume 2" },
    { "Cold saw riff", "Mk 4", 45, "osc1Range 16'; osc1Level 10; osc2Range 16'; osc2Level 9; osc2Tune 0.1; monoCutoff 0; emphasis 2.5; contour 3.5; follow 1/3; filterDecay 4; filterSustain 4; loudDecay 4; loudSustain 8; monoRelease On; glide 1; volume 3.5" },
    { "Flat pulse riff", "Mk 4", 45, "osc1Range 16'; osc1Wave Wide pulse; osc1Level 8; osc2Range 16'; osc2Wave Narrow pulse; osc2Level 8; osc2Tune 0.05; monoCutoff 3.5; loudDecay 1.9; volume 2.5" },
    { "Nimble square lead", "Mk 4", 72, "osc1Wave Square; osc1Level 9; osc2Wave Square; osc2Level 6; osc2Tune 0.08; monoCutoff 1; emphasis 2; contour 3; follow Full; filterDecay 4; filterSustain 5; loudDecay 4; monoRelease On; glide 4; volume 2" },
    { "Slow horn lead", "Mk 4", 67, "osc1Level 10; monoCutoff -3; emphasis 2.5; contour 5; follow 2/3; filterAttack 4; filterDecay 3.2; filterSustain 9; loudAttack 1; loudDecay 4; monoRelease On; glide 2.5; modDepth 0.25; osc3Range LO; osc3Wave Triangle; osc3Control Off; osc3Tune 2; oscMod On; volume 5.5" },
    { "Growling brass", "Mk 4", 48, "osc1Range 4'; osc1Level 10; osc3Range 32'; osc3Tune -1; osc3Wave Triangle; osc3Control Off; filterMod On; modDepth 2; monoCutoff -5; emphasis 2; contour 6.5; follow Full; filterAttack 4; filterDecay 5.1; filterSustain 5; loudAttack 1.7; volume 5" },
    { "Filter drum", "Mk 4", 36, "osc1Level 0; monoNoise 3; monoCutoff -4; emphasis 8.5; contour 4; follow 1/3; filterDecay 1.9; filterSustain 0; loudDecay 3.2; loudSustain 0; monoRelease On; volume 11.5" },
#if __has_include("MorePresets.h")
 #include "MorePresets.h"   // further ones for Mk 4, in the same form
#endif
    { "Smoky keys riff", "Mk 5", 67, "saw Off; pulse On; osc1Width 3; osc1Level 8; osc2Fine 0.8; osc2Level 7; cutoff 5.6; resonance 2; envToCutoff 5; keyToCutoff 5; filterDecay 5.5; filterSustain 3; filterRelease 4; decay 6.3; sustain 4; release 4; volume 1.5" },
    { "Midnight pad", "Mk 5", 60, "saw Off; pulse On; osc1Level 8; osc2Fine 0.7; osc2Level 4; cutoff 5.5; resonance 3; envToCutoff 2; keyToCutoff 5; filterAttack 2; filterDecay 6; filterSustain 5; filterRelease 4; attack 1.5; decay 5; sustain 9; release 3; volume 2.5" },
    { "Blurred keys", "Mk 5", 55, "osc1Level 8; osc2Saw Off; osc2Pulse On; osc2Width 4; osc2Fine 0.4; osc2Level 4; cutoff 4.3; resonance 2; envToCutoff 3.5; keyToCutoff 10; filterDecay 7; filterSustain 2; filterRelease 3; decay 7; sustain 7; release 2.5; volume 4" },
    { "Garden strings", "Mk 5", 69, "osc1Level 8; osc2Pulse On; osc2Width 4; osc2Fine 0.6; osc2Level 8; cutoff 6.5; resonance 1; envToCutoff 1.5; keyToCutoff 5; filterAttack 5.5; filterDecay 6; filterSustain 7; filterRelease 6; attack 5.6; decay 5; release 5.6; lfoRate 6.5; modDepth 0.8; wheelPitch Off; wheelWidth 2; volume -6.5" },
    { "Broad brass", "Mk 5", 60, "osc1Level 8; osc2Fine 0.9; osc2Level 8; cutoff 3.8; resonance 1.5; envToCutoff 5; keyToCutoff 10; filterAttack 4.8; filterDecay 6; filterSustain 5; filterRelease 4; attack 3.5; decay 5; sustain 9; release 3.5; volume -2" },
    { "Tearing lead", "Mk 5", 69, "saw Off; pulse On; sync On; osc1Pitch 9; osc1Level 9; polyEnv 6.2; polyPitch On; cutoff 9.5; filterDecay 6.8; filterSustain 0; filterRelease 2; release 1; lfoRate 7.4; unison On; volume -8.5" },
    { "Shouting lead", "Mk 5", 67, "saw Off; pulse On; sync On; osc1Pitch 7; osc1Level 9; osc2Saw Off; osc2Pulse On; osc2Level 3; polyEnv 4; polyPitch On; cutoff 10; filterDecay 4.5; filterSustain 2; filterRelease 1; release 1; lfoRate 7.4; unison On; glide 5.7; volume -9.5" },
    { "Glass plucks", "Mk 5", 72, "saw Off; pulse On; osc1Pitch -12; osc1Level 8; osc2Pitch 7; osc2Fine 2; osc2Saw Off; osc2Triangle On; polyOsc 6; polyPitch On; cutoff 6; resonance 3; envToCutoff 5; keyToCutoff 10; filterDecay 5; filterSustain 0; filterRelease 5; decay 5.5; sustain 0; release 5.5; volume 6" },
    { "Rusty chimes", "Mk 5", 76, "saw Off; pulse On; osc1Pitch 5; osc1Level 7; osc2Pitch -12; osc2Saw Off; osc2Triangle On; osc2Level 2; polyOsc 5.5; polyPitch On; cutoff 5.5; resonance 1; envToCutoff 3.5; keyToCutoff 10; filterDecay 6; filterSustain 0; filterRelease 6; decay 6.3; sustain 0; release 6.3; volume 1" },
    { "Whistling sweep", "Mk 5", 60, "osc1Level 5; osc2Fine 0.4; osc2Level 4; cutoff 4; resonance 10; envToCutoff 5.5; keyToCutoff 5; filterAttack 5; filterDecay 5.5; filterSustain 0; filterRelease 4.5; release 2.5; volume 1" },
    { "Biting bass", "Mk 5", 40, "osc1Level 9; osc2Pitch -12; osc2Saw Off; osc2Triangle On; osc2Level 4; cutoff 6; resonance 6; envToCutoff 5; keyToCutoff 5; filterDecay 5; filterSustain 0; filterRelease 1; release 1; unison On; volume 1.5" },
    { "Thin sequence", "Mk 5", 50, "saw Off; pulse On; osc1Width 3; osc1Level 7; osc2Pitch 12; osc2Level 4; cutoff 6.8; resonance 3; envToCutoff 3.5; keyToCutoff 5; filterDecay 4.2; filterSustain 1; filterRelease 2; decay 4.8; sustain 3; release 2; volume 10.5" },
    { "Shy flute lead", "Mk 5", 79, "saw Off; pulse On; osc1Level 3; osc2Saw Off; osc2Triangle On; osc2Level 9; monoNoise 1; cutoff 4.5; resonance 1; envToCutoff 1.5; keyToCutoff 10; filterAttack 2.5; filterDecay 4; filterSustain 4; filterRelease 2; attack 3; decay 4; sustain 8; release 2.5; lfoRate 7.2; modDepth 0.15; unison On; glide 4.5; volume -0.5" },
    { "Stop-start hook", "Mk 5", 67, "osc1Level 8; osc2Pitch 12; osc2Fine 0.5; osc2Saw Off; osc2Pulse On; osc2Width 4; osc2Level 7; cutoff 5.5; resonance 3; envToCutoff 5; keyToCutoff 5; filterDecay 4; filterSustain 1; filterRelease 1; decay 4.5; sustain 5; release 0.5; volume 7.5" },
    { "Echo stab", "Mk 5", 64, "saw Off; pulse On; osc1Width 4; osc1Level 8; osc2Fine 0.5; osc2Level 5; cutoff 5.8; resonance 2; envToCutoff 5; keyToCutoff 5; filterDecay 4.5; filterSustain 0; filterRelease 3; decay 4.5; sustain 2; release 3; volume 9" },
    { "Thick funk bass", "Mk 5", 45, "osc1Pitch -12; osc1Level 9; osc2Pitch -12; osc2Fine 0.4; osc2Pulse On; osc2Level 8; cutoff 5; resonance 4; envToCutoff 5.5; keyToCutoff 5; filterDecay 4.6; filterSustain 1; filterRelease 1; decay 5; sustain 7; release 1; unison On; volume -2.5" },
    { "Wobbling block bass", "Mk 6", 57, "osc1Form Pulse; osc1Feet 32'; osc1Level 10; hpCutoff 3.2; hpResonance 4; cutoff 5; resonance 6.6; lfoToCutoff 8; lfoRate 0.9; release 0.5; glide 1; volume -3" },
    { "Round walking bass", "Mk 6", 48, "osc1Form Triangle; osc1Feet 16'; osc1Level 10; osc2Feet 16'; osc2Level 4; cutoff 4; resonance 1; envToCutoff 3; decay 5; sustain 6; release 1; volume -2.5" },
    { "Driven engine bass", "Mk 6", 53, "osc1Feet 32'; osc1Level 10; osc2Feet 16'; osc2Interval 0.1; osc2Level 10; hpCutoff 1; hpResonance 3; cutoff 4; resonance 5.5; lfoRate 0.1; lfoToCutoff 2; envToCutoff 4; decay 3; sustain 5; release 1; glide 2; volume -5" },
    { "Assembly line sequence", "Mk 6", 50, "osc1Feet 16'; osc1Level 10; osc2Form Square; osc2Feet 16'; osc2Level 6; hpCutoff 1; hpResonance 2; cutoff 3.5; resonance 5; envToCutoff 6.5; decay 2.4; sustain 0; release 0.5; volume -0.5" },
    { "Hollow plucked bass", "Mk 6", 60, "osc1Form Pulse; pulseWidth 4; osc1Feet 32'; osc1Level 10; osc2Form Narrow pulse; osc2Feet 16'; osc2Level 9; hpCutoff 2; hpResonance 2.5; cutoff 4.2; resonance 2; envToCutoff 7; decay 3.2; sustain 3; release 2; volume -3" },
    { "Sludge riff", "Mk 6", 52, "osc1Form Pulse; osc1Feet 32'; osc1Level 10; osc2Form Square; osc2Feet 16'; osc2Interval -5; osc2Level 8; hpCutoff 3; hpResonance 10; envToHp 3; cutoff 2; resonance 6.5; envToCutoff 8; decay 6.5; sustain 0; release 5; glide 2; volume -4" },
    { "Clanging bass hit", "Mk 6", 55, "pulseWidth 4.5; osc1Feet 16'; osc1Level 10; osc2Form Ring; osc2Feet 16'; osc2Interval 7; osc2Level 9; hpCutoff 0.5; hpResonance 5.5; envToHp 7; cutoff 3; resonance 5; envToCutoff 9; decay 3.2; sustain 0; release 3.2; volume -2" },
    { "Stacked fourths lead", "Mk 6", 67, "osc1Feet 16'; osc1Level 10; osc2Feet 16'; osc2Interval 5; osc2Level 10; hpCutoff 3; hpResonance 5; cutoff 5.5; resonance 5; envToCutoff 4; decay 4; sustain 3.5; release 1; volume -2" },
    { "Torn paper lead", "Mk 6", 72, "osc1Feet 16'; osc1Level 10; osc2Form Square; osc2Feet 8'; osc2Interval 0.08; osc2Level 10; hpCutoff 3; hpResonance 7.5; cutoff 6.5; resonance 7.5; envToCutoff 3; decay 3; sustain 8; release 1; glide 1.5; volume -2" },
    { "Breathing double saw", "Mk 6", 60, "osc1Level 9; osc2Interval 0.06; osc2Level 9; hpCutoff 1; cutoff 7.5; resonance 4; lfoRate 1.5; lfoToCutoff 3.5; sustain 8; release 1.5" },
    { "Lonely whistle lead", "Mk 6", 72, "osc1Form Triangle; osc1Feet 4'; osc1Level 10; hpCutoff 4; hpResonance 6; cutoff 6.5; resonance 6; pitchLfo 0.6; lfoRate 2.7; attack 1.5; release 2.5; glide 4.5; volume -1.5" },
    { "Protesting sweep", "Mk 6", 48, "osc1Feet 32'; osc1Level 10; osc2Feet 16'; osc2Interval 0.1; osc2Level 10; hpCutoff 3; hpResonance 9; envToHp 5; cutoff 3; resonance 9; envToCutoff 9; decay 7; sustain 0; release 6; volume -2.5" },
    { "Talking filters", "Mk 6", 60, "osc1Feet 32'; osc1Level 10; osc2Feet 16'; osc2Level 5; hpCutoff 4; hpResonance 4.5; envToHp 5; cutoff 5.8; resonance 7.8; lfoRate 0.6; lfoToCutoff 8; attack 0.7; decay 3.5; sustain 5; release 1; glide 2; volume 0.5" },
    { "Filter kick", "Mk 6", 48, "osc1Level 0; hpCutoff 1; hpResonance 2; cutoff 2.2; resonance 9.5; envToCutoff 6; decay 2.2; sustain 0; release 2.2; volume 1" },
    { "Torn noise snare", "Mk 6", 60, "osc1Form Noise; osc1Level 10; hpCutoff 4; hpResonance 8.5; envToHp 4; cutoff 7; resonance 3; envToCutoff 5; decay 1.6; sustain 0; release 1.6; volume 6.5" },
    { "Tin hat", "Mk 6", 60, "osc1Form Noise; osc1Level 10; hpCutoff 8; hpResonance 3; cutoff 10; decay 0.9; sustain 0; release 0.9; volume 12" },
    { "Temple gong", "Mk 6", 48, "pulseWidth 5; osc1Feet 32'; osc1Level 0; osc2Form Ring; osc2Feet 4'; osc2Interval 2.5; osc2Level 10; hpCutoff 1; hpResonance 2; cutoff 6.5; resonance 3; envToCutoff 4; decay 7; sustain 0; release 7; volume -0.5" },
    { "Harbour siren", "Mk 6", 72, "osc1Form Triangle; osc1Level 10; osc2Feet 16'; osc2Level 3; pitchEnv 6; pitchAttack 5; pitchRelease 6; hpCutoff 3; hpResonance 2; cutoff 6.5; resonance 2; release 6; volume -2" },
    { "Cliff wind", "Mk 6", 60, "osc1Form Noise; osc1Level 7; hpCutoff 4; hpResonance 6.8; lfoRate 0.05; lfoToHp 1; cutoff 5; resonance 6.9; lfoToCutoff 2; attack 4.5; release 6; volume 1" },
};

// "id value; id value"
inline std::vector<std::pair<juce::String, juce::String>> settingsOf (const Preset& preset)
{
    std::vector<std::pair<juce::String, juce::String>> all;
    for (const auto& one : juce::StringArray::fromTokens (preset.settings, ";", ""))
        if (one.trim().isNotEmpty())
            all.push_back ({ one.trim().upToFirstOccurrenceOf (" ", false, false), one.trim().fromFirstOccurrenceOf (" ", false, false).trim() });
    return all;
}
