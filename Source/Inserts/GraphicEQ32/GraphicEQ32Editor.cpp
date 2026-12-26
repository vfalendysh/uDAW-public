#include "GraphicEQ32Presets.h"

namespace studio
{
namespace
{
using EQ = GraphicEQ32;
using Draft = PluginParameterDraft<EQ::Audition::Sound>;
constexpr auto padding = SettingsPanel::padding;
constexpr int bodyWidth = 936, bodyHeight = 451;
constexpr auto controlSize = reverbLab::selectorSize;
constexpr int controlCaptionHeight = 16;
constexpr int rackHeight = controlSize + padding + controlCaptionHeight;
constexpr int groupGap = instrumentPanel::SpaceControls::groupGap;
constexpr float graphRange = 24.f;

void paintPresetIcon(juce::Graphics& g, int icon)
{
    using Shape = graphicEQ32::QuickIcon;
    const auto shape = static_cast<Shape>(icon);
    const juce::PathStrokeType stroke(1.65f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    const auto contour = [&](std::array<float, 5> height) {
        juce::Path curve;
        curve.startNewSubPath(-10.f, height[0]);
        for (size_t i = 1; i < height.size(); ++i)
        {
            const float right = -10.f + 5.f * static_cast<float>(i);
            curve.cubicTo(right - 3.f, height[i - 1], right - 2.f, height[i], right, height[i]);
        }
        {
            const juce::Graphics::ScopedSaveState save(g);
            g.setOpacity(.36f);
            g.drawHorizontalLine(2, -10.f, 10.f);
        }
        g.strokePath(curve, stroke);
    };
    switch (shape)
    {
        case Shape::rumble:     contour({7, 4, -4, -4, -4}); break;
        case Shape::foundation: contour({-6, -6, -1, 2, 2}); break;
        case Shape::air:        contour({2, 2, 2, -2, -7}); break;
        case Shape::smile:      contour({-5, -1, 4, -1, -5}); break;
        case Shape::warmth:     contour({0, -6, -3, 2, 6}); break;
        case Shape::lowMids:    contour({-3, 6, 3, -3, -3}); break;
        case Shape::deEss:      contour({-3, -3, -3, 6, -3}); break;
        case Shape::voice:
        {
            g.drawRoundedRectangle(-4.2f, -9.f, 8.4f, 12.f, 4.f, 1.6f);
            juce::Path stand;
            stand.startNewSubPath(-7.f, -1.f);
            stand.quadraticTo(-7.f, 6.f, 0.f, 6.f);
            stand.quadraticTo(7.f, 6.f, 7.f, -1.f);
            stand.startNewSubPath(0.f, 6.f);
            stand.lineTo(0.f, 10.f);
            g.strokePath(stand, stroke);
            g.drawLine(-3.f, 10.f, 3.f, 10.f, 1.6f);
            break;
        }
        case Shape::drums:
        {
            g.drawEllipse(-9.f, -4.f, 18.f, 6.f, 1.5f);
            juce::Path shell;
            shell.startNewSubPath(-9.f, -1.f);
            shell.lineTo(-9.f, 6.f);
            shell.quadraticTo(0.f, 12.f, 9.f, 6.f);
            shell.lineTo(9.f, -1.f);
            g.strokePath(shell, stroke);
            g.drawLine(-7.f, -9.f, 2.f, -3.f, 1.5f);
            g.drawLine(7.f, -9.f, -2.f, -3.f, 1.5f);
            break;
        }
        case Shape::bass:
        {
            g.drawRoundedRectangle(-10.f, -7.f, 20.f, 14.f, 2.f, 1.5f);
            const float sizes[] {2.4f, 2.f, 1.5f, 1.f};
            for (int string = 0; string < 4; ++string)
            {
                const auto y = -4.5f + 3.f * static_cast<float>(string);
                g.drawLine(-6.f, y, 6.f, y, sizes[string]);
            }
            break;
        }
        case Shape::guitar:
        {
            juce::Path body;
            body.startNewSubPath(-3.f, -1.f);
            body.cubicTo(-1.f, 1.f, -3.f, 2.f, -5.5f, 1.f);
            body.cubicTo(-12.f, 0.f, -12.f, 8.f, -7.f, 9.2f);
            body.cubicTo(-3.f, 11.f, 1.f, 7.f, -.5f, 4.f);
            body.cubicTo(-2.f, 2.f, 2.f, 2.f, 3.f, -.5f);
            body.lineTo(9.f, -6.5f);
            body.lineTo(6.5f, -9.f);
            body.lineTo(.5f, -3.f);
            body.quadraticTo(-2.f, -3.5f, -3.f, -1.f);
            g.strokePath(body, stroke);
            g.drawLine(-6.5f, 5.5f, -3.f, 2.f, 1.5f);
            break;
        }
        case Shape::piano:
            g.drawRoundedRectangle(-10.f, -8.f, 20.f, 16.f, 1.5f, 1.5f);
            for (const float x : {-3.3f, 3.3f})
            {
                g.drawLine(x, -7.5f, x, 8.f, 1.f);
                g.fillRoundedRectangle(x - 1.5f, -7.5f, 3.f, 9.f, .7f);
            }
            break;
    }
}

class QuickPresetStrip final : public juce::Component
{
public:
    static constexpr int count = static_cast<int>(graphicEQ32::quickPresets.size());
    static constexpr int width = count * controlSize + (count - 1) * padding;

    QuickPresetStrip()
    {
        setComponentID("graphic-eq-32-quick-presets");
        for (size_t i = 0; i < keys.size(); ++i)
        {
            const auto& quick = graphicEQ32::quickPresets[i];
            auto& key = keys[i];
            key.setComponentID("graphic-eq-32-quick-" + juce::String(quick.id));
            const auto* name = graphicEQ32::factory[quick.preset].name;
            setUiTitle(key, name);
            setUiTooltip(key, name);
            key.setToggleable(true);
            key.setWantsKeyboardFocus(true);
            key.choice = static_cast<int>(quick.icon);
            key.icon = paintPresetIcon;
            key.onClick = [this, preset = quick.preset] { if (onSelect) onSelect(preset); };
            addAndMakeVisible(key);
        }
        caption.setText(tr("Quick presets"), juce::dontSendNotification);
        caption.setInterceptsMouseClicks(false, false);
        caption.setJustificationType(juce::Justification::centred);
        caption.setBorderSize({});
        caption.setFont(juce::FontOptions(13.f, juce::Font::bold));
        caption.setColour(juce::Label::textColourId, reverbLab::ink);
        addAndMakeVisible(caption);
    }

    void setCurrent(std::optional<size_t> preset)
    {
        for (size_t i = 0; i < keys.size(); ++i)
            keys[i].setToggleState(preset == graphicEQ32::quickPresets[i].preset, juce::dontSendNotification);
    }

    void resized() override
    {
        auto row = getLocalBounds().removeFromTop(controlSize);
        for (auto& key : keys)
        {
            key.setBounds(row.removeFromLeft(controlSize));
            row.removeFromLeft(padding);
        }
        caption.setBounds(getLocalBounds().removeFromBottom(controlCaptionHeight));
    }

    std::function<void(size_t)> onSelect;

private:
    std::array<instrumentPanel::SwitchButton, count> keys;
    juce::Label caption;
};

class BandFader final : public juce::Slider
{
public:
    std::function<void()> select, beginPointerDrag;
    std::function<void(bool)> smoothStep;
    bool chosen = false, audible = true;

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (select) select();
        pointerDrag = event.mods.isLeftButtonDown() && !event.mods.isPopupMenu() && event.getNumberOfClicks() == 1;
        if (pointerDrag && beginPointerDrag) beginPointerDrag();
        juce::Slider::mouseDown(event);
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        const bool manual = pointerDrag && event.mouseWasDraggedSinceMouseDown() && smoothStep != nullptr;
        if (manual) smoothStep(true);
        juce::Slider::mouseDrag(event);
        if (manual) smoothStep(false);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        juce::Slider::mouseUp(event);
        pointerDrag = false;
    }

    void focusGained(FocusChangeType type) override
    {
        if (select) select();
        juce::Slider::focusGained(type);
        repaint();
    }

    void focusLost(FocusChangeType type) override
    {
        juce::Slider::focusLost(type);
        repaint();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const bool up = key.isKeyCode(juce::KeyPress::upKey);
        const bool down = key.isKeyCode(juce::KeyPress::downKey);
        if (!up && !down) return juce::Slider::keyPressed(key);
        const auto step = key.getModifiers().isShiftDown() ? 1. : .1;
        setValue(getValue() + (up ? step : -step), juce::sendNotificationSync);
        return true;
    }

private:
    bool pointerDrag = false;
};

class FaderLook final : public juce::LookAndFeel_V4
{
public:
    static constexpr int endInset = 6;

    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override
    {
        return {slider.getLocalBounds().reduced(0, endInset), {}};
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                          float, float, juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        const auto& fader = static_cast<const BandFader&>(slider);
        const auto lane = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                static_cast<float>(width), static_cast<float>(height));
        const auto centre = lane.getCentre();
        const auto colour = fader.chosen || fader.isMouseOverOrDragging() ? reverbLab::amber : reverbLab::mint;
        const auto ink = colour.withAlpha(fader.audible ? 1.f : .38f);
        if (fader.chosen)
        {
            g.setColour(reverbLab::amber.withAlpha(.10f));
            g.fillRoundedRectangle(slider.getLocalBounds().toFloat().reduced(1.f, 0.f), 3.f);
        }
        g.setColour(juce::Colour(0xff0a1410));
        g.fillRoundedRectangle(lane.withSizeKeepingCentre(4.f, lane.getHeight() + 4.f), 2.f);
        g.setColour(reverbLab::mint.withAlpha(.20f));
        g.drawRoundedRectangle(lane.withSizeKeepingCentre(4.f, lane.getHeight() + 4.f), 2.f, 1.f);
        g.setColour(ink.withMultipliedAlpha(.84f));
        g.drawLine(centre.x, centre.y, centre.x, position, 2.f);
        const juce::Rectangle<float> cap(centre.x - 6.f, position - 4.f, 12.f, 8.f);
        g.setColour(juce::Colour(0xff09130f));
        g.fillRoundedRectangle(cap.expanded(1.f), 2.f);
        g.setColour(ink);
        g.fillRoundedRectangle(cap, 2.f);
        g.setColour(juce::Colour(0xff294136));
        g.drawHorizontalLine(juce::roundToInt(position), cap.getX() + 2.f, cap.getRight() - 2.f);
        if (fader.hasKeyboardFocus(false))
        {
            g.setColour(reverbLab::mint.withAlpha(.85f));
            g.drawRoundedRectangle(slider.getLocalBounds().toFloat().reduced(1.5f), 3.f, 1.f);
        }
    }
};

juce::String bandLabel(size_t index)
{
    const auto hz = EQ::frequencies[index];
    if (hz < 1000.f) return EQ::bandTitle(index).upToFirstOccurrenceOf(" ", false, false);
    return juce::String(hz / 1000.f, hz >= 10000.f ? 1 : 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + "k";
}

class Display final : public juce::Component, private juce::Timer
{
public:
    Display(EQ& processor, Draft& draft) : eq(processor)
    {
        addAndMakeVisible(preset);
        for (size_t i = 0; i < bands.size(); ++i)
        {
            auto& band = bands[i];
            auto& param = static_cast<juce::RangedAudioParameter&>(*eq.getParameters()[static_cast<int>(i)]);
            band.setComponentID(param.paramID + "-fader");
            band.setTitle(param.getName(128));
            band.setSliderStyle(juce::Slider::LinearVertical);
            band.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            band.setLookAndFeel(&faders);
            band.setWantsKeyboardFocus(true);
            band.setScrollWheelEnabled(false);
            band.select = [this, i] {
                if (selected != i) bands[selected].chosen = false;
                selected = i;
                bands[i].chosen = true;
                repaint();
            };
            band.beginPointerDrag = [this, i] {
                dragBand = smoothEnabled ? std::optional<size_t>{i} : std::nullopt;
                if (dragBand)
                    for (size_t index = 0; index < bands.size(); ++index)
                        dragStart[index] = bands[index].getValue();
            };
            band.smoothStep = [this, i](bool start) {
                if (start) smoothingStep = dragBand == i;
                else if (smoothingStep)
                {
                    spreadDrag(i);
                    smoothingStep = false;
                    if (onSmoothDrag) onSmoothDrag();
                }
            };
            band.onValueChange = [this, i] { updateTooltip(i); repaint(); };
            addAndMakeVisible(band);
            attachments[i] = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(param), band);
            band.setDoubleClickReturnValue(true, 0.);
            updateTooltip(i);
        }
        bands[selected].chosen = true;
        updateRate();
        startTimerHz(8);
    }

    ~Display() override
    {
        for (auto& band : bands) band.setLookAndFeel(nullptr);
    }

    void resized() override
    {
        preset.placeOnScreen(getLocalBounds().toFloat());
        auto inner = getLocalBounds().reduced(reverbLab::screenGlassInset + padding);
        titleArea = inner.removeFromTop(24);
        inner.removeFromTop(padding);
        labels = inner.removeFromBottom(18).withTrimmedLeft(38);
        inner.removeFromBottom(4);
        auto faderArea = inner.removeFromBottom(108).withTrimmedLeft(38);
        inner.removeFromBottom(padding);
        graph = inner.withTrimmedLeft(38);
        for (size_t i = 0; i < bands.size(); ++i)
        {
            auto& band = bands[i];
            const auto left = faderArea.getX() + static_cast<int>(i) * faderArea.getWidth() / static_cast<int>(bands.size());
            const auto right = faderArea.getX() + static_cast<int>(i + 1) * faderArea.getWidth() / static_cast<int>(bands.size());
            band.setBounds(left, faderArea.getY(), right - left, faderArea.getHeight());
        }
    }

    void paint(juce::Graphics& g) override
    {
        reverbLab::screen(g, getLocalBounds().toFloat());
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.setColour(reverbLab::amber);
        const auto band = EQ::bandTitle(selected);
        const auto value = bands[selected].audible ? EQ::gainText(bands[selected].getValue()) : tr("Above processing range");
        g.drawFittedText(band + juce::String::fromUTF8("  ·  ") + value,
                         titleArea.withTrimmedLeft(titleArea.getWidth() / 2), juce::Justification::centredRight, 1);
        drawResponse(g);
        drawScale(g, graph, "+24", "-24");
        const auto fader = bands.front().getBounds();
        drawScale(g, graph.withY(fader.getY()).withHeight(fader.getHeight()).reduced(0, FaderLook::endInset), "+12", "-12");
        g.setFont(juce::FontOptions(11.f, juce::Font::bold).withHorizontalScale(.86f));
        for (size_t i = 0; i < bands.size(); ++i)
        {
            g.setColour(i == selected ? reverbLab::amber : reverbLab::mint.withAlpha(bands[i].audible ? .85f : .42f));
            const auto bounds = bands[i].getBounds();
            const auto label = labels.withX(bounds.getX()).withWidth(bounds.getWidth());
            g.drawText(bandLabel(i), label, juce::Justification::centred, false);
        }
    }

    instrumentPanel::PresetName preset {"graphic-eq-32-current-preset"};
    std::function<void()> onSmoothDrag;
    bool smoothEnabled = false;
    bool isSmoothingStep() const { return smoothingStep; }

private:
    void spreadDrag(size_t index)
    {
        const auto delta = bands[index].getValue() - dragStart[index];
        for (const auto offset : {-2, -1, 1, 2})
        {
            const auto neighbour = static_cast<int>(index) + offset;
            if (!juce::isPositiveAndBelow(neighbour, static_cast<int>(bands.size()))) continue;
            const auto band = static_cast<size_t>(neighbour);
            const auto gain = dragStart[band] + delta / (2. * std::abs(offset));
            bands[band].setValue(std::clamp(gain, -static_cast<double>(EQ::bandLimit),
                                          static_cast<double>(EQ::bandLimit)), juce::sendNotificationSync);
        }
    }

    static void drawScale(juce::Graphics& g, juce::Rectangle<int> area, const char* high, const char* low)
    {
        g.setFont(juce::FontOptions(11.f, juce::Font::bold));
        for (size_t i = 0; i < 3; ++i)
        {
            const auto y = area.getY() + static_cast<int>(i) * area.getHeight() / 2;
            g.setColour(reverbLab::mint.withAlpha(i == 1 ? .37f : .17f));
            g.drawHorizontalLine(y, static_cast<float>(area.getX()), static_cast<float>(area.getRight()));
            g.setColour(reverbLab::mint.withAlpha(.88f));
            const auto* caption = i == 0 ? high : i == 1 ? "0 dB" : low;
            g.drawText(caption, area.getX() - 36, y - 7, 30, 14, juce::Justification::centredRight);
        }
    }

    void drawResponse(juce::Graphics& g) const
    {
        juce::Path trace;
        std::array<double, EQ::bandCount> centres {}, gain {};
        bool flat = true;
        for (size_t i = 0; i < bands.size(); ++i)
        {
            if (!bands[i].audible || bands[i].getValue() == 0.) continue;
            flat = false;
            centres[i] = EQ::warpedFrequency(EQ::frequencies[i], rate);
            gain[i] = EQ::halfGain(bands[i].getValue());
        }
        const auto first = std::log(EQ::frequencies.front());
        const auto span = std::log(EQ::frequencies.back()) - first;
        const auto halfCell = bands.front().getWidth() * .5f;
        const auto xStart = static_cast<float>(graph.getX()) + halfCell;
        const auto xEnd = static_cast<float>(graph.getRight()) - halfCell;
        const auto xLimit = rate * EQ::frequencyLimit;
        if (xLimit < EQ::frequencies.front()) return;

        for (size_t i = 0; i < bands.size(); i += 4)
        {
            const auto x = bands[i].getBounds().getCentreX();
            g.setColour(reverbLab::mint.withAlpha(.13f));
            g.drawVerticalLine(x, static_cast<float>(graph.getY()), static_cast<float>(graph.getBottom()));
        }
        constexpr int points = 260;
        for (int i = 0; i <= points; ++i)
        {
            const auto mix = i / static_cast<double>(points);
            const auto hz = std::exp(first + mix * span);
            if (hz > xLimit) break;
            double power = 1.;
            if (!flat)
            {
                const auto probe = EQ::warpedFrequency(hz, rate);
                for (size_t section = 0; section < centres.size(); ++section)
                {
                    if (centres[section] == 0.) continue;
                    const auto ratio = probe / centres[section];
                    const auto real = 1. - ratio * ratio;
                    const auto imaginary = EQ::inverseQ * ratio;
                    const auto numerator = imaginary * gain[section];
                    const auto denominator = imaginary / gain[section];
                    power *= (real * real + numerator * numerator) / (real * real + denominator * denominator);
                }
            }
            const auto db = std::clamp(10. * std::log10(power), -static_cast<double>(graphRange), static_cast<double>(graphRange));
            const auto x = std::lerp(xStart, xEnd, static_cast<float>(mix));
            const auto y = static_cast<float>(graph.getCentreY() - db * graph.getHeight() / (2.f * graphRange));
            if (i == 0) trace.startNewSubPath(x, y);
            else trace.lineTo(x, y);
        }
        g.setColour(reverbLab::mint);
        g.strokePath(trace, juce::PathStrokeType(1.75f, juce::PathStrokeType::curved));
    }

    void updateTooltip(size_t i)
    {
        auto& band = bands[i];
        band.setTooltip(EQ::bandTitle(i) + "  " + (band.audible ? EQ::gainText(band.getValue()) : tr("Above processing range")));
    }

    void updateRate()
    {
        rate = eq.processingRate();
        for (size_t i = 0; i < bands.size(); ++i)
        {
            bands[i].audible = EQ::frequencies[i] < rate * EQ::frequencyLimit;
            updateTooltip(i);
        }
        repaint();
    }

    void timerCallback() override
    {
        if (rate != eq.processingRate()) updateRate();
    }

    EQ& eq;
    FaderLook faders;
    std::array<BandFader, EQ::bandCount> bands;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, EQ::bandCount> attachments;
    std::array<double, EQ::bandCount> dragStart {};
    std::optional<size_t> dragBand;
    juce::Rectangle<int> titleArea, graph, labels;
    size_t selected = 18;
    double rate = 48000.;
    bool smoothingStep = false;
};

class EQEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    EQEditor(EQ& processor, EQ::Audition& player)
        : AudioProcessorEditor(processor), eq(processor), audition(player), draft(eq), display(eq, draft)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(display);
        page.addAndMakeVisible(quickPresets);
        auto& param = eq.getParameters().getReference(static_cast<int>(EQ::bandCount));
        auto& output = static_cast<juce::RangedAudioParameter&>(*param);
        instrumentPanel::styleHardwareDial(outputDial, outputCaption, hardware, output);
        outputDial.setComponentID("output-gain-dial");
        outputDial.setScrollWheelEnabled(false);
        outputDial.setPopupDisplayEnabled(true, false, nullptr);
        page.addAndMakeVisible(outputDial);
        page.addAndMakeVisible(outputCaption);
        outputBinding = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(output), outputDial);

        setUiTitle(flatten, "Flatten EQ");
        setUiTooltip(flatten, "Flatten EQ");
        flatten.setComponentID("graphic-eq-32-flatten");
        flatten.setWantsKeyboardFocus(true);
        flatten.icon = [](juce::Graphics& g, int) {
            g.drawRoundedRectangle(-10.f, -8.f, 20.f, 16.f, 2.f, 1.4f);
            g.drawLine(-7.f, 0.f, 7.f, 0.f, 1.8f);
        };
        flatten.onClick = [this] {
            for (size_t i = 0; i < EQ::bandCount; ++i)
            {
                auto& host = static_cast<juce::RangedAudioParameter&>(*eq.getParameters()[static_cast<int>(i)]);
                auto& local = draft.parameter(host);
                if (local.getValue() != local.getDefaultValue()) local.setValueNotifyingHost(local.getDefaultValue());
            }
            refreshPreset();
        };
        setUiTitle(smooth, "Smooth");
        setUiTooltip(smooth, "Smooth");
        smooth.setComponentID("graphic-eq-32-smooth");
        smooth.setWantsKeyboardFocus(true);
        smooth.setClickingTogglesState(true);
        smooth.icon = [](juce::Graphics& g, int) {
            juce::Path curve;
            curve.startNewSubPath(-10.f, 5.f);
            curve.cubicTo(-5.f, 5.f, -5.f, -6.f, 0.f, -6.f);
            curve.cubicTo(5.f, -6.f, 5.f, 5.f, 10.f, 5.f);
            g.strokePath(curve, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.fillEllipse(-1.9f, -7.9f, 3.8f, 3.8f);
            g.fillEllipse(-6.8f, -.8f, 2.6f, 2.6f);
            g.fillEllipse(4.2f, -.8f, 2.6f, 2.6f);
        };
        smooth.onClick = [this] { display.smoothEnabled = smooth.getToggleState(); };
        editCaption.setText(tr("Band editing"), juce::dontSendNotification);
        editCaption.setJustificationType(juce::Justification::centred);
        editCaption.setBorderSize({});
        editCaption.setFont(juce::FontOptions(13.f, juce::Font::bold));
        editCaption.setColour(juce::Label::textColourId, reverbLab::ink);
        page.addAndMakeVisible(flatten);
        page.addAndMakeVisible(smooth);
        page.addAndMakeVisible(editCaption);
        page.layout = [this](juce::Rectangle<int> area) {
            constexpr int editWidth = 2 * controlSize + padding;
            constexpr int rackWidth = QuickPresetStrip::width + 2 * groupGap + editWidth + controlSize;
            auto rack = area.removeFromBottom(rackHeight).withSizeKeepingCentre(rackWidth, rackHeight);
            area.removeFromBottom(padding);
            display.setBounds(area);
            quickPresets.setBounds(rack.removeFromLeft(QuickPresetStrip::width));
            rack.removeFromLeft(groupGap);
            auto edit = rack.removeFromLeft(editWidth);
            auto actions = edit.removeFromTop(controlSize);
            flatten.setBounds(actions.removeFromLeft(controlSize));
            actions.removeFromLeft(padding);
            smooth.setBounds(actions);
            editCaption.setBounds(edit.removeFromBottom(controlCaptionHeight));
            rack.removeFromLeft(groupGap);
            outputDial.setBounds(rack.removeFromTop(controlSize));
            outputCaption.setBounds(rack.removeFromBottom(controlCaptionHeight)
                .withSizeKeepingCentre(editWidth, controlCaptionHeight));
        };

        for (size_t i = 0; i < compiledPresets.size(); ++i) compiledPresets[i] = normalized(i);
        draft.onPreview = [this](const auto&) { if (!display.isSmoothingStep()) preview(); };
        display.onSmoothDrag = [this] { preview(); };
        quickPresets.onSelect = [this](size_t index) {
            if (presets) presets->clearPresetSelection();
            draft.select(compiledPresets[index]);
        };
        auto [browser, names] = makeEffectPresetBrowser(audition.browserState, "Graphic EQ 32 presets",
                                                        graphicEQ32::factory, graphicEQ32::categories);
        const auto current = [this] { return currentPreset(); };
        display.preset.names = std::move(names);
        display.preset.current = current;
        refreshPreset();
        browser->onPreview = [this](const SoundPresetBrowser::Patch& patch) {
            draft.select(compiledPresets[patch.preset]);
            return juce::String{};
        };
        setSize(bodyWidth, bodyHeight);
        presets = std::make_unique<PluginPresetPanel>(*this, page, audition.panelOpen, std::move(browser),
                                                      "effect-factory-presets", "effect-presets-browser");
        presets->current = current;
        presets->usePresetFooter("effect-presets", [this] { finish(false); }, [this] { finish(true); });
        startTimerHz(5);
    }

    ~EQEditor() override
    {
        audition.stop();
        outputDial.setLookAndFeel(nullptr);
    }

    void resized() override
    {
        if (presets) presets->layoutFooter();
    }

    void paint(juce::Graphics& g) override
    {
        instrumentPanel::paint(g, getLocalBounds());
    }

private:
    EQ::Audition::Sound normalized(size_t index) const
    {
        auto result = graphicEQ32::factory[index].values;
        for (size_t i = 0; i < result.size(); ++i)
        {
            const auto& parameter = static_cast<const juce::RangedAudioParameter&>(*eq.getParameters()[static_cast<int>(i)]);
            result[i] = parameter.convertTo0to1(result[i]);
        }
        return result;
    }

    std::optional<size_t> currentPreset() const
    {
        const auto sound = draft.values();
        for (size_t i = 0; i < compiledPresets.size(); ++i)
        {
            const auto& preset = compiledPresets[i];
            if (std::equal(sound.begin(), sound.end(), preset.begin(),
                           [](float a, float b) { return std::abs(a - b) < .00001f; })) return i;
        }
        return {};
    }

    void refreshPreset()
    {
        quickPresets.setCurrent(currentPreset());
        display.preset.refresh();
    }

    void preview()
    {
        audition.preview(draft.denormalizedEdits());
        refreshPreset();
    }

    void timerCallback() override { refreshPreset(); }

    void finish(bool keep)
    {
        draft.finish(keep);
        audition.stop();
        refreshPreset();
    }

    EQ& eq;
    EQ::Audition& audition;
    Draft draft;
    SettingsPage page {"Graphic EQ 32", "One-third-octave equalizer", TrackBadge::effects, 0};
    Display display;
    QuickPresetStrip quickPresets;
    std::array<EQ::Audition::Sound, graphicEQ32::factory.size()> compiledPresets;
    reverbLab::HardwareLook hardware;
    ValueHintSlider outputDial;
    juce::Label outputCaption, editCaption;
    instrumentPanel::SwitchButton flatten, smooth;
    std::unique_ptr<juce::SliderParameterAttachment> outputBinding;
    std::unique_ptr<PluginPresetPanel> presets;
    juce::TooltipWindow tips {this, 550};
};
}

juce::AudioProcessorEditor* GraphicEQ32::createEditor()
{
    return new EQEditor(*this, audition);
}
}
