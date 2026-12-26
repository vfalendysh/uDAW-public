#pragma once

#include "MeterDisplay.h"
#include "PlayheadDisplay.h"

#include "AppPreferences.h"
#include "Application/SoftwareUpdates.h"
#include "AiSettingsView.h"
#include "DawMenu.h"
#include "PlaybackSettingsView.h"
#include "RecordingDevices.h"
#include "RecordingInputView.h"
#include "RemoteSettingsView.h"
#include "SongMetadataPanel.h"
#include "ShortcutsSettingsView.h"

namespace studio
{
class AppSettingsView final : public juce::Component
{
public:
    static constexpr int padding = SettingsPanel::padding;
    enum class Page { general, ui, playback, recording, shortcuts, remote, assistant, metadata };

    AppSettingsView(AppPreferences::Settings initial, const RecordingDevices::Catalog& catalog,
                    juce::AudioDeviceManager& devices, std::function<void()> releaseInputs,
                    std::function<juce::String()> restoreInputs, RecordingInputView::Probe probeInput = {})
        : settings(std::move(initial)), assistant(settings.assistant),
          outputSettings(devices, std::move(releaseInputs), std::move(restoreInputs)),
          defaultInput(settings.defaultRecordingInput, settings.useDefaultRecordingInput, catalog, std::move(probeInput)),
          remoteSettings(settings.remote),
          metadataDefaults(settings.defaultMetadata), keyBindings(settings.keyBindings)
    {
        for (auto* section : {&project, &timeline})
            generalPanels.addAndMakeVisible(*section);
        for (auto* section : {&interfaceSettings, &indicators})
            uiPanels.addAndMakeVisible(*section);
        styleCheckBox(resume, settings.autoOpenLastProject);
#if JUCE_WINDOWS
        updateStartupInitiallyEnabled = app::checkForUpdatesAtStartup();
        styleCheckBox(updateStartup, updateStartupInitiallyEnabled);
        setUiCaption(updateStartup, "Check for updates when app starts");
#endif
        styleCheckBox(copyAudio, settings.copyAudio);
        styleCheckBox(saveAfterTake, settings.saveAfterTake);
        styleCheckBox(masterMove, settings.allowMasterLaneMove);
        styleCheckBox(performance, settings.showPerformanceStats);
        styleCheckBox(animation, settings.smoothAnimation);
        for (auto* option : {&resume, &copyAudio, &saveAfterTake, &masterMove, &performance, &animation})
            setUiCaption(*option, option->getButtonText());
        setUiTooltip(animation, "Animate mixer and track height changes from clicks and menus.");
        setUiTooltip(masterMove, "Uncheck to keep the Master lane at the bottom.");
        for (auto* option : {&resume, &copyAudio, &saveAfterTake})
            project.addAndMakeVisible(*option);
#if JUCE_WINDOWS
        project.addAndMakeVisible(updateStartup);
#endif
        timeline.addAndMakeVisible(masterMove);
        for (auto* option : {&animation, &performance})
            interfaceSettings.addAndMakeVisible(*option);
        setUiTooltip(copyAudio, "Turn off to link imported WAVs to their original locations. Takes are always stored in the project.");
        setUiTooltip(saveAfterTake, "Save all project changes when a take ends. An unnamed project gets a recovery snapshot.");
        SettingsPanel::styleLabel(buttonStyleLabel, "Transport buttons");
        SettingsPanel::styleLabel(displayStyleLabel, "Transport display");
        SettingsPanel::styleLabel(transportLabel, "Control panel position");
        SettingsPanel::styleLabel(notificationLabel, "Notification position");
        SettingsPanel::styleLabel(schemeLabel, "Color scheme");
        SettingsPanel::styleLabel(paletteLabel, "Meter colors");
        SettingsPanel::styleLabel(effectLabel, "Meter effect");
        SettingsPanel::styleLabel(previewLabel, "Meter preview");
        indicators.addAndMakeVisible(meterPreview);
        SettingsPanel::styleLabel(playheadLabel, "Playhead style");
        SettingsPanel::styleLabel(playheadColourLabel, "Playhead color");
        SettingsPanel::styleLabel(playheadPreviewLabel, "Playhead preview");
        indicators.addAndMakeVisible(playheadPreview);
        SettingsPanel::styleLabel(languageLabel, "Language");
        for (auto* label : {&schemeLabel, &languageLabel, &transportLabel, &buttonStyleLabel, &displayStyleLabel, &notificationLabel})
            interfaceSettings.addAndMakeVisible(*label);
        for (auto* label : {&paletteLabel, &effectLabel, &previewLabel, &playheadLabel, &playheadColourLabel, &playheadPreviewLabel})
            indicators.addAndMakeVisible(*label);
        SettingsPanel::styleChoice(buttonStyle, "Transport buttons");
        SettingsPanel::styleChoice(displayStyle, "Transport display");
        SettingsPanel::styleChoice(transport, "Control panel position");
        SettingsPanel::styleChoice(notifications, "Notification position");
        SettingsPanel::styleChoice(scheme, "Color scheme");
        SettingsPanel::styleChoice(meterPalette, "Meter colors");
        SettingsPanel::styleChoice(meterEffect, "Meter effect");
        SettingsPanel::styleChoice(playheadChoice, "Playhead style");
        SettingsPanel::styleChoice(playheadColour, "Playhead color");
        SettingsPanel::styleChoice(language, "Language");
        for (auto* choice : {&scheme, &language, &transport, &buttonStyle, &displayStyle, &notifications})
            interfaceSettings.addAndMakeVisible(*choice);
        for (auto* choice : {&meterPalette, &meterEffect, &playheadChoice, &playheadColour})
            indicators.addAndMakeVisible(*choice);
        buttonStyle.addItem(tr("Classic"), 1);
        buttonStyle.addItem(tr("Deck"), 2);
        displayStyle.addItem(tr("Classic"), 1);
        displayStyle.addItem(tr("Digital"), 2);
        buttonStyle.setSelectedId(settings.deckButtons ? 2 : 1, juce::dontSendNotification);
        displayStyle.setSelectedId(settings.digitalDisplay ? 2 : 1, juce::dontSendNotification);
        transport.addItem(tr("Top"), 1);
        transport.addItem(tr("Bottom"), 2);
        transport.setSelectedId(settings.transportAtBottom ? 2 : 1, juce::dontSendNotification);
        for (size_t i = 0; i < AppPreferences::notificationPositionNames.size(); ++i)
            notifications.addItem(tr(AppPreferences::notificationPositionNames[i]), static_cast<int>(i) + 1);
        notifications.setSelectedId(static_cast<int>(settings.notificationPosition) + 1, juce::dontSendNotification);
        for (size_t i = 0; i < AppPreferences::colourSchemeNames.size(); ++i)
            scheme.addItem(tr(AppPreferences::colourSchemeNames[i]), static_cast<int>(i) + 1);
        scheme.setSelectedId(static_cast<int>(settings.colourScheme) + 1, juce::dontSendNotification);
        int meterId = 1;
        for (auto* name : MeterAppearance::palettes) meterPalette.addItem(tr(name), meterId++);
        meterId = 1;
        for (auto* name : MeterAppearance::effects) meterEffect.addItem(tr(name), meterId++);
        meterPalette.setSelectedId(static_cast<int>(settings.meters.palette) + 1, juce::dontSendNotification);
        meterEffect.setSelectedId(static_cast<int>(settings.meters.effect) + 1, juce::dontSendNotification);
        meterPreview.setStyle(settings.meters);
        int playheadId = 1;
        for (auto* name : playheadStyleNames) playheadChoice.addItem(tr(name), playheadId++);
        playheadChoice.setSelectedId(static_cast<int>(settings.playheadStyle) + 1, juce::dontSendNotification);
        int colourId = 1;
        for (auto* name : playheadColourNames) playheadColour.addItem(tr(name), colourId++);
        playheadColour.setSelectedId(static_cast<int>(settings.playheadColour) + 1, juce::dontSendNotification);
        playheadPreview.setStyle({settings.playheadStyle, settings.playheadColour});
        playheadChoice.onChange = playheadColour.onChange = [this] {
            playheadPreview.setStyle({selectedPlayhead(), selectedPlayheadColour()});
        };
        meterPalette.onChange = meterEffect.onChange = [this] { meterPreview.setStyle(selectedMeters()); };
        languagePacks = availableUiLanguages();
        auto selectedLanguage = 1;
        for (size_t i = 0; i < languagePacks.size(); ++i)
        {
            const auto id = static_cast<int>(i) + 1;
            language.addItem(languagePacks[i].name, id);
            if (languagePacks[i].code == settings.language)
                selectedLanguage = id;
        }
        language.setSelectedId(selectedLanguage, juce::dontSendNotification);

        inputList.setViewedComponent(&inputRows, false);
        inputList.setScrollBarsShown(true, false);
        availableDevices.addAndMakeVisible(inputList);
        recording.addAndMakeVisible(defaultInput);
        recording.addAndMakeVisible(availableDevices);
        populateInputs(catalog);
        recording.addAndMakeVisible(reconnect);
        recording.addAndMakeVisible(reconnectStatus);
        reconnectStatus.setBorderSize({});
        reconnect.onClick = [this] {
            if (!onReconnect || !reconnect.isEnabled()) return;
            reconnect.setEnabled(false);
            std::optional<RecordingDevices::Catalog> updated;
            const auto safe = juce::Component::SafePointer<AppSettingsView>(this);
            const auto run = onReconnect;
            const auto error = run(updated);
            if (!safe) return;
            if (updated)
            {
                const auto scroll = inputList.getViewPosition();
                defaultInput.refreshDevices(*updated);
                populateInputs(*updated);
                recording.resized();
                inputList.setViewPosition(scroll);
            }
            const auto message = error.isEmpty() ? tr("Audio devices reinitialized.") : error;
            reconnectStatus.setColour(juce::Label::textColourId, error.isEmpty() ? text : red);
            reconnectStatus.setText(message, juce::dontSendNotification);
            reconnectStatus.setTooltip(message);
            reconnectStatus.setTitle(message);
            reconnect.setEnabled(true);
        };
        generalList.setViewedComponent(&generalPanels, false);
        generalList.setScrollBarsShown(true, false);
        general.addAndMakeVisible(generalList);
        general.layout = [this](juce::Rectangle<int> area) {
            generalList.setBounds(area);
            const auto scrollbar = area.getHeight() < generalHeight ? generalList.getScrollBarThickness() : 0;
            generalPanels.setSize(std::max(0, area.getWidth() - scrollbar), generalHeight);
            layoutGeneral(generalPanels.getLocalBounds());
        };
        uiList.setViewedComponent(&uiPanels, false);
        uiList.setScrollBarsShown(true, false);
        uiPage.addAndMakeVisible(uiList);
        uiPage.layout = [this](juce::Rectangle<int> area) {
            layoutSettingsScroll(uiList, uiPanels, area, uiHeight);
            layoutInterface(uiPanels.getLocalBounds());
        };
        playback.addAndMakeVisible(outputSettings);
        playback.layout = [this](juce::Rectangle<int> area) { outputSettings.setBounds(area); };
        recording.layout = [this](juce::Rectangle<int> area) {
            defaultInput.setBounds(area.removeFromTop(RecordingInputView::preferredHeight));
            area.removeFromTop(padding);
            const auto count = std::max(1, static_cast<int>(inputs.size()));
            const int room = std::max(0, area.getHeight() - padding - settingsFooterHeight);
            availableDevices.setBounds(area.removeFromTop(std::min(room, SettingsPanel::heightForRows(count))));
            area.removeFromTop(padding);
            auto row = area.removeFromTop(settingsFooterHeight);
            const int width = juce::GlyphArrangement::getStringWidthInt(juce::Font(juce::FontOptions(15.0f)), reconnect.getButtonText());
            reconnect.setBounds(row.removeFromLeft(width + 2 * padding));
            reconnectStatus.setBounds(row.withTrimmedLeft(padding));
            inputList.setBounds(availableDevices.contentBounds());
            layoutInputs(count);
        };
        remoteScroll.setViewedComponent(&remoteSettings, false);
        remoteScroll.setScrollBarsShown(true, false);
        remotePage.addAndMakeVisible(remoteScroll);
        remotePage.layout = [this](juce::Rectangle<int> area) {
            layoutSettingsScroll(remoteScroll, remoteSettings, area, RemoteSettingsView::minimumContentHeight);
        };
        aiScroll.setViewedComponent(&assistant, false);
        aiScroll.setScrollBarsShown(true, false);
        assistantPage.addAndMakeVisible(aiScroll);
        assistantPage.layout = [this](juce::Rectangle<int> area) {
            layoutSettingsScroll(aiScroll, assistant, area, assistant.minimumContentHeight());
        };
        assistant.contentHeightChanged = [this] {
            if (assistantPage.layout)
                assistantPage.resized();
        };
        metadataPage.addAndMakeVisible(metadataDefaults);
        metadataPage.layout = [this](juce::Rectangle<int> area) { metadataDefaults.setBounds(area); };
        auto shortcutBadge = juce::Drawable::parseSVGPath(keyboardGlyph);
        shortcutBadge.applyTransform(juce::AffineTransform::scale(1.5f));
        shortcutsPage.setBadgeGlyph(std::move(shortcutBadge));
        shortcutsPage.addAndMakeVisible(keyBindings);
        shortcutsPage.layout = [this](juce::Rectangle<int> area) { keyBindings.setBounds(area); };
        styleSettingsTabs(tabs);
        addTab(tr("General"), general, dawMenuGlyph(appSettings));
        constexpr auto displayGlyph = "M2 2H14V11H2ZM8 11V14M5 14H11";
        auto displayBadge = juce::Drawable::parseSVGPath(displayGlyph);
        displayBadge.applyTransform(juce::AffineTransform::scale(1.5f));
        uiPage.setBadgeGlyph(std::move(displayBadge));
        addTab(tr("UI"), uiPage, displayGlyph);
        addTab(tr("Playback"), playback, dawMenuGlyph(viewCueMixes));
        addTab(tr("Recording"), recording,
               "M6 4C6 1.5 10 1.5 10 4V8C10 10.5 6 10.5 6 8ZM3.75 7.5C3.75 13 12.25 13 12.25 7.5M8 11.75V14M5.5 14H10.5");
        addTab(tr("Shortcuts"), shortcutsPage, keyboardGlyph);
        addTab(tr("Remote"), remotePage, "M1.5 5C5 1.5 11 1.5 14.5 5M3.75 7.5C6 5.25 10 5.25 12.25 7.5M6 10C7 9 9 9 10 10M8 12.5V13");
        addTab("AI", assistantPage, dawMenuGlyph(viewAssistant));
        addTab(tr("Metadata"), metadataPage, "M3.5 2H9.5L12.5 5V14H3.5ZM9.5 2V5H12.5M6 8H10M6 10.75H10");
        addAndMakeVisible(tabs);
        status.setColour(juce::Label::textColourId, red);
        addAndMakeVisible(status);
        for (auto* button : {&cancel, &apply})
            addAndMakeVisible(*button);
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        cancel.onClick = [this] { close(); };
        apply.onClick = [this] {
            auto draft = settings;
            draft.autoOpenLastProject = resume.getToggleState();
            draft.copyAudio = copyAudio.getToggleState();
            draft.saveAfterTake = saveAfterTake.getToggleState();
            draft.deckButtons = buttonStyle.getSelectedId() == 2;
            draft.digitalDisplay = displayStyle.getSelectedId() == 2;
            draft.transportAtBottom = transport.getSelectedId() == 2;
            draft.notificationPosition = static_cast<AppPreferences::NotificationPosition>(notifications.getSelectedId() - 1);
            draft.meters = selectedMeters();
            draft.playheadStyle = selectedPlayhead();
            draft.playheadColour = selectedPlayheadColour();
            draft.colourScheme = static_cast<AppPreferences::ColourScheme>(scheme.getSelectedId() - 1);
            const auto index = language.getSelectedId() - 1;
            if (juce::isPositiveAndBelow(index, static_cast<int>(languagePacks.size())))
                draft.language = languagePacks[static_cast<size_t>(index)].code;
            draft.allowMasterLaneMove = masterMove.getToggleState();
            draft.showPerformanceStats = performance.getToggleState();
            draft.smoothAnimation = animation.getToggleState();
            juce::StringArray checked;
            bool inputSettingsChanged = false;
            for (const auto& input : inputs)
            {
                const auto enabled = input.button->getToggleState();
                if (enabled)
                    checked.add(input.name);
                inputSettingsChanged |= enabled != input.initiallyEnabled;
            }
            if (inputSettingsChanged)
                draft.enabledInputs = std::move(checked);
            draft.defaultRecordingInput = defaultInput.value();
            draft.useDefaultRecordingInput = defaultInput.appliesToNewTracks();
            draft.defaultMetadata = metadataDefaults.values();
            draft.keyBindings = keyBindings.value();
            draft.remote = remoteSettings.value();
            if (!draft.remote.valid())
            {
                showPage(Page::remote);
                status.setText(draft.remote.port < 1024 || draft.remote.port > 65535
                    ? tr("Choose a UDP port from 1024 to 65535.") : tr("Enter a 32-character hexadecimal OSC key."),
                    juce::dontSendNotification);
                return;
            }
            auto error = onApply ? onApply(std::move(draft)) : tr("Could not save settings.");
#if JUCE_WINDOWS
            if (error.isEmpty() && updateStartup.getToggleState() != updateStartupInitiallyEnabled &&
                !app::saveCheckForUpdatesAtStartup(updateStartup.getToggleState()))
                error = tr("Could not save software update settings.");
#endif
            if (error.isEmpty())
                close();
            else
                status.setText(error, juce::dontSendNotification);
        };
        setSize(std::max(550, tabRowWidth() + 2 * padding), settingsDialogHeight(tabs, uiHeight));
    }

    std::function<juce::String(std::optional<RecordingDevices::Catalog>&)> onReconnect;
    std::function<juce::String(AppPreferences::Settings)> onApply;
    juce::String saveAssistant(ai::Settings& draft, const std::function<bool()>& save) { return assistant.save(draft, save); }
    void showPage(Page page) { tabs.setCurrentTabIndex(static_cast<int>(page)); }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(padding);
        status.setBounds(layoutSettingsFooter(area.removeFromBottom(settingsFooterHeight), cancel, apply));
        tabs.setBounds(area.withTrimmedBottom(padding));
    }

private:
    static constexpr auto keyboardGlyph =
        "M3 2.75H13Q15 2.75 15 4.75V11.25Q15 13.25 13 13.25H3Q1 13.25 1 11.25V4.75Q1 2.75 3 2.75Z"
        "M3.5 5.5H4M6.3 5.5H6.8M9.2 5.5H9.7M12 5.5H12.5M3.5 8H4M6.3 8H6.8M9.2 8H9.7M12 8H12.5M5 10.5H11";

    class TabIcon final : public juce::Component
    {
    public:
        explicit TabIcon(const char* glyph) : outline(juce::Drawable::parseSVGPath(glyph))
        {
            setSize(leftInset + 18, 16);
            setInterceptsMouseClicks(false, false);
            setAccessible(false);
        }

        void paint(juce::Graphics& g) override
        {
            const auto* tab = findParentComponentOfClass<juce::TabBarButton>();
            g.setColour(tab && tab->isFrontTab() ? text : secondary);
            g.strokePath(outline, juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                         juce::AffineTransform::translation(leftInset, (getHeight() - 16) * 0.5f));
        }

    private:
        static constexpr int leftInset = 6;
        juce::Path outline;
    };

    void addTab(const juce::String& label, SettingsPage& page, const char* glyph)
    {
        tabs.addTab(label, panel, &page, false);
        tabs.getTabbedButtonBar().getTabButton(tabs.getNumTabs() - 1)
            ->setExtraComponent(new TabIcon(glyph), juce::TabBarButton::beforeText);
    }

    int tabRowWidth()
    {
        auto& bar = tabs.getTabbedButtonBar();
        const auto depth = tabs.getTabBarDepth();
        auto& look = bar.getLookAndFeel();
        const auto overlap = look.getTabButtonOverlap(depth) + 2 * look.getTabButtonSpaceAroundImage();
        auto width = std::max(0, overlap);
        for (int i = 0; i < tabs.getNumTabs(); ++i)
            width += bar.getTabButton(i)->getBestTabLength(depth) - overlap;
        return width;
    }

#if JUCE_WINDOWS
    static constexpr int projectSectionHeight = SettingsPanel::heightForRows(4);
#else
    static constexpr int projectSectionHeight = SettingsPanel::heightForRows(3);
#endif
    static constexpr int timelineSectionHeight = SettingsPanel::heightForRows(1);
    static constexpr int generalHeight = projectSectionHeight + padding + timelineSectionHeight;
    static constexpr int interfaceSectionHeight = SettingsPanel::heightForRows(8);
    static constexpr int indicatorHeight = SettingsPanel::heightForRows(6);
    static constexpr int uiHeight = interfaceSectionHeight + padding + indicatorHeight;

    void layoutGeneral(juce::Rectangle<int> area)
    {
        project.setBounds(area.removeFromTop(projectSectionHeight));
        area.removeFromTop(padding);
        timeline.setBounds(area.removeFromTop(timelineSectionHeight));

        using Grid = SettingsPanel;
        auto projectRows = project.contentBounds();
        resume.setBounds(Grid::nextRow(projectRows));
#if JUCE_WINDOWS
        updateStartup.setBounds(Grid::nextRow(projectRows));
#endif
        for (auto* option : {&copyAudio, &saveAfterTake})
            option->setBounds(Grid::nextRow(projectRows));
        auto timelineRows = timeline.contentBounds();
        masterMove.setBounds(Grid::nextRow(timelineRows));
    }

    void layoutInterface(juce::Rectangle<int> area)
    {
        interfaceSettings.setBounds(area.removeFromTop(interfaceSectionHeight));
        area.removeFromTop(padding);
        indicators.setBounds(area.removeFromTop(indicatorHeight));
        using Grid = SettingsPanel;
        auto rows = interfaceSettings.contentBounds();
        const auto place = [&](juce::Label& label, juce::Component& control) {
            control.setBounds(Grid::fieldBounds(Grid::nextRow(rows), label));
        };
        place(schemeLabel, scheme);
        place(languageLabel, language);
        place(transportLabel, transport);
        place(buttonStyleLabel, buttonStyle);
        place(displayStyleLabel, displayStyle);
        place(notificationLabel, notifications);
        animation.setBounds(Grid::nextRow(rows));
        performance.setBounds(Grid::nextRow(rows));
        rows = indicators.contentBounds();
        place(paletteLabel, meterPalette);
        place(effectLabel, meterEffect);
        place(previewLabel, meterPreview);
        place(playheadLabel, playheadChoice);
        place(playheadColourLabel, playheadColour);
        place(playheadPreviewLabel, playheadPreview);
    }

    struct InputCheck
    {
        juce::String name;
        std::unique_ptr<juce::ToggleButton> button;
        bool initiallyEnabled;
    };

    static void styleCheckBox(juce::ToggleButton& button, bool checked)
    {
        button.setToggleState(checked, juce::dontSendNotification);
        button.setColour(juce::ToggleButton::textColourId, text);
        button.setColour(juce::ToggleButton::tickColourId, accent);
    }

    void populateInputs(const RecordingDevices::Catalog& catalog)
    {
        // Keep checkbox edits separate from the settings already in use.
        juce::StringArray selected, cleared;
        for (const auto& input : inputs)
            if (input.button->getToggleState() != input.initiallyEnabled)
                (input.initiallyEnabled ? cleared : selected).add(input.name);
        inputs.clear();
        inputRows.removeChildComponent(&noInputs);
        for (const auto& input : catalog.devices)
        {
            auto description = RecordingDevices::routeName(input.name);
            if (input.name == catalog.systemDefault)
                description += " (Windows default)";
            if (input.unavailableReason.isNotEmpty())
                description += " (" + input.unavailableReason + ")";
            else if (input.inspected && input.channels.isEmpty())
                description += " (unavailable)";
            addInput(input.name, description, input.isEnabled(settings.enabledInputs));
        }
        if (settings.enabledInputs)
            for (const auto& name : *settings.enabledInputs)
                if (catalog.find(name) == nullptr)
                    addInput(name, name + " (unavailable)", true);
        for (const auto& name : selected)
            if (!catalog.find(name)) addInput(name, trf("{0} (unavailable)", {name}), false);
        if (inputs.empty())
        {
            SettingsPanel::styleLabel(noInputs, noInputs.getText());
            noInputs.setColour(juce::Label::textColourId, secondary);
            inputRows.addAndMakeVisible(noInputs);
        }
        for (const auto& input : inputs)
            if (selected.contains(input.name) || cleared.contains(input.name))
                input.button->setToggleState(selected.contains(input.name), juce::dontSendNotification);
    }

    void addInput(const juce::String& name, const juce::String& description, bool enabled)
    {
        auto button = std::make_unique<juce::ToggleButton>(description);
        styleCheckBox(*button, enabled);
        button->setTooltip(description);
        inputRows.addAndMakeVisible(*button);
        inputs.push_back({name, std::move(button), enabled});
    }

    void layoutInputs(int count)
    {
        const auto height = count * SettingsPanel::rowHeight + (count - 1) * padding;
        const auto width = inputList.getWidth() - (height > inputList.getHeight() ? inputList.getScrollBarThickness() : 0);
        inputRows.setSize(std::max(0, width), height);
        auto rows = inputRows.getLocalBounds();
        if (inputs.empty())
            noInputs.setBounds(SettingsPanel::nextRow(rows));
        for (const auto& input : inputs)
            input.button->setBounds(SettingsPanel::nextRow(rows));
    }

    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(0);
    }

    AppPreferences::Settings settings;
    AiSettingsView assistant;
    juce::Label status,
        transportLabel {{}, "Control panel position"},
        notificationLabel {{}, "Notification position"},
        schemeLabel {{}, "Color scheme"},
        languageLabel {{}, "Language"},
        noInputs {{}, "Windows found no recording inputs."};
#if JUCE_WINDOWS
    bool updateStartupInitiallyEnabled = false;
    juce::ToggleButton updateStartup;
#endif
    juce::ToggleButton resume {"Open last project at startup"}, copyAudio {"Copy audio files to the project folder"},
        saveAfterTake {"Save after each take"},
        masterMove {"Allow moving the Master lane"}, performance {"Show memory and CPU usage"}, animation {"Smooth Animation"};
    PlayheadColour selectedPlayheadColour() const { return static_cast<PlayheadColour>(playheadColour.getSelectedId() - 1); }
    PlayheadStyle selectedPlayhead() const { return static_cast<PlayheadStyle>(playheadChoice.getSelectedId() - 1); }

    MeterAppearance selectedMeters() const
    {
        return {static_cast<MeterPalette>(meterPalette.getSelectedId() - 1),
                static_cast<MeterEffect>(meterEffect.getSelectedId() - 1)};
    }
    juce::Label buttonStyleLabel, displayStyleLabel;
    juce::ComboBox buttonStyle, displayStyle;
    juce::Label paletteLabel, effectLabel, previewLabel;
    juce::ComboBox transport, notifications, scheme, meterPalette, meterEffect, language;
    MeterPreview meterPreview;
    juce::Label playheadLabel, playheadColourLabel, playheadPreviewLabel;
    juce::ComboBox playheadChoice, playheadColour;
    PlayheadPreview playheadPreview;
    std::vector<UiLanguagePack> languagePacks;
    SettingsActionButton cancel {"Cancel"}, apply {"Apply"};
    PlaybackSettingsView outputSettings;
    RecordingInputView defaultInput;
    RemoteSettingsView remoteSettings;
    SongMetadataPanel metadataDefaults;
    ShortcutsSettingsView keyBindings;
    SettingsActionButton reconnect {tr("Reinitialize audio devices")};
    juce::Label reconnectStatus;
    SettingsPanel availableDevices {"Available devices"};
    juce::Component inputRows;
    juce::Viewport inputList;
    std::vector<InputCheck> inputs;
    juce::Component generalPanels, uiPanels;
    SettingsPanel project {"Project"}, interfaceSettings {"Appearance"}, indicators {"Meters and playhead"}, timeline {"Timeline"};
    juce::Viewport generalList, uiList, remoteScroll, aiScroll;
    SettingsPage general {"General Settings", "Manage project defaults and the timeline.", TrackBadge::effects, 4},
        uiPage {"User Interface", "Customize the transport, colors, meters and playhead.", TrackBadge::initial, 3},
        playback {"Audio Playback Device", "Choose the audio output. Changes apply immediately.", TrackBadge::speaker, 5},
        recording {"Recording Inputs", "Enable the audio inputs available to tracks.", TrackBadge::microphone, 1},
        remotePage {"Remote Control", "Control transport and tracks with Open Sound Control.", TrackBadge::waveform, 3},
        assistantPage {"AI Command Settings", "Choose the provider and model for AI commands.", TrackBadge::initial, 6, "AI"},
        metadataPage {"Default metadata", "Prefill song information for new projects.", TrackBadge::sample, 7},
        shortcutsPage {"Keyboard Shortcuts", "Choose a preset or assign your own keys.", TrackBadge::initial, 2};
    juce::TabbedComponent tabs {juce::TabbedButtonBar::TabsAtTop};
    juce::TooltipWindow tooltips {this, 550};
};
}
