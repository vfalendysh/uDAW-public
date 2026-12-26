#pragma once

#include "TimelineControls.h"

namespace studio
{
namespace TransportLayout
{
inline constexpr int buttonHeight = 35, buttonGap = 4, groupGap = 8;
inline constexpr int regularButton = 43, regularMeter = 44, regularCountIn = 59;
inline constexpr float cornerRadius = transportCornerRadius;
}

inline void drawTransportFrame(juce::Graphics& g, juce::Rectangle<int> area, bool splitLeft = false)
{
    const auto bounds = area.toFloat().reduced(0.5f);
    juce::Path frame;
    frame.addRoundedRectangle(bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(),
                              TransportLayout::cornerRadius, TransportLayout::cornerRadius, true, !splitLeft, true, !splitLeft);
    g.setColour(background);
    g.fillPath(frame);
    g.setColour(grid.brighter(0.15f));
    g.strokePath(frame, juce::PathStrokeType(1.0f));
}

class TransportButton : public juce::Button
{
public:
    enum class Action { save, mixer, console, muse, tuner, autoLooper, rewind, fastForward, stop, play, record, metronome, countIn, snap, options, zoomOut, zoomIn, follow, assistant, clear, addToTracks, open, loopPasses, flatTuning, referencePitch, settings };

    TransportButton(Action glyph, const juce::String& label, const juce::String& tooltip, bool split = false)
        : juce::Button(label), action(glyph), splitButton(split), idleTooltip(tooltip)
    {
        setUiTitle(*this, label);
        setUiTooltip(*this, tooltip);
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
        setToggleable(action == Action::mixer || action == Action::console || action == Action::muse || action == Action::tuner || action == Action::autoLooper || action == Action::play || action == Action::record || action == Action::metronome ||
                      action == Action::countIn || action == Action::snap || action == Action::follow || action == Action::assistant);
    }

    void setActive(bool active)
    {
        if (getToggleState() == active)
            return;
        setToggleState(active, juce::dontSendNotification);
        const auto label = action == Action::play ? (active ? "Pause" : "Play")
                                                 : (active ? "End Take" : "Record");
        setUiCaption(*this, label);
        setUiTitle(*this, label);
        setUiTooltip(*this, !active ? idleTooltip : action == Action::play ? "Pause (Space)" : "End Take");
    }

    void setOverdub(bool enabled)
    {
        if (overdub == enabled) return;
        overdub = enabled;
        setUiTitle(*this, overdub ? "Overdub" : "Record");
        setUiTooltip(*this, overdub ? "Record one overdub at the next loop boundary." : idleTooltip);
        repaint();
    }

    void paintButton(juce::Graphics& g, bool hovered, bool down) override
    {
        const auto rect = getLocalBounds().toFloat().reduced(0.5f);
        const auto active = showsActiveState();
        auto fill = panel.brighter(0.16f);
        if (active)
            fill = action == Action::record ? juce::Colour(0xff84343e)
                 : action == Action::save ? juce::Colour(0xff205939) : interfaceColours.transportActive;
        if (hovered || down)
            fill = fill.brighter(down ? 0.31f : 0.16f);
        const bool left = !isConnectedOnLeft() && (!splitButton || action != Action::options);
        const bool right = !isConnectedOnRight() && (!splitButton || action == Action::options);
        juce::Path face;
        face.addRoundedRectangle(rect.getX(), rect.getY(), rect.getWidth(), rect.getHeight(),
                                 TransportLayout::cornerRadius, TransportLayout::cornerRadius,
                                 left, right, left, right);
        g.setColour(fill);
        g.fillPath(face);
        const auto focused = hasKeyboardFocus(false);
        g.setColour(focused ? accent : grid.brighter(0.25f));
        g.strokePath(face, juce::PathStrokeType(focused ? 1.7f : 1.0f));

        paintSymbol(g, rect);
    }

protected:
    bool showsActiveState() const
    {
        return getToggleState() && (isEnabled() || (action != Action::mixer && action != Action::muse));
    }

    void paintSymbol(juce::Graphics& g, juce::Rectangle<float> rect) const
    {
        const auto active = showsActiveState();
        const auto ink = action == Action::save ? (active ? juce::Colour(0xff80e699) : secondary)
                       : action == Action::record ? (active && isLightScheme() ? juce::Colours::white : red)
                       : (action == Action::play || active) ? accent : studio::text;
        g.setColour(ink.withMultipliedAlpha(isEnabled() ? 1.0f : 0.33f));
        const auto x = rect.getCentreX();
        const auto y = rect.getCentreY();
        if (action == Action::assistant)
        {
            g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            g.drawText("AI", getLocalBounds(), juce::Justification::centred);
        }
        else if (action == Action::flatTuning || action == Action::referencePitch)
        {
            const auto flat = action == Action::flatTuning;
            g.setFont(juce::FontOptions(flat ? 20.0f : 12.0f, juce::Font::bold));
            g.drawText(flat ? juce::String::charToString(0x266d) : juce::String("A4"), getLocalBounds(), juce::Justification::centred);
        }
        else if (action == Action::save)
        {
            juce::Path disk;
            disk.startNewSubPath(x - 7, y - 7);
            disk.lineTo(x + 4, y - 7);
            disk.lineTo(x + 7, y - 4);
            disk.lineTo(x + 7, y + 7);
            disk.lineTo(x - 7, y + 7);
            disk.closeSubPath();
            g.strokePath(disk, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved));
            g.drawRect(x - 3, y + 1, 6.0f, 6.0f, 1.25f);
            g.fillRect(x - 3, y - 7, 6.0f, 3.75f);
        }
        else if (action == Action::mixer)
        {
            drawBusBadgeGlyph(g, getLocalBounds().withSizeKeepingCentre(20, 20), BusBadge::mixer);
        }
        else if (action == Action::console)
        {
            // Four channel strips, each with a rotary control and a fader.
            for (int i = 0; i < 4; ++i)
            {
                const float cx = x - 6.0f + 4.0f * i;
                g.fillEllipse(cx - 1.3f, y - 8.0f, 2.6f, 2.6f);
                g.fillRect(cx - 0.5f, y - 4.0f, 1.0f, 12.0f);
                g.fillRoundedRectangle(cx - 1.5f, y + (i % 2 ? 3.0f : -2.0f), 3.0f, 3.0f, 0.6f);
            }
        }
        else if (action == Action::muse)
        {
            g.strokePath(makeMuseGlyph(), juce::PathStrokeType(1.55f),
                         juce::AffineTransform::scale(0.8f).translated(x - 9.6f, y - 9.6f));
        }
        else if (action == Action::open)
        {
            juce::Path folder;
            folder.startNewSubPath(x - 8, y + 6);
            folder.lineTo(x - 8, y - 6);
            folder.lineTo(x - 2, y - 6);
            folder.lineTo(x + 1, y - 3);
            folder.lineTo(x + 8, y - 3);
            folder.lineTo(x + 8, y + 6);
            folder.closeSubPath();
            g.strokePath(folder, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved));
        }
        else if (action == Action::tuner)
        {
            juce::Path fork;
            fork.startNewSubPath(x - 4, y - 9);
            fork.lineTo(x - 4, y - 1);
            fork.quadraticTo(x - 4, y + 3, x, y + 3);
            fork.quadraticTo(x + 4, y + 3, x + 4, y - 1);
            fork.lineTo(x + 4, y - 9);
            fork.startNewSubPath(x, y + 3);
            fork.lineTo(x, y + 9);
            g.strokePath(fork, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else if (action == Action::autoLooper)
        {
            juce::Path arc;
            arc.addCentredArc(x, y, 7.0f, 7.0f, 0.0f, 0.65f, 5.9f, true);
            g.strokePath(arc, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved));
            juce::Path arrow;
            arrow.addTriangle(x - 3.0f, y - 10.0f, x + 1.4f, y - 7.0f, x - 3.8f, y - 4.1f);
            g.fillPath(arrow);
            g.fillEllipse(x - 2.25f, y - 2.25f, 4.5f, 4.5f);
        }
        else if (action == Action::rewind || action == Action::fastForward)
        {
            const float direction = action == Action::rewind ? -1.0f : 1.0f;
            for (const auto offset : {-4.0f, 4.0f})
            {
                const auto centre = x + offset;
                juce::Path arrow;
                arrow.startNewSubPath(centre - 3.8f * direction, y - 5.5f);
                arrow.lineTo(centre + 3.8f * direction, y);
                arrow.lineTo(centre - 3.8f * direction, y + 5.5f);
                g.strokePath(arrow, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved));
            }
        }
        else if (action == Action::stop)
        {
            g.fillRect(x - 5.5f, y - 5.5f, 11.0f, 11.0f);
        }
        else if (action == Action::record)
        {
            if (overdub)
            {
                g.drawEllipse(x - 7.0f, y - 7.0f, 14.0f, 14.0f, 1.4f);
                g.drawLine(x - 3.5f, y, x + 3.5f, y, 1.4f);
                g.drawLine(x, y - 3.5f, x, y + 3.5f, 1.4f);
            }
            else
                g.fillEllipse(x - 6.2f, y - 6.2f, 12.4f, 12.4f);
        }
        else if (action == Action::clear)
        {
            g.drawLine(x - 7.0f, y - 5.0f, x + 7.0f, y - 5.0f, 1.4f);
            g.drawLine(x - 2.5f, y - 8.0f, x + 2.5f, y - 8.0f, 1.4f);
            g.drawRoundedRectangle(x - 5.0f, y - 5.0f, 10.0f, 13.0f, 1.5f, 1.35f);
            for (const auto side : {-1.65f, 1.65f})
                g.drawLine(x + side, y - 2.0f, x + side, y + 5.0f, 1.2f);
        }
        else if (action == Action::addToTracks)
        {
            for (const auto row : {-6.0f, 0.0f, 6.0f})
                g.fillRoundedRectangle(x - 9.0f, y + row - 1.0f, row == 0.0f ? 6.0f : 9.0f, 2.0f, 1.0f);
            g.drawLine(x + 1.0f, y, x + 9.0f, y, 1.6f);
            g.drawLine(x + 5.0f, y - 4.0f, x + 5.0f, y + 4.0f, 1.6f);
        }
        else if (action == Action::metronome)
        {
            juce::Path body;
            body.startNewSubPath(x - 8.0f, y + 7.0f);
            body.lineTo(x - 3.0f, y - 8.0f);
            body.lineTo(x + 2.0f, y - 8.0f);
            body.lineTo(x + 7.0f, y + 7.0f);
            body.closeSubPath();
            g.strokePath(body, juce::PathStrokeType(1.35f, juce::PathStrokeType::curved));
            g.drawLine(x - 6.0f, y + 3.5f, x + 5.0f, y + 3.5f, 1.2f);
            g.drawLine(x - 0.5f, y + 2.0f, x + 8.0f, y - 7.0f, 1.5f);
            g.drawLine(x + 4.7f, y - 7.8f, x + 8.7f, y - 4.2f, 2.0f);
        }
        else if (action == Action::countIn)
        {
            g.drawRoundedRectangle(x - 8.0f, y - 6.0f, 16.0f, 12.0f, 2.0f, 1.35f);
            for (const auto mark : {-4.0f, 0.0f, 4.0f})
                g.drawLine(x + mark, y - 2.25f, x + mark, y + 2.25f, 1.4f);
        }
        else if (action == Action::loopPasses)
        {
            for (const auto row : {-5.0f, 0.0f, 5.0f})
                g.drawRoundedRectangle(x - 6.5f + row * 0.28f, y + row - 1.8f, 13.0f, 3.6f, 1.4f, 1.2f);
        }
        else if (action == Action::snap)
        {
            juce::Path magnet;
            magnet.startNewSubPath(x - 6, y - 6);
            magnet.lineTo(x - 6, y);
            magnet.quadraticTo(x - 6, y + 6, x, y + 6);
            magnet.quadraticTo(x + 6, y + 6, x + 6, y);
            magnet.lineTo(x + 6, y - 6);
            g.strokePath(magnet, juce::PathStrokeType(2.2f));
            for (const auto side : {-6.0f, 6.0f})
                g.drawLine(x + side - 2, y - 3, x + side + 2, y - 3, 1.0f);
        }
        else if (action == Action::options)
        {
            auto label = getLocalBounds().reduced(5, 0);
            const auto arrow = label.removeFromRight(9).getCentre().toFloat();
            g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawFittedText(getButtonText(), label, juce::Justification::centred, 1);
            juce::Path triangle;
            triangle.addTriangle(arrow.x - 3.0f, arrow.y - 1.5f, arrow.x + 3.0f, arrow.y - 1.5f, arrow.x, arrow.y + 2.0f);
            g.fillPath(triangle);
        }
        else if (action == Action::zoomOut || action == Action::zoomIn)
        {
            g.drawEllipse(x - 8.0f, y - 8.0f, 12.0f, 12.0f, 1.5f);
            g.drawLine(x + 2.4f, y + 2.4f, x + 7.5f, y + 7.5f, 1.7f);
            g.drawLine(x - 5.0f, y - 2.0f, x + 1.0f, y - 2.0f, 1.3f);
            if (action == Action::zoomIn)
                g.drawLine(x - 2.0f, y - 5.0f, x - 2.0f, y + 1.0f, 1.3f);
        }
        else if (action == Action::settings)
            TrackIcon::drawSettingsGlyph(g, x, y);
        else if (action == Action::follow)
        {
            g.drawRoundedRectangle(x - 9.0f, y - 6.0f, 18.0f, 12.0f, 2.2f, 1.2f);
            g.drawLine(x - 3.0f, y - 8.0f, x - 3.0f, y + 8.0f, 1.4f);
            g.drawLine(x - 0.4f, y, x + 5.7f, y, 1.2f);
            juce::Path arrow;
            arrow.startNewSubPath(x + 3.1f, y - 2.6f);
            arrow.lineTo(x + 6.0f, y);
            arrow.lineTo(x + 3.1f, y + 2.6f);
            g.strokePath(arrow, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved));
        }
        else if (active)
        {
            g.fillRoundedRectangle(x - 5.4f, y - 6.4f, 3.6f, 12.8f, 0.7f);
            g.fillRoundedRectangle(x + 1.8f, y - 6.4f, 3.6f, 12.8f, 0.7f);
        }
        else
        {
            juce::Path triangle;
            triangle.addTriangle(x - 4.8f, y - 7.0f, x + 7.2f, y, x - 4.8f, y + 7.0f);
            g.fillPath(triangle);
        }
    }

    const Action action;
    bool overdub = false;

private:
    bool splitButton;
    juce::String idleTooltip;
};

class OutputVolumeFace final : public juce::Component
{
public:
    OutputVolumeFace() { setInterceptsMouseClicks(false, false); }
    bool digital = true;

    void paint(juce::Graphics& g) override;
};

class OutputVolumeLook final : public juce::LookAndFeel_V4
{
public:
    bool digital = true;

private:
    int getSliderThumbRadius(juce::Slider&) override { return 5; }

    void drawLinearSlider(juce::Graphics&, int x, int y, int width, int height, float thumb,
                          float, float, juce::Slider::SliderStyle, juce::Slider&) override;
};

class OutputSpeaker final : public juce::Component
{
public:
    OutputSpeaker() { setInterceptsMouseClicks(false, false); }
    void setLevel(int percent)
    {
        if (std::exchange(level, percent) != percent)
            repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto x = getLocalBounds().toFloat().getCentreX();
        const auto y = getLocalBounds().toFloat().getCentreY();
        juce::Path cone;
        cone.startNewSubPath(x - 7, y - 2.5f);
        cone.lineTo(x - 3.5f, y - 2.5f);
        cone.lineTo(x + 1.5f, y - 6);
        cone.lineTo(x + 1.5f, y + 6);
        cone.lineTo(x - 3.5f, y + 2.5f);
        cone.lineTo(x - 7, y + 2.5f);
        cone.closeSubPath();
        g.setColour(level == 0 ? secondary : accent);
        g.fillPath(cone);
        if (level == 0)
        {
            g.drawLine(x + 4, y - 2, x + 8, y + 2, 1.2f);
            g.drawLine(x + 4, y + 2, x + 8, y - 2, 1.2f);
            return;
        }
        for (float width : {2.0f, 4.0f})
        {
            g.setColour(width == 4.0f && level < 50 ? secondary : accent);
            juce::Path wave;
            wave.startNewSubPath(x + 3.5f, y - width);
            wave.quadraticTo(x + 3.5f + width, y, x + 3.5f, y + width);
            g.strokePath(wave, juce::PathStrokeType(1.2f));
        }
    }

private:
    int level = 100;
};

class SongTimeBar final : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int height = 9;

    void update(double position, double length)
    {
        songLength = length;
        const auto next = length > 0 ? static_cast<float>(std::clamp(position / length, 0.0, 1.0)) : 0.0f;
        if (progress != next)
        {
            progress = next;
            repaint();
        }
        setTooltip(elapsedTimeText(position) + " / " + elapsedTimeText(length));
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        seekAt(event);
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        seekAt(event);
    }

    juce::MouseCursor getMouseCursor() override
    {
        return isEnabled() && songLength > 0 && seek ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor;
    }

    void paint(juce::Graphics& g) override
    {
        const auto rail = railBounds();
        const auto radius = rail.getHeight() / 2.0f;
        g.setColour(background.darker(0.18f));
        g.fillRoundedRectangle(rail, radius);
        g.setColour(grid.brighter(0.18f));
        g.drawRoundedRectangle(rail, radius, 1.0f);
        const auto filled = rail.getWidth() * progress;
        const auto end = rail.getX() + filled;
        if (filled > 0)
        {
            juce::Graphics::ScopedSaveState state(g);
            juce::Path shape;
            shape.addRoundedRectangle(rail, radius);
            g.reduceClipRegion(shape);
            g.setGradientFill(juce::ColourGradient(accent.darker(0.55f), rail.getX(), rail.getCentreY(),
                                                   accent, end, rail.getCentreY(), false));
            g.fillRect(rail.withWidth(filled));
        }
        if (songLength > 0 && getWidth() >= 9)
        {
            const auto x = std::clamp(end, 4.5f, getWidth() - 4.5f);
            FaderLook::drawFaderCap(g, {x - 4.0f, 0.5f, 8.0f, 7.0f}, true, *this, isEnabled() ? 1.0f : 0.55f);
        }
    }

    std::function<void(double)> seek;

private:
    void seekAt(const juce::MouseEvent& event)
    {
        if (!isEnabled() || songLength <= 0 || !seek || getWidth() <= 1 ||
            !event.mods.isLeftButtonDown() || event.mods.isPopupMenu())
            return;
        const auto rail = railBounds();
        const auto fraction = std::clamp((event.position.x - rail.getX()) / rail.getWidth(), 0.0f, 1.0f);
        seek(fraction * songLength);
    }

    juce::Rectangle<float> railBounds() const { return getLocalBounds().toFloat().reduced(0.5f, 2.0f); }

    double songLength = 0;
    float progress = 0;
};

namespace TransportMenu
{
inline constexpr int soundItems = 100, levelItems = 200, routeItems = 400;

inline UiMenu metronome(TimeSignature selected, const ClickSettings& settings, bool hasSecondPair, bool editMeter = true)
{
    UiMenu menu, quarters, eighths, sounds, volume, route;
    for (int beats = 1; beats <= 12; ++beats)
    {
        const TimeSignature quarter {beats, 4}, eighth {beats, 8};
        quarters.addItem(beats, quarter.text(), true, selected == quarter);
        eighths.addItem(beats + 12, eighth.text(), true, selected == eighth);
    }
    menu.addSubMenu("Quarter-note meters", quarters, editMeter, nullptr, selected.denominator == 4);
    menu.addSubMenu("Eighth-note meters", eighths, editMeter, nullptr, selected.denominator == 8);
    menu.addSeparator();
    for (size_t i = 0; i < ClickSettings::sounds.size(); ++i)
        sounds.addItem(soundItems + static_cast<int>(i), tr(ClickSettings::sounds[i]), true, settings.sound == static_cast<int>(i));
    for (const auto level : {0, 25, 50, 75, 100})
        volume.addItem(levelItems + level, juce::String(level) + "%", true, settings.volume == level);
    menu.addSubMenu(tr("Click sound"), sounds);
    menu.addSubMenu(tr("Click level"), volume);
    route.addItem(routeItems, tr("Master output"), true, !settings.separateOutput);
    route.addItem(routeItems + 1, tr("Second output pair"), hasSecondPair, settings.separateOutput);
    menu.addSubMenu(tr("Click output"), route);
    return menu;
}

inline bool applyClickOption(int choice, ClickSettings& settings)
{
    if (choice < soundItems) return false;
    if (choice >= routeItems) settings.separateOutput = choice != routeItems;
    else if (choice >= levelItems) settings.volume = choice - levelItems;
    else settings.sound = choice - soundItems;
    return true;
}

inline TimeSignature signature(int choice) { return {(choice - 1) % 12 + 1, choice > 12 ? 8 : 4}; }

inline juce::String bars(int count) { return juce::String(count) + " " + tr(count == 1 ? "bar" : "bars"); }
inline juce::String shortBars(int count) { return juce::String(count) + "br"; }
}

class TransportClock final : public juce::Component
{
public:
    static constexpr int width = 282, minimumWidth = 250, tempoWidth = 101;
    std::function<void(double)> onTempoChanged;

    explicit TransportClock(bool showTempoOnly = false) : tempoValue(showTempoOnly), tempoOnly(showTempoOnly)
    {
        tempoValue.setEditable(true, true, false);
        setUiTitle(tempoValue, "Tempo in BPM");
        setUiTooltip(tempoValue, "Enter tempo in BPM");
        lookAndFeelChanged();
        tempoValue.setFont(valueFont());
        tempoValue.setBorderSize(juce::BorderSize<int>(0));
        tempoValue.onEditorShow = [this] {
            if (auto* editor = tempoValue.getCurrentTextEditor())
                editor->setInputRestrictions(5, "0123456789.");
        };
        tempoValue.onTextChange = [this] {
            const auto input = tempoValue.getText().trim();
            if (input.containsOnly("0123456789.") && input.containsAnyOf("0123456789") &&
                input.indexOfChar('.') == input.lastIndexOfChar('.'))
                requestTempo(input.getDoubleValue());
            refreshTempo();
        };
        tempoUp.onClick = [this] { requestTempo(previousTempo + 1.0); };
        tempoDown.onClick = [this] { requestTempo(previousTempo - 1.0); };
        for (auto* child : {static_cast<juce::Component*>(&tempoValue), static_cast<juce::Component*>(&tempoUp),
                            static_cast<juce::Component*>(&tempoDown)})
            addAndMakeVisible(*child);
        refreshTempo();
    }

    void setTempoEnabled(bool enabled)
    {
        tempoEnabled = enabled;
        tempoValue.setEnabled(enabled);
        tempoUp.setEnabled(enabled && previousTempo < 300);
        tempoDown.setEnabled(enabled && previousTempo > 30);
    }

    void lookAndFeelChanged() override { tempoValue.setColour(juce::Label::textColourId, accent); }

    void setDigital(bool useDigital)
    {
        const auto plain = tempoOnly || !useDigital;
        if (tempoValue.plain == plain) return;
        tempoValue.plain = plain;
        repaint();
    }

    void commitTempoEdit() { tempoValue.hideEditor(false); }

    bool tempoFits() const
    {
        const juce::Font captionFont {juce::FontOptions(9.0f, juce::Font::bold)};
        return fields().tempo.getWidth() - 20 >= juce::GlyphArrangement::getStringWidthInt(captionFont, tempoCaption) &&
               tempoValue.getWidth() >= juce::GlyphArrangement::getStringWidthInt(juce::Font(valueFont()), "299.9");
    }

    void setTempo(double bpm)
    {
        if (previousTempo == bpm) return;
        previousTempo = bpm;
        refreshTempo();
        repaint();
    }

    static juce::String barsAt(double seconds, double bpm, TimeSignature meter = {})
    {
        const auto beat = static_cast<int>(std::floor(seconds / meter.beatSeconds(bpm) + 1.0e-9));
        return juce::String::formatted("%03d.%d", beat / meter.numerator + 1, beat % meter.numerator + 1);
    }

    static juce::String timeAt(double seconds)
    {
        return elapsedTimeText(seconds);
    }

    void update(double position, TempoMap timing, int count)
    {
        const auto local = timing.atTime(position);
        const auto quarters = local.quartersAt(position);
        const auto bpm = local.bpmAt(quarters);
        const auto beat = std::max(0, static_cast<int>(std::floor(quarters * local.meter.denominator / 4 + 1.0e-9)));
        const auto at = juce::String::formatted("%03d.%d", static_cast<int>(local.bar) + beat / local.meter.numerator,
                                                beat % local.meter.numerator + 1);
        if (position == previousPosition && bpm == previousTempo && bars == at && count == countIn)
            return;
        previousPosition = position;
        setTempo(bpm);
        bars = at;
        time = timeAt(position);
        countIn = count;
        repaint();
    }

    void resized() override
    {
        auto tempo = fields().tempo;
        auto arrows = tempo.removeFromRight(20);
        const auto half = arrows.getHeight() / 2;
        tempoUp.setBounds(arrows.removeFromTop(half).withTrimmedBottom(1));
        tempoDown.setBounds(arrows);
        tempo.removeFromTop(11);
        tempoValue.setBounds(tempo.withTrimmedRight(4));
    }

    void paint(juce::Graphics& g) override;

private:
    class TempoArrow final : public juce::Button
    {
    public:
        explicit TempoArrow(bool up) : juce::Button(up ? "Increase tempo" : "Decrease tempo"), upward(up)
        {
            setUiTooltip(*this, up ? "Increase tempo by 1 BPM" : "Decrease tempo by 1 BPM");
            setWantsKeyboardFocus(false);
            setRepeatSpeed(450, 140, 85);
        }

        void paintButton(juce::Graphics& g, bool hovered, bool pressed) override
        {
            const auto rect = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(panel.brighter(pressed ? 0.45f : hovered ? 0.24f : 0.02f));
            g.fillRoundedRectangle(rect, 3.0f);
            g.setColour((hovered ? accent : secondary).withMultipliedAlpha(isEnabled() ? 1.0f : 0.30f));
            const auto centre = rect.getCentre();
            const auto offset = upward ? -2.4f : 2.4f;
            juce::Path triangle;
            triangle.addTriangle(centre.x - 3.6f, centre.y - offset, centre.x + 3.6f, centre.y - offset,
                                 centre.x, centre.y + offset);
            g.fillPath(triangle);
        }

    private:
        const bool upward;
    };

    struct Fields { juce::Rectangle<int> position, elapsed, tempo; };

    Fields fields() const
    {
        auto inner = getLocalBounds().reduced(10, 3);
        if (tempoOnly) return {{}, {}, inner};
        const bool compact = getWidth() < width;
        const auto position = inner.removeFromLeft(compact ? 58 : 68);
        inner.removeFromLeft(compact ? 6 : 10);
        const auto elapsed = inner.removeFromLeft(compact ? 79 : 93);
        inner.removeFromLeft(compact ? 6 : 10);
        return {position, elapsed, inner};
    }

    void requestTempo(double value)
    {
        const auto bpm = std::round(juce::jlimit(30.0, 300.0, value) * 10.0) / 10.0;
        if (tempoEnabled && bpm != previousTempo && onTempoChanged)
            onTempoChanged(bpm);
    }

    void refreshTempo()
    {
        if (!tempoValue.isBeingEdited())
            tempoValue.setText(juce::String(previousTempo, previousTempo == std::floor(previousTempo) ? 0 : 1),
                               juce::dontSendNotification);
        setTempoEnabled(tempoEnabled);
    }

    static juce::FontOptions valueFont()
    {
        return juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 16.0f, juce::Font::plain);
    }

    static void drawLabel(juce::Graphics& g, const juce::String& caption, juce::Rectangle<int> area)
    {
        g.setColour(secondary);
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawText(caption, area, juce::Justification::centredLeft, false);
    }

    struct TempoReadout final : juce::Label
    {
        explicit TempoReadout(bool tempoOnly) : plain(tempoOnly) {}
        void paint(juce::Graphics&) override;
        bool plain;
    };

    static constexpr auto tempoCaption = "TEMPO (BPM)";
    TempoReadout tempoValue;
    TempoArrow tempoUp {true}, tempoDown {false};
    double previousPosition = -1, previousTempo = 120;
    juce::String bars {"001.1"}, time {"00:00.00"};
    int countIn = 0;
    bool tempoEnabled = true;
    const bool tempoOnly;
};
}
