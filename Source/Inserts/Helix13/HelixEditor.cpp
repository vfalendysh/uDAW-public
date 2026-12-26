#include "Helix13.h"
#include "HelixWheel.h"
#include "AdvancedPanel.h"
#include "../../Shared/Ui/AdvancedSettingsButton.h"

namespace studio::helix13
{
namespace
{
using Sound = std::array<float, Count>;
using Draft = PluginParameterDraft<Sound>;
using Preset = FactoryEffectPreset<Count>;

Preset patch(const char* title, size_t group, std::initializer_list<std::pair<int, float>> changes,
             std::initializer_list<int> melody = {})
{
    Preset result {title, group, {}};
    const auto initial = defaults();
    std::copy(initial.begin(), initial.end(), result.values.begin());
    for (const auto& [index, amount] : changes) result.values[index] = amount;
    int index = Steps;
    for (const int pitch : melody) result.values[index++] = (12 + pitch) / 24.f;
    return result;
}

const std::array categories {"Sequences", "Textures"};
const std::array library {
    patch("Original Orbit", 0, {}),
    patch("Glass Steps", 0, {{Timing, 1}, {Hold, 0}, {Pluck, .83f}, {Echo, .40f}, {Cutoff, .73f},
                              {Lock + 2, 0}, {Lock + 3, 0}}, {0, 7, 12, 4, 9, 7, 0, 4, 2, -5, 0, 7, 4}),
    patch("Subway Pulse", 0, {{Timing, 1}, {Cutoff, .29f}, {Wave, .73f}, {Dist, .61f}, {Space, .08f},
                               {Lock + 2, 2.f/6}, {Lock + 3, 4.f/6}}, {0, 0, -12, 0, 7, -5, 0, 0, 3, 0, -12, -2, -5}),
    patch("Slow Aurora", 1, {{Attack, .54f}, {Release, .74f}, {Sustain, .77f}, {Space, .57f},
                              {Mod, .55f}, {Lock + 1, 2.f/6}, {Gain, .38f}}, {0, 0, 0, 7, 0, 0, 0, 0, 0, 5, 0, 0, 0}),
    patch("Copper Wire", 1, {{Pluck, .84f}, {Motion, .48f}, {Dist, .46f}, {Lock, .5f},
                              {Lock + 2, 5.f/6}, {Cutoff, .73f}, {Phase, 3.f/19}}),
    patch("Still Water", 1, {{Wave, .14f}, {Motion, .5f}, {Release, .66f}, {Echo, .51f}, {Space, .52f},
                              {Gain, .41f}, {Lock, 1}, {Lock + 2, 0}}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0})
};

class Contour final : public juce::Component, public juce::SettableTooltipClient
{
public:
    using Parameter = juce::RangedAudioParameter;
    Contour()
    {
        setComponentID("helix-contour");
        setTitle(tr("Pitch contour"));
        setTooltip(tr("Drag to draw pitch in semitones. Use the arrow keys to select and tune steps."));
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        setWantsKeyboardFocus(true);
    }
    std::array<Parameter*, 13> steps {};
    int active = 0;

    // Windows RangeValue exposes only the number. Give a reader the step
    // position and signed pitch on initial focus and after preset recall too.
    void updateAccessiblePitch()
    {
        const auto title = tr("Pitch contour") + ", " + spokenValue();
        if (getTitle() == title) return;
        setTitle(title);
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    }

    void paint(juce::Graphics& g) override
    {
        auto bars = plot();
        const float width = bars.getWidth() / 13;
        const auto zero = bars.getCentreY();
        g.setColour(reverbLab::mint.withAlpha(.44f));
        g.drawHorizontalLine(juce::roundToInt(zero), 0, bars.getWidth());
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        for (int i = 0; i < 13; ++i)
        {
            auto cell = bars.withWidth(width).withX(i * width).reduced(2.f, 0.f);
            const auto colour = i == active ? reverbLab::amber : reverbLab::mint;
            g.setColour(colour.withAlpha(i == active ? .15f : .045f));
            g.fillRect(cell);
            auto value = steps[i]->getValue();
            const float end = (1.f - value) * bars.getHeight();
            g.setColour(colour.withAlpha(.8f));
            g.fillRect(cell.withY(std::min(zero, end)).withHeight(std::max(2.f, std::abs(end - zero))));
            g.setColour(colour);
            g.drawText(Helix13::parameterText(Steps + i, value), cell.withY(bars.getBottom()).withHeight(22),
                       juce::Justification::centred);
            if (hasKeyboardFocus(false) && i == selected) g.drawRect(cell, 1.f);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        selected = column(e.x);
        mouseDrag(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int next = column(e.x);
        const auto value = juce::jlimit(0.f, 1.f, 1.f - e.position.y / plot().getHeight());
        const int distance = std::abs(next - selected);
        const auto from = steps[selected]->getValue();
        for (int i = 1; i < distance; ++i)
            change(selected + (next > selected ? i : -i), from + (value - from) * i / distance);
        selected = next;
        change(next, value);
        changed(false);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        using K = juce::KeyPress;
        if (key == K::leftKey || key == K::rightKey)
            selected = juce::jlimit(0, 12, selected + (key == K::leftKey ? -1 : 1));
        else if (key == K::upKey || key == K::downKey)
            change(selected, steps[selected]->getValue() + (key == K::upKey ? 1.f : -1.f) / 24.f);
        else return false;
        changed(true);
        return true;
    }
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

private:
    struct PitchValue final : juce::AccessibilityValueInterface
    {
        explicit PitchValue(Contour& c) : owner(c) {}
        bool isReadOnly() const override { return false; }
        double getCurrentValue() const override { return owner.semitones(); }
        juce::String getCurrentValueAsString() const override { return owner.spokenValue(); }
        AccessibleValueRange getRange() const override { return {{-12, 12}, 1}; }
        void setValue(double value) override
        {
            if (!std::isfinite(value)) return;
            owner.change(owner.selected, static_cast<float>((std::clamp(value, -12., 12.) + 12) / 24));
            owner.changed(false);
        }
        void setValueAsString(const juce::String& value) override { setValue(value.getDoubleValue()); }
        Contour& owner;
    };

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::slider,
            juce::AccessibilityActions{}, juce::AccessibilityHandler::Interfaces{std::make_unique<PitchValue>(*this)});
    }
    int semitones() const { return steps[selected] ? rounded(24 * steps[selected]->getValue()) - 12 : 0; }
    juce::String spokenValue() const
    {
        const auto amount = semitones();
        return trf("Step {0} of 13, {1} semitones", {juce::String(selected + 1),
            (amount >= 0 ? "+" : "") + juce::String(amount)});
    }
    void changed(bool announce)
    {
        updateAccessiblePitch();
        repaint();
        if (auto* handler = getAccessibilityHandler())
        {
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
            if (announce && hasKeyboardFocus(false))
                juce::AccessibilityHandler::postAnnouncement(spokenValue(), juce::AccessibilityHandler::AnnouncementPriority::medium);
        }
    }

    int selected = 0;
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().withTrimmedBottom(22); }
    int column(int x) const { return juce::jlimit(0, 12, 13 * x / std::max(1, getWidth())); }
    void change(int i, float value)
    {
        auto& control = *steps[i];
        auto next = static_cast<float>(norm(Steps + i, value));
        if (std::abs(control.getValue() - next) < .00001f) return;
        control.beginChangeGesture();
        control.setValueNotifyingHost(next);
        control.endChangeGesture();
    }
};

struct LevelLook final : juce::LookAndFeel_V4
{
    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float pos,
                          float, float, juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        const auto colour = slider.findColour(juce::Slider::trackColourId);
        const auto bar = juce::Rectangle<float>(static_cast<float>(x), y + height * .5f - 3, static_cast<float>(width), 6);
        g.setColour(colour.withAlpha(.16f));
        g.fillRoundedRectangle(bar, 3);
        g.setColour(colour);
        g.fillRoundedRectangle(bar.withWidth(pos - x), 3);
        g.fillEllipse(pos - 5, bar.getCentreY() - 5, 10, 10);
        if (slider.hasKeyboardFocus(false) || slider.isMouseOverOrDragging())
            g.drawEllipse(pos - 7, bar.getCentreY() - 7, 14, 14, 1.f);
    }
};

class Editor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    Editor(Helix13& processor, EffectPresetAudition<Count>& preview)
        : AudioProcessorEditor(processor), synth(processor), draft(processor), audition(preview),
          advanced([this](int index) -> auto& { return control(index); })
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(display);
        page.addChildComponent(advanced);
        display.addAndMakeVisible(contour);
        display.addAndMakeVisible(preset);
        display.onPaint = [this](auto& g) { drawScreen(g); };
        draft.onPreview = [this](const auto&) {
            audition.preview(draft.denormalizedEdits());
            refresh();
        };
        for (int i = 0; i < 13; ++i) contour.steps[i] = &control(Steps + i);
        for (int i = 0; i < 7; ++i)
        {
            const int id = i < 3 ? i : Lock + i - 3;
            auto& menu = menus[i];
            juce::StringArray choices;
            for (int k = 0; k <= quant(id); ++k)
                choices.add(Helix13::parameterText(id, static_cast<float>(k) / quant(id)));
            menu.setOnGlass(true);
            menu.bind(control(id), choices, Helix13::parameterName(id));
            display.addAndMakeVisible(menu);
        }
        for (int i = 0; i < 4; ++i)
        {
            auto& slider = amounts[i];
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            slider.setWantsKeyboardFocus(true);
            slider.setScrollWheelEnabled(false);
            slider.setLookAndFeel(&levelLook);
            slider.setColour(juce::Slider::trackColourId, laneColours[i]);
            slider.setTitle(Helix13::parameterName(Dist + i));
            slider.setTooltip(slider.getTitle());
            display.addAndMakeVisible(slider);
            bind(Dist + i, slider);
        }
        for (int i = 0; i < 11; ++i)
        {
            instrumentPanel::styleHardwareDial(dials[i], labelsBelow[i], look, control(Wave + i));
            dials[i].setWantsKeyboardFocus(true);
            page.addAndMakeVisible(dials[i]);
            page.addAndMakeVisible(labelsBelow[i]);
            bind(Wave + i, dials[i]);
        }
        page.layout = [this](auto area) { layout(area); };
        setSize(instrumentPanel::SynthControls::width, 574);
        auto collection = makeEffectPresetBrowser(audition.browserState, "Helix 13 presets", library, categories);
        preset.names = std::move(collection.second);
        preset.current = [this]() -> std::optional<size_t> {
            const auto sound = draft.values();
            for (size_t i = 0; i < library.size(); ++i)
                if (std::equal(sound.begin(), sound.end(), library[i].values.begin(),
                               [](float a, float b) { return std::abs(a - b) < .00001f; })) return i;
            return {};
        };
        collection.first->onPreview = [this](const auto& choice) {
            draft.select(library[choice.preset].values);
            return juce::String{};
        };
        drawer = std::make_unique<PluginPresetPanel>(*this, page, audition.panelOpen, std::move(collection.first),
                                                     "helix-presets", "helix-browser");
        auto settings = std::make_unique<AdvancedSettingsButton>();
        settings->onPageChange = [this](bool show) {
            display.setVisible(!show);
            for (auto& dial : dials) dial.setVisible(!show);
            for (auto& label : labelsBelow) label.setVisible(!show);
            advanced.setVisible(show);
            dialReadout = -1;
            refresh();
            repaint();
        };
        page.addHeaderAction(std::move(settings));
        drawer->current = preset.current;
        drawer->usePresetFooter("helix", [this] { finish(false); }, [this] { finish(true); });
        for (const auto* id : {"helix-use", "helix-cancel"})
            if (auto* button = dynamic_cast<juce::Button*>(findChildWithID(id)))
            {
                const auto action = button->getComponentID() == "helix-use" ? tr("Apply changes and close")
                                                                           : tr("Discard changes and close");
                button->setTitle(action);
                button->setTooltip(action);
            }
        refresh();
        startTimerHz(60);
    }

    ~Editor() override
    {
        stopTimer();
        audition.stop();
        for (auto& amount : amounts) amount.setLookAndFeel(nullptr);
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }
    void paint(juce::Graphics& g) override
    {
        instrumentPanel::paint(g, getLocalBounds());
        auto footer = instrumentPanel::footerButtons(getLocalBounds());
        footer.removeFromRight(2 * (reverbLab::selectorSize + SettingsPanel::padding));
        g.setFont(juce::FontOptions(14.f, juce::Font::bold));
        g.setColour(reverbLab::mint);
        if (dialReadout >= 0)
        {
            const auto index = Wave + dialReadout;
            g.drawText(Helix13::parameterName(index) + "   " + Helix13::parameterText(index, static_cast<float>(values[index])),
                       footer.removeFromLeft(240), juce::Justification::centredLeft);
        }
        g.setColour(juce::Colours::white.withAlpha(.82f));
        g.drawFittedText(tr("Discard changes and close") + "    /    " + tr("Apply changes and close"),
                         footer, juce::Justification::centredRight, 1);
    }
    void resized() override { if (drawer) drawer->layoutFooter(); }

private:
    juce::RangedAudioParameter& control(int index)
    {
        return draft.parameter(static_cast<juce::RangedAudioParameter&>(*synth.getParameters()[index]));
    }

    void bind(int index, juce::Slider& slider)
    {
        auto& parameter = control(index);
        slider.setComponentID(parameter.paramID);
        bindings.push_back(std::make_unique<juce::SliderParameterAttachment>(parameter, slider, nullptr));
    }

    void finish(bool apply)
    {
        draft.finish(apply);
        audition.stop();
        refresh();
    }

    void refresh()
    {
        preset.refresh();
        values = synth.displayParameters();
        contour.updateAccessiblePitch();
        const auto describe = [this](juce::Slider& slider, int id) {
            const auto formatted = Helix13::parameterText(id, static_cast<float>(values[id]));
            if (slider.getDescription() == formatted) return;
            slider.setDescription(formatted);
            // Windows UI Automation reads Slider's HelpText from its tooltip.
            slider.setTooltip(Helix13::parameterName(id) + "  " + formatted);
        };
        for (int i = 0; i < 11; ++i) describe(dials[i], Wave + i);
        for (int i = 0; i < 4; ++i) describe(amounts[i], Dist + i);
        if (advanced.isVisible()) advanced.update(values, preset.getText());
        event = synth.displayStep();
        motion.update(values, event, juce::Time::getMillisecondCounterHiRes());
        contour.active = step(event);
        display.repaint();
        if (dialReadout >= 0) repaint(instrumentPanel::footerButtons(getLocalBounds()));
    }
    void timerCallback() override
    {
        if (advanced.isVisible())
        {
            if (values != synth.displayParameters()) refresh();
            return;
        }
        int selected = -1;
        for (int i = 0; i < 11; ++i)
            if (dials[i].isMouseOverOrDragging()) { selected = i; break; }
            else if (dials[i].hasKeyboardFocus(true)) selected = i;
        if (std::exchange(dialReadout, selected) != selected)
            repaint(instrumentPanel::footerButtons(getLocalBounds()));
        if (values != synth.displayParameters())
        {
            refresh();
            return;
        }
        const int next = synth.displayStep();
        const bool moved = motion.update(values, next, juce::Time::getMillisecondCounterHiRes());
        if (event != next)
        {
            event = next;
            contour.active = step(event);
            contour.repaint();
            display.repaint(wheel);
        }
        else if (moved)
            display.repaint(wheel);
    }

    void layout(juce::Rectangle<int> area)
    {
        constexpr int gap = SettingsPanel::padding;
        advanced.setBounds(area);
        auto rack = area.removeFromBottom(instrumentPanel::compactKnobHeight);
        for (int i = 0; i < 11; ++i)
        {
            auto cell = rack.removeFromLeft(rack.getWidth() / (11 - i));
            instrumentPanel::placeCompactKnob(cell, dials[i], labelsBelow[i]);
        }
        area.removeFromBottom(gap);
        display.setBounds(area);
        auto inside = display.getLocalBounds().reduced(reverbLab::screenGlassInset + gap);
        wheel = inside.removeFromLeft(inside.getHeight());
        inside.removeFromLeft(gap);
        auto top = inside.removeFromTop(48);
        for (int i = 2; i >= 0; --i)
        {
            menus[i].setBounds(top.removeFromRight(78).removeFromBottom(28));
            top.removeFromRight(gap);
        }
        preset.placeOnScreen(display.getLocalBounds().toFloat());
        preset.setBounds(top.removeFromBottom(28).withHeight(22));
        inside.removeFromTop(gap);
        auto lanes = inside.removeFromTop(80);
        for (int i = 0; i < 4; ++i)
        {
            auto lane = lanes.removeFromLeft((lanes.getWidth() - (3 - i) * gap) / (4 - i));
            lanes.removeFromLeft(gap);
            amounts[i].setBounds(lane.removeFromBottom(26));
            menus[3 + i].setBounds(lane.removeFromBottom(28));
        }
        inside.removeFromTop(gap);
        caption = inside.removeFromTop(28);
        inside.removeFromTop(gap);
        contour.setBounds(inside);
    }

    void drawScreen(juce::Graphics& g)
    {
        reverbLab::screen(g, display.getLocalBounds().toFloat());
        drawWheel(g, wheel, values, event, motion);
        if (wheel.contains(g.getClipBounds())) return;
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.setColour(reverbLab::mint);
        g.drawText(tr("Preset"), preset.getBounds().translated(0, -22), juce::Justification::centredLeft);
        g.drawText(tr("Pitch in semitones"), caption, juce::Justification::centredLeft);
        for (int i = 0; i < 3; ++i)
            g.drawText(Helix13::parameterName(i), menus[i].getBounds().translated(0, -26), juce::Justification::centred);
        for (int i = 0; i < 4; ++i)
        {
            g.setColour(laneColours[i]);
            const auto line = menus[i + 3].getBounds().translated(0, -28);
            g.drawText(Helix13::parameterName(Dist + i), line, juce::Justification::centredLeft);
            g.drawText(Helix13::parameterText(Dist + i, static_cast<float>(values[Dist + i])),
                       line, juce::Justification::centredRight);
        }
        g.setColour(reverbLab::mint.withAlpha(.75f));
        g.setFont(juce::FontOptions(13.f));
        g.drawText(tr("Drag to draw the contour"), caption, juce::Justification::centredRight);
    }

    struct Screen final : juce::Component
    {
        std::function<void(juce::Graphics&)> onPaint;
        void paint(juce::Graphics& g) override { onPaint(g); }
    };
    Helix13& synth;
    Draft draft;
    EffectPresetAudition<Count>& audition;
    SettingsPage page {"Helix 13", "13 pitch steps and 20 effect positions", TrackBadge::synth, 0};
    reverbLab::HardwareLook look;
    LevelLook levelLook;
    Screen display;
    WheelMotion motion;
    Params values = defaults();
    int event = 0, dialReadout = -1;
    juce::Rectangle<int> wheel, caption;
    Contour contour;
    instrumentPanel::PresetName preset {"helix-current-preset"};
    AdvancedPanel advanced;
    std::array<PluginValueButton, 7> menus;
    std::array<juce::Slider, 4> amounts;
    std::array<ValueHintSlider, 11> dials;
    std::array<juce::Label, 11> labelsBelow;
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>> bindings;
    std::unique_ptr<PluginPresetPanel> drawer;
    juce::TooltipWindow tips {this, 550};
};
}
}

juce::AudioProcessorEditor* studio::Helix13::createEditor()
{
    return new helix13::Editor(*this, audition);
}
