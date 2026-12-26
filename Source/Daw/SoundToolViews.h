#pragma once

#include "TimelineControls.h"
#include "AutomationTargets.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class SoundToolView : public juce::Component, private juce::FocusChangeListener
{
public:
    SoundToolView(const char* title, const char* detail, TrackBadge badge, const char* panelTitle,
                  const char* action = "Apply")
        : page(title, detail, badge, 6), frame(panelTitle), done(action)
    {
        viewport.setViewedComponent(&panelContent, false);
        viewport.setScrollBarsShown(true, false);
        frame.addAndMakeVisible(viewport);
        page.addAndMakeVisible(frame);
        page.layout = [this](juce::Rectangle<int> bounds) {
            frame.setBounds(bounds);
            layoutSettingsScroll(viewport, panelContent, frame.contentBounds(), minimumRowsHeight);
            if (layout) layout(panelContent.getLocalBounds());
        };
        addAndMakeVisible(page);
        for (auto* button : {&cancel, &done})
        {
            setUiTitle(*button, button->getButtonText());
            styleButton(*button);
            button->setWantsKeyboardFocus(true);
            addAndMakeVisible(*button);
        }
        done.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        done.onClick = [this] { if (!apply || apply()) close(); };
        cancel.onClick = [this] { close(); };
        status.setColour(juce::Label::textColourId, secondary);
        status.setBorderSize({});
        addAndMakeVisible(status);
        juce::Desktop::getInstance().addFocusChangeListener(this);
    }

    ~SoundToolView() override
    {
        juce::Desktop::getInstance().removeFocusChangeListener(this);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds();
        const auto footer = area.removeFromBottom(settingsFooterHeight + SettingsPanel::padding)
            .withTrimmedBottom(SettingsPanel::padding).reduced(SettingsPanel::padding, 0);
        if (cancel.isVisible())
            status.setBounds(layoutSettingsFooter(footer, cancel, done));
        else
        {
            done.setBounds(footer.withLeft(footer.getRight() - settingsButtonWidth));
            status.setBounds(footer.withTrimmedRight(settingsButtonWidth + SettingsPanel::padding));
        }
        page.setBounds(area);
    }
    void setStatus(const juce::String& message) { status.setText(tr(message), juce::dontSendNotification); }

protected:
    // A display can constrain the client below the full page height.
    // Follow keyboard focus without moving the fixed header or footer.
    void globalFocusChanged(juce::Component* focused) override
    {
        if (!focused || !panelContent.isParentOf(focused) || !isShowing()) return;
        const auto visible = viewport.getViewArea();
        const auto row = panelContent.getLocalArea(focused, focused->getLocalBounds());
        if (row.getHeight() > visible.getHeight()) return;
        if (row.getY() < visible.getY())
            viewport.setViewPosition(0, row.getY());
        else if (row.getBottom() > visible.getBottom())
            viewport.setViewPosition(0, row.getBottom() - visible.getHeight());
    }

    juce::Rectangle<int> withScrollGutter(juce::Rectangle<int> area)
    {
        return area.withTrimmedRight(viewport.getVerticalScrollBar().isVisible() ? SettingsPanel::padding : 0);
    }

    void setPreferredSize(int width, int height)
    {
        const auto contentHeight = std::max(0, height - dialogChromeHeight);
        setPreferredContentSize(width, contentHeight, contentHeight);
    }

    void setPreferredContentSize(int width, int contentHeight, int minimumContentHeight)
    {
        minimumRowsHeight = minimumContentHeight;
        setSize(width, contentHeight + dialogChromeHeight);
    }

    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
        {
            if (dialog->isCurrentlyModal()) dialog->exitModalState(0);
            else dialog->setVisible(false);
        }
    }
    void makeLive()
    {
        cancel.setVisible(false);
        setUiCaption(done, "Close");
        setUiTitle(done, "Close");
    }
    void addRow(juce::Label& label, juce::Component& field, const char* name)
    {
        SettingsPanel::styleLabel(label, name);
        setUiTitle(field, name);
        panelContent.addAndMakeVisible(label);
        panelContent.addAndMakeVisible(field);
    }
    void placeRow(juce::Rectangle<int>& area, juce::Label& label, juce::Component& field)
    {
        field.setBounds(SettingsPanel::fieldBounds(SettingsPanel::nextRow(area), label));
    }
    static void configureSlider(juce::Slider& field, double min, double max, double step, double value)
    {
        field.setSliderStyle(juce::Slider::LinearHorizontal);
        field.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 23);
        field.setColour(juce::Slider::backgroundColourId, background.interpolatedWith(secondary, 0.70f));
        field.setColour(juce::Slider::thumbColourId, text);
        field.setColour(juce::Slider::trackColourId, accent);
        field.setColour(juce::Slider::textBoxBackgroundColourId, background);
        field.setColour(juce::Slider::textBoxOutlineColourId, grid);
        field.setColour(juce::Slider::textBoxTextColourId, text);
        field.setRange(min, max, step);
        field.setValue(value, juce::dontSendNotification);
    }
    template<class Choices>
    static void configureChoice(juce::ComboBox& choice, const Choices& names, int value)
    {
        int id = 0;
        for (const auto* name : names) choice.addItem(tr(name), ++id);
        choice.setSelectedId(value + 1, juce::dontSendNotification);
    }

    SettingsPage page;
    static constexpr int dialogChromeHeight = SettingsPage::headerHeight + settingsFooterHeight +
                                              SettingsPanel::titleHeight + 5 * SettingsPanel::padding;
    SettingsPanel frame;
    juce::Component panelContent;
    juce::Viewport viewport;
    int minimumRowsHeight = 0;
    juce::TextButton cancel {"Cancel"}, done;
    juce::Label status;
    std::function<void(juce::Rectangle<int>)> layout;
    std::function<bool()> apply;
};

class GuitarRigView final : public SoundToolView
{
public:
    explicit GuitarRigView(std::optional<GuitarRig> settings)
        : SoundToolView("Legacy guitar rig", "This rig processes the track before its insert chain.",
                        TrackBadge::electricGuitar, "Rig"),
          current(settings.value_or(GuitarRig::preset(0)))
    {
        const std::array choiceNames {"Preset", "Amp", "Cabinet", "Microphone"};
        for (size_t i = 0; i < choices.size(); ++i)
        {
            SettingsPanel::styleChoice(choices[i], choiceNames[i]);
            addRow(choiceLabels[i], choices[i], choiceNames[i]);
        }
        configureChoice(choices[0], GuitarRig::amps, current.amp);
        configureChoice(choices[1], GuitarRig::amps, current.amp);
        configureChoice(choices[2], GuitarRig::cabinets, current.cabinet);
        configureChoice(choices[3], GuitarRig::microphones, current.microphone);
        choices[0].onChange = [this] {
            current = GuitarRig::preset(choices[0].getSelectedId() - 1);
            enabled.setToggleState(true, juce::dontSendNotification);
            loadValues();
        };
        const std::array sliderNames {"Drive", "Tone", "Output"};
        for (size_t i = 0; i < levels.size(); ++i)
        {
            configureSlider(levels[i], 0, 100, 1, 50);
            addRow(levelLabels[i], levels[i], sliderNames[i]);
        }
        setUiCaption(enabled, "Enable rig");
        enabled.setToggleState(true, juce::dontSendNotification);
        panelContent.addAndMakeVisible(enabled);
        for (size_t i = 0; i < pedals.size(); ++i)
        {
            auto& pedal = pedals[i];
            for (auto* component : std::array<juce::Component*, 4>{&pedal.enabled, &pedal.amount, &pedal.up, &pedal.down})
                panelContent.addAndMakeVisible(*component);
            configureSlider(pedal.amount, 0, 100, 1, 35);
            pedal.up.onClick = [this, i] { movePedal(i, -1); };
            pedal.down.onClick = [this, i] { movePedal(i, 1); };
        }
        styleButton(preview);
        panelContent.addAndMakeVisible(preview);
        preview.onClick = [this] { if (audition) audition(read()); };
        apply = [this] { return commit && commit(enabled.getToggleState() ? std::optional{read()} : std::nullopt); };
        layout = [this](juce::Rectangle<int> area) {
            auto actions = SettingsPanel::nextRow(area);
            preview.setBounds(actions.removeFromRight(92));
            enabled.setBounds(actions);
            for (size_t i = 0; i < choices.size(); ++i) placeRow(area, choiceLabels[i], choices[i]);
            for (size_t i = 0; i < levels.size(); ++i) placeRow(area, levelLabels[i], levels[i]);
            for (auto& pedal : pedals)
            {
                auto row = SettingsPanel::nextRow(area);
                pedal.enabled.setBounds(row.removeFromLeft(SettingsPanel::labelWidth));
                row.removeFromLeft(SettingsPanel::padding);
                pedal.down.setBounds(row.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
                row.removeFromRight(4);
                pedal.up.setBounds(row.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
                row.removeFromRight(SettingsPanel::padding);
                pedal.amount.setBounds(row);
            }
        };
        loadValues();
        setPreferredSize(580, 3 * SettingsPanel::padding + SettingsPage::headerHeight +
                     SettingsPanel::heightForRows(12) + settingsFooterHeight);
    }

    std::function<bool(std::optional<GuitarRig>)> commit;
    std::function<void(GuitarRig)> audition;

private:
    struct PedalControls
    {
        juce::ToggleButton enabled;
        juce::Slider amount;
        TrackIcon up {TrackIcon::Kind::up, "Move up", "Move pedal earlier"};
        TrackIcon down {TrackIcon::Kind::down, "Move down", "Move pedal later"};
    };
    GuitarRig read() const
    {
        auto result = current;
        result.amp = choices[1].getSelectedId() - 1;
        result.cabinet = choices[2].getSelectedId() - 1;
        result.microphone = choices[3].getSelectedId() - 1;
        result.gain = static_cast<float>(levels[0].getValue() / 100);
        result.tone = static_cast<float>(levels[1].getValue() / 100);
        result.level = static_cast<float>(levels[2].getValue() / 100);
        result.pedals = 0;
        for (size_t i = 0; i < pedals.size(); ++i)
        {
            const auto type = current.order[i];
            if (pedals[i].enabled.getToggleState()) result.pedals |= 1 << type;
            result.amounts[static_cast<size_t>(type)] = static_cast<float>(pedals[i].amount.getValue() / 100);
        }
        return result;
    }
    void movePedal(size_t index, int delta)
    {
        const auto to = static_cast<int>(index) + delta;
        if (!juce::isPositiveAndBelow(to, static_cast<int>(pedals.size()))) return;
        current = read();
        std::swap(current.order[index], current.order[static_cast<size_t>(to)]);
        loadValues();
    }
    void loadValues()
    {
        choices[1].setSelectedId(current.amp + 1, juce::dontSendNotification);
        choices[2].setSelectedId(current.cabinet + 1, juce::dontSendNotification);
        choices[3].setSelectedId(current.microphone + 1, juce::dontSendNotification);
        levels[0].setValue(100 * current.gain, juce::dontSendNotification);
        levels[1].setValue(100 * current.tone, juce::dontSendNotification);
        levels[2].setValue(100 * current.level, juce::dontSendNotification);
        for (size_t i = 0; i < pedals.size(); ++i)
        {
            const auto type = static_cast<size_t>(current.order[i]);
            setUiCaption(pedals[i].enabled, GuitarRig::pedalNames[type]);
            pedals[i].enabled.setToggleState((current.pedals & (1 << type)) != 0, juce::dontSendNotification);
            pedals[i].amount.setValue(100 * current.amounts[type], juce::dontSendNotification);
            pedals[i].up.setEnabled(i > 0);
            pedals[i].down.setEnabled(i + 1 < pedals.size());
        }
    }
    GuitarRig current;
    std::array<juce::Label, 4> choiceLabels;
    std::array<juce::ComboBox, 4> choices;
    std::array<juce::Label, 3> levelLabels;
    std::array<juce::Slider, 3> levels;
    std::array<PedalControls, GuitarRig::pedalCount> pedals;
    juce::ToggleButton enabled;
    juce::TextButton preview {"Preview"};
};

class PatchMacroView final : public SoundToolView
{
    class Pad final : public juce::Component
    {
    public:
        void paint(juce::Graphics& g) override
        {
            const auto box = getLocalBounds().toFloat().reduced(6);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2e5256), box.getTopRight(),
                                                    juce::Colour(0xff202632), box.getBottomLeft(), false));
            g.fillRoundedRectangle(box, 7.0f);
            g.setColour(secondary.withAlpha(0.35f));
            g.drawRoundedRectangle(box, 7.0f, 1.0f);
            g.drawVerticalLine(juce::roundToInt(box.getCentreX()), box.getY(), box.getBottom());
            g.drawHorizontalLine(juce::roundToInt(box.getCentreY()), box.getX(), box.getRight());
            const auto x = juce::jmap(position.x, box.getX(), box.getRight());
            const auto y = juce::jmap(position.y, box.getBottom(), box.getY());
            g.setColour(accent.withAlpha(0.30f));
            g.fillEllipse(x - 11, y - 11, 22, 22);
            g.setColour(accent);
            g.fillEllipse(x - 5, y - 5, 10, 10);
        }
        void mouseDown(const juce::MouseEvent& event) override
        {
            if (event.mods.isLeftButtonDown()) move(event, true);
        }
        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (event.mods.isLeftButtonDown()) move(event, false);
        }
        std::function<void(float, float, bool)> changed;
        juce::Point<float> position {0.5f, 0.5f};
    private:
        void move(const juce::MouseEvent& event, bool first)
        {
            const auto box = getLocalBounds().toFloat().reduced(6);
            if (changed && box.getWidth() > 0 && box.getHeight() > 0)
                changed((event.position.x - box.getX()) / box.getWidth(),
                        (box.getBottom() - event.position.y) / box.getHeight(), first);
        }
    };
public:
    explicit PatchMacroView(PatchMacros initial)
        : SoundToolView("Patch macros", "Shape the sound live. Save a setting in each morph corner.",
                        TrackBadge::synth, "Sound controls"), current(initial)
    {
        makeLive();
        for (size_t i = 0; i < sliders.size(); ++i)
        {
            configureSlider(sliders[i], 0, 100, 1, 100 * patchMacroRange(i).normalize(current.values[i]));
            addRow(labels[i], sliders[i], PatchMacros::names[i]);
            sliders[i].onDragStart = [this, i] { dragging = static_cast<int>(i); dragEdited = false; };
            sliders[i].onDragEnd = [this] { dragging = -1; };
            sliders[i].onValueChange = [this, i] {
                auto next = current;
                next.values[i] = patchMacroRange(i).denormalize(static_cast<float>(sliders[i].getValue() / 100));
                if (update(next, dragging < 0 || !dragEdited)) dragEdited = dragging >= 0;
            };
        }
        panelContent.addAndMakeVisible(pad);
        pad.position = {current.x, current.y};
        pad.changed = [this](float x, float y, bool first) {
            if (first) padEdited = false;
            auto next = current;
            next.morph(x, y);
            if (update(next, !padEdited)) padEdited = true;
        };
        for (size_t i = 0; i < corners.size(); ++i)
        {
            corners[i].setButtonText(tr("Store") + " " + juce::String(static_cast<int>(i) + 1));
            styleButton(corners[i]);
            panelContent.addAndMakeVisible(corners[i]);
            corners[i].onClick = [this, i] {
                auto next = current;
                next.corners[i] = current.values;
                update(next, true);
            };
        }
        layout = [this](juce::Rectangle<int> area) {
            for (size_t i = 0; i < sliders.size(); ++i) placeRow(area, labels[i], sliders[i]);
            auto footer = area.removeFromBottom(SettingsPanel::rowHeight);
            const auto width = (footer.getWidth() - 3 * SettingsPanel::padding) / 4;
            for (auto& button : corners)
            {
                button.setBounds(footer.removeFromLeft(width));
                footer.removeFromLeft(SettingsPanel::padding);
            }
            pad.setBounds(area.withTrimmedBottom(SettingsPanel::padding));
        };
        setPreferredSize(550, 470);
    }
    std::function<bool(const PatchMacros&, bool)> commit;
private:
    bool update(const PatchMacros& next, bool undoable)
    {
        if (next == current) return false;
        if (!commit || !commit(next, undoable))
        {
            setStatus("Select the original track to reopen its macros.");
            return false;
        }
        current = next;
        for (size_t i = 0; i < sliders.size(); ++i)
            sliders[i].setValue(patchMacroRange(i).normalize(current.values[i]) * 100, juce::dontSendNotification);
        pad.position = {current.x, current.y};
        pad.repaint();
        return true;
    }
    PatchMacros current;
    Pad pad;
    std::array<juce::Slider, 4> sliders;
    std::array<juce::Label, 4> labels;
    std::array<juce::TextButton, 4> corners;
    int dragging = -1;
    bool dragEdited = false, padEdited = false;
};
}
