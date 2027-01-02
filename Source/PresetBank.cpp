// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#include "PresetBank.h"

std::vector<std::pair<juce::String, juce::String>> settingsOf (const Preset& preset)
{
    std::vector<std::pair<juce::String, juce::String>> all;
    for (const auto& one : juce::StringArray::fromTokens (preset.settings, ";", ""))
        if (one.trim().isNotEmpty())
            all.push_back ({ one.trim().upToFirstOccurrenceOf (" ", false, false), one.trim().fromFirstOccurrenceOf (" ", false, false).trim() });
    return all;
}

PresetBank::PresetBank (juce::AudioProcessorValueTreeState& s, const Preset* first, int howMany, const char* folder, const char* ending)
    : presetFolder (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Audio/Presets/Antiphase").getChildFile (folder)),
      presetEnding (ending), state (s), list (first), count (howMany) {}

// A preset stands for every parameter but the master tuning, which is the player's.
void PresetBank::readPresets()
{
    for (int i = 0; i < count; ++i)
    {
        std::map<juce::String, juce::String> named { { "model", list[i].model } };
        for (const auto& [id, text] : settingsOf (list[i]))
            named[id] = text;
        auto& all = programs.emplace_back();
        for (auto* q : state.processor.getParameters())
            if (const auto id = static_cast<juce::AudioProcessorParameterWithID*> (q)->paramID; id != "tune")
                all.push_back ({ q, named.count (id) > 0 ? q->getValueForText (named[id]) : q->getDefaultValue() });
    }
}

void PresetBank::choose (int index)
{
    if (! juce::isPositiveAndBelow (index, count))
        return;
    for (auto [q, value] : programs[(size_t) index])
        q->setValueNotifyingHost (value);
    program = index;
    nowOwn ({}, {});
}

void PresetBank::nowOwn (const juce::String& name, Settings settings)
{
    const juce::ScopedLock lock (ownLock);
    ownName = name;
    ownSettings = std::move (settings);
}

juce::String PresetBank::presetName() const
{
    const juce::ScopedLock lock (ownLock);
    return ownName.isNotEmpty() ? ownName : juce::String (list[program].name);
}

bool PresetBank::atProgram() const
{
    const juce::ScopedLock lock (ownLock);
    const auto& settings = ownName.isNotEmpty() ? ownSettings : programs[(size_t) program.load()];
    return ! settings.empty() && std::all_of (settings.begin(), settings.end(), [] (const auto& s) { return std::abs (s.first->getValue() - s.second) <= 1.0e-4f; });
}

juce::StringArray PresetBank::ownPresets() const
{
    juce::StringArray names;
    for (const auto& file : presetFolder.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, true, "*" + presetEnding))
        names.add (nameOf (file));
    names.sortNatural();
    return names;
}

// The file is a project's state without the master tuning. It may come from anywhere: whatever it does not say, or says
// wrongly, stands as in a fresh synth.
PresetBank::Settings PresetBank::read (const juce::String& name) const
{
    const auto file = fileOf (name);
    if (name.isEmpty() || ! file.isAChildOf (presetFolder) || file.getSize() > 1000000)
        return {};
    const auto xml = juce::parseXML (file);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
        return {};
    Settings all;
    for (auto [q, start] : programs[0])
    {
        auto* p = static_cast<juce::RangedAudioParameter*> (q);
        const auto* said = xml->getChildByAttribute ("id", p->paramID);
        const auto text = said != nullptr ? said->getStringAttribute ("value") : juce::String();
        const auto value = text.containsAnyOf ("0123456789") ? text.getFloatValue() : NAN;
        const auto& range = p->getNormalisableRange();
        all.push_back ({ q, std::isfinite (value) ? p->convertTo0to1 (juce::jlimit (range.start, range.end, value)) : q->getDefaultValue() });
    }
    return all;
}

bool PresetBank::loadPreset (const juce::String& name)
{
    auto settings = read (name);
    for (auto [q, value] : settings)
        q->setValueNotifyingHost (value);
    if (settings.empty())
        return false;
    nowOwn (name, std::move (settings));
    return true;
}

bool PresetBank::savePreset (const juce::File& file)
{
    auto xml = state.copyState().createXml();
    if (xml == nullptr)
        return false;
    if (auto* tune = xml->getChildByAttribute ("id", "tune"))
        xml->removeChildElement (tune, true);
    if (! file.getParentDirectory().createDirectory() || ! xml->writeTo (file))
        return false;
    if (file.isAChildOf (presetFolder))
    {
        const auto name = nameOf (file);
        nowOwn (name, read (name));
    }
    return true;
}

void PresetBank::putInto (juce::XmlElement& xml) const
{
    xml.setAttribute ("preset", list[program].name);   // by name: a later release may have others between
    const juce::ScopedLock lock (ownLock);
    if (ownName.isNotEmpty())
        xml.setAttribute ("ownPreset", ownName);
}

void PresetBank::takeFrom (juce::XmlElement& xml)
{
    const auto name = xml.getStringAttribute ("preset");
    int found = 0;
    for (int i = 0; i < count; ++i)
        if (name == list[i].name)
            found = i;
    program = found;
    const auto own = xml.getStringAttribute ("ownPreset");
    nowOwn (own, read (own));
    xml.removeAttribute ("preset");
    xml.removeAttribute ("ownPreset");
}
