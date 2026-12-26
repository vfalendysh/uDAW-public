#pragma once

#include "RecordingDevices.h"
#include "RecordingChannelChoices.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
inline void enablePreferredInput(RecordingDevices::EnabledInputs& enabled, const RecordingDevices::Catalog& catalog,
                                 const juce::String& device)
{
    const auto* chosen = catalog.find(device);
    if (!chosen || RecordingInput::isApplication(device) || chosen->isEnabled(enabled)) return;
    if (!enabled)
    {
        enabled.emplace();
        for (const auto& item : catalog.devices)
            if (item.isEnabled(std::nullopt)) enabled->add(item.name);
    }
    enabled->addIfNotAlreadyThere(chosen->name);
}

class RecordingInputView final : public juce::Component
{
public:
    using Probe = std::function<juce::StringArray(const juce::String&)>;
    static constexpr int preferredHeight = SettingsPanel::heightForRows(4);

    RecordingInputView(RecordingInput initial, bool inherit, const RecordingDevices::Catalog& catalog, Probe probe = {})
        : catalog(catalog), probe(std::move(probe))
    {
        addAndMakeVisible(frame);
        const auto addRow = [this](juce::Label& label, juce::ComboBox& choice, const char* caption) {
            SettingsPanel::styleLabel(label, caption);
            SettingsPanel::styleChoice(choice, caption);
            frame.addAndMakeVisible(label);
            frame.addAndMakeVisible(choice);
        };
        addRow(modeLabel, mode, "Recording mode");
        addRow(deviceLabel, device, "Input device");
        addRow(channelLabel, channel, "Input channel");
        mode.addItem(tr("Mono"), 1);
        mode.addItem(tr("Stereo"), 2);
        mode.setSelectedId(initial.stereo ? 2 : 1, juce::dontSendNotification);
        setUiTooltip(mode, "In Stereo, choose two adjacent inputs or duplicate one input to both sides.");
        setUiCaption(applyToNewTracks, "Use this input for new audio tracks");
        setUiTitle(applyToNewTracks, "Use this input for new audio tracks");
        applyToNewTracks.setColour(juce::ToggleButton::textColourId, text);
        applyToNewTracks.setColour(juce::ToggleButton::tickColourId, accent);
        applyToNewTracks.setToggleState(inherit, juce::dontSendNotification);
        frame.addAndMakeVisible(applyToNewTracks);
        populateDevices(initial.device);
        device.onChange = [this] { updateChannels(0, false, true); };
        mode.onChange = [this] {
            const auto previous = value();
            updateChannels(previous.channel, previous.duplicate, true);
        };
        updateChannels(initial.channel, initial.duplicate);
    }

    void refreshDevices(const RecordingDevices::Catalog& updated)
    {
        const auto previous = value();
        catalog = updated;
        populateDevices(previous.device);
        updateChannels(previous.channel, previous.duplicate);
    }

    RecordingInput value() const
    {
        const auto id = channel.getSelectedId();
        const auto stereo = mode.getSelectedId() == 2;
        const auto duplicate = stereo && id >= duplicateInputStart;
        const auto offset = id >= duplicateInputStart ? duplicateInputStart : 1;
        return {selectedDevice(), std::max(0, id - offset), stereo, duplicate};
    }

    bool appliesToNewTracks() const { return applyToNewTracks.getToggleState(); }

    void resized() override
    {
        using Grid = SettingsPanel;
        frame.setBounds(getLocalBounds());
        auto bounds = frame.contentBounds();
        mode.setBounds(Grid::fieldBounds(Grid::nextRow(bounds), modeLabel));
        device.setBounds(Grid::fieldBounds(Grid::nextRow(bounds), deviceLabel));
        channel.setBounds(Grid::fieldBounds(Grid::nextRow(bounds), channelLabel));
        applyToNewTracks.setBounds(Grid::nextRow(bounds));
    }

private:
    void populateDevices(const juce::String& selected)
    {
        routes.clear();
        device.clear(juce::dontSendNotification);
        routes.push_back(RecordingInput::systemDefault);
        auto systemLabel = tr("Windows default");
        if (catalog.systemDefault.isNotEmpty()) systemLabel += " - " + catalog.systemDefault;
        device.addItem(systemLabel, 1);
        for (const auto& entry : catalog.devices)
            if (!RecordingInput::isApplication(entry.name)) routes.push_back(entry.name);
        if (std::find(routes.begin(), routes.end(), selected) == routes.end()) routes.push_back(selected);
        for (size_t i = 1; i < routes.size(); ++i)
        {
            auto title = routes[i];
            if (!catalog.find(title)) title = trf("{0} (unavailable)", {title});
            device.addItem(title, static_cast<int>(i) + 1);
        }
        const auto found = std::find(routes.begin(), routes.end(), selected);
        device.setSelectedId(static_cast<int>(found - routes.begin()) + 1, juce::dontSendNotification);
    }

    juce::String selectedDevice() const
    {
        const auto id = device.getSelectedId() - 1;
        return juce::isPositiveAndBelow(id, static_cast<int>(routes.size())) ? routes[static_cast<size_t>(id)] : RecordingInput::systemDefault;
    }

    void updateChannels(int preferredChannel, bool duplicate, bool selectAvailable = false)
    {
        const auto route = selectedDevice();
        const auto* found = catalog.find(route);
        auto names = found ? found->channels : juce::StringArray{};
        if (names.isEmpty() && found && !found->inspected && probe) names = probe(route);
        const auto stereo = mode.getSelectedId() == 2;
        const auto* caption = stereo ? "Stereo input" : "Input channel";
        setUiCaption(channelLabel, caption);
        setUiTitle(channel, caption);
        populateRecordingChannels(channel, names, preferredChannel, stereo, duplicate, selectAvailable);
    }

    RecordingDevices::Catalog catalog;
    Probe probe;
    std::vector<juce::String> routes;
    SettingsPanel frame {"Default recording input"};
    juce::Label modeLabel, deviceLabel, channelLabel;
    juce::ComboBox mode, device, channel;
    juce::ToggleButton applyToNewTracks;
};
}
