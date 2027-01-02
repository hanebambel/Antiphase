// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "PresetBank.h"
#include "Widgets.h"

namespace widgets
{
// The menu of all presets and the key that saves one, 330 x 30.
struct PresetMenu final : juce::Component
{
    explicit PresetMenu (PresetBank& b) : bank (b)
    {
        preset.setComponentID ("preset");
        preset.setTitle ("PRESET");
        preset.beforeOpening = [this] { fill(); };   // another instance may have saved one
        preset.onChange = [this] { choose (preset.getSelectedId()); };
        addAndMakeVisible (preset);
        savePreset.setComponentID ("savePreset");
        savePreset.setTitle ("SAVE PRESET");
        savePreset.onClick = [this] { askWhereToSave(); };
        addAndMakeVisible (savePreset);
        fill();
    }

    void resized() override
    {
        preset.setBounds (0, 0, 266, 30);
        savePreset.setBounds (272, 0, 58, 30);
    }

    // For the panel's timer. Only what is new: a choice in the menu takes a moment to arrive, and would be undone here.
    void refresh()
    {
        if (! preset.isPopupActive() && (bank.presetName() != nameShown || bank.atProgram() != cleanShown))
            show();
    }

    juce::String saveTo (juce::File file)
    {
        if (file == juce::File())
            return {};
        if (! file.hasFileExtension (bank.presetEnding))
            file = file.getParentDirectory().getNonexistentChildFile (file.getFileName(), bank.presetEnding);
        const bool saved = bank.savePreset (file);
        fill();
        return ! saved ? "The preset was not saved. It could not be written to " + file.getFullPathName()
             : file.isAChildOf (bank.presetFolder) ? juce::String()
             : "Saved, but the menu lists only the presets in " + bank.presetFolder.getFullPathName();
    }

private:
    void fill()
    {
        preset.clear (juce::dontSendNotification);
        for (int i = 0; i < bank.numPresets(); ++i)
        {
            const auto& one = bank.preset (i);
            if (i > 0 && (i == 1 || std::strcmp (one.model, bank.preset (i - 1).model) != 0))
                preset.addSectionHeading (juce::String (one.model).toUpperCase());
            preset.addItem (one.name, i + 1);
        }
        own = bank.ownPresets();
        if (! own.isEmpty())
        {
            preset.addSectionHeading ("YOURS");
            preset.addItemList (own, firstOwn);
            preset.addSeparator();
            preset.addItem ("Show yours in Finder", showFolder);   // where they are renamed and thrown away
        }
        show();
    }

    // A sound that was changed has a star, and no entry is chosen: so its own can be again.
    void show()
    {
        const auto name = nameShown = bank.presetName();
        cleanShown = bank.atProgram();
        const int id = ! bank.ownIsCurrent() ? bank.chosen() + 1 : own.contains (name, true) ? firstOwn + own.indexOf (name, true) : 0;
        if (cleanShown && id != 0)
            preset.setSelectedId (id, juce::dontSendNotification);
        else
            preset.setText (name + (cleanShown ? "" : " *"), juce::dontSendNotification);
    }

    void choose (int id)
    {
        if (id == showFolder)
            bank.presetFolder.revealToUser();
        else if (id >= firstOwn)
        {
            if (! bank.loadPreset (own[id - firstOwn]))
                say ("This preset cannot be read: " + own[id - firstOwn]);
        }
        else if (id > 0)
        {
            bank.choose (id - 1);
            bank.state.processor.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));   // the host did not choose it
        }
        if (id > 0)
            show();
    }

    // The system's own dialog: it takes the typing away from the host's keys, and asks before it writes over anything.
    void askWhereToSave()
    {
        bank.presetFolder.createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Save preset", bank.presetFolder.getChildFile (bank.presetName() + bank.presetEnding), "*" + bank.presetEnding);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& c)
        {
            say (saveTo (c.getResult()));
        });
    }

    void say (const juce::String& what)
    {
        if (what.isNotEmpty())
            juce::NativeMessageBox::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Presets", what, this);
    }

    PresetBank& bank;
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
};
}
