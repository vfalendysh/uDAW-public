#pragma once

#include "TimelineControls.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class PlaybackSettingsView final : public juce::Component, private juce::ChangeListener
{
public:
    PlaybackSettingsView(juce::AudioDeviceManager& manager, std::function<void()> releaseInputs,
                         std::function<juce::String()> restoreInputs)
        : devices(manager), releaseInputs(std::move(releaseInputs)), restoreInputs(std::move(restoreInputs))
    {
        list.setViewedComponent(&controls, false);
        list.setScrollBarsShown(true, false);
        outputPanel.addAndMakeVisible(list);
        addAndMakeVisible(outputPanel);
        for (const auto [label, choice, caption] : std::array<ChoiceRow, 4>{{
                 {deviceTypeLabel, deviceType, "Audio device type"}, {outputLabel, output, "Output"},
                 {rateLabel, rate, "Sample rate"}, {bufferLabel, buffer, "Audio buffer size"}}})
        {
            SettingsPanel::styleLabel(label, caption);
            SettingsPanel::styleChoice(choice, caption);
            controls.addAndMakeVisible(label);
            controls.addAndMakeVisible(choice);
        }
        SettingsPanel::styleLabel(channelLabel, "Output channels");
        controls.addChildComponent(channelLabel);
        status.setColour(juce::Label::textColourId, red);
        status.setBorderSize({});
        controls.addChildComponent(status);
        for (auto* button : {&test, &driverPanel, &reset})
            controls.addAndMakeVisible(*button);
        test.onClick = [this] { devices.playTestSound(); };
        reset.onClick = [this] { restartDevice(); };
        driverPanel.onClick = [this] {
            if (auto* device = devices.getCurrentAudioDevice(); device && device->showControlPanel())
                restartDevice();
        };
        deviceType.onChange = [this] {
            if (deviceType.getSelectedId() > 0)
            {
                this->releaseInputs();
                devices.setCurrentAudioDeviceType(deviceType.getText(), true);
                const auto* type = devices.getCurrentDeviceTypeObject();
                if (devices.getCurrentAudioDevice() == nullptr && type && !type->getDeviceNames(false).isEmpty())
                    finishApply(tr("Could not open the selected playback device."));
                else
                    finishApply({});
            }
        };
        output.onChange = [this] {
            const auto index = output.getSelectedId() - 2;
            auto setup = devices.getAudioDeviceSetup();
            setup.outputDeviceName = outputs[index];
            if (const auto* type = devices.getCurrentDeviceTypeObject(); type && !type->hasSeparateInputsAndOutputs())
                setup.inputDeviceName = setup.outputDeviceName;
            setup.useDefaultOutputChannels = true;
            apply(setup);
        };
        rate.onChange = [this] {
            if (rate.getSelectedId() > 0)
            {
                auto setup = devices.getAudioDeviceSetup();
                setup.sampleRate = rate.getSelectedId();
                apply(setup);
            }
        };
        buffer.onChange = [this] {
            if (buffer.getSelectedId() > 0)
            {
                auto setup = devices.getAudioDeviceSetup();
                setup.bufferSize = buffer.getSelectedId();
                apply(setup);
            }
        };
        devices.addChangeListener(this);
        refresh();
    }

    ~PlaybackSettingsView() override { devices.removeChangeListener(this); }

    void resized() override
    {
        using Grid = SettingsPanel;
        const auto extraRows = static_cast<int>(channels.size()) + (driverPanel.isVisible() ? 1 : 0);
        const auto height = Grid::heightForRows(4 + extraRows) + (status.isVisible() ? 2 * Grid::rowHeight + Grid::padding : 0);
        outputPanel.setBounds(getLocalBounds().removeFromTop(height));
        layoutSettingsScroll(list, controls, outputPanel.contentBounds(), height - Grid::titleHeight - 2 * Grid::padding);
        auto rows = controls.getLocalBounds();
        deviceType.setBounds(Grid::fieldBounds(Grid::nextRow(rows), deviceTypeLabel));
        auto outputField = Grid::fieldBounds(Grid::nextRow(rows), outputLabel);
        test.setBounds(outputField.removeFromRight(64));
        outputField.removeFromRight(Grid::padding);
        output.setBounds(outputField);
        for (size_t i = 0; i < channels.size(); ++i)
        {
            const auto row = Grid::nextRow(rows);
            channels[i]->setBounds(i == 0 ? Grid::fieldBounds(row, channelLabel)
                                          : row.withTrimmedLeft(Grid::labelWidth + Grid::padding));
        }
        rate.setBounds(Grid::fieldBounds(Grid::nextRow(rows), rateLabel));
        buffer.setBounds(Grid::fieldBounds(Grid::nextRow(rows), bufferLabel));
        if (driverPanel.isVisible())
        {
            auto actions = Grid::nextRow(rows).withTrimmedLeft(Grid::labelWidth + Grid::padding);
            driverPanel.setBounds(actions.removeFromLeft((actions.getWidth() - Grid::padding) / 2));
            reset.setBounds(actions.withTrimmedLeft(Grid::padding));
        }
        if (status.isVisible())
            status.setBounds(Grid::nextRow(rows, 2 * Grid::rowHeight));
    }

private:
    struct ChoiceRow
    {
        juce::Label& label;
        juce::ComboBox& choice;
        const char* caption;
    };

    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }

    void apply(const juce::AudioDeviceManager::AudioDeviceSetup& setup)
    {
        releaseInputs();
        finishApply(devices.setAudioDeviceSetup(setup, true));
    }

    void finishApply(juce::String error)
    {
        const auto inputError = restoreInputs();
        if (error.isEmpty())
            error = inputError;
        status.setText(error, juce::dontSendNotification);
        status.setVisible(error.isNotEmpty());
        refresh();
    }

    void restartDevice()
    {
        releaseInputs();
        devices.closeAudioDevice();
        devices.restartLastAudioDevice();
        finishApply({});
    }

    void toggleChannel(int index)
    {
        auto setup = devices.getAudioDeviceSetup();
        auto& active = setup.outputChannels;
        const auto count = active.countNumberOfSetBits();
        if (active[index])
        {
            if (count <= 2)
            {
                refresh();
                return;
            }
            active.clearBit(index);
        }
        else
        {
            if (count >= OutputControl::maxChannels)
            {
                status.setText(tr("Enable up to 256 playback channels."), juce::dontSendNotification);
                status.setVisible(true);
                refresh();
                return;
            }
            active.setBit(index);
        }
        setup.useDefaultOutputChannels = false;
        apply(setup);
    }

    void refresh()
    {
        constexpr auto silent = juce::dontSendNotification;
        const auto& types = devices.getAvailableDeviceTypes();
        deviceType.clear(silent);
        for (int i = 0; i < types.size(); ++i)
            deviceType.addItem(types[i]->getTypeName(), i + 1);
        deviceType.setText(devices.getCurrentAudioDeviceType(), silent);
        deviceType.setEnabled(types.size() > 1);

        const auto* type = devices.getCurrentDeviceTypeObject();
        outputs = type ? type->getDeviceNames(false) : juce::StringArray{};
        output.clear(silent);
        output.addItem(tr("None"), 1);
        output.addItemList(outputs, 2);
        auto* device = devices.getCurrentAudioDevice();
        const auto setup = devices.getAudioDeviceSetup();
        const auto selected = device ? outputs.indexOf(setup.outputDeviceName) : -1;
        output.setSelectedId(selected < 0 ? 1 : selected + 2, silent);
        test.setEnabled(selected >= 0);
        driverPanel.setVisible(device && device->hasControlPanel());
        reset.setVisible(driverPanel.isVisible());

        rate.clear(silent);
        buffer.clear(silent);
        rate.setEnabled(device != nullptr);
        buffer.setEnabled(device != nullptr);
        if (device)
        {
            for (const auto sampleRate : device->getAvailableSampleRates())
                rate.addItem(juce::String(sampleRate, 0) + " Hz", juce::roundToInt(sampleRate));
            const auto currentRate = device->getCurrentSampleRate();
            rate.setText(juce::String(currentRate, 0) + " Hz", silent);
            const auto sizeText = [currentRate](int samples) {
                return juce::String(samples) + tr(" samples") + " (" + juce::String(samples * 1000.0 / std::max(1.0, currentRate), 1) + " ms)";
            };
            for (int samples : device->getAvailableBufferSizes())
                buffer.addItem(sizeText(samples), samples);
            buffer.setText(sizeText(device->getCurrentBufferSizeSamples()), silent);
        }

        auto names = device ? device->getOutputChannelNames() : juce::StringArray{};
        if (names.size() <= 2)
            names.clear();
        if (names != channelNames)
        {
            channels.clear();
            channelNames = std::move(names);
            for (int i = 0; i < channelNames.size(); ++i)
            {
                auto toggle = std::make_unique<juce::ToggleButton>(channelNames[i]);
                toggle->setColour(juce::ToggleButton::textColourId, text);
                toggle->setColour(juce::ToggleButton::tickColourId, accent);
                toggle->onClick = [this, i] { toggleChannel(i); };
                controls.addAndMakeVisible(*toggle);
                channels.push_back(std::move(toggle));
            }
        }
        channelLabel.setVisible(!channels.empty());
        for (size_t i = 0; i < channels.size(); ++i)
            channels[i]->setToggleState(setup.outputChannels[static_cast<int>(i)], silent);
        resized();
    }

    juce::AudioDeviceManager& devices;
    std::function<void()> releaseInputs;
    std::function<juce::String()> restoreInputs;
    juce::ComboBox deviceType, output, rate, buffer;
    juce::Label deviceTypeLabel, outputLabel, rateLabel, bufferLabel, channelLabel, status;
    SettingsActionButton test {tr("Test")}, driverPanel {tr("Control Panel")}, reset {tr("Reset Device")};
    juce::StringArray outputs, channelNames;
    std::vector<std::unique_ptr<juce::ToggleButton>> channels;
    SettingsPanel outputPanel {"Output configuration"};
    juce::Component controls;
    juce::Viewport list;
};
}
