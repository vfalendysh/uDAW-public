#pragma once

#include "AmpStudio.h"
#include "AmpHeadEditor.h"

namespace studio
{
class AmpStudioEditor final : public AmpHeadEditor, private juce::ComponentListener
{
public:
    explicit AmpStudioEditor(AmpStudio& processor, juce::File favoritesFile = userWorkspace::root().getChildFile("Amp Studio Favorites.json"),
                             const char* meadowName = nullptr)
        : AmpHeadEditor(processor, true, processor.modelExtension, processor.bassExtension, std::move(favoritesFile),
                        processor.vintageExtension, meadowName, processor.meadowExtension, processor.expandedExtension), effect(processor), meadow(meadowName != nullptr),
          openingRig(meadow ? effect.captureRig() : juce::MemoryBlock{}), placement(*this)
    {
        factoryRig.setValueTitle(tr("Factory rig"));
        factoryRig.setComponentID("amp-factory-rig");
        factoryRig.setTextWhenNothingSelected(tr("Factory rig"));
        factoryRig.setValueHint(tr("Load a factory rig into the selected A/B slot."));
        for (size_t i = 0; i < effect.factoryRigCount(); ++i)
            factoryRig.addItem(tr(ampStudioPresets[i].name), static_cast<int>(i) + 1);
        factoryRig.onChange = [this] {
            const auto selection = factoryRig.getSelectedId();
            if (selection <= 0) return;
            meadowPresetFile = juce::File{};
            effect.loadFactoryRig(selection - 1);
            rigChoices[activeRig] = selection;
            revealActiveModel();
        };
        if (!meadow) addAndMakeVisible(factoryRig);
        if (!meadow)
            configurePresetButton(presets, "Presets...", "Audition factory rigs and open your saved presets.", "amp-presets",
                                  [this] { browsePresets(); });
        configurePresetButton(openPreset, "Open...", "Open an Amp Studio preset file.", "amp-open-preset",
                              [this] { choosePreset(false); });
        configurePresetButton(savePreset, "Save...", "Save the current amp, cabinet and microphone settings.", "amp-save-preset",
                              [this] { choosePreset(true); });
        presetStatus.setColour(juce::Label::textColourId, meadow ? juce::Colour(0xffdbd4bd) : secondary);
        presetStatus.setJustificationType(meadow ? juce::Justification::centredLeft : juce::Justification::centredRight);
        addAndMakeVisible(presetStatus);
        for (size_t i = 0; i < rigButtons.size(); ++i)
        {
            auto& button = rigButtons[i];
            const auto* caption = i == 0 ? "A" : "B";
            styleButton(button);
            button.setButtonText(caption);
            button.setComponentID(i == 0 ? "amp-bank-a" : "amp-bank-b");
            button.setTitle(caption);
            button.setTooltip(tr("Switch rigs. Each slot remembers its own amp, cabinet, and mic settings."));
            button.setToggleable(true);
            button.onClick = [this, i] { switchRig(i); };
            addAndMakeVisible(button);
        }
        rigButtons[0].setToggleState(true, juce::dontSendNotification);
        setUiCaption(match, "Match levels");
        setUiTooltip(match, "Match the two rig levels using the same incoming audio.");
        match.setComponentID("amp-match-levels");
        match.setToggleState(true, juce::dontSendNotification);
        match.setEnabled(false);
        match.onClick = [this] { updateAudition(nullptr); };
        if (!meadow)
        {
            addAndMakeVisible(match);
            addAndMakeVisible(rig);
            addAndMakeVisible(mic);
        }
        if (meadow)
        {
            configurePresetButton(cancel, "Cancel", "Restore the amp settings from before opening the editor.",
                                  "meadow-amp-cancel", [this] { closeMeadowEditor(false); });
            configurePresetButton(use, "Use", "Keep the amp settings and close the editor.",
                                  "meadow-amp-use", [this] { closeMeadowEditor(true); });
            instrumentPanel::useFooterIcon(openPreset, instrumentPanel::FooterAction::open);
            instrumentPanel::useFooterIcon(savePreset, instrumentPanel::FooterAction::save);
            instrumentPanel::useFooterIcon(cancel, instrumentPanel::FooterAction::cancel);
            instrumentPanel::useFooterIcon(use, instrumentPanel::FooterAction::accept);
        }
        if (!meadow)
        {
            cabinet.bind(rig, *effect.cabinet);
            chorus.bind(rig, *effect.modulation);
            Grid::styleLabel(speakerLabel, "Built-in speakers");
            Grid::styleLabel(speaker, "");
            Grid::styleLabel(irName, "");
            irName.setComponentID("amp-custom-ir");
            for (auto* label : {&speakerLabel, &speaker, &irName}) rig.addAndMakeVisible(*label);
            styleButton(load);
            setUiCaption(load, "Load WAV IR...");
            setUiTooltip(load, "Load your own cabinet impulse response.");
            load.onClick = [this] { chooseIR(); };
            rig.addAndMakeVisible(load);
            microphone.bind(mic, *effect.microphone);
            profile.bind(mic, *effect.micProfile);
            secondProfile.bind(mic, *effect.secondProfile);
            room.bind(mic, *effect.roomType);
            setUiCaption(useSecond, "Second microphone");
            setUiTooltip(useSecond, "Blend a second independently placed microphone.");
            useSecond.setComponentID("amp-second-microphone");
            mic.addAndMakeVisible(useSecond);
            secondToggle = std::make_unique<juce::ButtonParameterAttachment>(*effect.secondMic, useSecond, nullptr);
            secondChange = std::make_unique<juce::ParameterAttachment>(*effect.secondMic, [this](float) { refreshMicProfile(); });
            bindSlider(blendLabel, blend, *effect.micBlend, blendChange);
            bindSlider(roomLabel, roomMix, *effect.roomLevel, roomMixChange);
            profileChange = std::make_unique<juce::ParameterAttachment>(*effect.micProfile, [this](float) { refreshMicProfile(); });
            micHelp.setText(tr("Drag a mic to change its aim and distance. Ctrl-drag across the cabinet face. "
                               "Shift-drag to tilt. Double-click the cabinet to aim the selected mic. Drag the background to rotate."),
                            juce::dontSendNotification);
            micHelp.setColour(juce::Label::textColourId, secondary);
            micHelp.setJustificationType(juce::Justification::topLeft);
            mic.addAndMakeVisible(micHelp);
            rig.addAndMakeVisible(placement);
        }
        else
        {
            setupMeadowControls();
            auto button = std::make_unique<juce::TextButton>();
            setUiTitle(*button, "Presets");
            setUiTooltip(*button, "Presets");
            button->setComponentID("meadow-amp-presets");
            button->setToggleable(true);
            button->setWantsKeyboardFocus(true);
            button->onClick = [this] { toggleMeadowPresets(); };
            meadowPresets = button.get();
            ampHeader().addHeaderAction(std::move(button));
            ampHeader().layout = [this](juce::Rectangle<int>) { layoutMeadowHeader(); };
        }
        modelChange = std::make_unique<juce::ParameterAttachment>(effect.ampModel(), [this](float) { refreshRig(); });
        extensionChange = std::make_unique<juce::ParameterAttachment>(*effect.modelExtension, [this](float) { refreshRig(); });
        bassExtensionChange = std::make_unique<juce::ParameterAttachment>(*effect.bassExtension, [this](float) { refreshRig(); });
        vintageExtensionChange = std::make_unique<juce::ParameterAttachment>(*effect.vintageExtension, [this](float) { refreshRig(); });
        if (effect.meadowExtension)
            meadowExtensionChange = std::make_unique<juce::ParameterAttachment>(*effect.meadowExtension, [this](float) { refreshRig(); });
        if (effect.expandedExtension)
            expandedExtensionChange = std::make_unique<juce::ParameterAttachment>(*effect.expandedExtension, [this](float) { refreshRig(); });
        cabinetChange = std::make_unique<juce::ParameterAttachment>(*effect.cabinet, [this](float) { refreshRig(); });
        refreshRig();
        refreshMicProfile();
        if (meadow)
        {
            using Layout = instrumentPanel::SpaceControls;
            setSize(916, meadowHeaderHeight + meadowRigScreenHeight + Layout::rackHeight + Layout::rackBottomInset +
                instrumentPanel::footerHeight);
        }
        else
            setSize(1040, ampFaceHeight() + Grid::heightForRows(10) + 2 * Grid::padding);
    }

    ~AmpStudioEditor() override
    {
        if (presetWindow) presetWindow->removeComponentListener(this);
        if (meadow) settleMeadowEditor(false);
        else effect.finishPresetPreview(false);
        effect.auditionRig(nullptr, nullptr);
        load.setLookAndFeel(nullptr);
    }

    void resized() override
    {
        AmpHeadEditor::resized();
        const auto body = ampBodyBounds();
        if (meadow)
        {
            const auto footer = instrumentPanel::footerButtons(getLocalBounds());
            instrumentPanel::layoutFileButtons(getLocalBounds(), openPreset, savePreset);
            presetStatus.setBounds(instrumentPanel::layoutFooterActions(footer, cancel, use).withTrimmedLeft(
                2 * (reverbLab::selectorSize + Grid::padding)));
            if (meadowBrowser && meadowBrowser->isVisible())
                meadowBrowser->setBounds(getLocalBounds().withLeft(body.getRight()).withTrimmedRight(Grid::padding)
                    .withTrimmedTop(meadowHeaderHeight).withTrimmedBottom(instrumentPanel::footerHeight + Grid::padding));
            layoutMeadowControls();
            return;
        }
        layoutPresetActions();
        auto switches = body.withHeight(SettingsPage::headerHeight + Grid::padding)
            .reduced(Grid::padding, 0).removeFromRight(398);
        switches = switches.withSizeKeepingCentre(switches.getWidth(), Grid::rowHeight);
        factoryRig.setBounds(switches.removeFromLeft(196));
        switches.removeFromLeft(Grid::padding);
        for (auto& button : rigButtons)
        {
            button.setBounds(switches.removeFromLeft(32));
            switches.removeFromLeft(5);
        }
        switches.removeFromLeft(7);
        match.setBounds(switches);
        auto area = body.withTrimmedTop(ampFaceHeight()).reduced(Grid::padding, 0);
        area.removeFromBottom(Grid::padding);
        rig.setBounds(area.removeFromLeft(area.getWidth() - 362 - Grid::padding));
        area.removeFromLeft(Grid::padding);
        mic.setBounds(area);
        auto rigRows = rig.contentBounds();
        const auto cabinetRow = Grid::nextRow(rigRows);
        cabinet.layout(cabinetRow);
        speaker.setBounds(Grid::fieldBounds(cabinetRow, speakerLabel));
        auto controls = Grid::nextRow(rigRows);
        chorus.layout(controls);
        load.setBounds(controls.removeFromRight(108));
        irName.setBounds(controls.withTrimmedRight(Grid::padding));
        placement.setBounds(rigRows);
        auto micRows = mic.contentBounds();
        profile.layout(Grid::nextRow(micRows));
        if (effect.micProfile->getIndex() == 0)
            microphone.layout(Grid::nextRow(micRows));
        useSecond.setBounds(Grid::nextRow(micRows));
        if (effect.secondMic->get())
        {
            secondProfile.layout(Grid::nextRow(micRows));
            blend.setBounds(Grid::fieldBounds(Grid::nextRow(micRows), blendLabel));
        }
        room.layout(Grid::nextRow(micRows));
        roomMix.setBounds(Grid::fieldBounds(Grid::nextRow(micRows), roomLabel));
        micHelp.setBounds(micRows);
    }

private:
    using Grid = SettingsPanel;

    // Sound Meadow shares the amp engine and placement view with the classic editor.

    struct MeadowButton : instrumentPanel::SwitchButton
    {
        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            if (cabinetThumbnail)
            {
                const auto bounds = getLocalBounds().toFloat().reduced(2);
                if (choice == 0 || choice == AmpStudio::customChoice)
                {
                    juce::Graphics::ScopedSaveState save(g);
                    const auto centre = bounds.getCentre();
                    g.addTransform(juce::AffineTransform::translation(centre.x, centre.y));
                    g.setColour(getToggleState() ? reverbLab::mint : juce::Colour(0xffe1dfcf));
                    if (choice == AmpStudio::customChoice)
                        instrumentPanel::drawImpulseIcon(g);
                    else
                    {
                        g.drawEllipse(-8.f, -8.f, 16.f, 16.f, 1.5f);
                        g.drawLine(-5.5f, 5.5f, 5.5f, -5.5f, 1.5f);
                    }
                }
                else
                    ampHardware::paintCabinet(g, bounds.reduced(3), ampHardware::cabinet(choice - 1));
                paintMeadowTileOutline(g, bounds, *this, over);
                return;
            }
            if (icon) { instrumentPanel::SwitchButton::paintButton(g, over, down); return; }
            reverbLab::switchFace(g, *this, over, down);
            g.setColour((getToggleState() ? reverbLab::amber : juce::Colour(0xffe1dfcf))
                .withMultipliedAlpha(isEnabled() ? 1.f : 0.48f));
            g.setFont(juce::FontOptions(13.f, juce::Font::bold));
            g.drawFittedText(getButtonText(), getLocalBounds().reduced(3), juce::Justification::centred, 1);
        }

        bool cabinetThumbnail = false;
    };

    using ButtonArray = std::vector<std::unique_ptr<MeadowButton>>;

    struct HeaderButton : juce::TextButton
    {
        bool levelIcon = false;
        size_t rigIndex = 0;

        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            auto& look = getLookAndFeel();
            look.drawButtonBackground(g, *this, findColour(buttonColourId), over, down);
            g.setColour(reverbLab::ink.withMultipliedAlpha(isEnabled() ? 1.f : 0.4f));
            const auto centre = getLocalBounds().toFloat().getCentre();
            if (!levelIcon)
            {
                for (size_t i = 0; i < 2; ++i)
                {
                    const juce::Rectangle<float> rig(centre.x - 9.f + static_cast<float>(i) * 10.f, centre.y - 5.f, 8.f, 10.f);
                    if (i == rigIndex) g.fillRoundedRectangle(rig, 1.2f);
                    else g.drawRoundedRectangle(rig, 1.2f, 1.2f);
                }
                return;
            }
            for (const auto y : {-4.f, 4.f})
            {
                g.drawLine(centre.x - 8.f, centre.y + y, centre.x + 8.f, centre.y + y, 1.5f);
                g.fillEllipse(centre.x + (y < 0 ? -5.f : 1.f), centre.y + y - 2.5f, 5.f, 5.f);
            }
        }
    };
    static constexpr std::array cabinetGroups {"Open", "Closed", "Other"};

    static int cabinetGroup(int choice)
    {
        using Factory = CabinetIR::Factory;
        if (choice == 0 || choice == AmpStudio::customChoice || choice == AmpStudio::cabinetChoice(Factory::acousticNearfield)) return 2;
        return choice == AmpStudio::cabinetChoice(Factory::british) || choice == AmpStudio::cabinetChoice(Factory::rectifier) ||
            choice == AmpStudio::cabinetChoice(Factory::studioClean) ? 1 : 0;
    }

    static void drawMicChoice(juce::Graphics& g, int choice)
    {
        if (choice == 0) { drawRoomChoice(g, 0); return; }
        --choice;
        const int profile = choice - 3;
        if (choice == 1 || profile == 3 || profile == 4)
            g.drawRoundedRectangle(-8.f, -11.f, 16.f, 13.f, 2.f, 1.4f);
        else if (choice == 2 || profile == 1)
            g.drawRoundedRectangle(-9.f, -12.f, 18.f, 14.f, 6.f, 1.4f);
        else
            g.drawEllipse(-7.f, -11.f, 14.f, 13.f, 1.4f);
        g.drawLine(-5.f, -5.f, 5.f, -5.f, 1.f);
        g.drawRoundedRectangle(-3.f, 2.f, 6.f, 9.f, 2.f, 1.4f);
        for (int contact = 0; contact <= profile; ++contact)
        {
            const auto x = 6.f + (contact % 2) * 3.5f;
            const auto y = 1.f + (contact / 2) * 3.5f;
            g.fillEllipse(x, y, 2.f, 2.f);
        }
    }

    static void drawRoomChoice(juce::Graphics& g, int choice)
    {
        if (choice == 0)
        {
            g.drawEllipse(-8.f, -8.f, 16.f, 16.f, 1.5f);
            g.drawLine(-5.f, 5.f, 5.f, -5.f, 1.5f);
            return;
        }
        const auto size = 10.f + 4.f * choice;
        const auto bounds = juce::Rectangle<float>(size, 9.f + 3.f * choice).withCentre({});
        g.drawRoundedRectangle(bounds, 1.5f, 1.4f);
        g.drawLine(bounds.getBottomLeft().x, bounds.getBottom(), -2.f, 2.f, 1.2f);
        g.drawLine(bounds.getBottomRight().x, bounds.getBottom(), 2.f, 2.f, 1.2f);
    }

    static void drawCabinetGroup(juce::Graphics& g, int group)
    {
        g.drawRoundedRectangle(-10.f, -8.f, 20.f, 16.f, 2.f, 1.5f);
        if (group == 2)
        {
            for (const auto x : {-5.f, 0.f, 5.f})
                g.fillEllipse(x - 1.f, -1.f, 2.f, 2.f);
            return;
        }
        g.drawEllipse(-5.f, -5.f, 10.f, 10.f, 1.3f);
        if (group == 0) g.drawLine(-10.f, 4.f, -4.f, 4.f, 1.5f);
        else g.drawLine(-8.f, 5.f, 8.f, 5.f, 1.5f);
    }

    static void drawStereoChoice(juce::Graphics& g, int choice)
    {
        if (choice == 0) { drawRoomChoice(g, 0); return; }
        g.drawLine(-10.f, 0.f, 10.f, 0.f, 1.3f);
        g.drawEllipse(-10.f, -7.f, 14.f, 14.f, 1.4f);
        g.drawEllipse(choice == 1 ? -4.f : 1.f, -7.f, 14.f, 14.f, 1.4f);
    }

    void setupMeadowButton(instrumentPanel::SwitchButton& button, const juce::String& title, const juce::String& id)
    {
        button.setTitle(title);
        button.setTooltip(title);
        button.setButtonText(title);
        button.setComponentID(id);
        button.setToggleable(true);
        button.setWantsKeyboardFocus(true);
        addAndMakeVisible(button);
    }

    template <typename Callback>
    void makeMeadowChoices(ButtonArray& buttons, const juce::StringArray& titles, const juce::String& id,
                          instrumentPanel::IconPainter draw, Callback choose)
    {
        for (int i = 0; i < titles.size(); ++i)
        {
            auto button = std::make_unique<MeadowButton>();
            setupMeadowButton(*button, tr(titles[i]), id + juce::String(i));
            button->icon = draw;
            button->choice = i;
            button->onClick = [choose, i] { choose(i); };
            buttons.push_back(std::move(button));
        }
    }

    void watchMeadow(juce::RangedAudioParameter& param)
    {
        meadowChanges.push_back(std::make_unique<juce::ParameterAttachment>(param, [this](float) {
            if (!changingMeadowControls) refreshMeadowControls();
        }));
    }

    static void setMeadowChoice(juce::RangedAudioParameter& param, int index)
    {
        juce::ParameterAttachment attachment(param, [](float) {});
        attachment.setValueAsCompleteGesture(static_cast<float>(index));
    }

    void layoutMeadowHeader()
    {
        constexpr auto size = reverbLab::selectorSize;
        auto row = ampHeader().getLocalBounds().reduced(Grid::padding).withHeight(settingsFooterHeight);
        const auto place = [&](juce::Component& control) {
            control.setBounds(row.removeFromRight(size).withSizeKeepingCentre(size, size));
            row.removeFromRight(Grid::padding);
        };
        place(*meadowPresets);
        for (auto* child : ampHeader().getChildren())
            if (child->getComponentID() == "plugin-about")
            {
                place(*child);
                break;
            }
        place(*meadowMatch);
        place(*meadowBanks[1]);
        place(*meadowBanks[0]);
    }

    void addSelectorCaption(juce::Label& label, const juce::String& name)
    {
        label.setBorderSize({});
        label.setJustificationType(juce::Justification::centred);
        label.setFont(juce::FontOptions(static_cast<float>(instrumentPanel::SpaceControls::selectorCaptionFontSize), juce::Font::bold));
        label.setColour(juce::Label::textColourId, reverbLab::ink);
        setUiCaption(label, name);
        addAndMakeVisible(label);
    }

    static void setupMeadowHeader(HeaderButton& button, const juce::String& title, const juce::String& id)
    {
        button.setTitle(title);
        button.setButtonText(title);
        button.setComponentID(id);
        button.setToggleable(true);
        button.setWantsKeyboardFocus(true);
    }

    void setupMeadowControls()
    {
        jassert(effect.meadowRig);
        auto level = std::make_unique<HeaderButton>();
        setupMeadowHeader(*level, tr("Match levels"), "amp-match-levels");
        level->setTooltip(tr("Match the two rig levels using the same incoming audio."));
        level->levelIcon = true;
        level->setClickingTogglesState(true);
        level->setToggleState(true, juce::dontSendNotification);
        level->setEnabled(false);
        level->onClick = [this] { updateAudition(nullptr); };
        meadowMatch = level.get();
        ampHeader().addHeaderAction(std::move(level));
        for (size_t i = meadowBanks.size(); i > 0; --i)
        {
            const auto index = i - 1;
            const auto title = index == 0 ? "A" : "B";
            auto bank = std::make_unique<HeaderButton>();
            setupMeadowHeader(*bank, trf("Rig {0}", {juce::String(title)}), "meadow-amp-bank-" + juce::String(title));
            bank->rigIndex = index;
            bank->setTooltip(tr("Switch rigs. Presets and edits apply to the active rig."));
            bank->setToggleState(index == 0, juce::dontSendNotification);
            bank->onClick = [this, index] { switchRig(index); };
            meadowBanks[index] = bank.get();
            ampHeader().addHeaderAction(std::move(bank));
        }
        for (auto& bank : rigButtons) bank.setVisible(false);

        for (size_t i = 0; i < cabinetGroups.size(); ++i)
        {
            auto& tab = cabTabs[i];
            setupMeadowButton(tab, tr(cabinetGroups[i]), "meadow-cab-tab-" + juce::String(i));
            tab.icon = drawCabinetGroup;
            tab.choice = static_cast<int>(i);
            tab.onClick = [this, i] { cabGroup = static_cast<int>(i); refreshMeadowControls(); };
        }
        makeMeadowChoices(cabChoices, effect.cabinet->choices, "meadow-cab-", nullptr, [this](int index) {
            if (index == AmpStudio::customChoice)
                chooseIR();
            else
                setMeadowChoice(*effect.cabinet, index);
        });
        for (auto& button : cabChoices)
        {
            button->cabinetThumbnail = true;
            button->setConnectedEdges(0);
        }
        addAndMakeVisible(placement);
        placement.toBack();

        const std::array switches {effect.firstMic, effect.secondMic};
        const std::array generic {effect.microphone, effect.secondGeneric};
        for (size_t i = 0; i < meadowMics.size(); ++i)
        {
            auto& group = meadowMics[i];
            const auto number = juce::String(i + 1);
            watchMeadow(*switches[i]);
            auto& micModel = effect.micModel(i);
            group.profiles.add(tr("Off"));
            group.profiles.addArray(generic[i]->choices);
            for (int profile = 1; profile < micModel.choices.size(); ++profile) group.profiles.add(micModel.choices[profile]);
            setupMeadowButton(group.model, tr(i == 0 ? "Mic 1" : "Mic 2"), "meadow-mic-" + number + "-model");
            group.model.icon = drawMicChoice;
            group.model.onClick = [this, i] {
                auto& mic = meadowMics[i];
                showMeadowMenu(mic.model, mic.profiles, [this, i](int choice) { selectMicModel(i, choice); });
            };
            watchMeadow(*generic[i]);
            watchMeadow(micModel);
            const auto* name = i == 0 ? "Mic 1" : "Mic 2";
            addSelectorCaption(group.caption, name);
            bindMeadowDial(group.level, group.levelCaption, *effect.micLevel[i], group.levelAttachment);
            group.level.setComponentID("meadow-mic-" + number + "-level");
            bindMeadowDial(group.pan, group.panCaption, *effect.micPan[i], group.panAttachment);
            setUiCaption(group.levelCaption, "Level");
            setUiCaption(group.panCaption, "Pan");
            group.pan.setComponentID("meadow-mic-" + number + "-pan");
            setUiTooltip(group.pan, "Pan offsets this microphone from its starting position. Mono output ignores pan.");
        }

        setupMeadowButton(meadowRoom, tr("Room"), "meadow-room-type");
        meadowRoom.icon = drawRoomChoice;
        meadowRoom.onClick = [this] {
            showMeadowMenu(meadowRoom, effect.roomType->choices, [this](int choice) { setMeadowChoice(*effect.roomType, choice); });
        };
        makeMeadowChoices(meadowStereoTypes, effect.modulation->choices, "meadow-stereo-", drawStereoChoice,
            [this](int index) { setMeadowChoice(*effect.modulation, index); });
        bindMeadowDial(roomMix, roomLabel, *effect.roomLevel, roomMixChange);
        addSelectorCaption(roomCaption, "Room");
        setUiCaption(roomLabel, "Mix");
        roomMix.setComponentID("meadow-room-mix");
        watchMeadow(*effect.roomType);
        watchMeadow(*effect.modulation);
        cabGroup = cabinetGroup(effect.cabinet->getIndex());
    }

    void showMeadowMenu(instrumentPanel::SwitchButton& button, const juce::StringArray& choices, std::function<void(int)> select)
    {
        juce::PopupMenu menu;
        for (int i = 0; i < choices.size(); ++i)
            menu.addItem(i + 1, choices[i], true, button.choice == i);
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&button),
            [safe = juce::Component::SafePointer<AmpStudioEditor>(this), select = std::move(select)](int result) {
                if (safe && result > 0) select(result - 1);
            });
    }

    static void updateMeadowMenu(instrumentPanel::SwitchButton& button, int choice, const juce::String& title)
    {
        button.choice = choice;
        button.setToggleState(choice != 0, juce::dontSendNotification);
        button.setTitle(title);
        button.setButtonText(title);
        button.setTooltip(title);
        button.repaint();
    }

    void selectMicModel(size_t index, int choice)
    {
        auto& generic = *(index == 0 ? effect.microphone : effect.secondGeneric);
        auto& enabled = *(index == 0 ? effect.firstMic : effect.secondMic);
        {
            const juce::ScopedValueSetter guard(changingMeadowControls, true);
            if (choice > 0)
            {
                if (choice <= generic.choices.size()) setMeadowChoice(generic, choice - 1);
                setMeadowChoice(effect.micModel(index), std::max(0, choice - generic.choices.size()));
            }
            setMeadowChoice(enabled, choice > 0 ? 1 : 0);
        }
        refreshMeadowControls();
    }

    void bindMeadowDial(ValueHintSlider& slider, juce::Label& label, juce::AudioParameterFloat& param,
                        std::unique_ptr<juce::SliderParameterAttachment>& attachment)
    {
        instrumentPanel::styleHardwareDial(slider, label, footerLook, param);
        addAndMakeVisible(slider);
        addAndMakeVisible(label);
        attachment = std::make_unique<juce::SliderParameterAttachment>(param, slider, nullptr);
    }

    bool meadowStereoControlsVisible() const override { return meadow && effect.isStereoJazz(); }

    juce::String modelDisplayName() const override
    {
        auto name = AmpHeadEditor::modelDisplayName();
        if (!meadow || effect.isCombo()) return name;
        const auto choice = effect.cabinet->getIndex();
        auto cabinet = effect.cabinet->choices[choice];
        if (choice == AmpStudio::customChoice && effect.customName().isNotEmpty()) cabinet = effect.customName();
        return name + " / " + cabinet;
    }

    void layoutMeadowControls()
    {
        constexpr auto size = reverbLab::selectorSize;
        auto screen = meadowScreenContent();
        placement.setBounds(screen.withBottom(meadowRigTitleBounds().getY() - Grid::padding));
        auto toolbar = screen.withHeight(size).withTrimmedRight(size + instrumentPanel::SpaceControls::groupGap);
        auto tabs = toolbar.removeFromRight(reverbLab::selectorRowWidth(static_cast<int>(cabTabs.size())));
        auto picker = screen.removeFromRight(meadowTileGridWidth);
        picker.removeFromTop(size);
        for (auto& tab : cabTabs)
        {
            tab.setBounds(tabs.removeFromLeft(size));
            tabs.removeFromLeft(Grid::padding);
        }
        picker.removeFromTop(Grid::padding);
        if (!effect.isCombo())
        {
            int index = 0;
            juce::Rectangle<int> row;
            for (auto& button : cabChoices)
            {
                if (!button->isVisible()) continue;
                if (index++ % meadowTileColumns == 0) row = picker.removeFromTop(meadowTileSize + meadowTileGap);
                button->setBounds(row.removeFromLeft(meadowTileSize).withHeight(meadowTileSize));
                row.removeFromLeft(meadowTileGap);
            }
        }

        if (meadowStereoControlsVisible())
        {
            auto stereo = meadowStereoBounds();
            for (auto& button : meadowStereoTypes)
            {
                button->setBounds(stereo.removeFromLeft(size));
                stereo.removeFromLeft(Grid::padding);
            }
        }

        using Layout = instrumentPanel::SpaceControls;
        constexpr auto micWidth = 3 * size + 2 * Layout::padding;
        constexpr auto roomWidth = 2 * size + Layout::padding;
        constexpr auto width = 2 * micWidth + 2 * Layout::groupGap + roomWidth;
        auto strip = Layout::selectorRow(meadowControlRack());
        strip = strip.withSizeKeepingCentre(width, strip.getHeight());
        const auto placeControl = [&](juce::Component& control, juce::Label& caption) {
            auto cell = strip.removeFromLeft(size);
            control.setBounds(cell.removeFromTop(size));
            caption.setFont(juce::FontOptions(static_cast<float>(Layout::selectorCaptionFontSize), juce::Font::bold));
            caption.setMinimumHorizontalScale(0.65f);
            caption.setBounds(cell.expanded(Layout::padding / 2, 0));
        };
        for (auto& group : meadowMics)
        {
            placeControl(group.model, group.caption);
            strip.removeFromLeft(Layout::padding);
            placeControl(group.level, group.levelCaption);
            strip.removeFromLeft(Layout::padding);
            placeControl(group.pan, group.panCaption);
            strip.removeFromLeft(Layout::groupGap);
        }
        placeControl(meadowRoom, roomCaption);
        strip.removeFromLeft(Layout::padding);
        placeControl(roomMix, roomLabel);
    }

    static void selectMeadowChoice(const ButtonArray& buttons, int active)
    {
        for (size_t i = 0; i < buttons.size(); ++i)
            buttons[i]->setToggleState(static_cast<int>(i) == active, juce::dontSendNotification);
    }

    void refreshMeadowControls()
    {
        const auto combo = effect.isCombo();
        const auto choice = effect.cabinet->getIndex();
        if (lastCabinetChoice != choice)
        {
            lastCabinetChoice = choice;
            cabGroup = cabinetGroup(choice);
        }
        for (size_t i = 0; i < cabTabs.size(); ++i)
        {
            cabTabs[i].setVisible(!combo);
            cabTabs[i].setToggleState(static_cast<int>(i) == cabGroup, juce::dontSendNotification);
        }
        selectMeadowChoice(cabChoices, chooser ? AmpStudio::customChoice : choice);
        for (size_t i = 0; i < cabChoices.size(); ++i)
            cabChoices[i]->setVisible(!combo && cabinetGroup(static_cast<int>(i)) == cabGroup);
        setUiTooltip(placement, "Drag the aim dot or double-click the grille to set X and Y. Drag either Front or Overhead mic to move closer or farther. "
                                "Drag a Room Corner mic left, right, up, or down. Ctrl-drag to move it closer or farther. "
                                "Scroll to zoom. Drag the background left or right to rotate.");
        placement.setEnabled(effect.selectedCabinet() != 0);
        placement.repaint();
        for (size_t i = 0; i < meadowBanks.size(); ++i)
            meadowBanks[i]->setToggleState(i == activeRig, juce::dontSendNotification);

        for (size_t i = 0; i < meadowMics.size(); ++i)
        {
            auto& group = meadowMics[i];
            const auto enabled = (i == 0 ? effect.firstMic : effect.secondMic)->get();
            const auto profile = effect.micModel(i).getIndex();
            const auto generic = (i == 0 ? effect.microphone : effect.secondGeneric)->getIndex();
            const auto current = enabled ? (profile == 0 ? generic : profile + 2) + 1 : 0;
            updateMeadowMenu(group.model, current, group.caption.getText() + " / " + group.profiles[current]);
            group.level.setEnabled(enabled);
            group.pan.setEnabled(enabled && effect.getMainBusNumOutputChannels() > 1);
        }
        const auto roomType = effect.roomType->getIndex();
        updateMeadowMenu(meadowRoom, roomType, roomCaption.getText() + " / " + effect.roomType->getCurrentChoiceName());
        roomMix.setEnabled(roomType != 0);
        setUiTooltip(roomLabel, trf("Room type / {0}", {effect.roomType->getCurrentChoiceName()}));
        for (auto& button : meadowStereoTypes) button->setVisible(meadowStereoControlsVisible());
        selectMeadowChoice(meadowStereoTypes, effect.modulation->getIndex());
        if (getWidth() > 0) resized();
    }

    void bindSlider(juce::Label& label, ValueHintSlider& slider, juce::AudioParameterFloat& value,
                    std::unique_ptr<juce::SliderParameterAttachment>& attachment)
    {
        Grid::styleLabel(label, value.getName(64));
        slider.setTitle(value.getName(64));
        slider.setTooltip(value.getName(64));
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 52, Grid::rowHeight);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, background);
        slider.setColour(juce::Slider::textBoxOutlineColourId, grid);
        slider.setColour(juce::Slider::textBoxTextColourId, text);
        mic.addAndMakeVisible(label);
        mic.addAndMakeVisible(slider);
        attachment = std::make_unique<juce::SliderParameterAttachment>(value, slider, nullptr);
    }

    void refreshMicProfile()
    {
        if (meadow)
        {
            refreshMeadowControls();
            return;
        }
        microphone.show(effect.micProfile->getIndex() == 0);
        const auto two = effect.secondMic->get();
        secondProfile.show(two);
        blend.setVisible(two);
        blendLabel.setVisible(two);
        placement.repaint();
        resized();
    }

    void switchRig(size_t target)
    {
        if (target == activeRig) return;
        meadowPresetFile = juce::File{};
        rigStates[activeRig] = effect.captureRig();
        if (rigStates[target].isEmpty())
        {
            rigStates[target] = rigStates[activeRig];
            rigChoices[target] = rigChoices[activeRig];
        }
        activeRig = target;
        match.setEnabled(true);
        if (meadowMatch) meadowMatch->setEnabled(true);
        updateAudition(&rigStates[activeRig]);
        for (size_t i = 0; i < rigButtons.size(); ++i)
            rigButtons[i].setToggleState(i == activeRig, juce::dontSendNotification);
        factoryRig.setSelectedId(rigChoices[activeRig], juce::dontSendNotification);
        revealActiveModel();
        refreshRig();
    }

    void updateAudition(const juce::MemoryBlock* state)
    {
        try
        {
            const auto& other = rigStates[1 - activeRig];
            effect.auditionRig(state, (meadowMatch ? meadowMatch->getToggleState() : match.getToggleState()) && !other.isEmpty() ? &other : nullptr);
        }
        catch (const std::exception&)
        {
            match.setToggleState(false, juce::dontSendNotification);
            if (meadowMatch) meadowMatch->setToggleState(false, juce::dontSendNotification);
            effect.auditionRig(state, nullptr);
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, effect.getName(),
                                                   tr("Could not start level matching."), {}, this);
        }
    }

    void configurePresetButton(juce::TextButton& button, const char* name, const char* help,
                               const char* id, std::function<void()> action)
    {
        styleButton(button);
        setUiCaption(button, name);
        setUiTitle(button, name);
        setUiTooltip(button, help);
        button.setComponentID(id);
        button.onClick = std::move(action);
        addAndMakeVisible(button);
    }

    void layoutPresetActions()
    {
        auto actions = modelPickerActions();
        for (auto* button : std::array<juce::TextButton*, 3>{&savePreset, &openPreset, &presets})
        {
            button->setBounds(actions.removeFromRight(button == &presets ? 96 : 74));
            actions.removeFromRight(Grid::padding);
        }
        presetStatus.setBounds(actions);
    }

    PresetLibraryScanner::Locations presetLocations() const
    {
        return {userWorkspace::root().getChildFile(userWorkspace::ampStudioPresets), {},
            effect.lastPreset == juce::File{} ? juce::File{} : effect.lastPreset.getParentDirectory(), AmpStudio::presetExtension};
    }

    std::unique_ptr<SoundPresetBrowser> makePresetBrowser()
    {
        SoundPresetBrowser::Options options {meadow ? "Sound Meadow Amp Studio presets" : "Amp Studio presets",
            "Preview a factory rig or a saved preset.", TrackBadge::amplifier,
            meadow ? "meadow-amp-preset" : "amp-preset", {}, {}, meadow, meadow};
        for (const auto* name : AmpHead::typeNames) options.groups.push_back(tr(name));
        for (size_t i = 0; i < effect.factoryRigCount(); ++i)
        {
            const auto& preset = ampStudioPresets[i];
            const auto type = static_cast<size_t>(AmpStudio::factoryRigType(i));
            options.factory.push_back({tr(preset.name), options.groups[type], {}, type, i, tr(preset.description)});
        }
        auto browser = std::make_unique<SoundPresetBrowser>(effect.presetScanner, effect.presetBrowserState, std::move(options));
        browser->onPreview = [this](const SoundPresetBrowser::Patch& patch) {
            if (!meadow) return effect.previewPreset(patch);

            // Keep the amp, cabinet and mic controls editable on the auditioned rig.
            if (patch.isFactory())
                effect.loadFactoryRig(static_cast<int>(patch.preset));
            else if (const auto error = effect.openPreset(patch.file); error.isNotEmpty())
                return error;
            meadowPresetFile = patch.file;
            showPresetResult(trf("Previewing {0}", {patch.name}),
                patch.isFactory() ? static_cast<int>(patch.preset) + 1 : 0);
            return juce::String{};
        };
        return browser;
    }

    void browsePresets()
    {
        if (presetChooser || chooser) return;
        if (presetWindow && presetWindow->isVisible())
        {
            presetWindow->toFront(true);
            return;
        }
        if (presetWindow) presetWindow->removeComponentListener(this);
        auto browser = makePresetBrowser();
        auto* view = browser.get();
        view->onUse = [this](const SoundPresetBrowser::Patch& patch) {
            effect.finishPresetPreview(true);
            if (!patch.isFactory()) effect.lastPreset = patch.file;
            showPresetResult(trf("Loaded preset {0}.", {patch.name}), patch.isFactory() ? static_cast<int>(patch.preset) + 1 : 0);
        };
        presetWindow.reset(createSettingsDialog(std::move(browser), *this, tr("Amp Studio presets")));
        presetWindow->setComponentID("amp-presets-browser");
        presetWindow->addComponentListener(this);
        setEnabled(false);
        if (presetWindow->isCurrentlyBlockedByAnotherModalComponent()) presetWindow->enterModalState(true);
        else presetWindow->setVisible(true);
        presetWindow->toFront(true);
        view->refreshSaved(presetLocations());
        view->startBrowsing();
    }

    void toggleMeadowPresets()
    {
        if (presetChooser || chooser) return;
        const bool firstOpen = !meadowBrowser;
        if (firstOpen)
        {
            meadowBrowser = makePresetBrowser();
            meadowBrowser->setComponentID("meadow-amp-preset-browser");
            meadowBrowser->onClose = [this] { closeMeadowEditor(false); };
            addChildComponent(*meadowBrowser);
        }
        const auto show = !meadowBrowser->isVisible();
        meadowPresets->setToggleState(show, juce::dontSendNotification);
        meadowBrowser->setVisible(show);
        const auto width = ampBodyBounds().getWidth();
        setMeadowDrawerWidth(show ? PluginPresetPanel::width : 0);
        setSize(width + (show ? PluginPresetPanel::width : 0), getHeight());
        if (!show) return;

        meadowBrowser->refreshSaved(presetLocations());
        if (firstOpen) meadowBrowser->startBrowsing();
        if (auto* window = dynamic_cast<juce::DialogWindow*>(getTopLevelComponent()); window && window->isOnDesktop())
        {
            const auto overflow = window->getRight() - window->getParentMonitorArea().getRight();
            if (overflow > 0) window->setTopLeftPosition(window->getX() - overflow, window->getY());
        }
    }

    void settleMeadowEditor(bool keep)
    {
        if (openingRig.isEmpty()) return;
        if (keep && meadowPresetFile != juce::File{}) effect.lastPreset = meadowPresetFile;
        auto before = std::exchange(openingRig, juce::MemoryBlock{});
        if (!keep && effect.captureRig() != before) effect.restoreEditorRig(before);
    }

    void closeMeadowEditor(bool keep)
    {
        if (chooser || presetChooser) return;
        settleMeadowEditor(keep);
        closePluginEditorWindow(*this);
    }

    void componentVisibilityChanged(juce::Component& component) override
    {
        if (&component != presetWindow.get() || component.isVisible()) return;
        effect.finishPresetPreview(false);
        setEnabled(true);
        if (presets.isShowing()) presets.grabKeyboardFocus();
    }

    void choosePreset(bool saving)
    {
        if (presetChooser || chooser) return;
        const auto hasRecent = effect.lastPreset != juce::File{} && effect.lastPreset.getParentDirectory().isDirectory();
        const auto directory = hasRecent ? effect.lastPreset.getParentDirectory() : userWorkspace::folder(userWorkspace::ampStudioPresets);
        const juce::String extension(AmpStudio::presetExtension);
        const auto initial = saving ? directory.getChildFile(hasRecent ? effect.lastPreset.getFileName() : effect.getName() + extension)
                                    : directory;
        presetChooser = std::make_unique<juce::FileChooser>(tr(saving ? "Save amp preset" : "Open amp preset"),
                                                           initial, "*" + extension, true, false, this);
        using Mode = juce::FileBrowserComponent;
        presetChooser->launchAsync((saving ? Mode::saveMode | Mode::warnAboutOverwriting : Mode::openMode) | Mode::canSelectFiles,
            [safe = juce::Component::SafePointer<AmpStudioEditor>(this), saving](const juce::FileChooser& picker) {
                const auto file = picker.getResult();
                juce::MessageManager::callAsync([safe, file, saving] {
                    if (auto* editor = safe.getComponent()) editor->finishPresetChoice(file, saving);
                });
            });
    }

    void finishPresetChoice(juce::File file, bool saving)
    {
        presetChooser.reset();
        if (file == juce::File{}) return;
        if (saving && file.getFileExtension().isEmpty()) file = file.withFileExtension(AmpStudio::presetExtension);
        const auto error = saving ? effect.savePreset(file) : effect.openPreset(file);
        if (error.isNotEmpty())
        {
            showPresetResult(tr(error));
            return;
        }
        effect.lastPreset = file;
        meadowPresetFile = juce::File{};
        showPresetResult(trf(saving ? "Saved preset {0}." : "Loaded preset {0}.", {file.getFileNameWithoutExtension()}),
                         saving ? std::nullopt : std::optional<int>{0});
    }

    void showPresetResult(const juce::String& message, std::optional<int> factoryChoice = {})
    {
        presetStatus.setText(message, juce::dontSendNotification);
        presetStatus.setTooltip(message);
        if (!factoryChoice) return;
        rigChoices[activeRig] = *factoryChoice;
        factoryRig.setSelectedId(*factoryChoice, juce::dontSendNotification);
        revealActiveModel();
        refreshRig();
    }

    struct Choice
    {
        void bind(juce::Component& parent, juce::AudioParameterChoice& value)
        {
            const auto title = value.getName(96);
            Grid::styleLabel(label, title);
            control.bind(value, value.choices, title);
            parent.addAndMakeVisible(label);
            parent.addAndMakeVisible(control);
        }
        void layout(juce::Rectangle<int> row) { control.setBounds(Grid::fieldBounds(row, label)); }
        void show(bool visible) { label.setVisible(visible); control.setVisible(visible); }
        juce::Label label;
        PluginValueButton control;
    };

    struct Placement final : juce::Component, juce::SettableTooltipClient
    {
        using Point = juce::Point<float>;

        explicit Placement(AmpStudioEditor& owner)
            : editor(owner)
        {
            const auto bind = [this](auto& parameter) {
                return std::make_unique<juce::ParameterAttachment>(parameter, [this](float) { repaint(); });
            };
            for (size_t i = 0; i < links.size(); ++i)
            {
                auto& effect = owner.effect;
                links[i] = {bind(*effect.micX[i]), bind(*effect.micY[i]), bind(effect.micDistance(i)), bind(effect.micAngle(i))};
                if (owner.meadow)
                {
                    placementChanges[i] = bind(*effect.micPlacement[i]);
                    const auto& roomMic = effect.roomMic[i];
                    links[i].roomX = bind(*roomMic.x);
                    links[i].roomY = bind(*roomMic.y);
                    links[i].roomDepth = bind(*roomMic.depth);
                }
            }
            if (owner.meadow)
            {
                setUiTitle(positions, "Mic positions");
                setUiTooltip(positions, "Choose a mic setup, toggle Stereo Pair, or set each mic to Front, Overhead, or Room Corner.");
                positions.setComponentID("meadow-mic-positions");
                setUiCaption(positions, "Mic positions");
                positions.icon = drawPositionsIcon;
                positions.setWantsKeyboardFocus(true);
                positions.onClick = [this] { showPositions(); };
                addAndMakeVisible(positions);
            }
            originalPositionChange = bind(*owner.effect.position);
            setComponentID("amp-studio-cabinet-view");
            setTitle(tr("Microphone placement"));
            setTooltip(tr("Drag a mic to change its aim and distance. Ctrl-drag across the cabinet face. "
                          "Shift-drag to tilt. Double-click the cabinet to aim the selected mic. Drag the background to rotate."));
            setWantsKeyboardFocus(true);
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        }

        ~Placement() override { finishDrag(); }

        void resized() override
        {
            if (!editor.meadow) return;
            constexpr auto size = reverbLab::selectorSize;
            positions.setBounds(getLocalBounds().removeFromTop(size).removeFromRight(size));
        }

        void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            if (!editor.meadow)
            {
                juce::Component::mouseWheelMove(event, wheel);
                return;
            }
            if (wheel.deltaY == 0 || wheel.isInertial) return;
            finishDrag();
            const auto step = (wheel.deltaY > 0) != wheel.isReversed ? 1 : -1;
            zoomStep = std::clamp(zoomStep + step, -5, 8);
            repaint();
        }

        enum class MicSetup { closeCenter, closeEdge, closeAndRoom, stereoPair };

        void applyMicSetup(MicSetup setup)
        {
            auto& effect = editor.effect;
            const auto shape = effect.cabinetShape();
            const auto model = effect.effectiveModelIndex();
            const auto artwork = visualCabinet(shape);
            const auto first = effect.speakerCenter(0, shape, model, artwork);
            const auto stereo = setup == MicSetup::stereoPair;
            const auto room = setup == MicSetup::closeAndRoom;
            if (stereo && artwork.enclosure.speakers < 2) return;
            const auto set = [](juce::RangedAudioParameter& parameter, float value) {
                juce::ParameterAttachment attachment(parameter, [](float) {});
                attachment.setValueAsCompleteGesture(value);
            };
            {
                const juce::ScopedValueSetter guard(editor.changingMeadowControls, true);
                set(*effect.position, 0.f);
                set(*effect.firstMic, 1.f);
                set(*effect.secondMic, stereo || room ? 1.f : 0.f);
                set(*effect.micStereoPair, stereo ? 1.f : 0.f);
                set(*effect.micLevel[0], stereo ? 70.f : 100.f);
                if (stereo || room) set(*effect.micLevel[1], stereo ? 70.f : 35.f);
                for (auto* pan : effect.micPan) set(*pan, 0.f);
                const auto placeFront = [&](size_t mic, Point aimed, float cm) {
                    set(*effect.micPlacement[mic], 0.f);
                    const auto origin = effect.micOrigin(mic, shape, first);
                    set(*effect.micX[mic], AmpStudio::aimOffset(aimed.x, origin.x, shape.width()));
                    set(*effect.micY[mic], AmpStudio::aimOffset(aimed.y, origin.y, shape.height()));
                    set(effect.micDistance(mic), cm);
                    set(effect.micAngle(mic), 0.f);
                };
                placeFront(0, first.translated(setup == MicSetup::closeEdge ? -0.8f * shape.radius() : 0.f, 0.f), 4.f);
                if (stereo)
                    placeFront(1, effect.speakerCenter(1, shape, model, artwork), 4.f);
                if (room)
                {
                    set(*effect.micPlacement[1], 2.f);
                    set(*effect.roomMic[1].x, 28.f);
                    set(*effect.roomMic[1].y, 20.f);
                    set(*effect.roomMic[1].depth, 85.f);
                }
            }
            selected = 0;
            editor.refreshMeadowControls();
        }

        static void drawPositionsIcon(juce::Graphics& g, int)
        {
            static const auto mic = juce::Drawable::parseSVGPath(
                "M0 1L4 -3Q6 -5 8 -3Q10 -1 8 1L4 5Q2 7 0 5Q-2 3 0 1ZM1 0L5 4M1 6L-1 8");
            g.strokePath(mic, juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.drawEllipse(-8.f, -8.f, 7.f, 7.f, 1.25f);
            g.fillEllipse(-5.5f, -5.5f, 2.f, 2.f);
        }

        void showPositions()
        {
            constexpr int firstSetup = 100, pairToggle = 200;
            static constexpr std::array setupNames {"Close Center", "Close Edge", "Close and Room", "Stereo Speakers"};
            juce::PopupMenu menu, setups;
            const auto twoSpeakers = visualCabinet(editor.effect.cabinetShape()).enclosure.speakers >= 2;
            for (size_t index = 0; index < setupNames.size(); ++index)
                setups.addItem(firstSetup + static_cast<int>(index), tr(setupNames[index]), index != 3 || twoSpeakers);
            menu.addSubMenu(tr("Mic presets"), setups);
            menu.addItem(pairToggle, tr("Stereo Pair"), editor.effect.getMainBusNumOutputChannels() > 1, editor.effect.micStereoPair->get());
            menu.addSeparator();
            for (size_t mic = 0; mic < links.size(); ++mic)
            {
                const auto& parameter = *editor.effect.micPlacement[mic];
                juce::PopupMenu modes;
                for (int i = 0; i < parameter.choices.size(); ++i)
                    modes.addItem(1 + static_cast<int>(mic) * parameter.choices.size() + i, parameter.choices[i], true,
                                  parameter.getIndex() == i);
                menu.addSubMenu(tr(mic == 0 ? "Mic 1" : "Mic 2"), modes);
            }
            menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&positions),
                [safe = juce::Component::SafePointer<Placement>(this)](int result) {
                    if (!safe || result == 0) return;
                    safe->finishDrag();
                    if (result == pairToggle)
                    {
                        auto& pair = *safe->editor.effect.micStereoPair;
                        setMeadowChoice(pair, pair.get() ? 0 : 1);
                        return;
                    }
                    if (result >= firstSetup && result < firstSetup + static_cast<int>(setupNames.size()))
                    {
                        safe->applyMicSetup(static_cast<MicSetup>(result - firstSetup));
                        return;
                    }
                    const auto choices = safe->editor.effect.micPlacement[0]->choices.size();
                    const auto mic = static_cast<size_t>((result - 1) / choices);
                    if (mic < safe->links.size())
                    {
                        safe->selected = mic;
                        setMeadowChoice(*safe->editor.effect.micPlacement[mic], (result - 1) % choices);
                        safe->repaint();
                    }
                });
        }

        void mouseDown(const juce::MouseEvent& event) override
        {
            if (!isEnabled() || !event.mods.isLeftButtonDown()) return;
            finishDrag();
            grabKeyboardFocus();
            down = event.position;
            initialYaw = yaw;
            const auto scene = camera();
            auto closest = editor.meadow ? 13.f : std::max(12.f, scene.scale * .18f);
            auto onMic = false, onAim = false;
            const auto shape = editor.effect.cabinetShape();
            for (size_t mic = 0; mic < links.size(); ++mic)
            {
                if (!micEnabled(mic)) continue;
                Point nearest;
                const auto line = micLine(scene, mic);
                const auto bodyDistance = line.getDistanceFromPoint(down, nearest);
                const auto radius = scene.scale * micBody(mic).diameter / (2 * centimetresPerUnit);
                const auto at = editor.meadow ? std::min(std::max(0.f, bodyDistance - std::max(0.f, radius - 8.f)),
                    visibleMicTag(line).getCentre().getDistanceFrom(down)) : bodyDistance;
                if (at <= closest) { closest = at; selected = mic; onMic = true; onAim = false; }
                if (editor.meadow && editor.effect.placementOf(mic) != AmpStudio::MicPlacement::corner)
                {
                    const auto target = editor.effect.micTarget(mic, shape);
                    const auto distance = scene.grillePoint(target).getDistanceFrom(down);
                    if (distance <= std::min(9.f, closest))
                    {
                        closest = distance;
                        selected = mic;
                        onAim = true;
                    }
                }
            }
            selectAvailableMic();
            initialTarget = editor.effect.micTarget(selected, shape);
            initialDistance = editor.effect.micDistance(selected).get();
            initialTilt = editor.effect.micAngle(selected).get();
            const auto mode = editor.effect.placementOf(selected);
            gesture = Gesture::orbit;
            auto& control = links[selected];
            if (onAim)
                gesture = Gesture::face;
            else if (onMic)
            {
                if (mode == AmpStudio::MicPlacement::corner)
                {
                    const auto& room = editor.effect.roomMic[selected];
                    initialRoom = {room.x->get(), room.y->get()};
                    initialDistance = room.depth->get();
                    gesture = event.mods.isCtrlDown() ? Gesture::roomDepth : Gesture::roomPlane;
                }
                else if (mode == AmpStudio::MicPlacement::front && event.mods.isShiftDown())
                    gesture = Gesture::tilt;
                else if (event.mods.isCtrlDown())
                    gesture = Gesture::face;
                else
                    gesture = editor.meadow ? Gesture::distance : Gesture::placement;
            }
            if (gesture == Gesture::placement) { control.x->beginGesture(); control.depth->beginGesture(); }
            if (gesture == Gesture::face) { control.x->beginGesture(); control.y->beginGesture(); }
            if (gesture == Gesture::distance) control.depth->beginGesture();
            if (gesture == Gesture::roomPlane) { control.roomX->beginGesture(); control.roomY->beginGesture(); }
            if (gesture == Gesture::roomDepth) control.roomDepth->beginGesture();
            if (gesture == Gesture::tilt) control.tilt->beginGesture();
            repaint();
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            const auto delta = event.position - down;
            switch (gesture)
            {
                case Gesture::orbit:
                    yaw = editor.meadow ? std::clamp(initialYaw + delta.x * .0045f, -.76f, .76f)
                                        : std::clamp(initialYaw + delta.x * .006f, .30f, 1.18f);
                    repaint();
                    break;
                case Gesture::tilt:
                    links[selected].tilt->setValueAsPartOfGesture(std::clamp(initialTilt + delta.x * 0.5f, 0.0f, 60.0f));
                    break;
                case Gesture::face:
                {
                    const auto scene = camera();
                    aim(initialTarget + scene.grillePosition(event.position) - scene.grillePosition(down), true, true);
                    break;
                }
                case Gesture::distance:
                {
                    const auto scene = camera();
                    const auto change = depthDelta(scene, delta, initialTarget, initialDistance, scene.grilleDepth(initialTarget.y));
                    auto& distance = editor.effect.micDistance(selected);
                    links[selected].depth->setValueAsPartOfGesture(bound(distance, initialDistance + change * centimetresPerUnit));
                    break;
                }
                case Gesture::roomPlane:
                {
                    const auto scene = camera();
                    const auto depth = initialDistance / centimetresPerUnit;
                    const auto move = faceDelta(scene, delta) * (centimetresPerUnit * (1.f - depth * scene.perspective));
                    moveRoom(initialRoom + Point(move.x, -move.y), true);
                    break;
                }
                case Gesture::roomDepth:
                {
                    const auto change = depthDelta(camera(), delta,
                        Point(initialRoom.x, -initialRoom.y) / centimetresPerUnit, initialDistance);
                    auto& depth = *editor.effect.roomMic[selected].depth;
                    links[selected].roomDepth->setValueAsPartOfGesture(bound(depth, initialDistance + change * centimetresPerUnit));
                    break;
                }
                case Gesture::placement:
                {
                    const auto scene = camera();
                    const auto determinant = scene.x.x * scene.z.y - scene.z.x * scene.x.y;
                    const auto across = (delta.x * scene.z.y - delta.y * scene.z.x) / determinant;
                    const auto away = (scene.x.x * delta.y - scene.x.y * delta.x) / determinant;
                    aim(initialTarget + Point(across, 0), true, false);
                    links[selected].depth->setValueAsPartOfGesture(std::clamp(initialDistance + away * centimetresPerUnit, 2.0f, 60.0f));
                    break;
                }
                default: break;
            }
        }

        void mouseUp(const juce::MouseEvent&) override { finishDrag(); }

        void mouseDoubleClick(const juce::MouseEvent& event) override
        {
            if (!isEnabled() || !event.mods.isLeftButtonDown()) return;
            finishDrag();
            const auto scene = camera();
            const auto point = scene.grillePosition(event.position);
            const auto cabinet = editor.effect.cabinetShape();
            if (!selectAvailableMic() || editor.effect.placementOf(selected) == AmpStudio::MicPlacement::corner) return;
            if (std::abs(point.x) <= cabinet.width() && std::abs(point.y) <= cabinet.height())
                aim(point, false, true);
        }

        bool keyPressed(const juce::KeyPress& key) override
        {
            const auto code = key.getKeyCode();
            if ((code == '1' && micEnabled(0)) || (code == '2' && micEnabled(1)))
            {
                finishDrag();
                selected = code == '1' ? 0 : 1;
                repaint();
                return true;
            }
            if (!selectAvailableMic()) return false;
            const auto mode = editor.effect.placementOf(selected);
            if (mode == AmpStudio::MicPlacement::corner)
            {
                const auto& room = editor.effect.roomMic[selected];
                Point change;
                if (code == juce::KeyPress::leftKey) change.x = -2.f;
                else if (code == juce::KeyPress::rightKey) change.x = 2.f;
                else if (code == juce::KeyPress::upKey) change.y = 2.f;
                else if (code == juce::KeyPress::downKey) change.y = -2.f;
                else return false;
                if (key.getModifiers().isCtrlDown() && change.y != 0.f)
                    links[selected].roomDepth->setValueAsCompleteGesture(bound(*room.depth, room.depth->get() + change.y));
                else
                    moveRoom(Point(room.x->get(), room.y->get()) + change, false);
                return true;
            }
            if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
            {
                const auto step = code == juce::KeyPress::leftKey ? -2.0f : 2.0f;
                if (mode == AmpStudio::MicPlacement::front && key.getModifiers().isShiftDown())
                    links[selected].tilt->setValueAsCompleteGesture(std::clamp(editor.effect.micAngle(selected).get() + step, 0.0f, 60.0f));
                else
                    aim(editor.effect.micTarget(selected, editor.effect.cabinetShape()) + Point(step * 0.02f, 0), false, false);
                return true;
            }
            if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
            {
                const auto step = code == juce::KeyPress::upKey ? -1.0f : 1.0f;
                if (key.getModifiers().isCtrlDown())
                    aim(editor.effect.micTarget(selected, editor.effect.cabinetShape()) + Point(0, step * 0.04f), false, true);
                else
                {
                    const auto& distance = editor.effect.micDistance(selected);
                    links[selected].depth->setValueAsCompleteGesture(bound(distance, distance.get() + step));
                }
                return true;
            }
            return false;
        }

        void paint(juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat().reduced(1);
            if (!editor.meadow)
            {
                g.setGradientFill(juce::ColourGradient(background.brighter(0.12f), area.getTopLeft(), background.darker(0.55f),
                                                        area.getBottomRight(), false));
                g.fillRoundedRectangle(area, 5);
                g.setColour(grid);
                g.drawRoundedRectangle(area, 5, 1);
            }
            const auto displayColour = editor.meadow ? reverbLab::mint : accent;
            if (editor.effect.selectedCabinet() == 0)
            {
                if (editor.meadow)
                {
                    const auto head = editor.meadowEnclosure(editor.effect.effectiveModelIndex());
                    const auto scene = meadowSceneArea();
                    ampHardware::paintPreview(g, scene.reduced(35.f, 32.f).translated(0.f, -.1f * scene.getHeight()), head, true);
                }
                else
                {
                    g.setColour(secondary);
                    g.drawFittedText(tr("Cabinet bypass"), area.toNearestInt(), juce::Justification::centred, 1);
                }
                return;
            }
            const auto scene = camera();
            const auto cab = editor.effect.cabinetShape();
            const auto artwork = visualCabinet(cab);
            const auto model = editor.effect.effectiveModelIndex();
            const auto combo = editor.effect.isCombo();
            const auto cloth = juce::Colour(cab.finish);
            const auto box = [&](std::initializer_list<Point> points, juce::Colour colour) {
                juce::Path path;
                path.startNewSubPath(*points.begin());
                for (auto p = points.begin() + 1; p != points.end(); ++p) path.lineTo(*p);
                path.closeSubPath();
                g.setColour(colour);
                g.fillPath(path);
                g.setColour(colour.brighter(0.30f));
                g.strokePath(path, juce::PathStrokeType(0.8f));
            };
            const auto p = [&](float x, float y, float z = 0) { return scene.project(x, y, z); };
            const auto d = -cab.depth();
            const auto w = cab.width();
            const auto h = cab.height();
            g.setColour(editor.meadow ? displayColour.withAlpha(0.14f) : grid.withAlpha(0.42f));
            for (int i = -4; i <= 4; ++i)
            {
                const auto x = i * 0.42f;
                g.drawLine(juce::Line<float>(p(x, h + 0.09f, d), p(x, h + 0.09f, 2.6f)), 0.6f);
            }
            for (int i = 0; i <= 8; ++i)
            {
                const auto z = d + i * 0.42f;
                g.drawLine(juce::Line<float>(p(-1.68f, h + 0.09f, z), p(1.68f, h + 0.09f, z)), 0.6f);
            }
            if (editor.meadow)
            {
                const juce::Graphics::ScopedSaveState clip(g);
                const auto preview = meadowSceneArea().toNearestInt().expanded(Grid::padding, 0).withY(0)
                    .withBottom(getLocalBounds().getBottom());
                g.reduceClipRegion(getLocalBounds().getIntersection(preview));
                const auto enclosure = AmpStudio::hasComboArtwork(model, editor.effect.selectedCabinet())
                    ? editor.meadowEnclosure(model) : ampHardware::speakerEnclosure(artwork);
                const auto& dimensions = enclosure.cabinet.enclosure;
                const auto project = [&](ampHardware::Vertex point) {
                    return p(point.x * (2.f * w / dimensions.widthCm), point.y * (2.f * h / dimensions.heightCm),
                             point.z * (cab.depth() / dimensions.depthCm));
                };
                ampHardware::paintEnclosure(g, enclosure, project, yaw, true);
                if (const auto head = separateHead())
                    ampHardware::paintEnclosure(g, *head, [&](ampHardware::Vertex point) {
                        return project(onCabinet(point, head->cabinet.enclosure, dimensions));
                    }, yaw, true);
            }
            else
            {
                box({p(-w, -h, d), p(w, -h, d), p(w, -h), p(-w, -h)}, cloth.darker(.70f));
                box({p(-w, -h, d), p(-w, -h), p(-w, h), p(-w, h, d)}, cloth.darker(1.4f));
                box({p(-w, -h), p(w, -h), p(w, h), p(-w, h)}, cloth.darker(.65f));
                const juce::Graphics::ScopedSaveState save(g);
                g.addTransform({scene.x.x, 0, scene.origin.x, scene.x.y, scene.verticalScale, scene.origin.y});
                const auto cabinet = juce::Rectangle<float>(-w, -h, 2 * w, 2 * h).reduced(0.055f);
                g.setColour(juce::Colour(0xff101217));
                g.fillRoundedRectangle(cabinet, 0.045f);
                auto baffle = cabinet.reduced(0.041f);
                g.setColour(cloth.withMultipliedBrightness(0.90f));
                g.drawRoundedRectangle(baffle.expanded(0.014f), 0.025f, 0.014f);
                if (combo)
                {
                    const auto panel = baffle.removeFromTop(0.15f);
                    g.setGradientFill({cloth.brighter(0.20f), panel.getTopLeft(), cloth.darker(0.50f), panel.getBottomLeft(), false});
                    g.fillRect(panel);
                    g.setColour(juce::Colour(0xff19191c));
                    for (int i = 1; i <= 7; ++i)
                        g.fillEllipse(juce::Rectangle<float>(0.07f, 0.07f).withCentre(
                            {panel.getX() + panel.getWidth() * i / 8.0f, panel.getCentreY()}));
                }
                g.setGradientFill({cloth.darker(0.42f), baffle.getTopLeft(), cloth.darker(1.35f), baffle.getBottomRight(), false});
                g.fillRect(baffle);
                g.setColour(juce::Colours::black.withAlpha(0.21f));
                for (auto y = baffle.getY() + 0.013f; y < baffle.getBottom(); y += 0.027f)
                    g.drawLine(baffle.getX(), y, baffle.getRight(), y, 0.006f);
                for (int c = 0; c < cab.speakers; ++c)
                    drawCabinetCone(g, cab.cone(c, combo), cab.radius());
            }
            const auto active = micEnabled(selected) ? selected : 1 - selected;
            std::array<size_t, 2> order {1 - active, active};
            const auto tintFor = [&](size_t index) {
                return editor.meadow && index == active ? juce::Colour(0xffffd34f)
                    : index == 0 ? displayColour : juce::Colour(0xffffb779);
            };
            if (editor.meadow && micEnabled(0) && micEnabled(1) &&
                micDepth(scene, order[0]) > micDepth(scene, order[1]))
                std::swap(order[0], order[1]);

            std::vector<MicFace> faces;
            for (const auto index : order)
            {
                if (!micEnabled(index)) continue;
                const auto line = micLine(scene, index);
                const auto highlighted = editor.meadow && index == active;
                const auto tint = tintFor(index);
                const auto inRoom = editor.effect.placementOf(index) == AmpStudio::MicPlacement::corner;
                if (!inRoom || editor.meadow)
                {
                    const auto aimed = inRoom ? Point{} : editor.effect.micTarget(index, cab);
                    const auto point = scene.grillePoint(aimed);
                    g.setColour(tint.withAlpha(highlighted ? 1.f : 0.62f));
                    g.drawDashedLine({point, line.getStart()}, dash.data(), static_cast<int>(dash.size()), highlighted ? 1.7f : 1.f);
                    const auto size = editor.meadow ? 9.f : 7.f;
                    if (!inRoom)
                        g.drawEllipse(juce::Rectangle<float>(size, size).withCentre(point), highlighted ? 1.6f : 1.2f);
                }
                drawMicCable(g, line, index);
                if (editor.meadow)
                    appendMicMesh(faces, scene, line, index, tint, highlighted);
                else
                {
                    drawClassicMic(g, scene, line, index);
                    drawMicTag(g, line, index, tint, index == selected);
                }
            }

            if (editor.meadow)
            {
                paintMicMeshes(g, faces);
                for (const auto index : order)
                    if (micEnabled(index))
                        drawMicTag(g, micLine(scene, index), index, tintFor(index), index == active);
            }
        }

    private:
        enum class Gesture { none, orbit, placement, face, tilt, distance, roomPlane, roomDepth };
        static constexpr float centimetresPerUnit = 30.0f;
        static constexpr std::array dash {4.0f, 3.0f};

        struct Camera
        {
            Point origin, x, z;
            float scale, verticalScale, perspective = 0.f;
            float grilleSlope = 0.f, grilleOffset = 0.f;

            float grilleDepth(float down) const { return grilleOffset + down * grilleSlope; }

            Point grillePoint(Point point) const { return project(point.x, point.y, grilleDepth(point.y)); }

            Point grillePosition(Point pixel) const
            {
                pixel -= origin;
                const auto down = Point(0.f, verticalScale) + (z + pixel * perspective) * grilleSlope;
                const auto offset = pixel * (1.f - grilleOffset * perspective) - z * grilleOffset;
                const auto determinant = x.x * down.y - x.y * down.x;
                return {(offset.x * down.y - offset.y * down.x) / determinant,
                        (x.x * offset.y - x.y * offset.x) / determinant};
            }

            Point project(float across, float down, float depth) const
            {
                const auto magnification = 1.f / (1.f - depth * perspective);
                return origin + (x * across + z * depth + Point(0, down * verticalScale)) * magnification;
            }
        };

        std::optional<ampHardware::Enclosure> separateHead() const
        {
            const auto model = editor.effect.effectiveModelIndex();
            if (AmpStudio::hasComboArtwork(model, editor.effect.selectedCabinet())) return {};
            auto head = editor.meadowEnclosure(model);
            // Tweed Bass can also be paired with a separate cabinet. Draw its amp chassis only.
            if (head.cabinet.enclosure.speakers > 0)
            {
                auto& dimensions = head.cabinet.enclosure;
                dimensions.speakers = 0;
                dimensions.heightCm = head.model->faceHeight * 2.f;
                head.cabinet.controlsCm = 0.f;
            }
            return head;
        }

        static ampHardware::Vertex onCabinet(ampHardware::Vertex point, const CabinetShape& head, const CabinetShape& cabinet)
        {
            point.y -= (cabinet.heightCm + head.heightCm) * .5f;
            point.z -= (cabinet.depthCm - head.depthCm) * .5f;
            return point;
        }

        juce::Rectangle<float> meadowSceneArea() const
        {
            return getLocalBounds().withTrimmedTop(reverbLab::selectorSize + Grid::padding)
                .reduced(meadowTileGridWidth + Grid::padding + 7, 0).toFloat();
        }

        Camera camera() const
        {
            const auto shape = editor.effect.cabinetShape();
            const auto sine = std::sin(yaw), cosine = std::cos(yaw);
            const auto x = Point(cosine, (editor.meadow ? -.18f : -.26f) * sine);
            const auto z = Point(sine, (editor.meadow ? .26f : .37f) * cosine);
            const auto w = shape.width(), h = shape.height(), depth = shape.depth();
            // Fit the cabinet and the longest microphone at the full 60 cm distance.
            constexpr auto reach = (60.0f + 16.0f) / centimetresPerUnit;
            const auto min = Point(-w * x.x - depth * z.x, -h + w * x.y - depth * z.y);
            const auto max = Point(w * x.x + reach, h - w * x.y + reach * z.y);
            if (editor.meadow)
            {
                const auto dimensions = visualCabinet(shape).enclosure;
                const auto across = x * (dimensions.widthCm / shape.widthCm);
                const auto vertical = dimensions.heightCm / shape.heightCm;
                const auto into = z * (dimensions.depthCm / shape.depthCm);
                constexpr float perspective = .07f;
                const auto unit = Camera{{}, across, into, 1.f, vertical, perspective};
                juce::Rectangle<float> enclosure;
                for (const auto side : {-w, w})
                    for (const auto edge : {-h, h})
                        for (const auto front : {-depth, 0.f})
                        {
                            const auto corner = unit.project(side, edge, front);
                            enclosure = enclosure.getUnion({corner.x, corner.y, .001f, .001f});
                        }
                if (const auto head = separateHead())
                {
                    const auto& outline = head->cabinet.enclosure;
                    for (const auto side : {-outline.widthCm * .5f, outline.widthCm * .5f})
                        for (const auto edge : {-outline.heightCm * .5f, outline.heightCm * .5f})
                            for (const auto front : {-outline.depthCm, 0.f})
                            {
                                const auto point = onCabinet({side, edge, front}, outline, dimensions);
                                const auto corner = unit.project(point.x * (w * 2.f / dimensions.widthCm),
                                    point.y * (h * 2.f / dimensions.heightCm), point.z * (depth / dimensions.depthCm));
                                enclosure = enclosure.getUnion({corner.x, corner.y, .001f, .001f});
                            }
                }
                const auto usable = meadowSceneArea();
                const auto centred = enclosure.getCentre();
                // Leave room for the mic bodies, labels and cable at the edges of the scene.
                const auto combo = editor.effect.isCombo();
                const auto fit = std::max(1.f, std::min({usable.getWidth() / (enclosure.getWidth() + (combo ? 1.9f : 1.65f)),
                    usable.getHeight() / (enclosure.getHeight() + (combo ? .85f : 1.45f)), combo ? 135.f : 105.f}));
                const auto limit = std::min((usable.getWidth() - 2 * Grid::padding) / enclosure.getWidth(),
                                            (usable.getHeight() - 2 * Grid::padding) / enclosure.getHeight());
                const auto normalScale = std::min(fit * 1.35f, limit * .91f);
                const auto fittedScale = std::min(fit * 1.65f, limit);
                const auto scale = zoomStep <= 0 ? normalScale * (1.f + zoomStep * .1f)
                    : zoomStep <= 5 ? juce::jmap(static_cast<float>(zoomStep) / 5.f, normalScale, fittedScale)
                                    : fittedScale * (1.f + .25f * (zoomStep - 5) / 3.f);
                // Reserve room below the rig for the title and floor grid.
                auto center = usable.getCentre().translated(0.f, -.1f * usable.getHeight());
                if (zoomStep > 5)
                {
                    const auto halfHeight = enclosure.getHeight() * scale * .5f;
                    const auto topInset = static_cast<float>(Grid::padding);
                    const auto bottomLimit = getHeight() - topInset;
                    if (2.f * halfHeight <= bottomLimit - topInset)
                        center.y = std::clamp(center.y, topInset + halfHeight, bottomLimit - halfHeight);
                    else
                        center.y = std::max(center.y, getHeight() * .5f);
                }
                const auto model = editor.effect.effectiveModelIndex();
                const auto tilt = AmpStudio::hasComboArtwork(model, editor.effect.selectedCabinet())
                    ? std::tan(juce::degreesToRadians(ampHardware::models[model].baffleTilt)) : 0.f;
                const auto slope = tilt * vertical * shape.depth() / dimensions.depthCm;
                return {center - centred * scale, across * scale, into * scale, scale, vertical * scale, perspective,
                        slope, -h * slope - .2f * shape.depth() / dimensions.depthCm};
            }
            const auto usable = getLocalBounds().toFloat().reduced(20, 12).withTrimmedBottom(20);
            const auto scale = std::max(1.0f, std::min({usable.getWidth() / (max.x - min.x),
                                                       usable.getHeight() / (max.y - min.y), 85.0f}));
            return {usable.getCentre() - (max + min) * (0.5f * scale), x * scale, z * scale, scale, scale};
        }

        ampHardware::Cabinet visualCabinet(const CabinetShape& shape) const
        {
            const auto model = editor.effect.effectiveModelIndex();
            return AmpStudio::visualCabinet(shape, model, editor.effect.selectedCabinet(model));
        }

        bool micEnabled(size_t index) const
        {
            if (index == 1) return editor.effect.secondMic->get();
            return !editor.meadow || editor.effect.firstMic->get();
        }

        bool selectAvailableMic()
        {
            if (!micEnabled(selected) && micEnabled(1 - selected)) selected = 1 - selected;
            return micEnabled(selected);
        }

        static Point faceDelta(const Camera& scene, Point pixel)
        {
            const auto x = pixel.x / scene.x.x;
            return {x, (pixel.y - x * scene.x.y) / scene.verticalScale};
        }

        static float depthDelta(const Camera& scene, Point pixels, Point origin, float distance, float baseDepth = 0.f)
        {
            const auto depth = distance / centimetresPerUnit + baseDepth;
            const auto direction = scene.project(origin.x, origin.y, depth + 1.f) - scene.project(origin.x, origin.y, depth);
            const auto magnitude = direction.getDistanceSquaredFromOrigin();
            return magnitude > 1.f ? direction.getDotProduct(pixels) / magnitude : -pixels.y / scene.scale;
        }

        static float bound(const juce::AudioParameterFloat& parameter, float value)
        {
            const auto& range = parameter.getNormalisableRange();
            return std::clamp(value, range.start, range.end);
        }

        void aim(Point point, bool dragging, bool moveY)
        {
            const auto shape = editor.effect.cabinetShape();
            const auto from = editor.effect.micOrigin(selected, shape);
            const auto apply = [dragging](juce::ParameterAttachment& control, float value) {
                if (dragging) control.setValueAsPartOfGesture(value);
                else control.setValueAsCompleteGesture(value);
            };
            apply(*links[selected].x, AmpStudio::aimOffset(point.x, from.x, shape.width()));
            if (moveY) apply(*links[selected].y, AmpStudio::aimOffset(point.y, from.y, shape.height()));
        }

        void moveRoom(Point position, bool dragging)
        {
            auto& control = links[selected];
            const auto& room = editor.effect.roomMic[selected];
            const auto x = bound(*room.x, position.x), y = bound(*room.y, position.y);
            if (dragging)
            {
                control.roomX->setValueAsPartOfGesture(x);
                control.roomY->setValueAsPartOfGesture(y);
            }
            else
            {
                control.roomX->setValueAsCompleteGesture(x);
                control.roomY->setValueAsCompleteGesture(y);
            }
        }

        static juce::Rectangle<float> micTag(juce::Line<float> line)
        {
            return juce::Rectangle<float>(18, 18).withCentre(line.getEnd() + Point(9, -12));
        }

        juce::Rectangle<float> visibleMicTag(juce::Line<float> line) const
        {
            const auto tag = micTag(line);
            if (!editor.meadow) return tag;
            auto area = getLocalBounds().toFloat().withTrimmedTop(24.f).reduced(10.f);
            const auto center = tag.getCentre();
            return tag.withCentre({std::clamp(center.x, area.getX(), area.getRight()),
                                   std::clamp(center.y, area.getY(), area.getBottom())});
        }

        struct MicBody { float length, grille, diameter; };

        MicBody micBody(size_t index) const
        {
            constexpr std::array profiles {MicBody{16, 4, 3.5f}, MicBody{16, 4, 3.2f}, MicBody{16, 6, 5},
                                          MicBody{13, 5, 5}, MicBody{16, 6, 2.6f}, MicBody{15, 3, 3.8f}};
            return profiles[static_cast<size_t>(editor.effect.micModel(index).getIndex())];
        }

        using MicVertex = ampHardware::Vertex;

        static MicVertex cross(MicVertex a, MicVertex b)
        {
            return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
        }

        static float dot(MicVertex a, MicVertex b)
        {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        }

        static MicVertex normalized(MicVertex point)
        {
            const auto length = std::sqrt(dot(point, point));
            return length > .0001f ? MicVertex{point.x / length, point.y / length, point.z / length} : MicVertex{0, 0, 1};
        }

        MicVertex micPosition(const Camera& scene, size_t index) const
        {
            if (editor.effect.placementOf(index) == AmpStudio::MicPlacement::corner)
            {
                const auto& mic = editor.effect.roomMic[index];
                return {mic.x->get() / centimetresPerUnit, -mic.y->get() / centimetresPerUnit, mic.depth->get() / centimetresPerUnit};
            }

            const auto aimed = editor.effect.micTarget(index, editor.effect.cabinetShape());
            return {aimed.x, aimed.y, editor.effect.micDistance(index).get() / centimetresPerUnit + scene.grilleDepth(aimed.y)};
        }

        MicVertex micAxis(MicVertex tip, size_t index) const
        {
            switch (editor.effect.placementOf(index))
            {
                case AmpStudio::MicPlacement::overhead: return {0, -1, 0};
                case AmpStudio::MicPlacement::corner: return normalized(tip);
                case AmpStudio::MicPlacement::front: break;
            }
            const auto angle = juce::degreesToRadians(editor.effect.micAngle(index).get());
            return {std::sin(angle), 0, std::cos(angle)};
        }

        juce::Line<float> micLine(const Camera& scene, size_t index) const
        {
            const auto length = micBody(index).length / centimetresPerUnit;
            if (editor.effect.placementOf(index) == AmpStudio::MicPlacement::corner)
                return roomMicLine(scene, index, length);

            const auto tip = micPosition(scene, index);
            const auto axis = micAxis(tip, index);
            return {scene.project(tip.x, tip.y, tip.z),
                    scene.project(tip.x + axis.x * length, tip.y + axis.y * length, tip.z + axis.z * length)};
        }

        juce::Line<float> roomMicLine(const Camera& scene, size_t index, float length) const
        {
            const auto position = micPosition(scene, index);
            const auto axis = micAxis(position, index);
            const auto tip = scene.project(position.x, position.y, position.z);
            auto body = scene.project(position.x + axis.x * length, position.y + axis.y * length, position.z + axis.z * length) - tip;

            // A mic aimed toward the camera still needs a visible body and a grab point.
            const auto minimum = std::clamp(scene.scale * length * 0.65f, 20.f, 44.f);
            if (body.getDistanceFromOrigin() < minimum)
            {
                const auto angle = std::atan2(body.y, body.x);
                const auto side = tip.x < scene.origin.x ? -1.f : 1.f;
                const auto outward = Point(side * .80f, -.60f);
                const auto weight = std::clamp(body.getDistanceFromOrigin() / minimum, 0.f, 1.f);
                const auto direction = outward * (1.f - weight) + Point(std::cos(angle), std::sin(angle)) * weight;
                const auto size = direction.getDistanceFromOrigin();
                body = (size > .05f ? direction / size : outward) * minimum;
            }

            auto line = juce::Line<float>(tip, tip + body);
            const auto safe = getLocalBounds().toFloat().withTrimmedTop(30.f).reduced(19.f, 16.f)
                .withTrimmedBottom(14.f);
            const auto fit = [&](float a, float b, float low, float high) {
                if (std::min(a, b) < low) return low - std::min(a, b);
                return std::min(0.f, high - std::max(a, b));
            };
            const auto end = line.getEnd();
            const auto shift = Point(fit(tip.x, end.x, safe.getX(), safe.getRight()),
                                     fit(tip.y, end.y, safe.getY(), safe.getBottom()));
            return {tip + shift, end + shift};
        }

        float micDepth(const Camera& scene, size_t index) const
        {
            const auto tip = micPosition(scene, index);
            return tip.z + micAxis(tip, index).z * micBody(index).length / (2 * centimetresPerUnit);
        }

        struct MicFace
        {
            juce::Path outline;
            juce::Colour colour, edge;
            float depth, edgeWidth;
            bool grille;
        };

        void appendMicMesh(std::vector<MicFace>& faces, const Camera& scene, juce::Line<float> line, size_t index,
                           juce::Colour tint, bool highlighted) const
        {
            const auto dimensions = micBody(index);
            const auto length = dimensions.length / centimetresPerUnit;
            const auto radius = dimensions.diameter / (2 * centimetresPerUnit);
            const auto grille = dimensions.grille / dimensions.length;
            const auto profile = editor.effect.micModel(index).getIndex();
            const auto tip = micPosition(scene, index);
            const auto axis = micAxis(tip, index);
            const auto right = normalized(cross(axis, std::abs(axis.y) > .85f ? MicVertex{0, 0, 1} : MicVertex{0, 1, 0}));
            const auto up = cross(axis, right);
            const auto centerAt = [&](float t) {
                return MicVertex{tip.x + axis.x * length * t, tip.y + axis.y * length * t, tip.z + axis.z * length * t};
            };
            const auto project = [&scene](MicVertex p) { return scene.project(p.x, p.y, p.z); };
            const auto tipScreen = project(tip);
            const auto tailScreen = project(centerAt(1.f));
            const auto room = editor.effect.placementOf(index) == AmpStudio::MicPlacement::corner;
            const auto widthScale = room ? std::min(1.f, 15.f / (scene.scale * 2.f * radius)) : 1.f;
            const auto vertex = [&](float t, float width, MicVertex normal) {
                auto position = centerAt(t);
                position.x += normal.x * radius * width * widthScale;
                position.y += normal.y * radius * width * widthScale;
                position.z += normal.z * radius * width * widthScale;
                const auto shift = (line.getStart() - tipScreen) * (1.f - t) + (line.getEnd() - tailScreen) * t;
                return std::pair{project(position) + shift, position.z};
            };

            struct Ring { float t, radius; };
            const std::array rings {Ring{0, .48f}, Ring{.045f, .81f}, Ring{.12f, 1.f}, Ring{grille, .96f},
                Ring{grille + .025f, .93f}, Ring{grille + .055f, .76f}, Ring{.86f, .68f},
                Ring{.93f, .54f}, Ring{.98f, .51f}, Ring{1, .42f}};
            constexpr int sides = 16;
            std::array<MicVertex, sides> normals;
            for (int side = 0; side < sides; ++side)
            {
                const auto theta = juce::MathConstants<float>::twoPi * static_cast<float>(side) / sides;
                const auto c = std::cos(theta), sn = std::sin(theta);
                normals[static_cast<size_t>(side)] = {right.x * c + up.x * sn, right.y * c + up.y * sn, right.z * c + up.z * sn};
            }
            std::array<std::array<std::pair<Point, float>, sides>, std::tuple_size_v<decltype(rings)>> vertices;
            for (size_t row = 0; row < rings.size(); ++row)
                for (size_t side = 0; side < normals.size(); ++side)
                    vertices[row][side] = vertex(rings[row].t, rings[row].radius, normals[side]);

            faces.reserve(faces.size() + (rings.size() - 1) * sides + 2);
            const auto edge = highlighted ? tint : juce::Colour(0xff12171b);
            const auto edgeWidth = highlighted ? 1.9f : .9f;
            const auto mesh = juce::Colour(profile == 1 ? 0xff8e969e : 0xffb9bbc0);
            const auto housing = juce::Colour(profile == 2 ? 0xffaf9478 : 0xff656e79);
            const auto light = normalized({-.65f, -.78f, .85f});
            for (size_t row = 0; row + 1 < rings.size(); ++row)
                for (size_t side = 0; side < normals.size(); ++side)
                {
                    const auto next = (side + 1) % normals.size();
                    const auto a = vertices[row][side], b = vertices[row][next];
                    const auto c = vertices[row + 1][next], d = vertices[row + 1][side];
                    juce::Path face;
                    face.startNewSubPath(a.first);
                    face.lineTo(b.first);
                    face.lineTo(c.first);
                    face.lineTo(d.first);
                    face.closeSubPath();
                    const bool isGrille = row < 3;
                    const auto colour = isGrille ? mesh : row == 3 || row == 4 ? mesh.brighter(.25f) :
                        row >= 7 ? juce::Colour(0xff242a31) : housing;
                    const auto diffuse = .53f + .64f * std::max(0.f, .5f * (dot(normals[side], light) + dot(normals[next], light)));
                    faces.push_back({std::move(face), colour.withMultipliedBrightness(diffuse), edge,
                                     (a.second + b.second + c.second + d.second) * .25f, edgeWidth, isGrille});
                }
            for (auto row : {size_t{0}, rings.size() - 1})
            {
                juce::Path cap;
                cap.startNewSubPath(vertices[row][0].first);
                for (size_t side = 1; side < normals.size(); ++side) cap.lineTo(vertices[row][side].first);
                cap.closeSubPath();
                faces.push_back({std::move(cap), row == 0 ? mesh.darker(.3f) : juce::Colour(0xff161a20), edge,
                                 centerAt(rings[row].t).z, edgeWidth, row == 0});
            }
        }

        static void paintMicMeshes(juce::Graphics& g, std::vector<MicFace>& faces)
        {
            // Paint both microphones back to front so a selected mic can be occluded.
            std::stable_sort(faces.begin(), faces.end(), [](const auto& a, const auto& b) { return a.depth < b.depth; });
            for (const auto& face : faces)
            {
                g.setColour(face.edge);
                g.strokePath(face.outline, juce::PathStrokeType(face.edgeWidth));
            }
            for (const auto& face : faces)
            {
                g.setColour(face.colour);
                g.fillPath(face.outline);
                g.strokePath(face.outline, juce::PathStrokeType(.55f));
                if (!face.grille || face.outline.getBounds().getWidth() < 2.f) continue;
                juce::Graphics::ScopedSaveState clip(g);
                g.reduceClipRegion(face.outline);
                const auto bounds = face.outline.getBounds();
                g.setColour(juce::Colour(0x75404750));
                for (auto y = bounds.getY() + 1.3f; y < bounds.getBottom(); y += 2.4f)
                    for (auto x = bounds.getX() + 1.3f; x < bounds.getRight(); x += 2.4f)
                        g.fillEllipse(x, y, 1.f, 1.f);
            }
        }

        void drawMicCable(juce::Graphics& g, juce::Line<float> line, size_t index) const
        {
            const auto direction = (line.getEnd() - line.getStart()) / std::max(1.0f, line.getLength());
            g.setColour(juce::Colour(0xff101216));
            juce::Path cable;
            cable.startNewSubPath(line.getEnd());
            if (editor.effect.placementOf(index) == AmpStudio::MicPlacement::overhead)
                cable.lineTo(line.getEnd().translated(0, -24));
            else
                cable.cubicTo(line.getEnd() + direction * 9, line.getEnd() + Point(11, 10), line.getEnd() + Point(12, 23));
            g.strokePath(cable, juce::PathStrokeType(1.8f));
        }

        void drawClassicMic(juce::Graphics& g, const Camera& scene, juce::Line<float> line, size_t index) const
        {
            const auto direction = (line.getEnd() - line.getStart()) / std::max(1.0f, line.getLength());
            const auto dimensions = micBody(index);
            const auto grilleLength = line.getLength() * dimensions.grille / dimensions.length;
            const auto diameter = scene.scale * dimensions.diameter / centimetresPerUnit;
            const auto capsule = line.getStart() + direction * grilleLength;
            const auto profile = editor.effect.micModel(index).getIndex();
            g.setColour(juce::Colour(0xff15191f));
            g.drawLine(line, diameter * .86f + 1.f);
            g.setColour(juce::Colour(profile == 2 ? 0xffaf9478 : 0xff656e79));
            g.drawLine(line, diameter * .78f);
            g.setColour(juce::Colour(profile == 1 ? 0xff8e969e : 0xffb9bbc0));
            g.drawLine({line.getStart(), capsule}, diameter);
            const auto normal = Point(-direction.y, direction.x) * (diameter * .4f);
            g.setColour(juce::Colour(0xff454b53));
            for (int i = 1; i < 5; ++i)
            {
                const auto point = line.getStart() + direction * (i * grilleLength / 5.f);
                g.drawLine({point - normal, point + normal}, .8f);
            }
        }

        void drawMicTag(juce::Graphics& g, juce::Line<float> line, size_t index, juce::Colour tint, bool highlighted) const
        {
            const auto tag = visibleMicTag(line);
            g.setColour(juce::Colour(0xff181c22));
            g.fillEllipse(tag);
            g.setColour(tint);
            g.drawEllipse(tag, highlighted ? 1.6f : 0.8f);
            g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawText(juce::String(static_cast<int>(index) + 1), tag.toNearestInt(), juce::Justification::centred);
        }

        void finishDrag()
        {
            auto& control = links[selected];
            if (gesture == Gesture::placement) { control.x->endGesture(); control.depth->endGesture(); }
            if (gesture == Gesture::face) { control.x->endGesture(); control.y->endGesture(); }
            if (gesture == Gesture::distance) control.depth->endGesture();
            if (gesture == Gesture::roomPlane) { control.roomX->endGesture(); control.roomY->endGesture(); }
            if (gesture == Gesture::roomDepth) control.roomDepth->endGesture();
            if (gesture == Gesture::tilt) control.tilt->endGesture();
            gesture = Gesture::none;
        }

        AmpStudioEditor& editor;
        instrumentPanel::SwitchButton positions;
        int zoomStep = 0;
        std::array<std::unique_ptr<juce::ParameterAttachment>, 2> placementChanges;
        struct MicLinks { std::unique_ptr<juce::ParameterAttachment> x, y, depth, tilt, roomX, roomY, roomDepth; };
        std::array<MicLinks, 2> links;
        std::unique_ptr<juce::ParameterAttachment> originalPositionChange;
        Point down, initialTarget, initialRoom;
        size_t selected = 0;
        float yaw = editor.meadow ? .33f : .48f, initialYaw = 0, initialDistance = 0, initialTilt = 0;
        Gesture gesture = Gesture::none;
    };

    void refreshRig()
    {
        if (meadow)
        {
            refreshMeadowControls();
            return;
        }
        const auto combo = effect.isCombo();
        cabinet.show(!combo);
        speakerLabel.setVisible(combo);
        speaker.setVisible(combo);
        speaker.setText(effect.comboSpeaker(), juce::dontSendNotification);
        speaker.setTooltip(speaker.getText());
        chorus.show(effect.isStereoJazz());
        load.setVisible(!combo);
        irName.setVisible(!combo);
        juce::String loaded;
        if (effect.cabinet->getIndex() == AmpStudio::customChoice)
        {
            loaded = effect.customName();
            if (loaded.isEmpty()) loaded = tr("Choose a cabinet impulse response");
        }
        irName.setText(loaded, juce::dontSendNotification);
        irName.setTooltip(loaded);
        placement.setEnabled(effect.selectedCabinet() != 0);
        placement.repaint();
    }

    void chooseIR()
    {
        if (chooser || effect.isCombo()) return;
        chooser = std::make_unique<juce::FileChooser>(tr("Choose a cabinet impulse response"),
                                                     userWorkspace::folder(userWorkspace::impulseResponses), "*.wav",
                                                     true, false, getTopLevelComponent());
        if (meadow) refreshMeadowControls();
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<AmpStudioEditor>(this)](const juce::FileChooser& picker) {
                if (!safe) return;
                const auto file = picker.getResult();
                safe->chooser.reset();
                if (file == juce::File{} || safe->effect.isCombo())
                {
                    if (safe->meadow) safe->refreshMeadowControls();
                    return;
                }
                const auto error = safe->effect.loadCustomIR(file);
                if (safe->meadow || error.isEmpty()) safe->refreshRig();
                if (error.isNotEmpty())
                {
                    if (safe->meadow) safe->showPresetResult(tr(error));
                    else safe->irName.setText(tr(error), juce::dontSendNotification);
                }
            });
    }


    struct MeadowMic
    {
        instrumentPanel::SwitchButton model;
        juce::StringArray profiles;
        juce::Label caption, levelCaption, panCaption;
        ValueHintSlider level, pan;
        std::unique_ptr<juce::SliderParameterAttachment> levelAttachment, panAttachment;
    };

    AmpStudio& effect;
    const bool meadow;
    juce::MemoryBlock openingRig;
    reverbLab::HardwareLook footerLook;
    std::array<HeaderButton*, 2> meadowBanks {};
    HeaderButton* meadowMatch = nullptr;
    std::array<MeadowButton, cabinetGroups.size()> cabTabs;
    ButtonArray cabChoices, meadowStereoTypes;
    instrumentPanel::SwitchButton meadowRoom;
    std::array<MeadowMic, 2> meadowMics;
    std::vector<std::unique_ptr<juce::ParameterAttachment>> meadowChanges;
    juce::Label roomCaption;
    int cabGroup = 0, lastCabinetChoice = -1;
    bool changingMeadowControls = false;
    Grid rig {"Cabinet"}, mic {"Microphone placement"};
    Choice cabinet, chorus, microphone, profile, secondProfile, room;
    Placement placement;
    juce::Label speakerLabel, speaker, irName, micHelp, blendLabel, roomLabel;
    ValueHintSlider blend, roomMix;
    juce::TextButton load, presets;
    instrumentPanel::SwitchButton openPreset, savePreset, cancel, use;
    juce::TextButton* meadowPresets = nullptr;
    juce::Label presetStatus;
    PluginValueButton factoryRig;
    std::array<juce::TextButton, 2> rigButtons;
    juce::ToggleButton match, useSecond;
    std::array<juce::MemoryBlock, 2> rigStates;
    std::array<int, 2> rigChoices {};
    size_t activeRig = 0;
    std::unique_ptr<juce::ParameterAttachment> modelChange, cabinetChange, profileChange, secondChange,
                                               extensionChange, bassExtensionChange, vintageExtensionChange, meadowExtensionChange, expandedExtensionChange;
    std::unique_ptr<juce::ButtonParameterAttachment> secondToggle;
    std::unique_ptr<juce::SliderParameterAttachment> blendChange, roomMixChange;
    std::unique_ptr<juce::DialogWindow> presetWindow;
    std::unique_ptr<SoundPresetBrowser> meadowBrowser;
    juce::File meadowPresetFile;
    std::unique_ptr<juce::FileChooser> chooser, presetChooser;
    juce::TooltipWindow tips {this, 550};
};
}
