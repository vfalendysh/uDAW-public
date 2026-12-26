#pragma once

#include "PedalSliderSwitch.h"
#include "ReverbLab.h"
#include "SettingsPanel.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio::instrumentPanel
{
inline constexpr int footerHeight = settingsFooterHeight + 2 * SettingsPanel::padding;

enum class PresetPosition { screen, controlRow };

struct SpaceControls
{
    static constexpr int width = 640, height = 594;
    static constexpr int headerHeight = settingsFooterHeight + 2 * SettingsPanel::padding;
    static constexpr int dialSize = 88, labelHeight = 14;
    static constexpr int padding = SettingsPanel::padding;
    static constexpr int selectorTop = padding + padding / 2;
    static constexpr int selectorHeight = reverbLab::selectorSize + reverbLab::selectorCaptionHeight;
    static constexpr int groupGap = 3 * padding;
    static constexpr int selectorCaptionFontSize = 12, dialCaptionFontSize = 14;
    static constexpr int dialTop = selectorTop + selectorHeight + 2 * padding;
    static constexpr int rackHeight = dialTop + dialSize + labelHeight + padding;
    static constexpr int rackBottomInset = 2 * padding;
    static constexpr int screenHeight = height - footerHeight - headerHeight - reverbLab::faceplateInset
        - rackBottomInset - rackHeight;

    static juce::Rectangle<int> reserve(juce::Rectangle<int>& body, int size = dialSize, int caption = labelHeight)
    {
        body.removeFromBottom(padding - reverbLab::faceplateInset);
        return body.removeFromBottom(rackHeight - dialSize - labelHeight + size + caption);
    }

    static juce::Rectangle<int> selectorRow(juce::Rectangle<int> rack)
    {
        return rack.reduced(padding, 0).withTrimmedTop(selectorTop).withHeight(selectorHeight);
    }

    static juce::Rectangle<int> uncaptionedSelectorRow(juce::Rectangle<int> rack)
    {
        const auto dial = juce::Rectangle<int>(0, dialTop, dialSize, dialSize);
        const auto indicatorTop = juce::roundToInt(reverbLab::HardwareLook::indicatorTop(dial));
        const auto gap = rack.reduced(padding, 0).withHeight(indicatorTop);
        return gap.withSizeKeepingCentre(gap.getWidth(), reverbLab::selectorSize);
    }

    static constexpr int dialPitch(int count)
    {
        constexpr auto standardWidth = width - 2 * (reverbLab::faceplateInset + 2 * padding);
        return std::min(148, standardWidth / std::max(1, count));
    }

    static juce::Rectangle<int> dialRow(juce::Rectangle<int> rack, int count, int referenceCount = 0)
    {
        auto row = rack.reduced(padding, 0).withTrimmedTop(dialTop);
        const auto pitch = std::min(dialPitch(referenceCount > 0 ? referenceCount : count), row.getWidth() / std::max(1, count));
        return row.withSizeKeepingCentre(pitch * count, row.getHeight());
    }

    template<size_t N>
    static void placeDials(juce::Rectangle<int> rack, std::array<ValueHintSlider, N>& dials,
                           std::array<juce::Label, N>& labels)
    {
        auto row = dialRow(rack, static_cast<int>(N));
        const auto pitch = row.getWidth() / static_cast<int>(N);
        for (size_t i = 0; i < N; ++i)
        {
            auto cell = row.removeFromLeft(pitch);
            dials[i].setBounds(cell.removeFromTop(dialSize).withSizeKeepingCentre(dialSize, dialSize));
            labels[i].setBounds(cell.removeFromTop(labelHeight));
        }
    }
};

inline void styleHardwareDial(ValueHintSlider& dial, juce::Label& label, reverbLab::HardwareLook& look,
                              juce::RangedAudioParameter& parameter)
{
    const auto title = parameter.getName(128);
    SettingsPanel::styleParameterSlider(dial, look, title, true);
    dial.setDoubleClickReturnValue(true, parameter.convertFrom0to1(parameter.getDefaultValue()));
    label.setText(title, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setBorderSize({});
    label.setColour(juce::Label::textColourId, reverbLab::ink);
    label.setFont(juce::FontOptions(13.f, juce::Font::bold));
}

inline void paint(juce::Graphics& g, juce::Rectangle<int> bounds)
{
    const auto footer = bounds.removeFromBottom(footerHeight);
    reverbLab::chassis(g, bounds.toFloat());
    g.setColour(juce::Colour(0xff141513));
    g.fillRect(footer);
}

inline juce::Rectangle<int> footerButtons(juce::Rectangle<int> bounds)
{
    return bounds.removeFromBottom(footerHeight).reduced(SettingsPanel::padding);
}

inline void layoutFileButtons(juce::Rectangle<int> bounds, juce::Button& open, juce::Button& save)
{
    auto buttons = footerButtons(bounds);
    constexpr auto size = reverbLab::selectorSize;
    open.setBounds(buttons.removeFromLeft(size).withSizeKeepingCentre(size, size));
    buttons.removeFromLeft(SettingsPanel::padding);
    save.setBounds(buttons.removeFromLeft(size).withSizeKeepingCentre(size, size));
}

inline juce::Rectangle<int> layoutFooterActions(juce::Rectangle<int> row, juce::Button& cancel, juce::Button& apply)
{
    constexpr auto size = reverbLab::selectorSize;
    for (auto* action : {&apply, &cancel})
    {
        action->setBounds(row.removeFromRight(size).withSizeKeepingCentre(size, size));
        row.removeFromRight(SettingsPanel::padding);
    }
    return row;
}

inline void layout(juce::Rectangle<int> bounds, SettingsPage& page, juce::Button& cancel, juce::Button& ok)
{
    layoutFooterActions(footerButtons(bounds), cancel, ok);
    bounds.removeFromBottom(footerHeight);
    page.setBounds(bounds.reduced(reverbLab::faceplateInset));
}

inline constexpr int compactKnobSize = 60, knobLabelGap = 4, knobLabelHeight = 16;
inline constexpr int compactKnobHeight = compactKnobSize + knobLabelGap + knobLabelHeight;

struct SynthControls
{
    static constexpr int width = 916, displayHeight = 66;
    static constexpr int padding = SettingsPanel::padding;

    template<size_t N>
    static std::array<juce::Rectangle<int>, N> panelBounds(juce::Rectangle<int> area, const std::array<int, N>& columns)
    {
        std::array<int, N> widths {};
        int extra = area.getWidth() - (static_cast<int>(N) - 1) * padding;
        for (size_t i = 0; i < N; ++i)
        {
            widths[i] = columns[i] * (compactKnobSize + padding) + padding;
            extra -= widths[i];
        }
        std::array<juce::Rectangle<int>, N> panels;
        for (size_t i = 0; i < N; ++i)
        {
            const auto share = extra / static_cast<int>(N - i);
            panels[i] = area.removeFromLeft(widths[i] + share);
            area.removeFromLeft(padding);
            extra -= share;
        }
        return panels;
    }

    static juce::Rectangle<int> statusBounds(juce::Rectangle<int> screen)
    {
        auto status = screen.reduced(reverbLab::screenGlassInset).reduced(padding, 0);
        return status.removeFromBottom(18).removeFromLeft(status.getWidth() / 2);
    }
};

inline void placeCompactKnob(juce::Rectangle<int> cell, juce::Slider& knob, juce::Label& label)
{
    auto stack = cell.withHeight(compactKnobHeight);
    knob.setBounds(stack.removeFromTop(compactKnobSize).withSizeKeepingCentre(compactKnobSize, compactKnobSize));
    stack.removeFromTop(knobLabelGap);
    label.setBounds(stack);
}

class PresetName final : public juce::Label, private juce::Timer
{
public:
    explicit PresetName(const char* id)
    {
        setComponentID(id);
        setInterceptsMouseClicks(false, false);
        setBorderSize({});
        setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 18.f, juce::Font::bold));
        startTimerHz(5);
    }

    void refresh()
    {
        const auto index = current ? current() : std::nullopt;
        const auto name = index && *index < names.size() ? names[*index] : (customName ? customName() : tr("Custom"));
        if (name != getText()) setText(name, juce::dontSendNotification);
    }

    void placeOnFaceplate(juce::Rectangle<int> area)
    {
        onScreen = false;
        setJustificationType(juce::Justification::centred);
        setColour(juce::Label::textColourId, reverbLab::ink);
        setBounds(area);
    }

    void placeOnScreen(juce::Rectangle<float> frame)
    {
        onScreen = true;
        setColour(juce::Label::textColourId, reverbLab::mint);
        const auto title = frame.reduced(reverbLab::screenGlassInset).toNearestInt()
                                .reduced(SettingsPanel::padding).removeFromTop(22);
        setBounds(title.withWidth(title.getWidth() / 2));
    }

    void paint(juce::Graphics& g) override
    {
        if (!onScreen) { juce::Label::paint(g); return; }
        const auto area = getLocalBounds().toFloat();
        if (area.isEmpty()) return;
        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(getFont(), getText(), 0, 0, area.getWidth(), area.getHeight(),
                             juce::Justification::centredLeft, 1);
        juce::Path outline;
        glyphs.createPath(outline);
        const auto ink = outline.getBounds().getPosition();
        g.setColour(findColour(juce::Label::textColourId));
        g.fillPath(outline, juce::AffineTransform::translation(-ink.x, -ink.y));
    }

    std::function<juce::String()> customName;
    std::vector<juce::String> names;
    std::function<std::optional<size_t>()> current;

private:
    bool onScreen = false;
    void timerCallback() override { refresh(); }
};

template <typename Catalog, typename SoundAt, typename CurrentSound>
void configureSynthPresetName(PresetName& readout, const Catalog& catalog, SoundAt soundAt, CurrentSound currentSound)
{
    std::vector<decltype(soundAt(size_t{}))> sounds;
    for (size_t i = 0; i < catalog.size(); ++i)
    {
        readout.names.push_back(tr(catalog[i].name));
        sounds.push_back(soundAt(i));
    }
    readout.current = [sounds = std::move(sounds), currentSound = std::move(currentSound)]() -> std::optional<size_t> {
        const auto values = currentSound();
        const auto found = std::find_if(sounds.begin(), sounds.end(), [&](const auto& sound) {
            return std::equal(values.begin(), values.end(), sound.begin(),
                              [](float a, float b) { return std::abs(a - b) < .00001f; });
        });
        if (found == sounds.end()) return std::nullopt;
        return static_cast<size_t>(std::distance(sounds.begin(), found));
    };
    readout.refresh();
}

using IconPainter = void (*)(juce::Graphics&, int);

class SwitchButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
    IconPainter icon = nullptr;
    int choice = 0;

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (isEnabled() && key.isKeyCode(juce::KeyPress::spaceKey))
        {
            triggerClick();
            return true;
        }
        return juce::TextButton::keyPressed(key);
    }

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        if (!icon) { juce::TextButton::paintButton(g, over, down); return; }
        juce::Graphics::ScopedSaveState saved(g);
        const auto enabled = isEnabled();
        if (!enabled) g.beginTransparencyLayer(.55f);
        reverbLab::switchFace(g, *this, over, down);
        g.setColour(getToggleState() || (enabled && down) ? reverbLab::amber : juce::Colour(0xffe1dfcf));
        const auto centre = getLocalBounds().toFloat().getCentre();
        g.addTransform(juce::AffineTransform::translation(centre.x, centre.y));
        icon(g, choice);
        if (!enabled) g.endTransparencyLayer();
    }
};

inline void drawImpulseIcon(juce::Graphics& g)
{
    juce::Path waveform;
    waveform.startNewSubPath(-10.f, 5.f);
    waveform.lineTo(-5.f, 5.f);
    waveform.lineTo(-3.f, -8.f);
    waveform.lineTo(0.f, 8.f);
    waveform.lineTo(3.f, 0.f);
    waveform.lineTo(6.f, 5.f);
    waveform.lineTo(10.f, 5.f);
    g.strokePath(waveform, juce::PathStrokeType(1.65f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

enum class FooterAction { open, save, clear, cancel, accept };

inline void useFooterIcon(SwitchButton& button, FooterAction action)
{
    if (button.getTitle().isEmpty()) button.setTitle(button.getButtonText());
    if (button.getTooltip().isEmpty()) button.setTooltip(button.getTitle());
    button.setWantsKeyboardFocus(true);
    button.setButtonText({});
    button.choice = static_cast<int>(action);
    button.icon = [](juce::Graphics& g, int value) {
        const auto stroke = juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        juce::Path outline;
        switch (static_cast<FooterAction>(value))
        {
            case FooterAction::open:
                outline.startNewSubPath(-10.f, 7.f);
                outline.lineTo(-10.f, -7.f);
                outline.lineTo(-4.f, -7.f);
                outline.lineTo(-1.f, -4.f);
                outline.lineTo(9.f, -4.f);
                outline.lineTo(9.f, 0.f);
                outline.startNewSubPath(-10.f, 7.f);
                outline.lineTo(8.f, 7.f);
                outline.lineTo(11.f, 0.f);
                outline.lineTo(-6.f, 0.f);
                outline.closeSubPath();
                break;
            case FooterAction::save:
                g.drawRoundedRectangle(-8.f, -9.f, 16.f, 18.f, 2.f, 1.7f);
                g.drawRect(-4.f, -9.f, 8.f, 6.f, 1.4f);
                g.drawRoundedRectangle(-5.f, 2.f, 10.f, 7.f, 1.f, 1.4f);
                break;
            case FooterAction::clear:
                g.drawLine(-8.f, -5.f, 8.f, -5.f, 1.7f);
                g.drawLine(-3.f, -8.f, 3.f, -8.f, 1.5f);
                outline.startNewSubPath(-6.f, -5.f);
                outline.lineTo(-5.f, 8.f);
                outline.lineTo(5.f, 8.f);
                outline.lineTo(6.f, -5.f);
                g.drawLine(-2.f, -1.f, -2.f, 5.f, 1.2f);
                g.drawLine(2.f, -1.f, 2.f, 5.f, 1.2f);
                break;
            case FooterAction::cancel:
                g.drawLine(-7.f, -7.f, 7.f, 7.f, 2.3f);
                g.drawLine(-7.f, 7.f, 7.f, -7.f, 2.3f);
                break;
            case FooterAction::accept:
                outline.startNewSubPath(-9.f, 0.f);
                outline.lineTo(-3.f, 6.f);
                outline.lineTo(9.f, -7.f);
                break;
        }
        g.strokePath(outline, stroke);
    };
    button.repaint();
}

class IconChoiceMenu final : public juce::Component
{
public:
    static constexpr int captionWidth = 68;

    IconChoiceMenu(const juce::AudioParameterChoice& source, juce::RangedAudioParameter& value, IconPainter icon)
        : title(source.getName(128)), choices(source.choices),
          attachment(value, [this](float current) {
              button.choice = juce::roundToInt(current);
              const auto description = title + " / " + choices[button.choice];
              button.setButtonText(description);
              button.setTitle(description);
              button.setTooltip(description);
              button.setToggleState(button.choice != 0, juce::dontSendNotification);
              button.repaint();
          })
    {
        setTitle(title);
        button.icon = icon;
        button.setComponentID(source.paramID + "-menu");
        button.setWantsKeyboardFocus(true);
        button.setToggleable(true);
        button.onClick = [this] {
            juce::PopupMenu menu;
            for (int i = 0; i < choices.size(); ++i)
                menu.addItem(i + 1, choices[i], true, i == button.choice);
            menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&button),
                [safe = juce::Component::SafePointer<IconChoiceMenu>(this)](int result) {
                    if (safe && result > 0 && result <= safe->choices.size())
                        safe->attachment.setValueAsCompleteGesture(static_cast<float>(result - 1));
                });
        };
        addAndMakeVisible(button);
        attachment.sendInitialUpdate();
    }

    void resized() override
    {
        button.setBounds(getLocalBounds().withHeight(reverbLab::selectorSize)
            .withSizeKeepingCentre(reverbLab::selectorSize, reverbLab::selectorSize));
    }

    void paint(juce::Graphics& g) override
    {
        g.setFont(juce::FontOptions(static_cast<float>(SpaceControls::selectorCaptionFontSize), juce::Font::bold));
        g.setColour(reverbLab::ink);
        g.drawFittedText(title, getLocalBounds().withTrimmedTop(reverbLab::selectorSize), juce::Justification::centred, 1);
    }

    static void drawFieldScene(juce::Graphics& g, int choice)
    {
        g.drawRoundedRectangle(-10.f, -7.f, 20.f, 14.f, 2.f, 1.35f);
        juce::Path terrain;
        terrain.startNewSubPath(-8.f, 4.f);
        terrain.lineTo(-3.f, -1.f);
        terrain.lineTo(0.f, 2.f);
        terrain.lineTo(4.f, -2.f);
        terrain.lineTo(8.f, 3.f);
        g.strokePath(terrain, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved));
        if (choice != 0) g.fillEllipse(-7.f, -4.5f, 2.5f, 2.5f);
    }

private:
    const juce::String title;
    const juce::StringArray choices;
    SwitchButton button;
    juce::ParameterAttachment attachment;
};

class ChoiceReadout final : public juce::TextButton
{
public:
    ChoiceReadout(const juce::AudioParameterChoice& source, juce::RangedAudioParameter& value)
        : attachment(value, [this, &source](float current) { setButtonText(source.choices[juce::roundToInt(current)]); })
    {
        setComponentID(source.paramID + "-readout");
        setToggleState(true, juce::dontSendNotification);
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
        setAccessible(false);
        attachment.sendInitialUpdate();
    }

private:
    void paintButton(juce::Graphics& g, bool, bool) override
    {
        reverbLab::switchFace(g, *this, false, false);
        g.setColour(reverbLab::amber);
        g.setFont(juce::FontOptions(15.f, juce::Font::bold));
        g.drawFittedText(getButtonText(), getLocalBounds().reduced(3), juce::Justification::centred, 1);
    }

    juce::ParameterAttachment attachment;
};

inline void styleSelectorCaption(juce::Label& label, const char* title)
{
    setUiCaption(label, title);
    label.setFont(juce::FontOptions(13.f, juce::Font::bold));
    label.setColour(juce::Label::textColourId, reverbLab::ink);
    label.setBorderSize({});
    label.setJustificationType(juce::Justification::centred);
    label.setInterceptsMouseClicks(false, false);
}

inline void drawSelectorCaption(juce::Graphics& g, const juce::Component& control)
{
    g.setFont(juce::FontOptions(13.f, juce::Font::bold));
    g.setColour(reverbLab::ink);
    g.drawFittedText(control.getTitle(), control.getLocalBounds().withTrimmedTop(reverbLab::selectorSize),
                     juce::Justification::centred, 1);
}

class Selector final : public juce::Component
{
public:
    explicit Selector(const juce::AudioParameterChoice& source, IconPainter icon, bool caption = true)
        : showCaption(caption)
    {
        const auto title = source.getName(128);
        setTitle(title);
        jassert(icon != nullptr);
        for (int i = 0; i < source.choices.size(); ++i)
        {
            auto button = std::make_unique<SwitchButton>();
            button->icon = icon;
            button->choice = i;
            const auto name = source.choices[i];
            button->setTitle(title + " / " + name);
            button->setTooltip(name);
            button->setComponentID(source.paramID + "-" + juce::String(i));
            button->setToggleable(true);
            button->setWantsKeyboardFocus(true);
            button->onClick = [this, i] {
                if (attachment) attachment->setValueAsCompleteGesture(static_cast<float>(i));
            };
            addAndMakeVisible(*button);
            keys.push_back(std::move(button));
        }
    }

    void bind(juce::RangedAudioParameter& parameter)
    {
        attachment = std::make_unique<juce::ParameterAttachment>(parameter, [this](float value) {
            for (size_t i = 0; i < keys.size(); ++i)
                keys[i]->setToggleState(static_cast<int>(i) == juce::roundToInt(value), juce::dontSendNotification);
        });
        attachment->sendInitialUpdate();
    }

    int preferredWidth() const { return reverbLab::selectorRowWidth(static_cast<int>(keys.size())); }

    void resized() override
    {
        auto row = getLocalBounds().withSizeKeepingCentre(preferredWidth(), getHeight()).withHeight(reverbLab::selectorSize);
        for (auto& key : keys)
        {
            key->setBounds(row.removeFromLeft(reverbLab::selectorSize));
            row.removeFromLeft(SettingsPanel::padding);
        }
    }

    void paint(juce::Graphics& g) override
    {
        if (showCaption) drawSelectorCaption(g, *this);
    }

private:
    const bool showCaption;
    std::vector<std::unique_ptr<SwitchButton>> keys;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

class SlideSelector final : public juce::Slider
{
public:
    SlideSelector(const juce::AudioParameterChoice& source, juce::RangedAudioParameter& draft, juce::StringArray captions)
    {
        look.names = captions.size() == source.choices.size() ? std::move(captions) : source.choices;
        look.useWideStops = true;
        look.topInset = reverbLab::selectorSize * .5f - (look.grooveTop + look.grooveHeight * .5f);
        look.captionSize = 11.f;
        look.captionInk = reverbLab::ink;
        look.selectedInk = juce::Colour(0xff914b10);

        const auto title = source.getName(128);
        setTitle(title);
        setComponentID(source.paramID + "-switch");
        setSliderStyle(LinearHorizontal);
        setTextBoxStyle(NoTextBox, false, 0, 0);
        setScrollWheelEnabled(false);
        setWantsKeyboardFocus(true);
        setSliderSnapsToMousePosition(true);
        setLookAndFeel(&look);
        onValueChange = [this] { setTooltip(getTitle() + "  /  " + getTextFromValue(getValue())); };
        attachment = std::make_unique<juce::SliderParameterAttachment>(draft, *this);
        onValueChange();
    }

    ~SlideSelector() override { setLookAndFeel(nullptr); }

    int preferredWidth() const { return 34 * look.names.size(); }

    void paint(juce::Graphics& g) override
    {
        juce::Slider::paint(g);
        drawSelectorCaption(g, *this);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto code = key.getKeyCode();
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
        {
            setValue(getValue() + (code == juce::KeyPress::rightKey ? 1 : -1), juce::sendNotificationSync);
            return true;
        }
        return juce::Slider::keyPressed(key);
    }

private:
    PedalSliderSwitchLook look;
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
};
}
