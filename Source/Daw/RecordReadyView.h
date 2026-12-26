#pragma once

#include "GuitarPatches.h"
#include "RecordingInput.h"
#include "RecordingDevices.h"
#include "TrackInputOptions.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class RecordReadyView final : public juce::Component
{
    using Grid = SettingsPanel;
    struct InputMeter final : juce::Component
    {
        TrackLevels levels;
        MeterTrail trail;
        void paint(juce::Graphics& graphics) override
        {
            paintLevelGauge(graphics, getLocalBounds().reduced(0, 3), levels, LevelGaugeStyle::horizontal, 1.0f, {}, trail.positions);
        }
    };

public:
    struct Choice
    {
        juce::Uuid track = juce::Uuid::null();
        juce::String input;
        int channel = 0, patch = 0, cue = -1;
        float cueLevel = 0;
        bool stereo = false, duplicate = false, monitor = false;
    };

    RecordReadyView(const Arrangement& project, const juce::Uuid& selected, TrackInputOptions available,
                    const std::array<juce::String, CueSend::pairCount>& cueOutputs, const juce::String& playback,
                    juce::int64 diskBytes, bool hasPlayback, std::optional<RecordingInput> preferred = {},
                    std::optional<juce::Array<juce::PluginDescription>> enabledPlugins = {})
        : inputs(std::move(available)), preferredInput(std::move(preferred)), playbackAvailable(hasPlayback)
    {
        setOpaque(true);
        addAndMakeVisible(page);
        page.addAndMakeVisible(scroll);
        scroll.setViewedComponent(&body, false);
        scroll.setScrollBarsShown(true, false);
        page.layout = [this](juce::Rectangle<int> area) {
            layoutSettingsScroll(scroll, body, area, bodyHeight);
            layoutBody();
        };

        for (auto* box : {&target, &device, &channel, &mode, &tone, &cue})
            Grid::styleChoice(*box, {});
        addRow(tracking, targetLabel, target, "Audio track");
        addRow(tracking, deviceLabel, device, "Input device");
        addRow(tracking, channelLabel, channel, "Input channel");
        addRow(tracking, modeLabel, mode, "Recording mode");
        addRow(tracking, monitorLabel, monitor, "Monitoring");
        addRow(tracking, meterLabel, meter, "Input level");
        setUiCaption(monitor, "Listen through track effects");
        setUiTooltip(monitor, "Use headphones to avoid feedback while monitoring.");
        setUiTitle(meter, "Input level");

        mode.addItem(tr("Mono"), 1);
        mode.addItem(tr("Stereo"), 2);
        mode.addItem(tr("Dual mono"), 3);
        for (size_t i = 0; i < inputs.size(); ++i)
        {
            const auto& input = inputs[i];
            const auto id = static_cast<int>(i + 1);
            device.addItem(input.problem.isEmpty() ? input.label : input.label + " (" + tr(input.problem) + ")", id);
            device.setItemEnabled(id, input.problem.isEmpty());
        }
        tone.addItem(tr("Keep current inserts"), 1);
        for (size_t i = 0; i < guitarPatches.size(); ++i)
        {
            const auto id = guitarPatchPresetBase + static_cast<int>(i);
            if (!enabledPlugins || guitarPatchAvailable(id, *enabledPlugins)) tone.addItem(tr(guitarPatches[i].name), id);
        }
        setUiTooltip(tone, "Choosing a tone replaces the track's insert chain.");
        cue.addItem(tr("Keep cue sends"), 1);
        for (size_t i = 0; i < cueOutputs.size(); ++i)
            if (cueOutputs[i].isNotEmpty())
                cue.addItem(tr(i == 0 ? "Cue A" : "Cue B") + "  /  " + cueOutputs[i], static_cast<int>(i) + 2);
        cueLevel.setLookAndFeel(&faderLook);
        cueLevel.setSliderStyle(juce::Slider::LinearHorizontal);
        cueLevel.setTextBoxStyle(juce::Slider::TextBoxRight, false, 50, Grid::rowHeight);
        cueLevel.setRange(0, 100, 1);
        cueLevel.setTextValueSuffix("%");
        cueLevel.setColour(juce::Slider::textBoxTextColourId, text);
        cueLevel.setColour(juce::Slider::textBoxOutlineColourId, grid);
        cueLevel.setColour(juce::Slider::textBoxBackgroundColourId, background);
        addRow(sound, toneLabel, tone, "Guitar or bass tone");
        addRow(sound, cueLabel, cue, "Headphones");
        addRow(sound, cueLevelLabel, cueLevel, "Cue level (%)");
        if (cueOutputs[0].isEmpty() && cueOutputs[1].isEmpty())
            setUiTooltip(cue, "Enable another output pair in Playback settings.");

        addRow(checks, playbackLabel, playbackValue, "Playback device");
        addRow(checks, latencyLabel, latencyValue, "Monitoring delay");
        addRow(checks, diskLabel, diskValue, "Recording disk");
        addRow(checks, signalLabel, signalValue, "Signal check");
        for (auto* value : {&playbackValue, &latencyValue, &diskValue, &signalValue, &message})
        {
            value->setColour(juce::Label::textColourId, secondary);
            value->setBorderSize({});
        }
        for (auto* section : {&tracking, &sound, &checks})
            body.addAndMakeVisible(*section);
        showValue(playbackValue, playback);
        showValue(diskValue, diskBytes < 0 ? tr("Space unavailable")
            : trf("{0} GiB free", {juce::String(diskBytes / (1024.0 * 1024 * 1024), 1)}));
        for (auto* button : {&check, &close, &record})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        addAndMakeVisible(message);
        target.setComponentID("record-ready-track");
        device.setComponentID("record-ready-device");
        tone.setComponentID("record-ready-tone");
        check.setComponentID("record-ready-arm");
        record.setComponentID("record-ready-record");
        setUiCaption(check, "Arm");
        setUiTooltip(check, "Apply settings, arm the track, and show its live input.");
        setUiCaption(close, "Close");
        setUiCaption(record, "Record");
        setUiTooltip(record, "Apply settings and record all armed tracks.");
        record.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        check.onClick = [this] { submit(false); };
        record.onClick = [this] { submit(true); };
        close.onClick = [this] {
            if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->exitModalState(0);
        };
        target.onChange = [this] { loadTarget(); };
        device.onChange = mode.onChange = [this] { rebuildChannels(channel.getSelectedId()); invalidateMeter(); };
        channel.onChange = [this] { invalidateMeter(); };
        cue.onChange = [this] { updateCueLevel(); };
        setTracks(project, selected);
        setSize(680, bodyHeight + SettingsPage::headerHeight + settingsFooterHeight + 5 * Grid::padding);
    }

    void setTracks(const Arrangement& project, const juce::Uuid& selected)
    {
        tracks.clear();
        target.clear(juce::dontSendNotification);
        if (project.tracks.size() < 64) target.addItem(tr("New audio track"), newTrack);
        int choice = 0;
        for (const auto& track : project.tracks)
        {
            if (!track.acceptsAudio() || track.frozen) continue;
            tracks.push_back(track);
            const auto id = static_cast<int>(tracks.size()) + newTrack;
            target.addItem(track.name, id);
            if (track.id == selected) choice = id;
        }
        if (choice == 0) choice = tracks.empty() ? (target.getNumItems() > 0 ? newTrack : 0) : 1 + newTrack;
        target.setSelectedId(choice, juce::dontSendNotification);
        loadTarget();
    }

    void showChecked(int index, double delay, int armed)
    {
        meterTrack = index;
        peak = 0;
        showValue(latencyValue, delay >= 0 ? juce::String(delay * 1000, 1) + " ms" : tr("Unavailable"));
        showMessage(trf("Armed tracks: {0}", {juce::String(armed)}));
    }

    void updateMeter(const Meters& levels)
    {
        if (!juce::isPositiveAndBelow(meterTrack, static_cast<int>(levels.tracks.size()))) return;
        meter.levels = levels.tracks[static_cast<size_t>(meterTrack)];
        meter.trail.advance({meterFraction(meter.levels.stereo ? meter.levels.peaks[0] : meter.levels.maximum()),
                             meterFraction(meter.levels.peaks[1])}, meterAppearance.effect, juce::Time::getMillisecondCounterHiRes());
        meter.repaint();
        peak = std::max(peak, meter.levels.maximum());
        if (peak >= 1.0f) showValue(signalValue, tr("Clipping"));
        else if (peak > 0.001f)
            showValue(signalValue, trf("Signal received ({0} peak)", {juce::Decibels::toString(juce::Decibels::gainToDecibels(peak), 1)}));
        else showValue(signalValue, tr("Waiting for signal"));
    }

    void showMessage(const juce::String& value) { showValue(message, tr(value)); }
    void resized() override
    {
        auto area = getLocalBounds().reduced(Grid::padding);
        auto footer = layoutSettingsFooter(area.removeFromBottom(settingsFooterHeight), close, record);
        check.setBounds(footer.removeFromRight(settingsButtonWidth));
        message.setBounds(footer.withTrimmedRight(Grid::padding));
        page.setBounds(area.withTrimmedBottom(Grid::padding).expanded(Grid::padding, 0).withTop(0));
    }
    void paint(juce::Graphics& graphics) override { graphics.fillAll(panel); }
    std::function<void(Choice, bool)> onApply;

private:
    static constexpr int newTrack = 1;
    static constexpr int bodyHeight = Grid::heightForRows(6) + Grid::heightForRows(3) + Grid::heightForRows(4) + 2 * Grid::padding;
    static void addRow(Grid& section, juce::Label& label, juce::Component& field, const char* title)
    {
        Grid::styleLabel(label, title);
        setUiTitle(field, title);
        section.addAndMakeVisible(label);
        section.addAndMakeVisible(field);
    }
    static void showValue(juce::Label& label, const juce::String& value)
    {
        if (label.getText() == value) return;
        label.setText(value, juce::dontSendNotification);
        label.setTooltip(value);
    }
    void layoutBody()
    {
        auto area = body.getLocalBounds();
        const auto section = [&](Grid& group, int rows) {
            group.setBounds(area.removeFromTop(Grid::heightForRows(rows)));
            area.removeFromTop(Grid::padding);
            return group.contentBounds();
        };
        const auto place = [](juce::Rectangle<int>& area, juce::Label& label, juce::Component& field) {
            field.setBounds(Grid::fieldBounds(Grid::nextRow(area), label));
        };
        auto input = section(tracking, 6);
        place(input, targetLabel, target);
        place(input, deviceLabel, device);
        place(input, channelLabel, channel);
        place(input, modeLabel, mode);
        place(input, monitorLabel, monitor);
        place(input, meterLabel, meter);
        auto rig = section(sound, 3);
        place(rig, toneLabel, tone);
        place(rig, cueLabel, cue);
        place(rig, cueLevelLabel, cueLevel);
        auto report = section(checks, 4);
        place(report, playbackLabel, playbackValue);
        place(report, latencyLabel, latencyValue);
        place(report, diskLabel, diskValue);
        place(report, signalLabel, signalValue);
    }
    const Track* selectedTrack() const
    {
        const auto index = target.getSelectedId() - 1 - newTrack;
        return juce::isPositiveAndBelow(index, static_cast<int>(tracks.size())) ? &tracks[static_cast<size_t>(index)] : nullptr;
    }
    void loadTarget()
    {
        const auto* track = selectedTrack();
        const auto name = track ? track->inputDevice : preferredInput ? preferredInput->device : juce::String{};
        const auto found = std::find_if(inputs.begin(), inputs.end(), [&](const auto& entry) { return entry.key == name; });
        auto selected = found;
        if (selected == inputs.end() && name.isEmpty())
            selected = std::find_if(inputs.begin(), inputs.end(), [](const auto& entry) { return entry.problem.isEmpty(); });
        device.setSelectedId(selected == inputs.end() ? 0 : static_cast<int>(selected - inputs.begin()) + 1, juce::dontSendNotification);
        const auto stereo = track ? track->stereoInput : preferredInput && preferredInput->stereo;
        const auto duplicate = track ? track->duplicateInput : preferredInput && preferredInput->duplicate;
        mode.setSelectedId(stereo ? (duplicate ? 3 : 2) : 1, juce::dontSendNotification);
        monitor.setToggleState(track && track->monitor, juce::dontSendNotification);
        tone.setSelectedId(1, juce::dontSendNotification);
        cue.setSelectedId(1, juce::dontSendNotification);
        updateCueLevel();
        const auto channel = track ? track->inputChannel : preferredInput ? preferredInput->channel : 0;
        rebuildChannels(channel + 1, !track && preferredInput.has_value());
        invalidateMeter();
    }
    void rebuildChannels(int preferred, bool requirePreferred = false)
    {
        channel.clear(juce::dontSendNotification);
        const auto index = device.getSelectedId() - 1;
        device.setTooltip(device.isItemEnabled(device.getSelectedId()) ? juce::String{} : device.getText());
        if (juce::isPositiveAndBelow(index, static_cast<int>(inputs.size())))
        {
            const auto& input = inputs[static_cast<size_t>(index)];
            monitor.setEnabled(!RecordingDevices::isLoopback(input.key));
            if (!monitor.isEnabled()) monitor.setToggleState(false, juce::dontSendNotification);
            const auto paired = mode.getSelectedId() == 2;
            for (int i = 0; i + static_cast<int>(paired) < input.channels.size(); ++i)
                channel.addItem(paired ? input.channels[i] + " / " + input.channels[i + 1] : input.channels[i], i + 1);
            if (channel.getNumItems() > 0 && (!requirePreferred || preferred <= channel.getNumItems()))
                channel.setSelectedId(juce::jlimit(1, channel.getNumItems(), preferred), juce::dontSendNotification);
            if (input.problem.isNotEmpty()) channel.setTextWhenNothingSelected(tr(input.problem));
            else channel.setTextWhenNothingSelected(tr("No available channels"));
        }
        const auto* track = selectedTrack();
        const auto locked = track && track->editLock != EditLock::none;
        const auto canApply = !locked && playbackAvailable && target.getSelectedId() != 0 && channel.getSelectedId() != 0;
        check.setEnabled(canApply);
        record.setEnabled(canApply);
    }
    void updateCueLevel()
    {
        const auto bus = cue.getSelectedId() - 2;
        const auto* track = selectedTrack();
        cueLevel.setEnabled(bus >= 0);
        const auto value = track && bus >= 0 ? track->cueSends[static_cast<size_t>(bus)].level * 100 : 0.0f;
        cueLevel.setValue(value > 0 ? value : 70, juce::dontSendNotification);
    }
    void invalidateMeter()
    {
        meterTrack = -1;
        meter.levels = {};
        meter.trail = {};
        meter.repaint();
        showValue(signalValue, tr("Arm to check the input"));
        showValue(latencyValue, {});
        const auto* track = selectedTrack();
        showMessage(track && track->editLock != EditLock::none ? "Unlock this track to record." : "");
    }
    void submit(bool start)
    {
        if (!check.isEnabled()) return;
        const auto index = device.getSelectedId() - 1;
        if (!onApply || channel.getSelectedId() <= 0 || !juce::isPositiveAndBelow(index, static_cast<int>(inputs.size()))) return;
        Choice draft;
        if (const auto* track = selectedTrack()) draft.track = track->id;
        draft.input = inputs[static_cast<size_t>(index)].key;
        draft.channel = channel.getSelectedId() - 1;
        draft.stereo = mode.getSelectedId() != 1;
        draft.duplicate = mode.getSelectedId() == 3;
        draft.monitor = monitor.getToggleState();
        draft.cue = cue.getSelectedId() - 2;
        draft.cueLevel = static_cast<float>(cueLevel.getValue() / 100);
        if (tone.getSelectedId() >= guitarPatchPresetBase) draft.patch = tone.getSelectedId();
        onApply(std::move(draft), start);
    }

    TrackInputOptions inputs;
    std::vector<Track> tracks;
    std::optional<RecordingInput> preferredInput;
    bool playbackAvailable;
    int meterTrack = -1;
    float peak = 0;
    SettingsPage page {"Record Ready", "Set up the track, check the input, and record.", TrackBadge::microphone, 8};
    juce::Component body;
    juce::Viewport scroll;
    Grid tracking {"Recording input"}, sound {"Sound and headphones"}, checks {"Readiness"};
    juce::Label targetLabel, deviceLabel, channelLabel, modeLabel, monitorLabel, meterLabel,
        toneLabel, cueLabel, cueLevelLabel, playbackLabel, playbackValue, latencyLabel, latencyValue,
        diskLabel, diskValue, signalLabel, signalValue, message;
    juce::ComboBox target, device, channel, mode, tone, cue;
    juce::ToggleButton monitor;
    InputMeter meter;
    FaderLook faderLook;
    ValueHintSlider cueLevel;
    juce::TextButton check, close, record;
};
}
