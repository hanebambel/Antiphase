// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// One built-in preset. `settings` are controls by their parameter names, "id value; id value", the values in the parameters'
// own words; what a preset does not name stands as it does in a fresh synth. The first of a list is that fresh synth.
struct Preset
{
    const char* name;
    const char* model;      // the heading it stands under in the menu; where there is a parameter "model", its value too
    int key;                // where it is meant to be played: the tests play it there
    const char* settings;
};
std::vector<std::pair<juce::String, juce::String>> settingsOf (const Preset&);

// A synth's presets: the built-in ones, which are also the host's list of programs, and the player's own.
class PresetBank
{
public:
    // Files end in `ending` and stand in `folder`, under the user's presets of this company.
    PresetBank (juce::AudioProcessorValueTreeState&, const Preset* list, int count, const char* folder, const char* ending);
    void readPresets();                         // once, when the parameters are there

    int numPresets() const { return count; }
    const Preset& preset (int index) const { return list[index]; }
    int chosen() const { return program; }
    void choose (int);

    // The player's: files in this folder, or in folders in it. The host's list must not change while the plugin
    // is loaded, so only the panel's menu has them; the host goes on seeing the built-in one chosen last.
    juce::File presetFolder;
    const juce::String presetEnding;
    juce::StringArray ownPresets() const;
    bool loadPreset (const juce::String& name);
    bool savePreset (const juce::File&);        // it is the current one after, if it is in the folder

    juce::String presetName() const;            // of the current one, whichever kind
    bool ownIsCurrent() const { const juce::ScopedLock lock (ownLock); return ownName.isNotEmpty(); }
    bool atProgram() const;                     // the panel still stands as that one set it

    // Which one is current, in a project.
    void putInto (juce::XmlElement&) const;
    void takeFrom (juce::XmlElement&);

    juce::AudioProcessorValueTreeState& state;

private:
    using Settings = std::vector<std::pair<juce::AudioProcessorParameter*, float>>;   // what a preset sets, and to what
    Settings read (const juce::String& ownPreset) const;
    juce::File fileOf (const juce::String& ownPreset) const { return presetFolder.getChildFile (ownPreset + presetEnding); }
    juce::String nameOf (const juce::File& file) const { return file.getRelativePathFrom (presetFolder).dropLastCharacters (presetEnding.length()); }
    void nowOwn (const juce::String& name, Settings);

    const Preset* list;
    int count;
    std::atomic<int> program { 0 };
    std::vector<Settings> programs;             // the built-in ones
    juce::CriticalSection ownLock;              // the panel asks while a host may be loading a project
    juce::String ownName;                       // the player's preset that is current, if one is
    Settings ownSettings;                       // empty when its file is gone
};

// The panel's part of saving a preset that comes after the system's dialog. It answers with what there is to tell, if anything.
struct PresetSaver
{
    virtual ~PresetSaver() = default;
    virtual juce::String saveTo (juce::File) = 0;
};
