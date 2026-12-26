#pragma once

#include "PluginPresetPanel.h"
#include "PluginGraph.h"
#include "PianoSelector.h"
#include "PluginValueButton.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
class EffectEditor final : public juce::AudioProcessorEditor
{
    using Grid = SettingsPanel;

public:
    EffectEditor(juce::AudioProcessor& processor, const char* title, const char* description,
                 const char* action = nullptr, std::function<void()> onAction = {},
                 std::unique_ptr<juce::Component> display = {},
                 int displayHeight = 112, int editorWidth = 525,
                 std::function<bool(const juce::RangedAudioParameter&)> showParameter = {})
        : AudioProcessorEditor(processor), page(title, description, TrackBadge::effects, 0), visual(std::move(display))
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(panel);
        if (visual) page.addAndMakeVisible(*visual);
        panel.addAndMakeVisible(scroll);
        scroll.setViewedComponent(&rows, false);
        scroll.setScrollBarsShown(true, false);
        for (auto* base : processor.getParameters())
        {
            auto& value = static_cast<juce::RangedAudioParameter&>(*base);
            if (showParameter && !showParameter(value)) continue;
            auto row = std::make_unique<Row>(value, look);
            rows.addAndMakeVisible(row->label);
            rows.addAndMakeVisible(row->control());
            fields.push_back(std::move(row));
        }
        if (action != nullptr)
        {
            styleButton(extra);
            setUiTitle(extra, action);
            setUiCaption(extra, action);
            setUiTooltip(extra, action);
            extra.onClick = std::move(onAction);
            rows.addAndMakeVisible(extra);
        }
        const int dialCount = static_cast<int>(std::count_if(fields.begin(), fields.end(),
            [](const auto& field) { return !field->choice.isBound(); }));
        const int columns = std::max(1, (editorWidth - 4 * Grid::padding) / 110);
        const int dialRows = (dialCount + columns - 1) / columns;
        const int otherRows = static_cast<int>(fields.size()) - dialCount + (action != nullptr ? 1 : 0);
        constexpr int dialHeight = 104;
        const int contentHeight = std::max(0, dialRows * (dialHeight + Grid::padding)
            + otherRows * (Grid::rowHeight + Grid::padding) - Grid::padding);
        page.layout = [this, columns, dialCount, displayHeight, contentHeight](juce::Rectangle<int> area) {
            if (visual)
            {
                auto plot = area.removeFromTop(displayHeight);
                if (embedded)
                    if (const auto* about = page.findChildWithID("plugin-about"))
                        plot.removeFromRight(about->getWidth() + Grid::padding);
                visual->setBounds(plot);
                area.removeFromTop(Grid::padding);
            }
            panel.setBounds(area);
            scroll.setBounds(panel.contentBounds());
            const auto scrollbar = contentHeight > scroll.getHeight() ? scroll.getScrollBarThickness() + Grid::padding : 0;
            rows.setSize(scroll.getWidth() - scrollbar, contentHeight);
            auto layout = rows.getLocalBounds();
            juce::Rectangle<int> strip;
            int remaining = dialCount, cells = 0;
            for (auto& field : fields)
            {
                if (field->choice.isBound()) continue;
                if (!cells)
                {
                    cells = std::min(columns, remaining);
                    strip = Grid::nextRow(layout, dialHeight);
                }
                auto cell = Grid::nextColumn(strip, cells);
                Grid::layoutKnob(cell, field->slider, field->label);
                --remaining;
                --cells;
            }
            for (auto& field : fields)
                if (field->choice.isBound())
                    field->choice.setBounds(Grid::fieldBounds(Grid::nextRow(layout), field->label));
            if (extra.isVisible())
                extra.setBounds(Grid::nextRow(layout).removeFromRight(150));
        };
        const int bodyHeight = Grid::titleHeight + 2 * Grid::padding + std::min(320, contentHeight);
        setSize(editorWidth, SettingsPage::headerHeight + bodyHeight + 2 * Grid::padding + (visual ? Grid::padding + displayHeight : 0));
    }

    void useEmbeddedPresentation()
    {
        embedded = true;
        page.hideEmbeddedHeader();
        setSize(getWidth(), getHeight() - SettingsPage::headerHeight);
    }

    void setChoiceIcon(const juce::AudioParameterChoice& parameter, instrumentPanel::IconPainter icon)
    {
        for (auto& field : fields)
            if (&field->source == &parameter) field->icon = icon;
    }

    void addHeaderAction(std::unique_ptr<juce::Button> action)
    {
        page.usePluginHeader();
        page.addHeaderAction(std::move(action));
    }

    void setChoiceDial(const juce::AudioParameterChoice& parameter)
    {
        for (auto& field : fields)
            if (&field->source == &parameter) field->useChoiceDial = true;
    }

    void setCustomChoiceSelector(const juce::AudioParameterChoice& parameter,
                                 std::unique_ptr<juce::Component> selector, int width)
    {
        for (auto& field : fields)
            if (&field->source == &parameter)
            {
                field->selectorWidth = width;
                field->selector = std::move(selector);
                break;
            }
    }

    enum class SelectorCaptions { hidden, visible };

    void useSpaceControlLayout(instrumentPanel::PresetPosition presetPosition = instrumentPanel::PresetPosition::screen,
                               SelectorCaptions captions = SelectorCaptions::hidden,
                               int groupGap = instrumentPanel::SpaceControls::groupGap, int dialPitchReference = 0)
    {
        spacePresetPosition = presetPosition;
        spaceSelectorCaptions = captions;
        spaceSelectorGroupGap = groupGap;
        spaceDialPitchReference = dialPitchReference;
    }

    void setIconChoiceMenu(const juce::AudioParameterChoice& parameter, instrumentPanel::IconPainter icon)
    {
        for (auto& field : fields)
            if (&field->source == &parameter) field->popupIcon = icon;
    }

    void setChoiceSlider(const juce::AudioParameterChoice& parameter, juce::StringArray captions = {})
    {
        for (auto& field : fields)
            if (&field->source == &parameter) field->slideCaptions = std::move(captions);
    }

    void setChoicePiano(const juce::AudioParameterChoice& parameter)
    {
        jassert(parameter.choices.size() == instrumentPanel::PianoSelector::noteCount);
        if (parameter.choices.size() != instrumentPanel::PianoSelector::noteCount) return;
        for (auto& field : fields)
            if (&field->source == &parameter) field->usesPiano = true;
    }

    void setActionIcon(instrumentPanel::IconPainter icon)
    {
        extra.icon = icon;
        extra.setWantsKeyboardFocus(true);
        Grid::styleLabel(extraCaption, extra.getTitle());
        extraCaption.setJustificationType(juce::Justification::centred);
        extraCaption.setBorderSize({});
        extraCaption.setFont(juce::FontOptions(13.f, juce::Font::bold));
        extraCaption.setColour(juce::Label::textColourId, reverbLab::ink);
        rows.addAndMakeVisible(extraCaption);
    }

    void bindPresetControls(const std::function<juce::RangedAudioParameter&(juce::RangedAudioParameter&)>& draftParameter)
    {
        for (auto& field : fields) field->bind(draftParameter(field->source));
    }

    void attachPresetLibrary(bool& open, std::unique_ptr<SoundPresetBrowser> browser,
                             std::function<void()> discard, std::function<void()> commit,
                             std::vector<juce::String> names, std::function<std::optional<size_t>()> current)
    {
        resetAudition = std::move(discard);
        if (auto* graph = dynamic_cast<PluginGraph*>(visual.get())) graph->useInstrumentScreen(spacePresetPosition.has_value());
        panel.setVisible(false);
        page.addAndMakeVisible(scroll);
        for (auto& field : fields)
        {
            field->label.setColour(juce::Label::textColourId, reverbLab::ink);
            const auto* option = dynamic_cast<const juce::AudioParameterChoice*>(&field->source);
            if (option)
            {
                field->choice.setVisible(false);
                field->choice.unbind();
            }
            if (option && !field->useChoiceDial)
            {
                field->label.setVisible(false);
                if (!field->selector && field->usesPiano)
                    field->selector = std::make_unique<instrumentPanel::PianoSelector>(*option, *field->bound);
                else if (!field->selector && field->popupIcon)
                {
                    field->selector = std::make_unique<instrumentPanel::IconChoiceMenu>(*option, *field->bound, field->popupIcon);
                    // In a full group gap the caption can extend beyond the key.
                    // Compact rows with adjacent sliders need the entire caption width reserved.
                    field->selectorWidth = spaceSelectorGroupGap >= instrumentPanel::SpaceControls::groupGap
                        ? reverbLab::selectorSize : instrumentPanel::IconChoiceMenu::captionWidth;
                }
                else if (!field->selector && field->slideCaptions)
                {
                    auto selector = std::make_unique<instrumentPanel::SlideSelector>(*option, *field->bound, *field->slideCaptions);
                    field->selectorWidth = selector->preferredWidth();
                    field->selector = std::move(selector);
                }
                else if (!field->selector)
                {
                    const auto showCaption = !spacePresetPosition || spaceSelectorCaptions == SelectorCaptions::visible;
                    auto selector = std::make_unique<instrumentPanel::Selector>(*option, field->icon, showCaption);
                    selector->bind(*field->bound);
                    field->selectorWidth = selector->preferredWidth();
                    field->selector = std::move(selector);
                }
                if (spacePresetPosition && field->usesPiano) page.addAndMakeVisible(*field->selector);
                else rows.addAndMakeVisible(*field->selector);
            }
            else
            {
                if (option)
                {
                    Grid::styleParameterSlider(field->slider, hardware, option->getName(128), true);
                    field->slider.setComponentID(option->paramID + "-dial");
                    field->slider.setScrollWheelEnabled(false);
                    field->slider.setWantsKeyboardFocus(true);
                    field->dial = std::make_unique<juce::SliderParameterAttachment>(*field->bound, field->slider, nullptr);
                    field->readout = std::make_unique<instrumentPanel::ChoiceReadout>(*option, *field->bound);
                    rows.addAndMakeVisible(field->slider);
                    rows.addAndMakeVisible(*field->readout);
                }
                field->slider.setLookAndFeel(&hardware);
                if (spacePresetPosition)
                {
                    if (spacePresetPosition == instrumentPanel::PresetPosition::screen)
                        field->label.setFont(juce::FontOptions(14.f, juce::Font::bold));
                    field->label.setBorderSize({});
                    field->label.setJustificationType(juce::Justification::centred);
                }
            }
        }
        if (extra.isVisible())
        {
            extra.setLookAndFeel(&hardware);
            extra.setColour(juce::TextButton::textColourOffId, reverbLab::ink);
        }
        presetName = std::make_unique<instrumentPanel::PresetName>("effect-current-preset");
        presetName->names = std::move(names);
        presetName->current = current;
        presetName->refresh();
        page.addAndMakeVisible(*presetName);
        page.layout = [this](juce::Rectangle<int> area) {
            if (spacePresetPosition) layoutSpaceInstrument(area);
            else layoutInstrument(area);
        };
        using Layout = instrumentPanel::SpaceControls;
        const auto stripPadding = 2 * (reverbLab::faceplateInset + 2 * Layout::padding);
        const auto dialClearance = hasChoiceReadout() ? Layout::dialSize - reverbLab::selectorSize : 0;
        const auto dialWidth = spaceDialPitchReference > 0
            ? spaceDialCount() * Layout::dialPitch(spaceDialPitchReference) + stripPadding : 0;
        const int width = spacePresetPosition ? std::max({Layout::width, dialWidth, spaceSelectorWidth() + stripPadding + dialClearance})
                                             : Layout::width;
        setSize(width,
                compactEditorHeight - instrumentPanel::footerHeight - 2 * reverbLab::faceplateInset);
        presets = std::make_unique<PluginPresetPanel>(*this, page, open, std::move(browser),
                                                      "effect-factory-presets", "effect-presets-browser");
        presets->current = std::move(current);
        presets->usePresetFooter("effect-presets", resetAudition, std::move(commit));
        setSize(getWidth(), requiredHeight);
    }

    void refreshPresetName() { if (presetName) presetName->refresh(); }
    void hidePresetName()
    {
        if (!presetName) return;
        presetName->setVisible(false);
        page.resized();
    }

    ~EffectEditor() override { if (resetAudition) resetAudition(); }
    void resized() override
    {
        if (presets) presets->layoutFooter();
        else page.setBounds(getLocalBounds());
    }
    void paint(juce::Graphics& g) override
    {
        if (presets) instrumentPanel::paint(g, getLocalBounds());
        else g.fillAll(studio::panel);
    }

private:
    bool hasChoiceReadout() const
    {
        return std::any_of(fields.begin(), fields.end(), [](const auto& field) { return field->readout != nullptr; });
    }

    int spaceDialCount() const
    {
        return static_cast<int>(std::count_if(fields.begin(), fields.end(),
            [](const auto& field) { return !field->selector; }));
    }

    int spaceSelectorWidth() const
    {
        int total = 0, count = 0;
        for (const auto& field : fields)
        {
            const int width = field->readout ? reverbLab::selectorSize
                            : field->selector && !field->usesPiano ? field->selectorWidth : 0;
            total += width;
            count += width > 0 ? 1 : 0;
        }
        if (extra.isVisible() && extra.icon)
        {
            total += reverbLab::selectorSize;
            ++count;
        }
        return total + spaceSelectorGroupGap * std::max(0, count - 1);
    }

    void layoutSpaceInstrument(juce::Rectangle<int> body)
    {
        using Layout = instrumentPanel::SpaceControls;
        // Program Bank draws its patch inside the display. Reserve only a
        // dial row when no selectors or faceplate readout occupy the strip.
        const bool dialsOnly = !presetName->isVisible() && spaceSelectorWidth() == 0;
        auto rack = Layout::reserve(body);
        if (dialsOnly)
        {
            // Extend the display into the vacant selector area without moving
            // the dial row or losing the standard bottom padding.
            rack.removeFromTop(Layout::dialTop - Layout::padding);
            body.setBottom(rack.getY());
        }
        for (auto& field : fields)
            if (field->usesPiano)
            {
                using Piano = instrumentPanel::PianoSelector;
                auto space = body.removeFromRight(Piano::preferredWidth);
                field->selector->setBounds(space.withSizeKeepingCentre(space.getWidth(), Piano::preferredHeight));
                body.removeFromRight(Layout::padding);
            }
        visual->setBounds(body);
        const auto nameOnScreen = spacePresetPosition == instrumentPanel::PresetPosition::screen;
        if (auto* graph = dynamic_cast<PluginGraph*>(visual.get())) graph->setShowsPresetName(nameOnScreen);
        if (nameOnScreen)
            presetName->placeOnScreen(body.toFloat());
        else
            presetName->placeOnFaceplate(Layout::selectorRow(rack));
        scroll.setBounds(rack);
        rows.setSize(rack.getWidth(), rack.getHeight());

        const auto dialCount = spaceDialCount();
        const auto hasAction = extra.isVisible() && extra.icon;
        const auto strip = spaceSelectorCaptions == SelectorCaptions::visible
            ? Layout::selectorRow(rows.getLocalBounds())
            : Layout::uncaptionedSelectorRow(rows.getLocalBounds());
        auto selectorRow = strip.withSizeKeepingCentre(spaceSelectorWidth(), strip.getHeight());
        auto dialRow = Layout::dialRow(rows.getLocalBounds(), dialCount, spaceDialPitchReference);
        if (dialsOnly) dialRow = dialRow.withY(Layout::padding).withHeight(Layout::dialSize + Layout::labelHeight);
        const auto pitch = dialRow.getWidth() / std::max(1, dialCount);
        for (auto& field : fields)
        {
            if (field->usesPiano) continue;
            if (field->selector)
            {
                auto bounds = selectorRow.removeFromLeft(field->selectorWidth);
                if (field->popupIcon)
                    bounds = bounds.withSizeKeepingCentre(instrumentPanel::IconChoiceMenu::captionWidth, bounds.getHeight());
                field->selector->setBounds(bounds);
                selectorRow.removeFromLeft(spaceSelectorGroupGap);
            }
            else
            {
                auto column = dialRow.removeFromLeft(pitch);
                if (field->readout)
                {
                    field->readout->setBounds(selectorRow.removeFromLeft(reverbLab::selectorSize).withHeight(reverbLab::selectorSize));
                    selectorRow.removeFromLeft(spaceSelectorGroupGap);
                }
                field->slider.setBounds(column.removeFromTop(Layout::dialSize).withSizeKeepingCentre(Layout::dialSize, Layout::dialSize));
                field->label.setBounds(column.removeFromTop(Layout::labelHeight));
            }
        }
        if (hasAction)
        {
            extra.setBounds(selectorRow.removeFromTop(reverbLab::selectorSize));
            extraCaption.setBounds(selectorRow.expanded(Layout::padding, 0));
        }
    }

    void layoutInstrument(juce::Rectangle<int> area)
    {
        constexpr int gap = Grid::padding;
        constexpr int dialSize = 88, dialHeight = dialSize + 18;
        constexpr int selectorHeight = reverbLab::selectorSize + reverbLab::selectorCaptionHeight;
        const int width = area.getWidth() - 2 * gap;
        struct Group { juce::Component* control; int width; };
        std::vector<Group> groups;
        const auto hasPiano = std::any_of(fields.begin(), fields.end(),
            [](const auto& field) { return field->usesPiano; });
        int controlsY = hasPiano ? 0 : gap;
        int controlRows = 0;
        int count = 0;
        for (auto& field : fields)
        {
            if (field->usesPiano)
            {
                using Piano = instrumentPanel::PianoSelector;
                const auto pianoWidth = std::min(width, Piano::preferredWidth);
                field->selector->setBounds((area.getWidth() - pianoWidth) / 2, controlsY, pianoWidth, Piano::preferredHeight);
                controlsY += Piano::preferredHeight + gap;
                ++controlRows;
            }
            else if (field->selector) groups.push_back({field->selector.get(), field->selectorWidth});
            else ++count;
        }
        if (extra.icon) groups.push_back({&extra, reverbLab::selectorSize});

        for (size_t first = 0; first < groups.size();)
        {
            size_t end = first + 1;
            int stripWidth = std::min(width, groups[first].width);
            while (end < groups.size() && stripWidth + instrumentPanel::SpaceControls::groupGap + groups[end].width <= width)
                stripWidth += instrumentPanel::SpaceControls::groupGap + groups[end++].width;
            int x = (area.getWidth() - stripWidth) / 2;
            for (size_t i = first; i < end; ++i)
            {
                const int keyWidth = std::min(width, groups[i].width);
                juce::Rectangle<int> slot(x, controlsY, keyWidth, selectorHeight);
                if (groups[i].control == &extra)
                {
                    extra.setBounds(slot.removeFromTop(reverbLab::selectorSize).withSizeKeepingCentre(reverbLab::selectorSize, reverbLab::selectorSize));
                    extraCaption.setBounds(slot.expanded(gap + 2, 0));
                }
                else groups[i].control->setBounds(slot);
                x += keyWidth + instrumentPanel::SpaceControls::groupGap;
            }
            controlsY += selectorHeight + gap;
            ++controlRows;
            first = end;
        }
        if (extra.isVisible() && !extra.icon)
        {
            extra.setBounds((area.getWidth() - 100) / 2, controlsY, 100, Grid::rowHeight);
            controlsY += Grid::rowHeight + gap;
            ++controlRows;
        }
        if (count > 0)
        {
            const int pitch = std::min(148, width / count);
            int x = (area.getWidth() - count * pitch) / 2;
            for (auto& field : fields)
                if (!field->selector)
                {
                    field->slider.setBounds(x + (pitch - dialSize) / 2, controlsY, dialSize, dialSize);
                    field->label.setBounds(x, controlsY + dialSize, pitch, 18);
                    field->label.setJustificationType(juce::Justification::centred);
                    x += pitch;
                }
            controlsY += dialHeight + gap;
            ++controlRows;
        }
        constexpr int screenHeight = 244;
        const bool presetOnScreen = visual && controlRows > 1;
        if (visual)
        {
            visual->setBounds(area.removeFromTop(screenHeight));
            area.removeFromTop(gap);
        }
        auto* graph = dynamic_cast<PluginGraph*>(visual.get());
        if (graph) graph->setShowsPresetName(presetOnScreen);
        if (presetOnScreen)
        {
            const auto screen = visual->getBounds();
            presetName->placeOnScreen(graph ? graph->paintedFrame(screen) : screen.toFloat());
            if (!hasPiano)
                area.removeFromTop(Grid::rowHeight + gap);
        }
        else
        {
            presetName->placeOnFaceplate(area.removeFromTop(Grid::rowHeight));
            area.removeFromTop(gap);
        }
        requiredHeight = std::max(compactEditorHeight, area.getY() + controlsY + gap
                                                      + 2 * reverbLab::faceplateInset + instrumentPanel::footerHeight);
        const int controlHeight = std::min(controlsY, area.getHeight());
        scroll.setBounds(area.withSizeKeepingCentre(area.getWidth(), controlHeight));
        rows.setSize(area.getWidth(), controlsY);
    }

    struct Row
    {
        Row(juce::RangedAudioParameter& parameter, FaderLook& look) : source(parameter)
        {
            const auto name = parameter.getName(128);
            Grid::styleLabel(label, name);
            if (dynamic_cast<juce::AudioParameterChoice*>(&parameter) == nullptr)
            {
                Grid::styleParameterSlider(slider, look, name, true);
                slider.setTitle(name);
                slider.setTooltip(name);
            }
            bind(parameter);
        }

        void bind(juce::RangedAudioParameter& parameter)
        {
            bound = &parameter;
            if (auto* option = dynamic_cast<juce::AudioParameterChoice*>(&source))
                choice.bind(parameter, option->choices, source.getName(128));
            else
            {
                dial.reset();
                dial = std::make_unique<juce::SliderParameterAttachment>(parameter, slider, nullptr);
            }
        }

        ~Row() { slider.setLookAndFeel(nullptr); }
        juce::Component& control()
        {
            return choice.isBound() ? static_cast<juce::Component&>(choice) : static_cast<juce::Component&>(slider);
        }

        juce::RangedAudioParameter& source;
        juce::RangedAudioParameter* bound = nullptr;
        instrumentPanel::IconPainter icon = nullptr, popupIcon = nullptr;
        std::optional<juce::StringArray> slideCaptions;
        bool usesPiano = false;
        bool useChoiceDial = false;
        std::unique_ptr<instrumentPanel::ChoiceReadout> readout;
        std::unique_ptr<juce::Component> selector;
        int selectorWidth = 0;
        juce::Label label;
        ValueHintSlider slider;
        PluginValueButton choice;
        std::unique_ptr<juce::SliderParameterAttachment> dial;
    };

    reverbLab::HardwareLook hardware;
    SettingsPage page;
    SettingsPanel panel {"Processor settings"};
    FaderLook look {FaderLook::RotaryScale::valueArc};
    juce::Component rows;
    juce::Viewport scroll;
    instrumentPanel::SwitchButton extra;
    juce::Label extraCaption;
    std::function<void()> resetAudition;
    std::vector<std::unique_ptr<Row>> fields;
    std::unique_ptr<juce::Component> visual;
    static constexpr int compactEditorHeight = instrumentPanel::SpaceControls::height;
    bool embedded = false;
    int requiredHeight = compactEditorHeight;
    std::optional<instrumentPanel::PresetPosition> spacePresetPosition;
    SelectorCaptions spaceSelectorCaptions = SelectorCaptions::hidden;
    int spaceSelectorGroupGap = instrumentPanel::SpaceControls::groupGap, spaceDialPitchReference = 0;
    std::unique_ptr<instrumentPanel::PresetName> presetName;
    std::unique_ptr<PluginPresetPanel> presets;
    juce::TooltipWindow tips {this, 550};
};

class ParameterEffect : public juce::AudioPluginInstance
{
public:
    explicit ParameterEffect(bool instrument = false)
        : AudioPluginInstance(instrument ? BusesProperties{}.withOutput("Output", juce::AudioChannelSet::stereo(), true)
                                        : BusesProperties{}.withInput("Input", juce::AudioChannelSet::stereo(), true)
                                                           .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return true; }
    void releaseResources() override {}
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& result) override
    {
        juce::MemoryOutputStream stream(result, false);
        stream.writeInt(1);
        writeParameters(stream);
    }

    void setStateInformation(const void* data, int size) override
    {
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() == 1 && stream.getNumBytesRemaining() == parameterBytes())
            readParameters(stream);
    }

protected:
    template <typename T, typename... Args>
    T* parameter(const juce::String& id, const juce::String& name, Args&&... args)
    {
        auto value = std::make_unique<T>(juce::ParameterID{id, 1}, tr(name), std::forward<Args>(args)...);
        auto* result = value.get();
        addHostedParameter(std::move(value));
        return result;
    }

    juce::AudioParameterFloat* amount(const juce::String& id, const juce::String& name,
                                      float low, float high, float step, float initial, const char* units, float skew = 1)
    {
        return parameter<juce::AudioParameterFloat>(id, name, juce::NormalisableRange<float>{low, high, step, skew},
            initial, juce::AudioParameterFloatAttributes{}.withLabel(units));
    }

    juce::AudioParameterChoice* options(const char* id, const char* name, std::initializer_list<const char*> values,
                                       int initial = 0)
    {
        juce::StringArray choices;
        for (const auto* item : values) choices.add(tr(item));
        return parameter<juce::AudioParameterChoice>(id, name, choices, initial);
    }

    static juce::PluginDescription describe(const char* id, const char* name, int number)
    {
        juce::PluginDescription result;
        result.name = name;
        result.descriptiveName = tr(name);
        result.fileOrIdentifier = id;
        result.uniqueId = number;
        result.manufacturerName = result.pluginFormatName = "uDAW";
        result.category = tr("Built-in");
        result.numInputChannels = result.numOutputChannels = 2;
        return result;
    }

    int64_t parameterBytes() const { return static_cast<int64_t>(getParameters().size()) * sizeof(float); }
    void writeParameters(juce::MemoryOutputStream& stream) const
    {
        for (const auto* value : getParameters()) stream.writeFloat(value->getValue());
    }

    void readParameters(juce::MemoryInputStream& stream)
    {
        for (auto* parameter : getParameters())
        {
            const auto number = stream.readFloat();
            if (std::isfinite(number)) parameter->setValueNotifyingHost(std::clamp(number, 0.0f, 1.0f));
        }
    }
};
}
