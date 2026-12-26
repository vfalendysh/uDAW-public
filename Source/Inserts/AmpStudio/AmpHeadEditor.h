#pragma once

#include "AmpHead.h"

namespace studio
{
class AmpHeadEditor : public juce::AudioProcessorEditor, private juce::ScrollBar::Listener, public juce::DragAndDropContainer, public juce::DragAndDropTarget
{
public:
    explicit AmpHeadEditor(AmpHead& amp, bool studioModel = false, juce::AudioParameterChoice* extension = nullptr,
                           juce::AudioParameterChoice* bassExtension = nullptr, juce::File favoritesFile = {},
                           juce::AudioParameterChoice* vintageExtension = nullptr, const char* meadowName = nullptr,
                           juce::AudioParameterChoice* meadowExtension = nullptr, juce::AudioParameterChoice* expandedExtension = nullptr)
        : AudioProcessorEditor(amp),
          header(meadowName ? meadowName : studioModel ? "Amp Studio" : amp.usesCollection() ? AmpHead::collectionName : "Amp Head",
                 studioModel ? "Choose a head or combo, then place a microphone in front of its speakers."
                             : "Shape your guitar tone before the Cabinet IR Loader.", TrackBadge::amplifier, 0),
          collection(amp.usesCollection()), studio(studioModel), meadow(meadowName != nullptr),
          favoriteFile(std::move(favoritesFile))
    {
        if (meadow)
        {
            header.useInstrumentHeader();
            header.setInstrumentSubtitle(tr(studio ? "Guitar and bass amp, cabinet and microphones" :
                                                     "Shape your guitar tone before the Cabinet IR Loader."));
        }
        addAndMakeVisible(header);
        auto& choice = amp.ampModel();
        const auto refreshModel = [this, &amp](float) { selectModel(amp.effectiveModelIndex()); };
        selection = std::make_unique<juce::ParameterAttachment>(choice, refreshModel);
        const auto addModel = [&](int i, const juce::String& name, const juce::String& detail, std::function<void()> select) {
            auto icon = std::make_unique<ModelIcon>(*this, i, styleForModel(static_cast<size_t>(i)), name);
            icon->setComponentID("amp-model-" + juce::String(i));
            if (detail.isNotEmpty())
            {
                icon->setDescription(detail);
                icon->setTooltip(name + "\n" + detail);
            }
            icon->onClick = std::move(select);
            addAndMakeVisible(*icon);
            models.push_back(std::move(icon));
        };
        for (int i = 0; i < choice.choices.size(); ++i)
            addModel(i, choice.choices[i], {}, [this, i] {
                selection->setValueAsCompleteGesture(static_cast<float>(i));
                if (extensionSelection) extensionSelection->setValueAsCompleteGesture(0);
                if (bassSelection) bassSelection->setValueAsCompleteGesture(0);
                if (vintageSelection) vintageSelection->setValueAsCompleteGesture(0);
                if (expandedSelection) expandedSelection->setValueAsCompleteGesture(0);
                if (meadowSelection) meadowSelection->setValueAsCompleteGesture(0);
            });
        if (expandedExtension) expandedSelection = std::make_unique<juce::ParameterAttachment>(*expandedExtension, refreshModel);
        if (meadowExtension) meadowSelection = std::make_unique<juce::ParameterAttachment>(*meadowExtension, refreshModel);
        if (vintageExtension) vintageSelection = std::make_unique<juce::ParameterAttachment>(*vintageExtension, refreshModel);
        if (bassExtension) bassSelection = std::make_unique<juce::ParameterAttachment>(*bassExtension, refreshModel);
        if (extension)
        {
            extensionSelection = std::make_unique<juce::ParameterAttachment>(*extension, refreshModel);
            for (size_t i = 0; i < AmpHead::studioExtensions.size(); ++i)
            {
                const auto& info = AmpHead::studioExtensions[i];
                const auto model = AmpHead::firstStudioExtension + static_cast<int>(i);
                if (model >= AmpHead::firstExpandedModel)
                {
                    if (!expandedSelection) break;
                    addModel(model, tr(info.name), tr(info.description), [this, model] {
                        expandedSelection->setValueAsCompleteGesture(static_cast<float>(model - AmpHead::firstExpandedModel + 1));
                    });
                    continue;
                }
                if (model >= AmpHead::firstMeadowExtension)
                {
                    if (!meadowSelection) break;
                    addModel(model, tr(info.name), tr(info.description), [this, model] {
                        meadowSelection->setValueAsCompleteGesture(static_cast<float>(model - AmpHead::firstMeadowExtension + 1));
                        if (expandedSelection) expandedSelection->setValueAsCompleteGesture(0);
                    });
                    continue;
                }
                const auto vintage = model >= AmpHead::firstVintageExtension;
                const auto bass = model >= AmpHead::firstBassExtension && !vintage;
                if ((vintage && !vintageSelection) || (bass && !bassSelection)) break;
                addModel(model, tr(info.name), tr(info.description), [this, model, bass, vintage] {
                    if (expandedSelection) expandedSelection->setValueAsCompleteGesture(0);
                    if (meadowSelection) meadowSelection->setValueAsCompleteGesture(0);
                    if (vintage)
                    {
                        vintageSelection->setValueAsCompleteGesture(static_cast<float>(model - AmpHead::firstVintageExtension + 1));
                        return;
                    }
                    if (bass) bassSelection->setValueAsCompleteGesture(static_cast<float>(model - AmpHead::firstBassExtension + 1));
                    else
                    {
                        extensionSelection->setValueAsCompleteGesture(static_cast<float>(model - AmpHead::firstStudioExtension + 1));
                        if (bassSelection) bassSelection->setValueAsCompleteGesture(0);
                    }
                    if (vintageSelection) vintageSelection->setValueAsCompleteGesture(0);
                });
            }
        }
        styleScreenTitle(modelName);
        if (meadow) modelName.setComponentID("meadow-amp-head-title");
        addAndMakeVisible(modelName);
        for (size_t i = 0; i < controls.size(); ++i)
        {
            auto& control = controls[i];
            auto& parameter = *static_cast<juce::RangedAudioParameter*>(amp.getParameters()[static_cast<int>(i) + 1]);
            const auto name = parameter.getName(48);
            control.label.setText(name, juce::dontSendNotification);
            control.label.setJustificationType(juce::Justification::centred);
            control.label.setColour(juce::Label::textColourId, juce::Colour(0xff251b0f));
            control.label.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            control.knob.setLookAndFeel(&dialLook);
            control.knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            control.knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            control.knob.setPopupDisplayEnabled(true, true, nullptr);
            control.knob.setTitle(name);
            control.knob.setTooltip(name);
            if (meadow)
            {
                instrumentPanel::styleHardwareDial(control.knob, control.label, hardwareLook, parameter);
                if (studio)
                    control.label.setFont(juce::FontOptions(static_cast<float>(instrumentPanel::SpaceControls::dialCaptionFontSize),
                                                           juce::Font::bold));
                control.knob.setComponentID("meadow-amp-knob-" + parameter.getParameterID());
            }
            control.attachment = std::make_unique<juce::SliderParameterAttachment>(parameter, control.knob, nullptr);
            addAndMakeVisible(control.knob);
            addAndMakeVisible(control.label);
        }
        if (studio)
        {
            categories.setComponentID("amp-type-tabs");
            categories.setColour(juce::TabbedButtonBar::tabTextColourId, meadow ? juce::Colour(0xffd5e1d6) : secondary);
            categories.setColour(juce::TabbedButtonBar::frontTextColourId, meadow ? reverbLab::mint : text);
            const auto tabEdge = meadow ? reverbLab::mint.withAlpha(0.35f) : grid;
            categories.setColour(juce::TabbedButtonBar::tabOutlineColourId, tabEdge);
            categories.setColour(juce::TabbedButtonBar::frontOutlineColourId, tabEdge);
            const auto addTab = [this](const char* label) {
                const auto title = tr(label);
                categories.addTab(title, meadow ? juce::Colour(0xff314137) : panel, -1);
                categories.getTabButton(categories.getNumTabs() - 1)->setTitle(title);
            };
            if (meadow)
                for (const auto* title : meadowTabLabels) addTab(title);
            else
                for (const auto* type : AmpHead::typeNames) addTab(type);
            addTab("Favorites");
            auto* favoriteTab = categories.getTabButton(favoriteTabIndex());
            favoriteTab->setComponentID("amp-favorites-tab");
            setUiTooltip(*favoriteTab, "Drop an amp here to add it to Favorites.");
            favorites = favoriteIds::read(favoriteFile);
            categories.onSelect = [this] {
                ampIconFirstRow = 0;
                if (showingFavorites()) favorites = favoriteIds::read(favoriteFile);
                if (meadow)
                    for (size_t i = 0; i < meadowTabs.size(); ++i)
                        meadowTabs[i].setToggleState(static_cast<int>(i) == categories.getCurrentTabIndex(), juce::dontSendNotification);
                resized();
            };
            if (meadow)
            {
                initialiseMeadowTabs();
                ampIconScroll.setComponentID("meadow-amp-model-scroll");
                ampIconScroll.setAutoHide(false);
                ampIconScroll.setSingleStepSize(1);
                ampIconScroll.addListener(this);
                addChildComponent(ampIconScroll);
            }
            else addAndMakeVisible(categories);
        }
        selection->sendInitialUpdate();
        if (studio) revealActiveModel();
        setSize(studio ? 984 : 710, ampFaceHeight());
    }

    ~AmpHeadEditor() override
    {
        ampIconScroll.removeListener(this);
        for (auto& control : controls) control.knob.setLookAndFeel(nullptr);
    }

    void scrollBarMoved(juce::ScrollBar*, double start) override
    {
        const auto next = juce::roundToInt(start);
        if (ampIconFirstRow != next)
        {
            ampIconFirstRow = next;
            resized();
        }
    }

    void resized() override
    {
        const auto titleArea = meadow ? ampBodyBounds().withHeight(meadowHeaderHeight)
            : getLocalBounds().withHeight(SettingsPage::headerHeight + SettingsPanel::padding);
        header.setBounds(studio && !meadow ? titleArea.withTrimmedRight(410) : titleArea);
        auto area = caseBounds().reduced(SettingsPanel::padding);
        auto grille = studio || meadow ? modelPickerBounds() : area.removeFromTop(grilleHeight()).reduced(0, SettingsPanel::padding);
        if (studio)
        {
            auto tabRow = grille.removeFromTop(meadow ? reverbLab::selectorSize : SettingsPanel::rowHeight);
            if (meadow)
            {
                for (auto& tab : meadowTabs)
                {
                    tab.setBounds(tabRow.removeFromLeft(reverbLab::selectorSize));
                    tabRow.removeFromLeft(SettingsPanel::padding);
                }
            }
            else categories.setBounds(tabRow.removeFromLeft(500));
            grille.removeFromTop(SettingsPanel::padding);
        }
        const auto title = grille.removeFromBottom(meadow ? meadowNameHeight : SettingsPanel::rowHeight);
        const auto titleBounds = meadow && studio ? meadowRigTitleBounds() : title;
        modelName.setBounds(titleBounds);
        const auto category = studio ? categories.getCurrentTabIndex() : 0;
        std::vector<ModelIcon*> visibleModels;
        for (size_t i = 0; i < models.size(); ++i)
        {
            const auto show = !studio || modelInCategory(i, category);
            if (!show) models[i]->setVisible(false);
            if (show) visibleModels.push_back(models[i].get());
        }
        const auto count = static_cast<int>(visibleModels.size());
        modelName.setText(showingFavorites() && count == 0 ? tr("Drag an amp to Favorites or right-click its icon.")
                                                           : modelDisplayName(), juce::dontSendNotification);
        const int gap = meadow && studio ? meadowTileGap : extensionSelection ? 7 : SettingsPanel::padding;
        const auto perRow = meadow ? meadowModelColumns(grille.getWidth()) : std::max(1, count);
        const auto columns = std::min(count, perRow);
        const auto spacing = gap * std::max(0, columns - 1);
        const auto iconWidth = meadow && studio ? meadowTileSize
            : juce::jlimit(1, 54, (grille.getWidth() - spacing) / std::max(1, columns));
        auto icons = meadow ? juce::Rectangle<int>{} : grille.withSizeKeepingCentre(iconWidth * count + spacing, 38);
        const auto tileStride = studio ? meadowTileSize + meadowTileGap : 42;
        const auto tileHeight = studio ? meadowTileSize : 40;
        if (meadow && studio) grille = grille.withWidth(meadowTileGridWidth);
        const auto tileRows = meadow && studio
            ? std::max(1, (meadowStereoBounds().getY() - grille.getY() + meadowTileGap) / tileStride) : 3;
        const auto lastStart = std::max(0, (count + perRow - 1) / perRow - tileRows);
        ampIconFirstRow = juce::jlimit(0, lastStart, ampIconFirstRow);
        const auto first = meadow ? ampIconFirstRow * perRow : 0;
        const auto end = meadow ? std::min(count, first + perRow * tileRows) : count;
        const auto iconArea = grille;
        for (int i = 0; i < count; ++i)
            visibleModels[static_cast<size_t>(i)]->setVisible(i >= first && i < end);
        int visible = 0;
        for (int i = first; i < end; ++i)
        {
            auto* icon = visibleModels[static_cast<size_t>(i)];
            if (meadow && visible++ % perRow == 0)
            {
                icons = grille.removeFromTop(tileStride).withHeight(tileHeight);
            }
            icon->setBounds(icons.removeFromLeft(iconWidth));
            icons.removeFromLeft(gap);
        }
        if (meadow)
        {
            ampIconScroll.setVisible(lastStart > 0);
            ampIconScroll.setBounds(iconArea.getRight() + 3, iconArea.getY(), 7, (tileRows - 1) * tileStride + tileHeight);
            ampIconScroll.setRangeLimits(0, lastStart + tileRows, juce::dontSendNotification);
            ampIconScroll.setCurrentRange(ampIconFirstRow, tileRows, juce::dontSendNotification);
            grille.removeFromTop(SettingsPanel::padding);
            meadowHeadPreview = titleBounds.withY(grille.getY()).withBottom(grille.getBottom())
                .reduced(SettingsPanel::padding, 0);
            using Layout = instrumentPanel::SpaceControls;
            auto row = caseBounds();
            for (size_t i = 0; i < controls.size(); ++i)
            {
                auto column = row.removeFromLeft(row.getWidth() / static_cast<int>(controls.size() - i));
                controls[i].knob.setBounds(column.removeFromTop(Layout::dialSize)
                    .withSizeKeepingCentre(Layout::dialSize, Layout::dialSize));
                controls[i].label.setBounds(column.removeFromTop(Layout::labelHeight));
            }
            return;
        }
        auto row = area.reduced(19, SettingsPanel::padding);
        constexpr auto dialSize = 58;
        for (size_t i = 0; i < controls.size(); ++i)
        {
            auto column = row.removeFromLeft(row.getWidth() / static_cast<int>(controls.size() - i));
            controls[i].label.setBounds(column.removeFromBottom(SettingsPanel::rowHeight));
            controls[i].knob.setBounds(column.withSizeKeepingCentre(dialSize, dialSize));
        }
    }

    void paint(juce::Graphics& graphics) override
    {
        if (meadow)
        {
            instrumentPanel::paint(graphics, getLocalBounds());
            reverbLab::screen(graphics, meadowModelScreen().toFloat());
            if (!studio && !meadowHeadPreview.isEmpty())
                paintMeadowHead(graphics, meadowHeadPreview.toFloat(), active, true);
            return;
        }
        graphics.fillAll(panel);
        const auto shell = caseBounds().toFloat();
        const auto& style = schemes[styleForModel(active)];
        graphics.setGradientFill({style.shell.brighter(0.24f), shell.getTopLeft(),
                                  style.shell.darker(0.34f), shell.getBottomLeft(), false});
        graphics.fillRoundedRectangle(shell, 9);
        if (studio)
        {
            paintStudioFace(graphics, shell, style);
            return;
        }
        const auto face = shell.reduced(static_cast<float>(SettingsPanel::padding));
        const auto grille = face.withHeight(grilleHeight());
        graphics.setColour(style.grille.darker(0.6f));
        graphics.fillRoundedRectangle(grille, 4);
        auto cloth = grille.toNearestInt().reduced(4);
        for (int y = cloth.getY(); y < cloth.getBottom(); y += 4)
        {
            if (active == 2)
            {
                graphics.setColour(style.grille);
                graphics.fillRect(cloth.getX(), y, cloth.getWidth(), 2);
                continue;
            }
            for (int x = cloth.getX(); x < cloth.getRight() - 3; x += 4)
            {
                graphics.setColour(style.grille);
                graphics.fillRect(x, y, active == 0 ? 3 : 2, active == 0 ? 2 : 3);
                graphics.setColour(style.grille.brighter(0.12f));
                graphics.fillRect(x + 2, y + 1, 2, 2);
            }
        }
        graphics.setColour(style.rim);
        graphics.drawRoundedRectangle(grille.reduced(0.5f), 4, 1.5f);
        const auto strip = face.withTrimmedTop(grilleHeight());
        graphics.setGradientFill({style.face.brighter(0.18f), strip.getTopLeft(),
                                  style.face.darker(0.27f), strip.getBottomLeft(), false});
        graphics.fillRoundedRectangle(strip, 3);
        graphics.setColour(style.rim.darker(0.48f));
        graphics.drawRoundedRectangle(strip.reduced(0.5f), 3, 1);
        for (const auto x : {strip.getX() + 9, strip.getRight() - 9})
        {
            const auto screw = juce::Rectangle<float>(6, 6).withCentre({x, strip.getCentreY()});
            graphics.fillEllipse(screw);
            graphics.setColour(style.rim.darker(0.48f));
        }
    }

protected:
    int ampFaceHeight() const
    {
        if (studio) return 340 + categoryHeight;
        if (!meadow) return 340;
        using Layout = instrumentPanel::SpaceControls;
        return meadowHeaderHeight + meadowScreenHeight + Layout::dialSize + Layout::labelHeight + 3 * SettingsPanel::padding;
    }

    juce::Rectangle<int> ampBodyBounds() const
    {
        return getLocalBounds().withTrimmedRight(meadowDrawerWidth);
    }

    static constexpr int meadowTileSize = 48, meadowTileGap = 6, meadowTileColumns = 3;
    static constexpr int meadowTileGridWidth = meadowTileColumns * (meadowTileSize + meadowTileGap) - meadowTileGap;
    static constexpr int meadowNameHeight = 20;

    static void paintMeadowTileOutline(juce::Graphics& g, juce::Rectangle<float> bounds, const juce::Button& button, bool over)
    {
        if (!button.getToggleState() && !over && !button.hasKeyboardFocus(true)) return;
        g.setColour(reverbLab::mint);
        g.drawRoundedRectangle(bounds, 4, button.getToggleState() ? 1.6f : 0.9f);
    }

    static void styleScreenTitle(juce::Label& label)
    {
        label.setJustificationType(juce::Justification::centred);
        label.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        label.setColour(juce::Label::textColourId, juce::Colour(0xfffbebcc));
    }

    virtual bool meadowStereoControlsVisible() const { return false; }

    juce::Rectangle<int> meadowStereoBounds() const
    {
        auto half = meadowModelScreenLeft();
        return half.removeFromBottom(reverbLab::selectorSize);
    }
    static constexpr int meadowHeaderHeight = instrumentPanel::SpaceControls::headerHeight;
    static constexpr int meadowScreenHeight = instrumentPanel::SpaceControls::screenHeight * 3 / 2;
    static constexpr int meadowRigScreenHeight = ((meadowScreenHeight * 3 + 1) / 2 * 4 + 2) / 5;

    juce::Rectangle<int> meadowControlRack() const
    {
        return meadowModelScreen().withY(meadowModelScreen().getBottom());
    }

    juce::Rectangle<int> meadowModelScreen() const
    {
        return ampBodyBounds().reduced(SettingsPanel::padding, 0).withTrimmedTop(meadowHeaderHeight)
            .withHeight(studio ? meadowRigScreenHeight : meadowScreenHeight);
    }

    juce::Rectangle<int> meadowScreenContent() const
    {
        return meadowModelScreen().reduced(reverbLab::screenGlassInset + SettingsPanel::padding);
    }

    juce::Rectangle<int> meadowRigTitleBounds() const
    {
        return meadowScreenContent().removeFromBottom(meadowNameHeight);
    }

    virtual juce::String modelDisplayName() const { return models[active]->getName(); }

    ampHardware::Enclosure meadowEnclosure(size_t model) const
    {
        const auto& hardware = ampHardware::models[model];
        if (model >= AmpHead::firstExpandedModel)
            return ampHardware::ampEnclosure(model, juce::Colour(hardware.shell), juce::Colour(hardware.rim));
        const auto& style = schemes[styleForModel(model)];
        return ampHardware::ampEnclosure(model, style.shell, style.rim);
    }

    SettingsPage& ampHeader() { return header; }

    void setMeadowDrawerWidth(int width) { meadowDrawerWidth = width; }

    juce::Rectangle<int> modelPickerActions() const
    {
        return modelPickerBounds().removeFromTop(SettingsPanel::rowHeight).withTrimmedLeft(512);
    }

    void revealActiveModel()
    {
        if (!studio) return;
        if (!showingFavorites() || !favorites.contains(static_cast<int>(active)))
            categories.setCurrentTabIndex(modelCategory(active));
        if (meadow && !models[active]->isVisible())
        {
            const auto category = categories.getCurrentTabIndex();
            int prior = 0;
            for (size_t i = 0; i < active; ++i)
                if (modelInCategory(i, category)) ++prior;
            const auto columns = meadowModelColumns(modelPickerBounds().getWidth());
            ampIconFirstRow = prior / columns;
            resized();
        }
    }

private:
    static constexpr int selectorHeight = 110;
    static constexpr int grilleHeight() { return selectorHeight; }
    static constexpr int categoryHeight = SettingsPanel::rowHeight + SettingsPanel::padding;

    static constexpr std::array meadowTabLabels {
        "Clean Heads", "Clean Combos", "Vintage Breakup", "British Crunch", "Classic Lead", "Modern High Gain", "Bass"
    };

    int favoriteTabIndex() const
    {
        return static_cast<int>(meadow ? meadowTabLabels.size() : AmpHead::typeNames.size());
    }

    bool showingFavorites() const { return categories.getCurrentTabIndex() == favoriteTabIndex(); }

    int meadowModelColumns(int width) const
    {
        return studio ? meadowTileColumns : std::min(6, std::max(1, (width + 7) / 61));
    }

    int modelCategory(size_t model) const
    {
        using Type = AmpHead::Type;
        const auto type = AmpHead::studioAmpType(model);
        if (!meadow) return static_cast<int>(type);
        switch (type)
        {
            case Type::clean: return ampHardware::models[model].speakers == 0 ? 0 : 1;
            case Type::crunch:
            {
                // These models are voiced for low-gain breakup. The other crunch models have a firmer drive.
                constexpr std::array<size_t, 12> vintage {1, 2, 7, 11, 21, 29, 30, 36, 46, 47, 57, 62};
                return std::find(vintage.begin(), vintage.end(), model) != vintage.end() ? 2 : 3;
            }
            case Type::highGain:
            {
                constexpr std::array<size_t, 8> classicLead {3, 12, 14, 25, 28, 35, 44, 51};
                return std::find(classicLead.begin(), classicLead.end(), model) != classicLead.end() ? 4 : 5;
            }
            case Type::bass: return 6;
        }
        return 0;
    }

    bool modelInCategory(size_t model, int category) const
    {
        if (category == favoriteTabIndex()) return favorites.contains(static_cast<int>(model));
        return modelCategory(model) == category;
    }

    static void drawMeadowAmpCategory(juce::Graphics& g, int category)
    {
        if (category == static_cast<int>(meadowTabLabels.size()))
        {
            juce::Path star;
            star.addStar({}, 5, 4.f, 9.f);
            g.strokePath(star, juce::PathStrokeType(1.6f));
            return;
        }

        // Head, combo, valve, stack, soft clipping, hard clipping, and bass speaker.
        static const std::array glyphs {
            juce::Drawable::parseSVGPath("M-10 -5H10V5H-10ZM-7 2H7M-6 -2h1m4 0h1m4 0h1"),
            juce::Drawable::parseSVGPath("M-8 -9H8V9H-8ZM-8 -4H8M0 -1a3 3 0 1 0 0 6a3 3 0 1 0 0 -6"),
            juce::Drawable::parseSVGPath("M-5 6V-4Q-5 -9 0 -9Q5 -9 5 -4V6ZM-2 6V9M2 6V9M-2 1H2M-2 -2H2"),
            juce::Drawable::parseSVGPath("M-9 -9H9V-4H-9ZM-8 -4V9H8V-4M-4 -1h1m6 0h1m-8 5h1m6 0h1"),
            juce::Drawable::parseSVGPath("M-10 4C-6 4 -8 -5 -3 -5H1C6 -5 4 5 10 5"),
            juce::Drawable::parseSVGPath("M-10 5H-7L-4 -5H3L6 5H10"),
            juce::Drawable::parseSVGPath("M0 -8a8 8 0 1 0 0 16a8 8 0 1 0 0 -16M0 -3a3 3 0 1 0 0 6a3 3 0 1 0 0 -6")
        };
        g.strokePath(glyphs[static_cast<size_t>(category)],
                     juce::PathStrokeType(1.55f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void initialiseMeadowTabs()
    {
        for (size_t i = 0; i < meadowTabs.size(); ++i)
        {
            auto& tab = meadowTabs[i];
            const auto index = static_cast<int>(i);
            const auto title = categories.getTabNames()[index];
            tab.setTitle(title);
            const auto favorite = index == favoriteTabIndex();
            tab.setTooltip(favorite ? tr("Favorites. Drop an amp here to add it.") : title);
            tab.setComponentID(favorite ? juce::String("amp-favorites-tab") : "meadow-amp-type-" + juce::String(index));
            tab.setButtonText(title);
            tab.icon = drawMeadowAmpCategory;
            tab.choice = index;
            tab.setToggleable(true);
            tab.setWantsKeyboardFocus(true);
            tab.setToggleState(index == categories.getCurrentTabIndex(), juce::dontSendNotification);
            tab.onClick = [this, index] { categories.setCurrentTabIndex(index); };
            addAndMakeVisible(tab);
        }
    }

    juce::Rectangle<int> favoriteTabBounds() const
    {
        if (meadow) return meadowTabs.back().getBounds();
        if (const auto* tab = categories.getTabButton(favoriteTabIndex()))
            return getLocalArea(tab, tab->getLocalBounds());
        return {};
    }

    bool isFavoriteDrop(juce::Point<int> point) const
    {
        return favoriteTabBounds().contains(point) || (showingFavorites() && modelPickerBounds().contains(point));
    }

    void highlightFavoriteDrop(bool highlight)
    {
        if (std::exchange(highlightingDrop, highlight) != highlight) repaint(favoriteTabBounds().expanded(2));
    }

    void paintOverChildren(juce::Graphics& g) override
    {
        if (!highlightingDrop) return;
        g.setColour(accent);
        g.drawRoundedRectangle(favoriteTabBounds().toFloat().reduced(1.f), 4.f, 2.f);
    }

    bool isInterestedInDragSource(const SourceDetails& source) override
    {
        const auto index = static_cast<int>(source.description);
        return studio && source.description.isInt() && juce::isPositiveAndBelow(index, static_cast<int>(models.size())) &&
               source.sourceComponent.get() == models[static_cast<size_t>(index)].get();
    }

    void itemDragEnter(const SourceDetails& source) override { itemDragMove(source); }
    void itemDragMove(const SourceDetails& source) override { highlightFavoriteDrop(isFavoriteDrop(source.localPosition)); }
    void itemDragExit(const SourceDetails&) override { highlightFavoriteDrop(false); }
    void itemDropped(const SourceDetails& source) override
    {
        highlightFavoriteDrop(false);
        if (isFavoriteDrop(source.localPosition) && isInterestedInDragSource(source))
            setFavorite(static_cast<int>(source.description), true, true);
    }

    void setFavorite(int model, bool enabled, bool reveal = false)
    {
        if (!favoriteIds::set(favoriteFile, "uDAW Amp Studio Favorites", favorites, model, enabled))
        {
            modelName.setText(tr("Could not save amp favorites."), juce::dontSendNotification);
            return;
        }
        if (reveal && !showingFavorites()) categories.setCurrentTabIndex(favoriteTabIndex());
        resized();
        models[static_cast<size_t>(model)]->repaint();
    }

    struct CategoryTabs final : juce::TabbedButtonBar
    {
        CategoryTabs() : juce::TabbedButtonBar(TabsAtTop) {}
        void currentTabChanged(int, const juce::String&) override { if (onSelect) onSelect(); }
        std::function<void()> onSelect;
    };
    struct Style { juce::Colour shell, grille, rim, face, ink; };
    static inline const std::array<Style, AmpHead::firstExpandedModel> schemes {{
        {juce::Colour(0xff1e3246), juce::Colour(0xff3a4e62), juce::Colour(0xff839bac), juce::Colour(0xffbacdd3), juce::Colour(0xff152a38)},
        {juce::Colour(0xff633b29), juce::Colour(0xff806649), juce::Colour(0xffd4b681), juce::Colour(0xffead9ae), juce::Colour(0xff372116)},
        {juce::Colour(0xff232121), juce::Colour(0xff46413c), juce::Colour(0xffaf8650), juce::Colour(0xffbd955b), juce::Colour(0xff281d12)},
        {juce::Colour(0xff22272d), juce::Colour(0xff6d7981), juce::Colour(0xff9ba8af), juce::Colour(0xff2e3740), juce::Colour(0xffedeef2)},
        {juce::Colour(0xffad7c38), juce::Colour(0xff62402b), juce::Colour(0xffdfb779), juce::Colour(0xffe2c68a), juce::Colour(0xff372219)},
        {juce::Colour(0xff45292b), juce::Colour(0xff765047), juce::Colour(0xffc39972), juce::Colour(0xffb0a47e), juce::Colour(0xff281916)},
        {juce::Colour(0xff202833), juce::Colour(0xff37475a), juce::Colour(0xff92a4bf), juce::Colour(0xff394556), juce::Colour(0xffe6eff9)},
        {juce::Colour(0xff241f23), juce::Colour(0xff605d62), juce::Colour(0xffb8acb0), juce::Colour(0xff38272d), juce::Colour(0xfff3e5e7)},
        {juce::Colour(0xff202520), juce::Colour(0xff525b45), juce::Colour(0xffaa9a68), juce::Colour(0xffb0a375), juce::Colour(0xff23231c)},
        {juce::Colour(0xff252a32), juce::Colour(0xff788388), juce::Colour(0xffb9ced6), juce::Colour(0xff2e4654), juce::Colour(0xffedf5ee)},
        {juce::Colour(0xff3a3232), juce::Colour(0xff837b77), juce::Colour(0xffccc1a8), juce::Colour(0xff434448), juce::Colour(0xfff3eadc)},
        {juce::Colour(0xff997849), juce::Colour(0xff745441), juce::Colour(0xffd5b984), juce::Colour(0xffcfac73), juce::Colour(0xff322111)},
        {juce::Colour(0xff492a20), juce::Colour(0xff63554a), juce::Colour(0xffb58c65), juce::Colour(0xff29282b), juce::Colour(0xfff7e9d2)},
        {juce::Colour(0xff282b30), juce::Colour(0xff3a4750), juce::Colour(0xffa4aeb0), juce::Colour(0xffacb8bd), juce::Colour(0xff192126)},
        {juce::Colour(0xff393040), juce::Colour(0xff493d47), juce::Colour(0xffbd8d76), juce::Colour(0xffc68e74), juce::Colour(0xff2e2028)},
        {juce::Colour(0xff2c394b), juce::Colour(0xff657685), juce::Colour(0xffb7c8cf), juce::Colour(0xffcbd7d7), juce::Colour(0xff253440)},
        {juce::Colour(0xff26463f), juce::Colour(0xff3f5b53), juce::Colour(0xff9ac1ab), juce::Colour(0xffafc4a4), juce::Colour(0xff263b31)},
        {juce::Colour(0xff28272a), juce::Colour(0xff655037), juce::Colour(0xffc89144), juce::Colour(0xffd9a85a), juce::Colour(0xff30251c)},
        {juce::Colour(0xff283940), juce::Colour(0xff3c5357), juce::Colour(0xff7dbab4), juce::Colour(0xff587c80), juce::Colour(0xffecf6ec)},
        {juce::Colour(0xff222731), juce::Colour(0xff59626a), juce::Colour(0xffb8c4cd), juce::Colour(0xff384553), juce::Colour(0xfff0f2f0)},
        {juce::Colour(0xffb75426), juce::Colour(0xff353437), juce::Colour(0xffe6a66a), juce::Colour(0xff393337), juce::Colour(0xfff5e8d4)},
        {juce::Colour(0xff272628), juce::Colour(0xff3b3532), juce::Colour(0xffb3a17f), juce::Colour(0xffb19657), juce::Colour(0xff291d13)},
        {juce::Colour(0xff564138), juce::Colour(0xff7e5941), juce::Colour(0xffc8a577), juce::Colour(0xffd5c49a), juce::Colour(0xff30271f)},
        {juce::Colour(0xff2d2e32), juce::Colour(0xff48474c), juce::Colour(0xffc3bca7), juce::Colour(0xff504e4a), juce::Colour(0xffe3ded1)},
        {juce::Colour(0xff232628), juce::Colour(0xff373a3c), juce::Colour(0xff9da5a9), juce::Colour(0xff303336), juce::Colour(0xffe8e7df)},
        {juce::Colour(0xff303034), juce::Colour(0xff414245), juce::Colour(0xffb5a48c), juce::Colour(0xffb69455), juce::Colour(0xff34281b)},
        {juce::Colour(0xff252727), juce::Colour(0xff747c7e), juce::Colour(0xffc1c3bf), juce::Colour(0xff35393a), juce::Colour(0xffeee7d6)},
        {juce::Colour(0xff26262b), juce::Colour(0xff6c6f74), juce::Colour(0xffa6b8bc), juce::Colour(0xff3a3b42), juce::Colour(0xffe6dfc8)},
        {juce::Colour(0xff252932), juce::Colour(0xff3c4752), juce::Colour(0xff9da6ba), juce::Colour(0xff343e50), juce::Colour(0xffe1e7f4)},
        {juce::Colour(0xff292525), juce::Colour(0xff453932), juce::Colour(0xffb59148), juce::Colour(0xffb98d42), juce::Colour(0xff30221a)},
        {juce::Colour(0xff353739), juce::Colour(0xff3e424a), juce::Colour(0xffb8c5cc), juce::Colour(0xff9fb3c6), juce::Colour(0xff262733)},
        {juce::Colour(0xff292c30), juce::Colour(0xff53565c), juce::Colour(0xffb2b4bc), juce::Colour(0xff45454b), juce::Colour(0xfff4f0e4)},
        {juce::Colour(0xff913b34), juce::Colour(0xffb5996e), juce::Colour(0xffd0ad82), juce::Colour(0xff333137), juce::Colour(0xffe6dfce)}
    }};

    void paintStudioFace(juce::Graphics& g, juce::Rectangle<float> shell, const Style& style)
    {
        const auto trim = shell.reduced(3);
        g.setColour(style.rim.withAlpha(0.32f));
        g.drawRoundedRectangle(trim, 7, 1.0f);
        for (const auto x : {shell.getX() + 5, shell.getRight() - 20})
            for (const auto y : {shell.getY() + 5, shell.getBottom() - 20})
            {
                const juce::Rectangle<float> corner(x, y, 15, 15);
                g.setGradientFill({style.rim.darker(0.50f), corner.getTopLeft(), style.shell.darker(0.8f),
                                   corner.getBottomRight(), false});
                g.fillRoundedRectangle(corner, 3.0f);
                g.setColour(style.rim.withAlpha(0.72f));
                g.fillEllipse(juce::Rectangle<float>(3, 3).withCentre(corner.getCentre()));
            }
        const auto strip = shell.reduced(static_cast<float>(SettingsPanel::padding));
        g.setColour(style.grille.darker(0.95f));
        g.fillRoundedRectangle(strip.expanded(2), 4);
        g.setGradientFill({style.face.brighter(0.18f), strip.getTopLeft(), style.face.darker(0.29f),
                           strip.getBottomRight(), false});
        g.fillRoundedRectangle(strip, 3);
        g.setColour(style.rim.withAlpha(0.65f));
        g.drawRoundedRectangle(strip.reduced(1), 3, 0.8f);
        for (const auto x : {strip.getX() + 9, strip.getRight() - 9})
        {
            const auto screw = juce::Rectangle<float>(6, 6).withCentre({x, strip.getCentreY()});
            g.setColour(style.ink.withAlpha(0.68f));
            g.fillEllipse(screw);
            g.setColour(style.rim);
            g.drawLine(screw.getX() + 1.5f, screw.getCentreY() + 1.5f,
                       screw.getRight() - 1.5f, screw.getCentreY() - 1.5f, 0.8f);
        }
        const auto lamp = juce::Rectangle<float>(10, 10).withCentre({strip.getRight() - 21, strip.getY() + 12});
        g.setColour(juce::Colour(0x44ffad55));
        g.fillEllipse(lamp.expanded(2));
        g.setColour(juce::Colour(0xff3a2a23));
        g.fillEllipse(lamp);
        g.setColour(juce::Colour(0xffffa25c));
        g.fillEllipse(lamp.reduced(2));
    }

    void paintMeadowHead(juce::Graphics& g, juce::Rectangle<float> area, size_t index, bool detailed) const
    {
        static_assert(ampHardware::models.size() == AmpHead::firstStudioExtension + AmpHead::studioExtensions.size());
        ampHardware::paintPreview(g, area.reduced(2), meadowEnclosure(index), detailed);
    }

    struct ModelIcon final : juce::Button
    {
        ModelIcon(AmpHeadEditor& editor, int model, size_t style, const juce::String& name)
            : juce::Button(name), owner(editor), id(model), index(style)
        {
            setTitle(name);
            setTooltip(name);
            setWantsKeyboardFocus(true);
            setToggleable(true);
        }

        void mouseDown(const juce::MouseEvent& event) override
        {
            if (!owner.studio || !event.mods.isPopupMenu())
            {
                juce::Button::mouseDown(event);
                return;
            }
            const bool favorite = owner.favorites.contains(id);
            juce::PopupMenu menu;
            menu.addItem(1, tr(favorite ? "Remove from Favorites" : "Add to Favorites"));
            menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this),
                [safe = juce::Component::SafePointer<ModelIcon>(this), favorite](int choice) {
                    if (safe != nullptr && choice == 1) safe->owner.setFavorite(safe->id, !favorite);
                });
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (owner.studio && !event.mods.isPopupMenu() && event.getDistanceFromDragStart() > 5 && !owner.isDragAndDropActive())
                owner.startDragging(id, this);
            juce::Button::mouseDrag(event);
        }

        void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            if (owner.ampIconScroll.isVisible() && wheel.deltaY != 0.f)
                owner.ampIconScroll.moveScrollbarInSteps(wheel.deltaY < 0.f ? 1 : -1);
            else
                juce::Button::mouseWheelMove(event, wheel);
        }

        bool keyPressed(const juce::KeyPress& key) override
        {
            if (owner.showingFavorites() && key == juce::KeyPress::deleteKey)
            {
                owner.setFavorite(id, false);
                return true;
            }
            return juce::Button::keyPressed(key);
        }

        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            const auto bounds = getLocalBounds().toFloat().reduced(2);
            if (owner.meadow)
            {
                owner.paintMeadowHead(g, bounds.reduced(1), static_cast<size_t>(id), false);
                paintMeadowTileOutline(g, bounds, *this, over);
                if (owner.favorites.contains(id))
                {
                    juce::Path star;
                    star.addStar(bounds.getTopRight().translated(-4.f, 4.f), 5, 2.1f, 4.6f);
                    g.setColour(juce::Colour(0xffffd483));
                    g.fillPath(star);
                }
                return;
            }
            const auto& style = schemes[index];
            g.setColour(style.shell);
            g.fillRoundedRectangle(bounds, 4);
            g.setColour(getToggleState() || over || hasKeyboardFocus(true)
                ? (owner.meadow ? reverbLab::mint : accent) : style.rim);
            g.drawRoundedRectangle(bounds, 4, getToggleState() ? 2.0f : 1.0f);
            const auto face = bounds.reduced(5);
            g.setColour(style.grille);
            g.fillRoundedRectangle(face.withTrimmedBottom(8), 2);
            const auto fascia = face.withTop(face.getBottom() - 7);
            g.setColour(style.face);
            g.fillRoundedRectangle(fascia, 1);
            g.setColour(style.ink);
            const auto dots = 3 + static_cast<int>(index % 5);
            for (int i = 0; i < dots; ++i)
                g.fillEllipse(fascia.getX() + (i + 1) * fascia.getWidth() / (dots + 1) - 1.5f, fascia.getCentreY() - 1.5f, 3, 3);
            if (owner.favorites.contains(id))
            {
                juce::Path star;
                star.addStar(face.getTopRight().translated(-3.f, 3.f), 5, 2.1f, 4.6f);
                g.setColour(juce::Colour(0xffffd483));
                g.fillPath(star);
            }
        }

        AmpHeadEditor& owner;
        int id;
        size_t index;
    };

    void selectModel(size_t index)
    {
        const auto previous = active;
        active = std::min(index, models.size() - 1);
        for (size_t i = 0; i < models.size(); ++i)
            models[i]->setToggleState(i == active, juce::dontSendNotification);
        modelName.setText(modelDisplayName(), juce::dontSendNotification);
        if (!meadow)
            for (auto& control : controls) control.label.setColour(juce::Label::textColourId, schemes[styleForModel(active)].ink);
        if (meadow && studio && active != previous && categories.getNumTabs() > 0) revealActiveModel();
        repaint();
    }

    juce::Rectangle<int> caseBounds() const
    {
        if (meadow)
        {
            const auto screen = meadowModelScreen();
            using Layout = instrumentPanel::SpaceControls;
            constexpr auto height = Layout::dialSize + Layout::labelHeight;
            if (studio)
            {
                constexpr int echoChamberDials = 4;
                return Layout::dialRow(ampBodyBounds().withY(screen.getBottom()), static_cast<int>(controls.size()), echoChamberDials).withHeight(height);
            }
            const auto width = std::min(6 * 148, screen.getWidth());
            return {screen.getCentreX() - width / 2, screen.getBottom() + SettingsPanel::padding, width, height};
        }
        const auto first = studio ? modelPickerBounds().getBottom() : SettingsPage::headerHeight;
        const auto bounds = getLocalBounds().withHeight(ampFaceHeight()).withTrimmedTop(first).reduced(SettingsPanel::padding);
        return studio ? bounds.withSizeKeepingCentre(std::min(682, bounds.getWidth()), bounds.getHeight()) : bounds;
    }

    juce::Rectangle<int> meadowModelScreenLeft() const
    {
        auto content = meadowScreenContent();
        return content.removeFromLeft(content.getWidth() / 2).withTrimmedRight(SettingsPanel::padding);
    }

    juce::Rectangle<int> modelPickerBounds() const
    {
        if (meadow) return studio ? meadowModelScreenLeft() : meadowScreenContent();
        return getLocalBounds().withTrimmedTop(SettingsPage::headerHeight + SettingsPanel::padding)
            .removeFromTop(76 + categoryHeight).reduced(SettingsPanel::padding, 0);
    }

    size_t styleForModel(size_t index) const
    {
        if (!collection) return index;
        if (!studio || index < AmpHead::collectionModels.size()) return AmpHead::headModels.size() + index;
        if (index < AmpHead::collectionModels.size() + AmpHead::headModels.size()) return index - AmpHead::collectionModels.size();
        return index;
    }

    struct Control
    {
        ValueHintSlider knob;
        juce::Label label;
        std::unique_ptr<juce::SliderParameterAttachment> attachment;
    };
    SettingsPage header;
    const bool collection, studio, meadow;
    int meadowDrawerWidth = 0;
    juce::Rectangle<int> meadowHeadPreview;
    const juce::File favoriteFile;
    juce::Array<int> favorites;
    bool highlightingDrop = false;
    int ampIconFirstRow = 0;
    juce::ScrollBar ampIconScroll {true};
    std::vector<std::unique_ptr<ModelIcon>> models;
    CategoryTabs categories;
    std::array<instrumentPanel::SwitchButton, meadowTabLabels.size() + 1> meadowTabs;
    juce::Label modelName;
    size_t active = 0;
    FaderLook dialLook {FaderLook::RotaryScale::valueArc, studio ? juce::Colour(0xff66c9ff) : rotaryArcValueColour};
    reverbLab::HardwareLook hardwareLook;
    std::array<Control, 6> controls;
    std::unique_ptr<juce::ParameterAttachment> selection, extensionSelection, bassSelection, vintageSelection, meadowSelection, expandedSelection;
    juce::TooltipWindow tooltips {this, 550};
};

class AmpHeadIvoryEditor final : public juce::AudioProcessorEditor
{
    using Controls = instrumentPanel::SpaceControls;
    using Sound = AmpHead::Audition::Sound;
    using Preset = FactoryEffectPreset<std::tuple_size_v<Sound>>;
    static constexpr size_t modelCount = ampHeadLibrary::models.size();

public:
    explicit AmpHeadIvoryEditor(AmpHead& processor)
        : AudioProcessorEditor(processor), effect(processor), draft(processor), display(*this)
    {
        addAndMakeVisible(page);
        page.setComponentID("amp-head-face");
        page.addAndMakeVisible(display);
        page.addAndMakeVisible(presetName);
        for (size_t i = 0; i < dials.size(); ++i)
        {
            auto& host = parameter(i + 1);
            instrumentPanel::styleHardwareDial(dials[i], labels[i], look, host);
            dials[i].setComponentID("amp-head-" + host.paramID);
            page.addAndMakeVisible(dials[i]);
            page.addAndMakeVisible(labels[i]);
            auto& local = draft.parameter(host);
            dialsAttached[i] = std::make_unique<juce::SliderParameterAttachment>(local, dials[i]);
            dials[i].onValueChange = [this] { display.refreshSelection(); };
        }

        for (size_t i = 0; i < types.size(); ++i)
        {
            auto& button = types[i];
            button.setButtonText(tr(AmpHead::typeNames[i]));
            button.setTitle(button.getButtonText());
            button.setTooltip(button.getButtonText());
            button.setComponentID("amp-head-type-" + juce::String(static_cast<int>(i)));
            button.setToggleable(true);
            button.setWantsKeyboardFocus(true);
            button.icon = drawType;
            button.choice = static_cast<int>(i);
            button.onClick = [this, i] {
                category = i;
                layoutSelectors();
                display.refreshSelection();
            };
            page.addAndMakeVisible(button);
        }

        for (size_t i = 0; i < modelCount; ++i)
        {
            auto& button = heads[i];
            const auto name = tr(ampHeadLibrary::models[i].name);
            button.setButtonText(name);
            button.setTitle(name);
            button.setTooltip(name);
            button.setComponentID("amp-head-model-" + juce::String(static_cast<int>(i)));
            button.setToggleable(true);
            button.setWantsKeyboardFocus(true);
            button.icon = drawHead;
            button.choice = static_cast<int>(i);
            button.onClick = [this, i] {
                if (i < AmpHead::headModels.size())
                    modelPick->setValueAsCompleteGesture(static_cast<float>(i));
                const auto expanded = i < AmpHead::headModels.size() ? 0 : i - AmpHead::headModels.size() + 1;
                expansionPick->setValueAsCompleteGesture(static_cast<float>(expanded));
            };
            page.addChildComponent(button);
        }
        modelPick = std::make_unique<juce::ParameterAttachment>(draft.parameter(*effect.model),
            [this](float) { refreshModel(); });
        expansionPick = std::make_unique<juce::ParameterAttachment>(draft.parameter(*effect.expandedHead),
            [this](float) { refreshModel(); });
        refreshModel();

        page.layout = [this](juce::Rectangle<int> area) {
            const auto rack = Controls::reserve(area);
            display.setBounds(area);
            presetName.placeOnScreen(area.toFloat());
            selectorBounds = Controls::uncaptionedSelectorRow(rack);
            layoutSelectors();
            Controls::placeDials(rack, dials, labels);
        };
        auto [browser, names] = makeEffectPresetBrowser(effect.audition.browserState,
            "Amp Head presets", factory, AmpHead::typeNames);
        presetName.names = std::move(names);
        presetName.current = [this] { return currentPreset(); };
        presetName.customName = [this] { return tr(ampHeadLibrary::models[modelIndex()].name); };
        presetName.refresh();
        draft.onPreview = [this](const Sound&) {
            effect.audition.preview(draft.denormalizedEdits());
            display.refreshSelection();
        };
        browser->onPreview = [this](const SoundPresetBrowser::Patch& patch) {
            draft.select(presetSound(patch.preset));
            presetName.refresh();
            display.refreshSelection();
            return juce::String{};
        };
        setSize(Controls::width, Controls::height - instrumentPanel::footerHeight - 2 * reverbLab::faceplateInset);
        presets = std::make_unique<PluginPresetPanel>(*this, page, effect.audition.panelOpen, std::move(browser),
            "amp-head-presets", "amp-head-preset-browser");
        presets->current = presetName.current;
        presets->usePresetFooter("amp-head-preset", [this] { finish(false); }, [this] { finish(true); });
    }

    ~AmpHeadIvoryEditor() override
    {
        effect.audition.stop();
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }
    void resized() override { if (presets) presets->layoutFooter(); }

private:
    static constexpr size_t categoryFor(size_t index)
    {
        return static_cast<size_t>(AmpHead::studioAmpType(ampHeadLibrary::models[index].profile));
    }

    static constexpr auto factory = [] {
        std::array<Preset, ampHeadLibrary::presets.size()> patches {};
        for (size_t i = 0; i < patches.size(); ++i)
        {
            const auto& entry = ampHeadLibrary::presets[i];
            auto& patch = patches[i];
            patch.name = entry.name;
            patch.group = static_cast<size_t>(AmpHead::studioAmpType(ampHeadLibrary::models[entry.model].profile));
            if (entry.model < AmpHead::headModels.size()) patch.values.front() = static_cast<float>(entry.model);
            else patch.values.back() = static_cast<float>(entry.model - AmpHead::headModels.size() + 1);
            std::copy(entry.controls.begin(), entry.controls.end(), patch.values.begin() + 1);
        }
        return patches;
    }();

    static void drawType(juce::Graphics& g, int index)
    {
        const auto type = static_cast<AmpHead::Type>(index);
        juce::Path glyph;
        if (type == AmpHead::Type::bass)
        {
            glyph.startNewSubPath(-6.f, 9.f);
            glyph.cubicTo(7.f, 5.f, 7.f, -8.f, 0.f, -8.f);
            glyph.cubicTo(-5.f, -8.f, -7.f, -4.f, -4.f, -2.f);
            g.fillEllipse(-6.5f, -4.3f, 4.3f, 4.3f);
            g.fillEllipse(7.2f, -7.3f, 2.6f, 2.6f);
            g.fillEllipse(7.2f, -1.8f, 2.6f, 2.6f);
        }
        else if (type == AmpHead::Type::highGain)
        {
            glyph.startNewSubPath(-12.f, 6.f);
            glyph.lineTo(-7.f, 6.f);
            glyph.lineTo(-7.f, -6.f);
            glyph.lineTo(1.f, -6.f);
            glyph.lineTo(1.f, 6.f);
            glyph.lineTo(9.f, 6.f);
            glyph.lineTo(9.f, -6.f);
            glyph.lineTo(12.f, -6.f);
        }
        else
        {
            for (int sample = 0; sample <= 32; ++sample)
            {
                const auto fraction = sample / 32.f;
                const auto wave = std::sin(juce::MathConstants<float>::twoPi * fraction);
                const auto height = type == AmpHead::Type::crunch ? 8.4f * AmpHead::softClip(2.2f * wave) : 7.5f * wave;
                if (sample == 0) glyph.startNewSubPath(-12.f, -height);
                else glyph.lineTo(-12.f + 24.f * fraction, -height);
            }
        }
        g.strokePath(glyph, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    static void drawHead(juce::Graphics& g, int index)
    {
        using ampHeadLibrary::Face;
        const auto& model = ampHeadLibrary::models[static_cast<size_t>(index)];
        const auto width = model.face == Face::narrow ? 20.f : 25.f;
        const auto top = model.face == Face::slim ? -4.f : -7.f;
        const juce::Rectangle<float> shell(-width * .5f, top, width, 8.f - top);
        g.drawRoundedRectangle(shell, 2.f, 1.25f);
        if (model.face == Face::rack)
        {
            g.drawVerticalLine(-9, shell.getY() + 2.f, shell.getBottom() - 2.f);
            g.drawVerticalLine(9, shell.getY() + 2.f, shell.getBottom() - 2.f);
        }
        else
        {
            juce::Path handle;
            handle.startNewSubPath(-4.f, top);
            handle.quadraticTo(-4.f, top - 4.f, 0.f, top - 4.f);
            handle.quadraticTo(4.f, top - 4.f, 4.f, top);
            g.strokePath(handle, juce::PathStrokeType(1.3f));
        }
        const auto controls = shell.reduced(model.face == Face::rack ? 4.f : 3.f, 0.f);
        g.drawHorizontalLine(1, controls.getX(), controls.getRight());
        if (model.face != Face::slim)
            for (float x = controls.getX() + 2.f; x < controls.getRight() - 1.f; x += 3.f)
                g.drawLine(x, top + 2.f, x, -1.f, .85f);
        const auto pitch = controls.getWidth() / (model.knobs + 1);
        for (int i = 1; i <= model.knobs; ++i)
            g.fillEllipse(controls.getX() + pitch * i - 1.f, 3.5f, 2.f, 2.f);
    }

    class TransferView final : public juce::Component
    {
    public:
        explicit TransferView(AmpHeadIvoryEditor& owner) : editor(owner)
        {
            setComponentID("amp-head-transfer");
            setTitle(tr("Preamp transfer"));
            typeName.setComponentID("amp-head-screen-type");
            modelName.setComponentID("amp-head-screen-model");
            for (auto* label : {&typeName, &modelName})
            {
                label->setJustificationType(juce::Justification::centredRight);
                label->setColour(juce::Label::textColourId, reverbLab::mint.withAlpha(.85f));
                label->setFont(juce::FontOptions(12.f));
                label->setBorderSize({});
                label->setInterceptsMouseClicks(false, false);
                addAndMakeVisible(*label);
            }
        }

        void refreshSelection()
        {
            const auto index = editor.modelIndex();
            const auto name = tr(AmpHead::typeNames[editor.category]);
            const auto browsing = editor.category != categoryFor(index);
            typeName.setText(browsing ? trf("Browsing {0}", {name}) : name, juce::dontSendNotification);
            modelName.setText(tr(ampHeadLibrary::models[index].name), juce::dontSendNotification);
            modelName.setVisible(editor.currentPreset().has_value());
            repaint();
        }

        void resized() override
        {
            auto area = screenContent();
            auto top = area.removeFromTop(22);
            typeName.setBounds(top.removeFromRight(top.getWidth() / 2));
            auto second = area.removeFromTop(16);
            modelName.setBounds(second.removeFromRight(second.getWidth() / 2));
        }

        void paint(juce::Graphics& g) override
        {
            reverbLab::screen(g, getLocalBounds().toFloat());
            const auto plot = screenContent().withTrimmedTop(22 + 16 + Controls::padding).toFloat();
            if (plot.isEmpty()) return;
            g.setColour(reverbLab::mint.withAlpha(.16f));
            for (int i = 0; i <= 8; ++i)
                g.drawVerticalLine(juce::roundToInt(plot.getX() + plot.getWidth() * i / 8.f), plot.getY(), plot.getBottom());
            for (int i = 0; i <= 4; ++i)
                g.drawHorizontalLine(juce::roundToInt(plot.getY() + plot.getHeight() * i / 4.f), plot.getX(), plot.getRight());
            const auto profileIndex = ampHeadLibrary::models[editor.modelIndex()].profile;
            const auto profile = AmpHead::selectedProfile(profileIndex);
            const auto drive = static_cast<float>(editor.dials.front().getValue());
            const auto gain = profile.input * juce::Decibels::decibelsToGain((drive - 5.f) * 3.f);
            const auto bias = AmpHead::softClip(profile.bias);
            juce::Path curve;
            for (int i = 0; i <= 144; ++i)
            {
                const auto fraction = i / 144.f;
                auto output = AmpHead::softClip(gain * (2.f * fraction - 1.f) + profile.bias) - bias;
                if (AmpHead::usesCascade(profileIndex)) output = AmpHead::softClip(profile.cascade * output);
                const auto x = plot.getX() + fraction * plot.getWidth();
                const auto y = plot.getCentreY() - output * plot.getHeight() * .40f;
                if (i == 0) curve.startNewSubPath(x, y);
                else curve.lineTo(x, y);
            }
            g.setColour(reverbLab::amber.withAlpha(.19f));
            g.strokePath(curve, juce::PathStrokeType(6.f));
            g.setColour(reverbLab::amber);
            g.strokePath(curve, juce::PathStrokeType(1.8f));
        }

    private:
        juce::Rectangle<int> screenContent() const
        {
            return getLocalBounds().reduced(Controls::padding + reverbLab::screenGlassInset);
        }

        AmpHeadIvoryEditor& editor;
        juce::Label typeName, modelName;
    };

    juce::RangedAudioParameter& parameter(size_t i) const
    {
        return *static_cast<juce::RangedAudioParameter*>(effect.getParameters()[static_cast<int>(i)]);
    }

    size_t modelIndex()
    {
        auto& classic = draft.parameter(*effect.model);
        auto& expanded = draft.parameter(*effect.expandedHead);
        return AmpHead::headSelection(juce::roundToInt(classic.convertFrom0to1(classic.getValue())),
                                      juce::roundToInt(expanded.convertFrom0to1(expanded.getValue())));
    }

    Sound presetSound(size_t index) const
    {
        auto values = factory[index].values;
        for (size_t i = 0; i < values.size(); ++i) values[i] = parameter(i).convertTo0to1(values[i]);
        return values;
    }

    std::optional<size_t> currentPreset()
    {
        const auto index = modelIndex();
        const auto sound = draft.values();
        for (size_t i = 0; i < factory.size(); ++i)
            if (ampHeadLibrary::presets[i].model == index)
            {
                const auto preset = presetSound(i);
                if (std::equal(sound.begin() + 1, sound.end() - 1, preset.begin() + 1,
                    [](float a, float b) { return std::abs(a - b) < .00001f; })) return i;
            }
        return {};
    }

    void refreshModel()
    {
        const auto next = modelIndex();
        if (selected == next) return;
        selected = next;
        category = categoryFor(selected);
        layoutSelectors();
        display.refreshSelection();
        presetName.refresh();
    }

    void layoutSelectors()
    {
        auto row = selectorBounds;
        for (size_t i = 0; i < types.size(); ++i)
        {
            types[i].setBounds(row.removeFromLeft(reverbLab::selectorSize));
            types[i].setToggleState(i == category, juce::dontSendNotification);
            row.removeFromLeft(Controls::padding);
        }
        row.removeFromLeft(2 * Controls::padding);
        for (size_t i = 0; i < heads.size(); ++i)
        {
            const auto visible = categoryFor(i) == category;
            heads[i].setVisible(visible);
            heads[i].setToggleState(i == selected, juce::dontSendNotification);
            if (!visible) continue;
            heads[i].setBounds(row.removeFromLeft(reverbLab::selectorSize));
            row.removeFromLeft(Controls::padding);
        }
    }

    void finish(bool keep)
    {
        draft.finish(keep);
        effect.audition.stop();
    }

    AmpHead& effect;
    PluginParameterDraft<Sound> draft;
    SettingsPage page {"Amp Head", "Shape guitar or bass before a speaker cabinet.", TrackBadge::amplifier, 0};
    reverbLab::HardwareLook look;
    TransferView display;
    instrumentPanel::PresetName presetName {"amp-head-current-preset"};
    std::array<instrumentPanel::SwitchButton, AmpHead::typeNames.size()> types;
    std::array<instrumentPanel::SwitchButton, modelCount> heads;
    std::array<ValueHintSlider, 6> dials;
    std::array<juce::Label, 6> labels;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 6> dialsAttached;
    std::unique_ptr<juce::ParameterAttachment> modelPick, expansionPick;
    std::unique_ptr<PluginPresetPanel> presets;
    juce::Rectangle<int> selectorBounds;
    size_t selected = modelCount, category = 0;
    juce::TooltipWindow tooltips {this, 550};
};
}
