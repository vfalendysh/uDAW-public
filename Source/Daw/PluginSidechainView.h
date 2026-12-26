#pragma once

#include "SoundToolViews.h"

namespace studio
{
class PluginSidechainView final : public SoundToolView
{
public:
    using Sources = std::vector<std::pair<juce::Uuid, juce::String>>;

    PluginSidechainView(const PluginSlot& slot, Sources candidates)
        : SoundToolView("Plug-in sidechain", "Feed the plug-in's external input from an audio track or bus.",
                        TrackBadge::effects, "Sidechain routing"), sources(std::move(candidates))
    {
        label.setText(insertDisplayName(slot), juce::dontSendNotification);
        label.setColour(juce::Label::textColourId, text);
        panelContent.addAndMakeVisible(label);
        SettingsPanel::styleChoice(source, "Sidechain source");
        addRow(sourceLabel, source, "Sidechain source");
        source.setComponentID("sidechain-source");
        tap.setComponentID("sidechain-tap");
        done.setComponentID("sidechain-apply");
        status.setComponentID("sidechain-status");
        SettingsPanel::styleChoice(tap, "Sidechain tap");
        addRow(tapLabel, tap, "Sidechain tap");
        configureChoice(tap, sidechainTapNames, static_cast<int>(slot.sidechainTap));
        source.addItem(tr("No sidechain source"), 1);
        auto selected = 1;
        for (size_t index = 0; index < sources.size(); ++index)
        {
            const auto item = static_cast<int>(index) + 2;
            source.addItem(sources[index].second, item);
            if (slot.sidechainSource == sources[index].first) selected = item;
        }
        if (selected == 1 && !slot.sidechainSource.isNull())
        {
            sources.emplace_back(slot.sidechainSource, tr("Unavailable saved source"));
            selected = static_cast<int>(sources.size()) + 1;
            source.addItem(sources.back().second, selected);
            setStatus("The saved sidechain source is unavailable.");
        }
        source.setSelectedId(selected, juce::dontSendNotification);
        tap.setEnabled(selected != 1);
        source.onChange = [this] { tap.setEnabled(source.getSelectedId() != 1); };
        layout = [this](juce::Rectangle<int> area) {
            label.setBounds(SettingsPanel::nextRow(area));
            placeRow(area, sourceLabel, source);
            placeRow(area, tapLabel, tap);
        };
        apply = [this] {
            const auto chosen = source.getSelectedId() - 2;
            const auto id = juce::isPositiveAndBelow(chosen, sources.size())
                ? sources[static_cast<size_t>(chosen)].first : juce::Uuid::null();
            if (!onApply) return false;
            const auto error = onApply(id, static_cast<SidechainTap>(tap.getSelectedId() - 1));
            if (error.isEmpty()) return true;
            setStatus(error);
            return false;
        };
        constexpr auto height = 3 * SettingsPanel::rowHeight + 2 * SettingsPanel::padding;
        setPreferredContentSize(536, height, height);
    }

    std::function<juce::String(const juce::Uuid&, SidechainTap)> onApply;

private:
    Sources sources;
    juce::Label label, sourceLabel, tapLabel;
    juce::ComboBox source, tap;
};

inline juce::DialogWindow* showPluginSidechain(juce::Component& owner, const PluginSlot& slot, PluginSidechainView::Sources sources,
                                std::function<juce::String(const juce::Uuid&, SidechainTap)> commit)
{
    auto form = std::make_unique<PluginSidechainView>(slot, std::move(sources));
    form->onApply = std::move(commit);
    auto* window = launchSettingsDialog(std::move(form), owner, insertDisplayName(slot) + " - " + tr("Plug-in sidechain"));
    window->setComponentID("plugin-sidechain-window");
    return window;
}
}
