#pragma once

#include "PluginPicker.h"
#include "SettingsSliderRail.h"
#include "EqualizerView.h"
#include "DynamicsView.h"
#include "SynthView.h"
#include "../Shared/Ui/SettingsPanel.h"
#include "InsertAutomationView.h"
#include "PluginSidechainView.h"
#include "RecordingChannelChoices.h"
#include "RecordingDevices.h"
#include "TrackInputOptions.h"
#include "MidiProcessingView.h"
#include "../Shared/UserWorkspace.h"

namespace studio
{
class TrackSettings final : public juce::Component
{
    using Grid = SettingsPanel;
    static constexpr int rackOutline = 1;

public:
    TrackSettings(std::shared_ptr<PluginCatalog> catalog, int index, Track track, bool isArmed, TrackInputOptions inputs,
                  double rate, int eqHeight, bool standalone = false)
        : trackIndex(index), draft(std::move(track)), armed(isArmed), inputOptions(std::move(inputs)),
          sampleRate(rate), equalizerHeight(eqHeight),
          inputRows(index < 0 || draft.isGroup ? 0 : draft.isMidi ? 2 : standalone ? 5 : 6),
          looperSetup(standalone),
          general(index < 0 ? "Master Settings" : standalone ? "Looper Settings" : "Track Settings",
                  index < 0 ? "Adjust the master mix and shared effect returns."
                            : standalone ? "Set up the looper input, monitoring, and effects."
                                         : "Set up this track's channel, input, and effects.",
                  index < 0 ? TrackBadge::speaker : draft.isMidi ? TrackBadge::piano : TrackBadge::waveform, 4),
          inputPanel(draft.isMidi ? "MIDI" : "Recording input"), channelStrip(index, true, standalone), picker(std::move(catalog))
    {
        channelStrip.renamed = [this](int, const juce::Uuid&, const juce::String& value) {
            draft.name = value.trim();
            updateStrip();
            preview();
        };
        channelStrip.badgeChanged = [this](int, TrackBadge badge) {
            draft.badge = badge;
            updateStrip();
            preview();
        };
        channelStrip.toggled = [this](int, TrackHeader::Toggle field) {
            switch (field)
            {
                case TrackHeader::Toggle::mute: draft.mix.muted = !draft.mix.muted; break;
                case TrackHeader::Toggle::solo: draft.mix.solo = !draft.mix.solo; break;
                case TrackHeader::Toggle::arm: armed = !armed; break;
                case TrackHeader::Toggle::monitor: draft.monitor = !draft.monitor; break;
                case TrackHeader::Toggle::fx: draft.mix.effectsEnabled = !draft.mix.effectsEnabled; break;
            }
            updateStrip();
            preview();
        };
        channelStrip.adjusted = [this](int, TrackHeader::Fader field, float value, bool) {
            TrackHeader::setMixValue(draft.mix, field, value);
            preview();
        };
        channelStrip.openEqualizer = [this](int) { showEqualizer(); };
        channelStrip.openDynamics = [this](int) { showDynamics(); };
        channelPanel.addAndMakeVisible(channelStrip);
        styleButton(dynamicsButton);
        setUiTitle(dynamicsButton, "Dynamics");
        setUiTooltip(dynamicsButton, "Open the compressor, limiter, and gate.");
        dynamicsButton.onClick = [this] { showDynamics(); };
        dynamicsButton.setEnabled(!draft.frozen);
        Grid::styleLabel(dynamicsLabel, "Dynamics");
        routing.addAndMakeVisible(dynamicsLabel);
        routing.addAndMakeVisible(dynamicsButton);
        const auto setupRouting = [this](juce::Label& label, ValueHintSlider& slider, const juce::String& name,
                                         const juce::String& hint, float MixSettings::* amount) {
            Grid::styleLabel(label, name);
            routing.addAndMakeVisible(label);
            slider.setLookAndFeel(&reverbLook);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            SettingsFaderLook::enableValueEntry(slider);
            slider.setRange(0, 100, 1);
            slider.setTextValueSuffix("%");
            slider.setPopupDisplayEnabled(true, true, nullptr);
            slider.setDoubleClickReturnValue(true, trackIndex < 0 ? 100 : 0);
            slider.setTitle(tr(name));
            setUiTooltip(slider, hint);
            slider.setValue(100 * (draft.mix.*amount), juce::dontSendNotification);
            slider.onValueChange = [this, &slider, amount] {
                draft.mix.*amount = static_cast<float>(slider.getValue() / 100);
                preview();
            };
            routing.addAndMakeVisible(slider);
        };
        setupRouting(reverbRoutingLabel, reverbRouting, trackIndex < 0 ? "Reverb return" : "Reverb send",
                     trackIndex < 0 ? "Adjust the shared reverb level in the Master mix." :
                                      "Send some of this track's output to the shared reverb.",
                     trackIndex < 0 ? &MixSettings::sharedReverbReturn : &MixSettings::sharedReverbSend);
        setupRouting(delayRoutingLabel, delayRouting, trackIndex < 0 ? "Delay return" : "Delay send",
                     trackIndex < 0 ? "Adjust the shared delay level in the Master mix." :
                                      "Send some of this track's output to the shared tempo-synced delay.",
                     trackIndex < 0 ? &MixSettings::sharedDelayReturn : &MixSettings::sharedDelaySend);
        Grid::styleLabel(recordingModeLabel, "Recording mode");
        Grid::styleLabel(deviceLabel, draft.isMidi ? "MIDI input" : "Input device");
        Grid::styleLabel(channelLabel, "Input channel");
        Grid::styleLabel(offsetLabel, "Recording offset");
        Grid::styleLabel(inputEffectLabel, "Input FX");
        Grid::styleLabel(instrumentLabel, "Instrument");
        for (auto* label : {&recordingModeLabel, &deviceLabel, &channelLabel, &offsetLabel,
                            &captureFormat, &inputEffectLabel, &instrumentLabel})
            inputPanel.addAndMakeVisible(*label);
        captureFormat.setColour(juce::Label::textColourId, secondary);
        captureFormat.setBorderSize({});
        message.setColour(juce::Label::textColourId, secondary);
        message.setBorderSize({});
        addAndMakeVisible(message);
        for (const auto& [source, caption] : std::array{
            std::pair{&recordingMode, "Recording mode"}, std::pair{&device, draft.isMidi ? "MIDI input" : "Input device"},
            std::pair{&channel, "Input channel"}, std::pair{&inputEffect, "Input FX"}})
        {
            Grid::styleChoice(*source, caption);
            source->setColour(juce::ComboBox::arrowColourId, text);
            inputPanel.addAndMakeVisible(*source);
        }
        recordingMode.addItem(tr("Mono"), monoMode);
        recordingMode.addItem(tr("Stereo"), stereoMode);
        recordingMode.setSelectedId(draft.stereoInput ? stereoMode : monoMode, juce::dontSendNotification);
        setUiTooltip(recordingMode, "In Stereo, choose two adjacent inputs or duplicate one input to both sides.");
        const auto audioTrack = trackIndex >= 0 && draft.acceptsAudio();
        recordingMode.setVisible(audioTrack);
        recordingModeLabel.setVisible(audioTrack);
        instrumentLabel.setVisible(draft.isMidi);
        device.addItem(draft.isMidi ? tr("No MIDI input") : tr("No input device"), 1);
        device.setComponentID("track-input-device");
        channel.setComponentID("track-input-channel");
        captureFormat.setComponentID("track-input-format");
        bool internalSection = false;
        int current = 1;
        for (size_t i = 0; i < inputOptions.size(); ++i)
        {
            const auto id = static_cast<int>(i) + 2;
            const auto& item = inputOptions[i];
            if (!internalSection && !item.internalSource.isNull())
            {
                device.addSeparator();
                internalSection = true;
            }
            device.addItem(item.label + (item.problem.isEmpty() ? "" : " (" + item.problem + ")"), id);
            device.setItemEnabled(id, item.problem.isEmpty());
            const auto matches = draft.hasInternalInput() ? item.internalSource == draft.internalInputSource :
                item.internalSource.isNull() && item.key == (draft.isMidi ? draft.midiInput : draft.inputDevice);
            if (matches) current = id;
        }
        device.setSelectedId(current, juce::dontSendNotification);
        refreshChannels(draft.inputChannel, draft.duplicateInput);
        updateStrip();
        recordingMode.onChange = [this] {
            refreshChannels(draft.inputChannel, draft.duplicateInput, true);
            updateRoute();
        };
        device.onChange = [this] { refreshChannels(0, draft.duplicateInput, true); updateRoute(); };
        channel.onChange = [this] { updateRoute(); };
        offset.setRange(-500, 500, 1);
        offset.setLookAndFeel(&reverbLook);
        offset.setTextValueSuffix(" ms");
        offset.setSliderStyle(juce::Slider::LinearHorizontal);
        offset.setPopupDisplayEnabled(true, true, nullptr);
        SettingsFaderLook::enableValueEntry(offset);
        offset.setValue(draft.recordingOffset * 1000, juce::dontSendNotification);
        setUiTitle(offset, "Recording offset");
        setUiTooltip(offset, "Adjust recorded placement after device latency compensation. Positive values move takes later.");
        offset.onValueChange = [this] { draft.recordingOffset = offset.getValue() / 1000.0; preview(); };
        inputPanel.addAndMakeVisible(offset);
        inputEffect.addItem(tr("Off"), static_cast<int>(InputEffect::none) + 1);
        inputEffect.addItem(tr("Peak Cap (-3 dB)"), static_cast<int>(InputEffect::peakCap) + 1);
        inputEffect.addItem(tr("Soft Drive"), static_cast<int>(InputEffect::softDrive) + 1);
        inputEffect.setSelectedId(static_cast<int>(draft.inputEffect) + 1, juce::dontSendNotification);
        setUiTooltip(inputEffect, "Process the input before the monitor fader. Peak Cap clips peaks at -3 dB. Soft Drive adds saturation.");
        printInputEffect.setColour(juce::ToggleButton::textColourId, text);
        setUiTitle(printInputEffect, "Print FX to recording");
        printInputEffect.setColour(juce::ToggleButton::tickColourId, text);
        printInputEffect.setColour(juce::ToggleButton::tickDisabledColourId, secondary);
        printInputEffect.setToggleState(draft.printInputEffect, juce::dontSendNotification);
        printInputEffect.setEnabled(!draft.frozen && draft.inputEffect != InputEffect::none);
        setUiTooltip(printInputEffect, "Write the selected input effect into new recordings. Leave unchecked to record dry.");
        printInputEffect.onClick = [this] { draft.printInputEffect = printInputEffect.getToggleState(); preview(); };
        inputEffect.onChange = [this] {
            draft.inputEffect = static_cast<InputEffect>(inputEffect.getSelectedId() - 1);
            const auto active = draft.inputEffect != InputEffect::none;
            draft.printInputEffect &= active;
            printInputEffect.setToggleState(draft.printInputEffect, juce::dontSendNotification);
            printInputEffect.setEnabled(active);
            preview();
        };
        inputPanel.addAndMakeVisible(printInputEffect);
        for (auto* control : {static_cast<juce::Component*>(&inputEffect), static_cast<juce::Component*>(&inputEffectLabel),
                               static_cast<juce::Component*>(&printInputEffect)})
            control->setVisible(audioTrack);
        if (standalone) printInputEffect.setVisible(false);
        updateInputAvailability();
        if (trackIndex < 0 || draft.isGroup)
        {
            for (auto* label : {&deviceLabel, &channelLabel, &offsetLabel}) label->setVisible(false);
            device.setVisible(false);
            channel.setVisible(false);
            offset.setVisible(false);
        }
        else if (draft.isMidi)
        {
            for (auto* label : {&channelLabel, &offsetLabel, &captureFormat}) label->setVisible(false);
            channel.setVisible(false);
            offset.setVisible(false);
            for (auto* button : {&chooseInstrument, &editInstrument})
            {
                styleButton(*button);
                inputPanel.addAndMakeVisible(*button);
            }
            chooseInstrument.onClick = [this] { choosePlugin(true); };
            editInstrument.onClick = [this] {
                if (draft.synth)
                    return showSynthEditor();
                if (!draft.instrument)
                    return;
                auto& instrument = *draft.instrument;
                if (!insertAvailable(instrument)) return showMessage(unavailableInsert);
                if (!instrument.live)
                {
                    loadPluginWithProgress(*this, instrument, sampleRate, true,
                        [safe = juce::Component::SafePointer<TrackSettings>(this), previous = instrument](PluginSlot slot, const juce::String& error) {
                            if (!safe || safe->draft.instrument != previous) return;
                            if (error.isNotEmpty()) return safe->showMessage(error);
                            safe->draft.instrument = std::move(slot);
                            safe->refreshInstrument();
                            safe->preview();
                            safe->rememberPlugin(*safe->draft.instrument);
                            safe->showMessage(showPluginEditor(*safe->draft.instrument, *safe, panel));
                        });
                    return;
                }
                rememberPlugin(instrument);
                if (const auto error = showPluginEditor(instrument, *this, panel); error.isNotEmpty()) showMessage(error);
            };
            refreshInstrument();
        }
        else if (draft.frozen)
            showMessage("Unfreeze this track to edit its effects or record.");

        rack.requested = [this](int row, InsertAction action) {
            if (!juce::isPositiveAndBelow(row, draft.plugins.size())) return;
            if ((action == InsertAction::edit || action == InsertAction::load) &&
                !insertAvailable(draft.plugins[static_cast<size_t>(row)])) return showMessage(unavailableInsert);
            if (action == InsertAction::sidechain)
            {
                if (!juce::isPositiveAndBelow(row, draft.plugins.size())) return;
                const auto live = draft.plugins[static_cast<size_t>(row)].live;
                showPluginSidechain(*this, draft.plugins[static_cast<size_t>(row)], pluginSidechainSources,
                    [safe = juce::Component::SafePointer<TrackSettings>(this), row, live](const juce::Uuid& source, SidechainTap tap) -> juce::String {
                        auto* settings = safe.getComponent();
                        if (!settings || !juce::isPositiveAndBelow(row, settings->draft.plugins.size()) ||
                            settings->draft.plugins[static_cast<size_t>(row)].live != live)
                            return "The track changed. Try editing the insert again.";
                        juce::String error;
                        auto& slot = settings->draft.plugins[static_cast<size_t>(row)];
                        const auto previous = slot;
                        if (!PluginRuntime::setSidechainSource(slot, source, settings->sampleRate, error, tap)) return error;
                        if (!settings->submit(false))
                        {
                            slot = previous;
                            return "Could not apply this route. Check for a feedback loop.";
                        }
                        settings->refreshRack(row);
                        return {};
                    });
                return;
            }
            if (action == InsertAction::automation)
            {
                if (!automationTime || !juce::isPositiveAndBelow(row, draft.plugins.size())) return;
                const auto [at, length] = automationTime();
                const auto live = draft.plugins[static_cast<size_t>(row)].live;
                showInsertAutomation(*this, draft.plugins[static_cast<size_t>(row)], at, length,
                    [safe = juce::Component::SafePointer<TrackSettings>(this), row, live](std::vector<PluginAutomation> edited) {
                        auto* settings = safe.getComponent();
                        if (!settings || !juce::isPositiveAndBelow(row, settings->draft.plugins.size()) ||
                            settings->draft.plugins[static_cast<size_t>(row)].live != live) return false;
                        settings->draft.plugins[static_cast<size_t>(row)].automation = std::move(edited);
                        settings->refreshRack(row);
                        settings->preview();
                        return true;
                    });
                return;
            }
            juce::String error;
            if (action == InsertAction::load)
            {
                const auto previous = draft.plugins[static_cast<size_t>(row)];
                loadPluginWithProgress(*this, previous, sampleRate, false,
                    [safe = juce::Component::SafePointer<TrackSettings>(this), previous, row](PluginSlot slot, const juce::String& problem) {
                        if (!safe || !juce::isPositiveAndBelow(row, safe->draft.plugins.size()) ||
                            safe->draft.plugins[static_cast<size_t>(row)] != previous) return;
                        safe->showMessage(problem);
                        if (problem.isNotEmpty()) return;
                        safe->draft.plugins[static_cast<size_t>(row)] = std::move(slot);
                        safe->refreshRack(row);
                        safe->preview();
                    });
                return;
            }
            if (action == InsertAction::edit)
                rememberPlugin(draft.plugins[static_cast<size_t>(row)]);
            const auto selection = runInsertAction(draft.plugins, row, action, draft.mix, *this, panel, error);
            if (error.isNotEmpty())
                showMessage(error);
            refreshRack(selection);
            if (action != InsertAction::edit && error.isEmpty())
                preview();
        };
        rack.reordered = [this](int from, int to) {
            if (!moveInsert(draft.plugins, from, to)) return;
            refreshRack(to);
            preview();
        };
        rack.setRowHeight(Grid::rowHeight);
        rack.setOutlineThickness(rackOutline);
        rack.setColour(juce::ListBox::outlineColourId, grid);
        rack.getViewport()->setScrollBarsShown(true, false);
        insertsPanel.addAndMakeVisible(rack);
        Grid::styleLabel(emptyInserts, "No inserts");
        emptyInserts.setColour(juce::Label::textColourId, secondary);
        emptyInserts.setInterceptsMouseClicks(false, false);
        insertsPanel.addAndMakeVisible(emptyInserts);
        if (draft.guitarRig)
        {
            Grid::styleLabel(legacyRigNotice, "Legacy guitar rig before inserts");
            legacyRigNotice.setColour(juce::Label::textColourId, secondary);
            setUiTooltip(legacyRigNotice, "This rig processes the track before its insert chain.");
            insertsPanel.addAndMakeVisible(legacyRigNotice);
        }
        for (auto* button : {&add, &presets})
        {
            styleButton(*button);
            insertsPanel.addAndMakeVisible(*button);
        }
        for (auto* button : {&apply, &cancel})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        setUiCaption(apply, "OK");
        setUiCaption(cancel, "Cancel");
        setUiTitle(apply, "OK");
        setUiTitle(cancel, "Cancel");
        apply.setWantsKeyboardFocus(true);
        cancel.setWantsKeyboardFocus(true);
        add.onClick = [this] { choosePlugin(); };
        presets.onClick = [this] { showFxPresets(); };
        cancel.onClick = [this] { rollback(); closeDialog(); };
        apply.onClick = [this] { if (submit(true)) closeDialog(); };
        generalBody.addAndMakeVisible(channelPanel);
        generalBody.addAndMakeVisible(routing);
        if (inputRows > 0 && !draft.isMidi && !looperSetup)
        {
            recording = std::make_unique<SettingsPage>("Recording Input", "Choose the recording source, channels and input effects.",
                                                       TrackBadge::microphone, 1);
            recordingBody.addAndMakeVisible(inputPanel);
            recordingViewport.setViewedComponent(&recordingBody, false);
            recordingViewport.setScrollBarsShown(true, false);
            recording->addAndMakeVisible(recordingViewport);
            recording->layout = [this](juce::Rectangle<int> area) { layoutRecording(area); };
        }
        else if (inputRows > 0)
            generalBody.addAndMakeVisible(inputPanel);
        if (looperSetup)
        {
            const auto addToggle = [](SettingsPanel& frame, juce::ToggleButton& toggle, const char* caption, const char* hint) {
                setUiCaption(toggle, caption);
                setUiTitle(toggle, caption);
                setUiTooltip(toggle, hint);
                toggle.setColour(juce::ToggleButton::textColourId, text);
                toggle.setColour(juce::ToggleButton::tickColourId, accent);
                frame.addAndMakeVisible(toggle);
            };
            addToggle(looperPanel, stopLooperMetronome, "Turn off metronome after the base loop",
                      "Turn off metronome after the base loop");
            addToggle(looperPanel, countInPerformance, "Count in before performance",
                      "Count in while the loop plays, using the performance count-in length in the Auto Looper toolbar.");
            stopLooperMetronome.onClick = [this] { preview(); };
            countInPerformance.onClick = [this] { preview(); };
            addToggle(cleanupPanel, alignStrum, "Align first strum", "Move the first strum to the bar line.");
            addToggle(cleanupPanel, fitTiming, "Fit loop timing", "Stretch the rest of the loop to fill the bars without changing pitch.");
            addToggle(cleanupPanel, smoothJoin, "Smooth loop join", "Crossfade the loop end while keeping the first attack intact.");
            const auto changeCleanup = [this] {
                if (submit(false) && hasLoopForCleanup && onLooperCleanup) onLooperCleanup(looperCleanupOptions());
            };
            alignStrum.onClick = [this, changeCleanup] {
                if (!alignStrum.getToggleState()) fitTiming.setToggleState(false, juce::dontSendNotification);
                changeCleanup();
            };
            fitTiming.onClick = [this, changeCleanup] {
                if (fitTiming.getToggleState()) alignStrum.setToggleState(true, juce::dontSendNotification);
                changeCleanup();
            };
            smoothJoin.onClick = changeCleanup;
            setUiCaption(restoreLoop, "Restore original loop");
            setUiTitle(restoreLoop, "Restore original loop");
            setUiTooltip(restoreLoop, "Restore the loop audio as it was before cleanup.");
            restoreLoop.onClick = [this] { if (onLooperCleanup) onLooperCleanup({}); };
            loopPreview.onClick = [this] { if (onLooperPreview) onLooperPreview(); };
            cleanupPanel.addAndMakeVisible(restoreLoop);
            cleanupPanel.addAndMakeVisible(loopPreview);
            setLooperCleanupState({}, false, false, false);
            behaviorBody.addAndMakeVisible(looperPanel);
            behaviorBody.addAndMakeVisible(cleanupPanel);
            behaviorViewport.setViewedComponent(&behaviorBody, false);
            behaviorViewport.setScrollBarsShown(true, false);
            behavior.addAndMakeVisible(behaviorViewport);
            behavior.layout = [this](juce::Rectangle<int> area) {
                constexpr auto behaviorHeight = Grid::heightForRows(2) + Grid::padding + Grid::heightForRows(4);
                auto body = scrollRows(behaviorViewport, behaviorBody, area, behaviorHeight);
                looperPanel.setBounds(body.removeFromTop(Grid::heightForRows(2)));
                auto rows = looperPanel.contentBounds();
                stopLooperMetronome.setBounds(Grid::nextRow(rows));
                countInPerformance.setBounds(Grid::nextRow(rows));
                body.removeFromTop(Grid::padding);
                cleanupPanel.setBounds(body);
                rows = cleanupPanel.contentBounds();
                for (auto* control : {&alignStrum, &fitTiming, &smoothJoin})
                    control->setBounds(Grid::nextRow(rows));
                auto actions = Grid::nextRow(rows);
                restoreLoop.setBounds(actions.removeFromRight(186));
                actions.removeFromRight(Grid::padding);
                loopPreview.setBounds(actions.removeFromRight(186));
            };
        }
        generalViewport.setViewedComponent(&generalBody, false);
        generalViewport.setScrollBarsShown(true, false);
        general.addAndMakeVisible(generalViewport);
        general.layout = [this](juce::Rectangle<int> area) { layoutGeneral(area); };
        inserts.addAndMakeVisible(insertsPanel);
        inserts.setBadgeGlyph(makePluginBadgeGlyph());
        inserts.layout = [this](juce::Rectangle<int> area) {
            insertsPanel.setBounds(area);
            auto rows = insertsPanel.contentBounds();
            auto actions = Grid::nextRow(rows);
            add.setBounds(actions.removeFromRight(settingsButtonWidth));
            actions.removeFromRight(Grid::padding);
            presets.setBounds(actions.removeFromRight(114));
            legacyRigNotice.setBounds(actions.withTrimmedRight(Grid::padding));
            rack.setBounds(rows);
            emptyInserts.setBounds(rows.reduced(Grid::padding, 0).removeFromTop(Grid::rowHeight));
        };
        styleSettingsTabs(tabs);
        tabs.addTab(tr("General"), panel, &general, false);
        if (recording)
            tabs.addTab(tr("Recording Input"), panel, recording.get(), false);
        if (draft.isMidi && index >= 0)
        {
            midiProcessing = std::make_unique<MidiProcessingView>(draft.midiProcessors, draft.midiScaleLock,
                                                                  !draft.drumKit);
            midiProcessing->setEnabled(!draft.frozen);
            midiProcessing->changed = [this] { preview(); };
            tabs.addTab(tr("MIDI Processing"), panel, midiProcessing.get(), false);
        }
        tabs.addTab(tr("Inserts"), panel, &inserts, false);
        if (looperSetup)
            tabs.addTab(tr("Behavior"), panel, &behavior, false);
        addAndMakeVisible(tabs);
        refreshRack();
        presets.setEnabled(!draft.frozen);
        setSize(620, settingsDialogHeight(tabs, generalHeight()));
    }

    ~TrackSettings() override
    {
        rollback();
        if (equalizerWindow != nullptr)
            equalizerWindow->exitModalState(0);
        if (dynamicsWindow != nullptr)
            dynamicsWindow->exitModalState(0);
        if (synthWindow != nullptr)
            synthWindow->exitModalState(0);
        if (previewSynth)
            previewSynth(std::nullopt);
        reverbRouting.setLookAndFeel(nullptr);
        delayRouting.setLookAndFeel(nullptr);
        for (auto& row : sendRows) row.level.setLookAndFeel(nullptr);
        offset.setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void updateMeter(const Meters& meters)
    {
        if (trackIndex < 0)
            channelStrip.showLevels(meters.master);
        else if (juce::isPositiveAndBelow(trackIndex, static_cast<int>(meters.tracks.size())))
            channelStrip.showLevels(meters.tracks[static_cast<size_t>(trackIndex)]);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(Grid::padding);
        message.setBounds(layoutSettingsFooter(area.removeFromBottom(settingsFooterHeight), cancel, apply));
        tabs.setBounds(area.withTrimmedBottom(Grid::padding));
    }

    std::function<juce::String(const Track&, bool, Session::AutoLooperOptions, bool keep, std::span<const PluginHistoryEdit>)> editSettings;
    std::function<void()> cancelSettings;
    std::function<void(Session::AutoLooperEdits)> onLooperCleanup;
    std::function<void()> onLooperPreview;
    std::function<void(bool)> closeLooperEditPreview;

    void enableArrangementInserts(std::function<std::pair<double, double>()> timing, PluginSidechainView::Sources sources)
    {
        automationTime = std::move(timing);
        pluginSidechainSources = std::move(sources);
        rack.allowAutomation = true;
    }

    void addDynamicsSources(std::vector<std::pair<juce::Uuid, juce::String>> sources)
    {
        if (sources.empty()) return;
        dynamicsSources = std::move(sources);
        Grid::styleLabel(keyLabel, "Sidechain source");
        Grid::styleChoice(keySource, "Sidechain source");
        setUiTooltip(keySource, "Trigger this channel's gate and compressor from an audio track or bus.");
        Grid::styleLabel(keyTapLabel, "Sidechain tap");
        Grid::styleChoice(keyTap, "Sidechain tap");
        for (size_t i = 0; i < sidechainTapNames.size(); ++i)
            keyTap.addItem(tr(sidechainTapNames[i]), static_cast<int>(i) + 1);
        keyTap.setSelectedId(static_cast<int>(draft.dynamicsKeyTap) + 1, juce::dontSendNotification);
        keySource.addItem(tr("This track"), 1);
        auto current = 1;
        for (size_t i = 0; i < dynamicsSources.size(); ++i)
        {
            const auto id = static_cast<int>(i + 2);
            keySource.addItem(dynamicsSources[i].second, id);
            if (draft.dynamicsKey == dynamicsSources[i].first) current = id;
        }
        keySource.setSelectedId(current, juce::dontSendNotification);
        keySource.setEnabled(!draft.frozen);
        keyTap.setEnabled(!draft.frozen && current != 1);
        keySource.onChange = [this] {
            const auto previous = draft.dynamicsKey;
            const auto index = keySource.getSelectedId() - 2;
            draft.dynamicsKey = index < 0 ? juce::Uuid::null() : dynamicsSources[static_cast<size_t>(index)].first;
            if (!submit(false))
            {
                draft.dynamicsKey = previous;
                const auto saved = std::find_if(dynamicsSources.begin(), dynamicsSources.end(),
                    [&](const auto& source) { return source.first == previous; });
                keySource.setSelectedId(saved == dynamicsSources.end() ? 1 : static_cast<int>(saved - dynamicsSources.begin()) + 2,
                                        juce::dontSendNotification);
            }
            keyTap.setEnabled(keySource.getSelectedId() > 1);
        };
        keyTap.onChange = [this] {
            const auto previous = draft.dynamicsKeyTap;
            draft.dynamicsKeyTap = static_cast<SidechainTap>(keyTap.getSelectedId() - 1);
            if (!submit(false))
            {
                draft.dynamicsKeyTap = previous;
                keyTap.setSelectedId(static_cast<int>(previous) + 1, juce::dontSendNotification);
            }
        };
        routing.addAndMakeVisible(keyLabel);
        routing.addAndMakeVisible(keySource);
        routing.addAndMakeVisible(keyTapLabel);
        routing.addAndMakeVisible(keyTap);
        resized();
    }

    void addBusSends(std::vector<std::pair<juce::Uuid, juce::String>> buses)
    {
        if (buses.empty()) return;
        sendBuses = std::move(buses);
        sendPage.addAndMakeVisible(sendPanel);
        sendPanel.addAndMakeVisible(sendScroll);
        sendScroll.setViewedComponent(&sendBody, false);
        sendScroll.setScrollBarsShown(true, false);
        for (size_t i = 0; i < sendRows.size(); ++i)
        {
            auto& row = sendRows[i];
            const auto label = trf("Send {0}", {juce::String(static_cast<int>(i + 1))});
            Grid::styleLabel(row.label, label);
            Grid::styleChoice(row.bus, label);
            setUiTooltip(row.bus, "Choose a group bus for this send.");
            Grid::styleChoice(row.point, trf("Send {0} point", {juce::String(static_cast<int>(i + 1))}));
            setUiTooltip(row.point, "Choose whether the send follows the channel fader and pan.");
            for (size_t point = 0; point < BusSend::pointNames.size(); ++point)
                row.point.addItem(tr(BusSend::pointNames[point]), static_cast<int>(point + 1));
            row.bus.addItem(tr("None"), 1);
            for (size_t bus = 0; bus < sendBuses.size(); ++bus)
                row.bus.addItem(sendBuses[bus].second, static_cast<int>(bus + 2));
            row.level.setLookAndFeel(&reverbLook);
            row.level.setSliderStyle(juce::Slider::LinearHorizontal);
            row.level.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            row.level.setRange(0, 100, 1);
            row.level.setTextValueSuffix("%");
            row.level.setPopupDisplayEnabled(true, true, nullptr);
            row.level.setTitle(label + " / " + tr("Level"));
            setUiTooltip(row.level, "Adjust the amount of signal sent to this bus.");
            row.bus.onChange = [this, i] {
                const auto choice = sendRows[i].bus.getSelectedId() - 2;
                if (choice < 0) draft.sends[i] = {};
                else draft.sends[i].bus = sendBuses[static_cast<size_t>(choice)].first;
                updateSendRows();
                preview();
            };
            row.level.onValueChange = [this, i] {
                draft.sends[i].gain = static_cast<float>(sendRows[i].level.getValue() / 100.0);
                preview();
            };
            row.point.onChange = [this, i] {
                draft.sends[i].point = static_cast<BusSend::Point>(sendRows[i].point.getSelectedId() - 1);
                preview();
            };
            sendBody.addAndMakeVisible(row.label);
            sendBody.addAndMakeVisible(row.bus);
            sendBody.addAndMakeVisible(row.point);
            sendBody.addAndMakeVisible(row.level);
        }
        sendPage.layout = [this](juce::Rectangle<int> area) {
            constexpr int count = static_cast<int>(BusSend::maxSlots);
            sendPanel.setBounds(area.removeFromTop(std::min(area.getHeight(), Grid::heightForRows(count))));
            auto rows = scrollRows(sendScroll, sendBody, sendPanel.contentBounds(),
                                   count * (Grid::rowHeight + Grid::padding) - Grid::padding);
            for (auto& row : sendRows)
            {
                auto field = Grid::fieldBounds(Grid::nextRow(rows), row.label);
                row.level.setBounds(field.removeFromRight(90));
                field.removeFromRight(Grid::padding);
                row.point.setBounds(field.removeFromRight(122));
                row.bus.setBounds(field.withTrimmedRight(Grid::padding));
            }
        };
        updateSendRows();
        tabs.addTab(tr("Sends"), panel, &sendPage, false);
    }
    void setLooperOptions(Session::AutoLooperOptions options)
    {
        stopLooperMetronome.setToggleState(options.stopMetronome, juce::dontSendNotification);
        countInPerformance.setToggleState(options.countInPerformance, juce::dontSendNotification);
        performanceCountInBars = options.performanceCountInBars;
        alignStrum.setToggleState(options.cleanup.alignStrum, juce::dontSendNotification);
        fitTiming.setToggleState(options.cleanup.fitTiming, juce::dontSendNotification);
        smoothJoin.setToggleState(options.cleanup.smoothJoin, juce::dontSendNotification);
    }
    void setLooperCleanupState(Session::AutoLooperEdits edits, bool available, bool busy, bool playing)
    {
        hasLoopForCleanup = available;
        for (auto* control : {&alignStrum, &fitTiming, &smoothJoin}) control->setEnabled(!busy);
        restoreLoop.setEnabled(available && !busy && edits != Session::AutoLooperEdits{});
        loopPreview.setEnabled(available);
        setLooperPreviewPlaying(playing);
        apply.setEnabled(!busy);
    }
    void setLooperPreviewPlaying(bool playing)
    {
        const auto* caption = playing ? "Stop preview" : "Play preview";
        setUiCaption(loopPreview, caption);
        setUiTitle(loopPreview, caption);
        setUiTooltip(loopPreview, caption);
    }
    void showLooperCleanupMessage(const juce::String& value) { showMessage(value); }
    std::function<void(std::optional<SynthSettings>)> previewSynth;
    std::shared_ptr<bool> synthPresetsOpen = std::make_shared<bool>(false);
    std::function<bool()> synthPlaying, toggleSynthPlayback;

private:
    Session::AutoLooperEdits looperCleanupOptions() const
    {
        return {alignStrum.getToggleState(), fitTiming.getToggleState(), smoothJoin.getToggleState()};
    }

    int stripPanelHeight() const
    {
        return Grid::titleHeight + 2 * Grid::padding + TrackHeader::settingsHeight(trackIndex < 0);
    }

    int inputHeight() const { return Grid::heightForRows(inputRows + static_cast<int>(captureFormat.isVisible())); }

    int generalHeight() const
    {
        return stripPanelHeight() + Grid::padding + routingHeight() +
            (inputRows > 0 && !recording ? Grid::padding + inputHeight() : 0);
    }
    int routingHeight() const { return Grid::heightForRows(dynamicsSources.empty() ? 3 : 5); }

    static juce::Rectangle<int> scrollRows(juce::Viewport& viewport, juce::Component& content,
                                           juce::Rectangle<int> area, int height)
    {
        layoutSettingsScroll(viewport, content, area, height);
        const auto gap = viewport.getVerticalScrollBar().isVisible() ? Grid::padding : 0;
        return content.getLocalBounds().removeFromTop(height).withTrimmedRight(gap);
    }

    void layoutGeneral(juce::Rectangle<int> area)
    {
        auto panels = scrollRows(generalViewport, generalBody, area, generalHeight());
        channelPanel.setBounds(panels.removeFromTop(stripPanelHeight()));
        channelStrip.setBounds(channelPanel.contentBounds());
        panels.removeFromTop(Grid::padding);
        if (inputRows > 0 && !recording)
        {
            inputPanel.setBounds(panels.removeFromTop(inputHeight()));
            layoutInput();
            panels.removeFromTop(Grid::padding);
        }
        routing.setBounds(panels.removeFromTop(routingHeight()));
        auto rows = routing.contentBounds();
        auto sends = rows.removeFromTop(2 * (Grid::rowHeight + Grid::padding))
                         .withTrimmedRight(SettingsFaderLook::actionColumn);
        place(sends, reverbRoutingLabel, reverbRouting);
        place(sends, delayRoutingLabel, delayRouting);
        place(rows, dynamicsLabel, dynamicsButton);
        if (!dynamicsSources.empty())
        {
            place(rows, keyLabel, keySource);
            place(rows, keyTapLabel, keyTap);
        }
    }

    void layoutRecording(juce::Rectangle<int> area)
    {
        inputPanel.setBounds(scrollRows(recordingViewport, recordingBody, area, inputHeight()));
        layoutInput();
    }

    void layoutInput()
    {
        auto rows = inputPanel.contentBounds();
        constexpr auto fieldStart = Grid::labelWidth + Grid::padding;
        if (draft.isMidi)
        {
            place(rows, deviceLabel, device);
            auto instrument = Grid::fieldBounds(Grid::nextRow(rows), instrumentLabel);
            editInstrument.setBounds(instrument.removeFromRight(settingsButtonWidth));
            chooseInstrument.setBounds(instrument.withTrimmedRight(Grid::padding));
            return;
        }

        place(rows, recordingModeLabel, recordingMode);
        place(rows, deviceLabel, device);
        place(rows, channelLabel, channel);
        if (captureFormat.isVisible())
            captureFormat.setBounds(Grid::nextRow(rows).withTrimmedLeft(fieldStart));
        place(rows, offsetLabel, offset);
        place(rows, inputEffectLabel, inputEffect);
        if (printInputEffect.isVisible())
            printInputEffect.setBounds(Grid::nextRow(rows).withTrimmedLeft(fieldStart));
    }

    static void place(juce::Rectangle<int>& bounds, juce::Label& label, juce::Component& control)
    {
        control.setBounds(Grid::fieldBounds(Grid::nextRow(bounds), label));
    }

    static constexpr int monoMode = 1, stereoMode = 2;

    void refreshChannels(int selectedChannel, bool duplicate, bool selectAvailable = false)
    {
        const auto stereo = recordingMode.getSelectedId() == stereoMode;
        const auto* caption = stereo ? "Stereo input" : "Input channel";
        setUiCaption(channelLabel, caption);
        setUiTitle(channel, caption);
        const auto index = device.getSelectedId() - 2;
        if (index < 0 || draft.isMidi)
        {
            channel.clear(juce::dontSendNotification);
            channel.setTextWhenNoChoicesAvailable(tr("No inputs available"));
            channel.setEnabled(false);
            return;
        }
        const auto& input = inputOptions[static_cast<size_t>(index)];
        if (!input.internalSource.isNull())
        {
            channel.clear(juce::dontSendNotification);
            channel.addItem(tr(stereo ? "Left and right" : "Stereo mix to mono"), 1);
            channel.setSelectedId(1, juce::dontSendNotification);
            channel.setEnabled(false);
            return;
        }
        populateRecordingChannels(channel, input.channels, selectedChannel, stereo, duplicate, selectAvailable);
    }

    void updateRoute()
    {
        const auto input = device.getSelectedId() - 2;
        if (draft.isMidi)
        {
            draft.midiInput = input < 0 ? juce::String{} : inputOptions[static_cast<size_t>(input)].key;
            draft.midiInputName = input < 0 ? juce::String{} : inputOptions[static_cast<size_t>(input)].label;
        }
        else
        {
            const auto* option = input < 0 ? nullptr : &inputOptions[static_cast<size_t>(input)];
            draft.internalInputSource = option ? option->internalSource : juce::Uuid::null();
            draft.inputDevice = option && !draft.hasInternalInput() ? option->key : juce::String{};
            draft.stereoInput = recordingMode.getSelectedId() == stereoMode;
            const auto id = channel.getSelectedId();
            draft.duplicateInput = !draft.hasInternalInput() && draft.stereoInput && id >= duplicateInputStart;
            draft.inputChannel = draft.hasInternalInput() ? 0 : std::max(0, id - (draft.duplicateInput ? duplicateInputStart : 1));
            if (draft.hasInternalInput() || RecordingDevices::isLoopback(draft.inputDevice)) draft.monitor = false;
            updateInputAvailability();
        }
        updateStrip();
        preview();
    }

    void updateInputAvailability()
    {
        const auto index = device.getSelectedId() - 2;
        const bool unavailable = index >= 0 && inputOptions[static_cast<size_t>(index)].problem.isNotEmpty();
        // The device selector stays usable so a missing input can be replaced.
        device.setTooltip(unavailable ? device.getText() : juce::String{});
        device.setColour(juce::ComboBox::textColourId, unavailable ? inputStatusColour(true, true) : text);
        recordingMode.setEnabled(!unavailable);
        if (unavailable) channel.setEnabled(false);
        inputEffect.setEnabled(!unavailable && !draft.frozen && !draft.hasInternalInput());
        printInputEffect.setEnabled(inputEffect.isEnabled() && draft.inputEffect != InputEffect::none);
        for (auto* box : {&recordingMode, &channel, &inputEffect})
        {
            const auto enabled = box->isEnabled();
            box->setColour(juce::ComboBox::backgroundColourId, enabled ? background : panel);
            box->setColour(juce::ComboBox::outlineColourId, enabled ? grid.brighter(0.15f) : grid);
            box->setColour(juce::ComboBox::textColourId, enabled ? text : secondary);
            box->setColour(juce::ComboBox::arrowColourId, enabled ? text : panel);
        }
    }

    void updateStrip()
    {
        setUiCaption(dynamicsButton, draft.mix.dynamics.caption());
        if (trackIndex < 0)
        {
            channelStrip.updateMaster(draft, false);
            return;
        }
        juce::String problem;
        juce::String format;
        const auto index = device.getSelectedId() - 2;
        if (index >= 0)
        {
            const auto& input = inputOptions[static_cast<size_t>(index)];
            problem = input.problem;
            if (!draft.isMidi && !draft.hasInternalInput() && problem.isEmpty() &&
                !juce::isPositiveAndBelow(draft.inputChannel, input.channels.size() - static_cast<int>(draft.usesInputPair())))
                problem = "unavailable";
            if (problem.isEmpty())
                format = input.captureFormat;
        }
        captureFormat.setText(format, juce::dontSendNotification);
        captureFormat.setTooltip(format);
        if (captureFormat.isVisible() != format.isNotEmpty())
        {
            captureFormat.setVisible(format.isNotEmpty());
            if (recording && recordingViewport.getWidth() > 0)
                layoutRecording(recordingViewport.getBounds());
            else if (!recording && generalViewport.getWidth() > 0)
                layoutGeneral(generalViewport.getBounds());
        }
        channelStrip.update(draft, false, armed, false, problem);
    }

    void showDynamics()
    {
        if (dynamicsWindow != nullptr || draft.frozen)
            return;
        auto view = std::make_unique<DynamicsView>(draft.mix.dynamics);
        view->changed = [safe = juce::Component::SafePointer<TrackSettings>(this)](const DynamicsSettings& dynamics) {
            if (auto* settings = safe.getComponent())
            {
                settings->draft.mix.dynamics = dynamics;
                settings->updateStrip();
                settings->preview();
            }
        };
        dynamicsWindow = launchSettingsDialog(std::move(view), *this, tr("Dynamics"));
    }

    void showEqualizer()
    {
        if (equalizerWindow != nullptr)
        {
            equalizerWindow->toFront(true);
            return;
        }
        const auto title = trackIndex < 0 ? tr("Master EQ") : draft.name + " EQ";
        auto form = std::make_unique<EqualizerView>();
        auto* view = form.get();
        view->setSize(EqualizerView::preferredWidth, equalizerHeight);
        view->update(title, draft.mix, !draft.frozen);
        view->changed = [safe = juce::Component::SafePointer<TrackSettings>(this), view, title](const GraphicEq& eq, bool) {
            if (auto* settings = safe.getComponent())
            {
                settings->draft.mix.graphicEq = eq;
                settings->updateStrip();
                settings->preview();
                view->update(title, settings->draft.mix, !settings->draft.frozen);
            }
        };
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = trackIndex < 0 ? tr("Master EQ") : tr("Track EQ");
        options.dialogBackgroundColour = panel;
        options.content.setOwned(form.release());
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.escapeKeyTriggersCloseButton = true;
        options.resizable = false;
        equalizerWindow = options.launchAsync();
    }

    bool submit(bool keep)
    {
        if (!editSettings || finished) return finished;
        if (keep) channelStrip.finishRename();
        if (draft.name.isEmpty())
        {
            showMessage("Enter a track name.");
            return false;
        }
        if (PluginRuntime::chainLatency(draft) > PluginRuntime::maxChainLatency)
        {
            showMessage("Bypass an insert to keep this channel under " + juce::String(PluginRuntime::maxChainLatency) +
                        " samples of plug-in delay.");
            return false;
        }
        std::vector<PluginHistoryEdit> changes;
        if (keep)
            for (const auto& plugin : pluginPreviews)
                if (plugin.runtime->captureState() != plugin.state)
                    changes.push_back({plugin.runtime, std::make_shared<const juce::MemoryBlock>(plugin.state)});
        const auto error = editSettings(draft, armed,
            {stopLooperMetronome.getToggleState(), countInPerformance.getToggleState(), looperCleanupOptions(), performanceCountInBars},
            keep, changes);
        if (error.isNotEmpty())
        {
            showMessage(error);
            return false;
        }
        previewed = true;
        finished = keep;
        if (keep && closeLooperEditPreview) closeLooperEditPreview(true);
        showMessage({});
        return true;
    }

    void preview() { submit(false); }

    void rememberPlugin(const PluginSlot& slot)
    {
        if (slot.live && std::none_of(pluginPreviews.begin(), pluginPreviews.end(),
            [&](const PluginPreview& saved) { return saved.runtime == slot.live; }))
            pluginPreviews.push_back({slot.live, slot.live->captureState(), slot.live->changes()});
    }

    void rollback()
    {
        if (std::exchange(finished, true)) return;
        for (const auto& plugin : pluginPreviews)
            plugin.runtime->restorePreviewState(plugin.state, plugin.changes);
        if ((previewed || !pluginPreviews.empty()) && cancelSettings) cancelSettings();
        if (closeLooperEditPreview) closeLooperEditPreview(false);
    }

    void refreshRack(int select = -2)
    {
        rack.update(draft.plugins, !draft.frozen, select);
        emptyInserts.setVisible(draft.plugins.empty());
        add.setEnabled(!draft.frozen && draft.plugins.size() < PluginRuntime::maxSlots);
    }

    void showFxPresets()
    {
        UiMenu menu;
        menu.addItem(2, "Load FX chain preset...");
        menu.addItem(1, "Save FX chain preset...", !draft.plugins.empty());
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(presets),
            [safe = juce::Component::SafePointer<TrackSettings>(this)](int choice) {
                if (auto* dialog = safe.getComponent(); dialog && choice != 0)
                    dialog->chooseFxPresetFile(choice == 1);
            });
    }

    void chooseFxPresetFile(bool save)
    {
        if (chooser != nullptr)
            return;
        const auto directory = userWorkspace::folder(userWorkspace::fxPresets);
        const auto name = juce::File::createLegalFileName(draft.name + " FX") + ".udawfx";
        chooser = std::make_unique<juce::FileChooser>(tr(save ? "Save FX Chain Preset" : "Load FX Chain Preset"),
            save ? directory.getChildFile(name) : directory, "*.udawfx", true, false, this);
        using Browser = juce::FileBrowserComponent;
        const auto mode = Browser::canSelectFiles | (save ? Browser::saveMode | Browser::warnAboutOverwriting : Browser::openMode);
        chooser->launchAsync(mode, [safe = juce::Component::SafePointer<TrackSettings>(this), save](const juce::FileChooser& result) {
            const auto file = result.getResult();
            if (auto* dialog = safe.getComponent())
            {
                dialog->chooser.reset();
                if (file == juce::File{})
                    return;
                if (save && !file.hasFileExtension("udawfx"))
                {
                    dialog->showMessage(tr("Use the .udawfx extension for FX chain presets."));
                    return;
                }
                const auto error = save ? saveFxChainPreset(file, dialog->draft) : loadFxChainPreset(file, dialog->draft.plugins);
                if (error.isNotEmpty())
                    dialog->showMessage(error);
                else if (save)
                    dialog->showMessage(tr("FX chain preset saved."));
                else
                {
                    dialog->refreshRack(-1);
                    if (dialog->submit(false))
                        dialog->showMessage(tr("Preset loaded. Load inserts to activate them."));
                }
            }
        });
    }

    void choosePlugin(bool instrument = false)
    {
        if (chooser)
            return;
        const auto safe = juce::Component::SafePointer<TrackSettings>(this);
        PluginPicker::Callbacks callbacks;
        callbacks.status = [safe](const juce::String& status) {
            if (auto* settings = safe.getComponent()) settings->showMessage(status);
        };
        callbacks.sampleRate = sampleRate;
        callbacks.chosen = [safe, instrument](PluginSlot slot) {
            if (auto* settings = safe.getComponent()) settings->append(std::move(slot), instrument);
        };
        if (instrument)
        {
            callbacks.builtInChosen = [safe](int choice) {
                if (auto* settings = safe.getComponent())
                {
                    auto& track = settings->draft;
                    track.instrument.reset();
                    track.sampleInstrument.reset();
                    track.drumKit = choice == 5;
                    if (choice == 4)
                    {
                        if (!track.synth) track.synth = SynthSettings::preset(0);
                    }
                    else
                        track.synth.reset();
                    settings->refreshInstrument();
                    settings->preview();
                }
            };
        }
        const auto selectedBuiltIn = draft.instrument ? 0 : draft.synth ? 4 : draft.drumKit ? 5 : 3;
        picker.open(instrument ? chooseInstrument : add, std::move(callbacks), selectedBuiltIn);
    }

    void append(PluginSlot slot, bool instrument)
    {
        if (!instrument && (draft.frozen || draft.plugins.size() >= PluginRuntime::maxSlots))
        {
            showMessage(tr(draft.frozen ? "Unfreeze the track before adding an insert." : "The track has no free insert slots."));
            return;
        }
        showMessage({});
        if (instrument)
        {
            draft.instrument = std::move(slot);
            draft.sampleInstrument.reset();
            draft.synth.reset();
            draft.drumKit = false;
            refreshInstrument();
        }
        else
        {
            draft.plugins.push_back(std::move(slot));
            refreshRack(static_cast<int>(draft.plugins.size()) - 1);
        }
        preview();
    }

    void refreshInstrument()
    {
        chooseInstrument.setButtonText(draft.instrument ? (draft.instrument->live ? insertDisplayName(*draft.instrument) :
                                                            trf("{0} (missing or unloaded)", {insertDisplayName(*draft.instrument)}))
                                                        : draft.synth ? tr("Analog Synth") : draft.drumKit ? tr("Drum Kit")
                                                        : draft.sampleInstrument ? tr("Sampler") + " / " + (draft.sampleInstrument->padBank ? tr("Drum pads") : draft.sampleInstrument->keyboard ?
                                                            trf("{0} zones", {juce::String(static_cast<int>(draft.sampleInstrument->keyboard->zones.size()))}) :
                                                            draft.sampleInstrument->source->name)
                                                        : tr("Built-in Keys"));
        editInstrument.setEnabled(draft.instrument.has_value() || draft.synth.has_value());
        setUiCaption(editInstrument, draft.instrument && !draft.instrument->live ? "Load" : "Edit");
        setUiTooltip(editInstrument, draft.synth ? "Edit the synth and hear changes during playback." : "Open the instrument editor.");
    }

    void showSynthEditor()
    {
        if (synthWindow != nullptr)
            return;
        const auto safe = juce::Component::SafePointer<TrackSettings>(this);
        auto form = std::make_unique<SynthView>(*draft.synth, synthPlaying && synthPlaying(), synthPresetsOpen);
        form->onApply = [safe](SynthSettings patch) {
            if (auto* owner = safe.getComponent())
            {
                owner->draft.synth = patch;
                owner->acceptedSynthPreview = patch;
                owner->preview();
            }
        };
        form->onPreview = [safe](const SynthSettings& patch) {
            if (auto* owner = safe.getComponent(); owner && owner->previewSynth) owner->previewSynth(patch);
        };
        form->onDismiss = [safe] {
            if (auto* owner = safe.getComponent(); owner && owner->previewSynth) owner->previewSynth(owner->acceptedSynthPreview);
        };
        form->onTogglePlayback = toggleSynthPlayback;
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = tr("Analog Synth");
        options.dialogBackgroundColour = panel;
        options.content.setOwned(form.release());
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.escapeKeyTriggersCloseButton = true;
        options.resizable = false;
        synthWindow = options.launchAsync();
    }

    void showMessage(const juce::String& value) { message.setText(tr(value), juce::dontSendNotification); }

    void closeDialog()
    {
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
        {
            if (window->isCurrentlyModal()) window->exitModalState(0);
            window->setVisible(false);
        }
    }

    const int trackIndex;
    std::function<std::pair<double, double>()> automationTime;
    PluginSidechainView::Sources pluginSidechainSources;
    Track draft;
    bool armed;
    TrackInputOptions inputOptions;
    const double sampleRate;
    const int equalizerHeight, inputRows;
    const bool looperSetup;
    SettingsPage general;
    std::unique_ptr<SettingsPage> recording;
    juce::Component recordingBody;
    juce::Viewport recordingViewport;
    SettingsPage inserts {"Insert effects", "Add and arrange VST3 effects for this channel.", TrackBadge::effects, 5};
    SettingsPage behavior {"Looper behavior", "Set up the performance countdown and automatic loop cleanup.", TrackBadge::drumMachine, 5};
    SettingsPage sendPage {"Bus sends", "Choose a bus, tap point, and level for each send.", TrackBadge::effects, 5};
    SettingsPanel sendPanel {"Post-fader sends"};
    juce::Component sendBody;
    juce::Viewport sendScroll;
    std::vector<std::pair<juce::Uuid, juce::String>> sendBuses;
    std::vector<std::pair<juce::Uuid, juce::String>> dynamicsSources;
    juce::Label keyLabel, keyTapLabel;
    juce::ComboBox keySource, keyTap;
    struct SendRow { juce::Label label; juce::ComboBox bus, point; ValueHintSlider level; };
    std::array<SendRow, BusSend::maxSlots> sendRows;
    SettingsPanel channelPanel {"Channel"}, routing {"Routing and dynamics"}, inputPanel, insertsPanel {"Inserts"};
    SettingsPanel looperPanel {"Looper behavior"};
    SettingsPanel cleanupPanel {"Loop cleanup"};
    juce::ToggleButton stopLooperMetronome, countInPerformance;
    int performanceCountInBars = 0;
    juce::ToggleButton alignStrum, fitTiming, smoothJoin;
    juce::TextButton restoreLoop, loopPreview;
    bool hasLoopForCleanup = false;
    juce::Component generalBody, behaviorBody;
    juce::Viewport generalViewport, behaviorViewport;
    std::unique_ptr<MidiProcessingView> midiProcessing;
    juce::TabbedComponent tabs {juce::TabbedButtonBar::TabsAtTop};
    TrackHeader channelStrip;
    juce::Label dynamicsLabel;
    juce::TextButton dynamicsButton;
    SettingsFaderLook reverbLook;
    juce::Label reverbRoutingLabel, delayRoutingLabel;
    ValueHintSlider reverbRouting, delayRouting;
    juce::ComboBox recordingMode, device, channel, inputEffect;
    ValueHintSlider offset;
    juce::ToggleButton printInputEffect {tr("Print FX to recording")};
    juce::Label recordingModeLabel, deviceLabel, channelLabel, offsetLabel, captureFormat,
        inputEffectLabel, instrumentLabel, emptyInserts, legacyRigNotice, message;
    InsertList rack;
    juce::TextButton add {"Add..."}, presets {"Presets"}, apply, cancel;
    juce::TextButton chooseInstrument, editInstrument {"Edit"};
    PluginPicker picker;
    std::unique_ptr<juce::FileChooser> chooser;
    std::optional<SynthSettings> acceptedSynthPreview;
    struct PluginPreview { std::shared_ptr<PluginRuntime> runtime; juce::MemoryBlock state; uint64_t changes; };
    std::vector<PluginPreview> pluginPreviews;
    bool previewed = false, finished = false;
    juce::Component::SafePointer<juce::DialogWindow> equalizerWindow, dynamicsWindow, synthWindow;
    juce::TooltipWindow tooltips {this, 550};

    void updateSendRows()
    {
        for (size_t i = 0; i < sendRows.size(); ++i)
        {
            auto& row = sendRows[i];
            const auto& send = draft.sends[i];
            int selected = 1;
            for (size_t index = 0; index < sendBuses.size(); ++index)
            {
                const auto& id = sendBuses[index].first;
                const auto item = static_cast<int>(index + 2);
                const auto inUse = std::any_of(draft.sends.begin(), draft.sends.end(), [&](const BusSend& other) {
                    return &other != &send && other.bus == id;
                });
                row.bus.setItemEnabled(item, !inUse);
                if (send.bus == id) selected = item;
            }
            row.bus.setSelectedId(selected, juce::dontSendNotification);
            row.level.setEnabled(selected > 1);
            row.point.setEnabled(selected > 1);
            row.point.setSelectedId(static_cast<int>(send.point) + 1, juce::dontSendNotification);
            row.level.setValue(send.gain * 100.0, juce::dontSendNotification);
        }
    }
};
}
