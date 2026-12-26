#include "Editor.h"
#include "../SoundToolViews.h"
#include "../SettingsSliderRail.h"
#if defined(UDAW_ENABLE_TESTS)
 #include "../Tests/Window/DialogAudit.h"
#endif

namespace studio::app
{
namespace
{
class VcaView final : public SoundToolView
{
public:
    VcaView(const Arrangement& project, const juce::Uuid& selected)
        : SoundToolView("VCA Groups", "Check groups for the selected channel. Gain and mute affect all members live.",
                        TrackBadge::effects, "Channel membership and group levels"), bank(project.vcaGroups)
    {
        makeLive();
        addRow(label, channel, "Channel");
        SettingsPanel::styleChoice(channel, "Channel");
        for (const auto& track : project.tracks)
        {
            ids.push_back(track.id);
            channel.addItem(track.name, static_cast<int>(ids.size()));
            if (track.id == selected) channel.setSelectedId(static_cast<int>(ids.size()), juce::dontSendNotification);
        }
        channel.onChange = [this] { refresh(); };
        for (size_t i = 0; i < bank.size(); ++i)
        {
            auto& row = rows[i];
            const auto title = "VCA " + juce::String(static_cast<int>(i) + 1);
            setUiTitle(row.member, title);
            setUiTitle(row.level, title + " " + tr("Gain"));
            configureSlider(row.level, -60, 12, .1, bank[i].decibels);
            alignSettingsSliderRail(row.level);
            row.level.setTextValueSuffix(" dB");
            row.level.setDoubleClickReturnValue(true, 0);
            setUiTitle(row.mute, title + " " + tr("Mute"));
            setUiCaption(row.mute, "Mute");
            setUiTitle(row.reset, title + " " + tr("Reset"));
            setUiCaption(row.reset, "Reset");
            styleButton(row.reset);
            panelContent.addAndMakeVisible(row.member);
            panelContent.addAndMakeVisible(row.level);
            panelContent.addAndMakeVisible(row.mute);
            panelContent.addAndMakeVisible(row.reset);
            row.member.onClick = [this, i] {
                const auto ch = channel.getSelectedItemIndex();
                if (!juce::isPositiveAndBelow(ch, static_cast<int>(ids.size()))) return;
                auto next = bank;
                if (rows[i].member.getToggleState()) next[i].members.insert(ids[ch]);
                else next[i].members.erase(ids[ch]);
                publish(next);
            };
            row.level.onDragStart = [this] { dragging = true; firstChange = true; };
            row.level.onDragEnd = [this] { dragging = false; };
            row.level.onValueChange = [this, i] {
                auto next = bank;
                next[i].decibels = static_cast<float>(rows[i].level.getValue());
                if (publish(next, !dragging || firstChange)) firstChange = false;
            };
            row.mute.onClick = [this, i] {
                auto next = bank;
                next[i].muted = rows[i].mute.getToggleState();
                publish(next);
            };
            row.reset.onClick = [this, i] {
                auto next = bank;
                next[i].muted = false;
                next[i].decibels = 0;
                publish(next);
            };
        }
        layout = [this](juce::Rectangle<int> area) {
            placeRow(area, label, channel);
            for (auto& row : rows)
            {
                auto bounds = SettingsPanel::nextRow(area);
                row.member.setBounds(bounds.removeFromLeft(180));
                bounds.removeFromLeft(SettingsPanel::padding);
                row.reset.setBounds(bounds.removeFromRight(72));
                bounds.removeFromRight(SettingsPanel::padding);
                row.mute.setBounds(bounds.removeFromRight(72));
                bounds.removeFromRight(SettingsPanel::padding);
                row.level.setBounds(bounds);
            }
        };
        refresh();
        setStatus("Reset clears gain and mute. Membership stays assigned.");
        constexpr int height = 9 * SettingsPanel::rowHeight + 8 * SettingsPanel::padding;
        setPreferredContentSize(708, height, height);
    }

    std::function<bool(const VcaBank&, bool)> change;

private:
    void refresh()
    {
        const auto index = channel.getSelectedItemIndex();
        if (!juce::isPositiveAndBelow(index, static_cast<int>(ids.size()))) return;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const auto& group = bank[i];
            auto& row = rows[i];
            row.member.setButtonText("VCA " + juce::String(static_cast<int>(i) + 1) + "  (" +
                                     juce::String(static_cast<int>(group.members.size())) + ")");
            row.member.setToggleState(group.members.contains(ids[index]), juce::dontSendNotification);
            row.level.setValue(group.decibels, juce::dontSendNotification);
            row.mute.setToggleState(group.muted, juce::dontSendNotification);
        }
    }

    bool publish(const VcaBank& next, bool checkpoint = true)
    {
        if (next == bank) return false;
        const auto accepted = change && change(next, checkpoint);
        if (accepted) bank = next;
        else setStatus("The project changed. Reopen VCA groups.");
        refresh();
        return accepted;
    }

    struct Row
    {
        juce::ToggleButton member, mute;
        juce::Slider level;
        juce::TextButton reset;
    };
    VcaBank bank;
    juce::Label label;
    juce::ComboBox channel;
    std::array<Row, 8> rows;
    std::vector<juce::Uuid> ids;
    bool dragging = false, firstChange = true;
};
}

#if defined(UDAW_ENABLE_TESTS)
void captureVca(DialogAudit& audit)
{
    VcaView dialog(audit.project, audit.project.tracks.front().id);
    audit.capture("VCA Groups", dialog);
}
#endif

void Editor::showVcaGroups(const juce::Uuid& id)
{
    const auto project = session.arrangement();
    if (session.hasRecording() || std::none_of(project.tracks.begin(), project.tracks.end(),
        [&](const Track& track) { return track.id == id; })) return;
    auto form = std::make_unique<VcaView>(project, id);
    form->change = [safe = juce::Component::SafePointer<Editor>(this), expected = project.revision]
        (const VcaBank& bank, bool first) mutable {
        if (!safe || !safe->session.setVcaGroups(bank, expected, first)) return false;
        expected = safe->session.revision();
        safe->updateControls();
        safe->refreshDirty();
        return true;
    };
    auto* window = launchSettingsDialog(std::move(form), *this, tr("VCA Groups"));
    window->setComponentID("vca-groups-window");
}
}
