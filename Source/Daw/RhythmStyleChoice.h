#pragma once

#include "TimelineControls.h"
#include "RhythmStyles.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
using RhythmTracks = std::vector<std::pair<juce::Uuid, juce::String>>;

inline void configureRhythmTrack(juce::ComboBox& choice, const RhythmTracks& tracks, const juce::Uuid& selected,
                                 const char* defaultCaption = "Use style rhythm")
{
    SettingsPanel::styleChoice(choice, "Rhythm source");
    choice.addItem(tr(defaultCaption), 1);
    int active = 1;
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const auto id = static_cast<int>(i) + 2;
        choice.addItem(tracks[i].second, id);
        if (selected == tracks[i].first) active = id;
    }
    choice.setSelectedId(active, juce::dontSendNotification);
    setUiTooltip(choice, "Follow attacks from a recorded audio or MIDI track.");
}

inline juce::Uuid rhythmTrack(const juce::ComboBox& choice, const RhythmTracks& tracks)
{
    const auto index = choice.getSelectedId() - 2;
    return juce::isPositiveAndBelow(index, tracks.size()) ? tracks[static_cast<size_t>(index)].first : juce::Uuid::null();
}

inline void addRhythmStyles(juce::ComboBox& choice, int offset = 0)
{
    std::array<juce::PopupMenu, RhythmStyles::families.size()> groups;
    for (int id = 0; id < RhythmStyles::count; ++id)
    {
        const auto& style = RhythmStyles::at(id);
        groups[style.family].addItem(id + offset + 1, tr(style.name));
    }
    auto& menu = *choice.getRootMenu();
    if (offset > 0) menu.addSeparator();
    for (size_t i = 0; i < groups.size(); ++i)
        menu.addSubMenu(tr(RhythmStyles::families[i]), groups[i]);
}

inline void bindRhythmVariations(juce::ComboBox& style, juce::ComboBox& variation, int selected, int styleOffset = 0)
{
    const auto populate = [&](int id, int item) {
        variation.clear(juce::dontSendNotification);
        for (int index = 0; index < RhythmStyles::variationCount(id); ++index)
            variation.addItem(tr(RhythmStyles::variationName(id, index)), index + 1);
        variation.setSelectedId(RhythmStyles::validVariation(id, item) ? item + 1 : 1, juce::dontSendNotification);
    };
    const auto id = style.getSelectedId() - styleOffset - 1;
    populate(id, selected);
    style.onChange = [&style, &variation, styleOffset, previous = id, populate]() mutable {
        const auto next = style.getSelectedId() - styleOffset - 1;
        auto selection = variation.getSelectedId() - 1;
        if (selection >= RhythmStyles::alternateVariation &&
            RhythmStyles::variationGroup(previous) != RhythmStyles::variationGroup(next))
            selection = RhythmStyles::main;
        populate(next, selection);
        previous = next;
    };
}
}
