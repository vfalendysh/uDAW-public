#pragma once

#include "AppPreferences.h"
#include "DawMenu.h"
#include "../Shared/Ui/FaderControls.h"
#include "InsertActions.h"
#include "DeviceDrag.h"
#include "RecordingDevices.h"
#include "../Shared/Ui/TrackBadges.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>

namespace studio
{
static_assert(colourPalettes.size() == AppPreferences::colourSchemeNames.size());

inline juce::Colour inputStatusColour(bool assigned, bool attention)
{
    return !assigned ? secondary : attention ? red
        : juce::Colour(isLightScheme() ? 0xff286026 : 0xff80cc70);
}
inline juce::String recordingRouteLabel(const juce::String& route)
{
    return route == RecordingDevices::defaultInput ? tr("Windows default") : RecordingDevices::routeName(route);
}
inline juce::Colour mixerBackgroundColour() { return background.interpolatedWith(accent, 0.08f); }
inline const char* panControlLabel(bool stereo) { return stereo ? "Balance" : "Pan"; }
inline constexpr int sidePanelWidth = 388, rulerHeight = 31;
inline constexpr int channelFramePadding = 16;
inline constexpr int primaryBadgeSize = 36;
inline constexpr int trackTitleX = 2 * leftPanelPadding + primaryBadgeSize;
inline constexpr int channelLabelWidth = 52;

inline juce::Path makeMuseGlyph()
{
    juce::Path music;
    music.addEllipse(3.5f, 15.5f, 5.0f, 3.5f);
    music.addEllipse(11.5f, 13.5f, 5.0f, 3.5f);
    music.startNewSubPath(8.5f, 17.25f);
    music.lineTo(8.5f, 8.5f);
    music.lineTo(16.5f, 6.5f);
    music.lineTo(16.5f, 15.25f);
    music.startNewSubPath(20.5f, 3.5f);
    music.lineTo(20.5f, 8.5f);
    music.startNewSubPath(18.0f, 6.0f);
    music.lineTo(23.0f, 6.0f);
    return music;
}
inline constexpr int mixerPanelPadding = 12, mixerBadgeSize = 24;
inline constexpr int gaugeToToneGap = 6, trackEffectGap = 3;
inline constexpr int trackCaptionRowHeight = 18;
inline constexpr float trackCaptionFontSize = 13.0f;
// Values live with the layout so adjusting a lane does not rebuild the editor.
extern const int superCompactTrackHeight, compactTrackHeight, collapsedTrackHeight, minimumExpandedTrackHeight;
extern const int minimumInsertRackTrackHeight, defaultExpandedTrackHeight, maximumTrackHeight;

inline constexpr int trackLaneBadgeSize = 24;
inline constexpr int smallTrackFrameWidth = 1;
inline constexpr int trackLaneBadgeClearance = 5;
inline constexpr int trackLaneBadgeGap = smallTrackFrameWidth + trackLaneBadgeClearance;
inline constexpr int trackLaneHeadingHeight = trackLaneBadgeSize + 2 * trackLaneBadgeGap;
inline constexpr int trackLaneHeadingCentre = trackLaneHeadingHeight / 2;
inline constexpr int laneFrameInset = smallTrackFrameWidth + leftPanelPadding;
inline constexpr int trackBadgeCentreX = laneFrameInset + primaryBadgeSize / 2;
inline constexpr int laneActionCentre = laneFrameInset + channelButtonSize / 2;
inline constexpr int laneBadgeCentre = laneFrameInset + trackLaneBadgeSize / 2;

inline constexpr int trackLaneTitleX(bool smallIcons)
{
    return laneFrameInset + leftPanelPadding + (smallIcons ? trackLaneBadgeSize : primaryBadgeSize);
}

inline juce::Rectangle<int> trackLaneBadgeBounds(int centreY, bool smallIcons = false)
{
    const auto left = smallIcons ? laneFrameInset : trackBadgeCentreX - trackLaneBadgeSize / 2;
    return {left, centreY - trackLaneBadgeSize / 2, trackLaneBadgeSize, trackLaneBadgeSize};
}

void paintMixerChannelFrame(juce::Graphics& g, juce::Rectangle<int> bounds, juce::Colour fill, bool selected);

inline juce::Colour trackLaneHeaderColour(juce::Colour tint) { return panel.interpolatedWith(tint, 0.18f); }
inline juce::Colour trackLaneBodyColour(juce::Colour tint) { return panel.darker(0.28f).interpolatedWith(tint, 0.18f); }
inline juce::Colour trackLaneBorderColour(juce::Colour tint) { return grid.interpolatedWith(tint, 0.45f); }

inline void drawTrackLaneLink(juce::Graphics& g, juce::Colour tint, int top, int bottom, bool smallIcons)
{
    if (bottom > top)
    {
        g.setColour(tint.brighter(0.38f));
        const auto centre = smallIcons ? laneFrameInset + trackLaneBadgeSize / 2 : trackBadgeCentreX;
        g.fillRect(centre - 1, std::max(1, top), 2, std::max(0, bottom - std::max(1, top) - 1));
    }
}

inline void drawLaneInsertionLine(juce::Graphics& g, juce::Rectangle<int> area, int y)
{
    if (area.getWidth() <= 6 || area.getHeight() < 2 || y < area.getY() || y > area.getBottom()) return;
    g.setColour(accent);
    g.fillRect(area.getX() + 3, juce::jlimit(area.getY(), area.getBottom() - 2, y - 1), area.getWidth() - 6, 2);
}

inline constexpr int masterLaneDividerHeight = smallTrackFrameWidth;

inline void drawMasterLaneDividers(juce::Graphics& g, juce::Rectangle<int> bounds, bool smallIcons)
{
    const auto width = smallIcons ? smallTrackFrameWidth : masterLaneDividerHeight;
    g.setColour(masterDivider);
    g.fillRect(bounds.removeFromTop(width));
    g.fillRect(bounds.removeFromBottom(width));
}

inline juce::Rectangle<int> layoutMixerPanelHeading(juce::Rectangle<int>& area, juce::Label& title)
{
    auto heading = area.removeFromTop(mixerBadgeSize);
    const auto badge = heading.removeFromLeft(mixerBadgeSize);
    heading.removeFromLeft(mixerPanelPadding / 2);
    title.setBounds(heading.withY(heading.getCentreY() - channelTitleHeight / 2).withHeight(channelTitleHeight));
    area.removeFromTop(mixerPanelPadding);
    return badge;
}

class MixerCornerButton final : public juce::Button
{
public:
    enum class Glyph { collapse, close };

    explicit MixerCornerButton(const char* caption, Glyph symbol = Glyph::collapse)
        : juce::Button(tr(caption)), glyph(symbol)
    {
        setUiTooltip(*this, caption);
        setWantsKeyboardFocus(true);
    }

    void positionIn(juce::Rectangle<int> bounds)
    {
        constexpr int inset = 4, size = 16;
        setBounds(bounds.getRight() - inset - size, bounds.getY() + inset, size, size);
    }

    void paintButton(juce::Graphics& g, bool hovered, bool pressed) override
    {
        const auto face = getLocalBounds().toFloat().reduced(1.5f);
        const auto highlighted = hovered || pressed || hasKeyboardFocus(false);
        const auto colour = highlighted ? accent.darker(0.55f) : panel.brighter(0.28f);
        g.setGradientFill(juce::ColourGradient(colour.brighter(pressed ? 0.0f : 0.22f), face.getX(), face.getY(),
                                               colour.darker(0.18f), face.getX(), face.getBottom(), false));
        g.fillEllipse(face);
        g.setColour(highlighted ? accent : secondary.withAlpha(0.7f));
        g.drawEllipse(face, 1.0f);
        g.setColour(studio::text);
        if (glyph == Glyph::close)
        {
            const auto c = face.getCentre();
            constexpr float reach = 2.4f;
            g.drawLine(c.x - reach, c.y - reach, c.x + reach, c.y + reach, 1.2f);
            g.drawLine(c.x - reach, c.y + reach, c.x + reach, c.y - reach, 1.2f);
        }
        else
            g.fillRoundedRectangle(face.withSizeKeepingCentre(5.0f, 1.25f), 0.625f);
    }

private:
    Glyph glyph;
};

inline juce::Colour trackColour(const Track& track)
{
    return track.colourPreset >= 0 ? paletteColour(track.colourPreset) : trackColour(track.colourIndex);
}

inline float meterFraction(float sample)
{
    return juce::jlimit(0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels(sample, -60.0f) / 60.0f);
}

enum class LevelGaugeStyle { horizontal, vertical, compact };

void paintLevelGauge(juce::Graphics& g, juce::Rectangle<int> bounds, const TrackLevels& levels,
                            LevelGaugeStyle style = LevelGaugeStyle::horizontal, float railOpacity = 1.0f,
                            std::array<float, 2> peakMarkers = {}, std::array<float, 2> trails = {},
                            MeterAppearance appearance = meterAppearance);

class TrackColourPicker final : public juce::Component
{
public:
    explicit TrackColourPicker(int selected)
    {
        constexpr std::array names {"Red", "Orange", "Gold", "Green", "Teal", "Blue", "Violet", "Magenta"};
        for (size_t i = 0; i < swatches.size(); ++i)
        {
            auto& swatch = swatches[i];
            swatch.colour = paletteColour(static_cast<int>(i));
            swatch.setToggleState(static_cast<int>(i) == selected, juce::dontSendNotification);
            const auto label = juce::String(names[i % 8]) + " shade " + juce::String(static_cast<int>(i / 8) + 1);
            swatch.setTitle(label);
            swatch.setTooltip(label);
            swatch.onClick = [this, i] { select(static_cast<int>(i)); };
            addAndMakeVisible(swatch);
        }
        styleButton(automatic);
        automatic.onClick = [this] { select(-1); };
        addAndMakeVisible(automatic);
        setSize(274, 308);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        for (size_t i = 0; i < swatches.size(); ++i)
            swatches[i].setBounds(10 + static_cast<int>(i % 8) * 32, 10 + static_cast<int>(i / 8) * 32, 29, 29);
        automatic.setBounds(10, 272, getWidth() - 20, 26);
    }

    std::function<void(int)> chosen;

private:
    class Swatch final : public juce::Button
    {
    public:
        Swatch() : Button("Colour") { setWantsKeyboardFocus(false); }
        void paintButton(juce::Graphics& g, bool hovered, bool down) override
        {
            const auto box = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(hovered || down ? colour.brighter(0.18f) : colour);
            g.fillRoundedRectangle(box, 4);
            g.setColour(hovered || getToggleState() ? studio::text : colour.brighter(0.35f));
            g.drawRoundedRectangle(box, 4, getToggleState() ? 2.0f : 1.0f);
            if (getToggleState())
            {
                juce::Path tick;
                tick.startNewSubPath(8, 14);
                tick.lineTo(12, 18);
                tick.lineTo(21, 9);
                g.strokePath(tick, juce::PathStrokeType(1.6f));
            }
        }
        juce::Colour colour;
    };

    void select(int preset)
    {
        if (chosen) chosen(preset);
        if (auto* callout = findParentComponentOfClass<juce::CallOutBox>()) callout->dismiss();
    }
    std::array<Swatch, Track::colourPresets> swatches;
    juce::TextButton automatic {"Automatic colour"};
    juce::TooltipWindow tooltips {this, 450};
};

inline juce::String elapsedTimeText(double seconds)
{
    const auto cs = static_cast<int>(std::floor(seconds * 100.0 + 1.0e-8));
    return juce::String::formatted("%02d:%02d.%02d", cs / 6000, (cs / 100) % 60, cs % 100);
}

inline void drawBeatGrid(juce::Graphics& g, TempoMap timing, double pixelsPerSecond,
                         int scroll, int height, bool labels, bool showTime = false)
{
    if (pixelsPerSecond <= 0) return;
    const auto visible = g.getClipBounds().translated(scroll, 0);
    const int labelWidth = showTime ? 112 : 48;
    timing.eachBeat(std::max(0.0, (visible.getX() - labelWidth) / pixelsPerSecond),
                    visible.getRight() / pixelsPerSecond, [&](double time, int bar, int beat, const TempoMap::Section& section)
    {
        const auto beatPixels = section.meter.beatSeconds(section.bpmAt(section.quartersAt(time))) * pixelsPerSecond;
        int barStep = 1;
        while (barStep * section.meter.numerator * beatPixels < labelWidth)
            barStep *= 2;
        const bool downbeat = beat == 0;
        if ((labels || beatPixels < 16) && (!downbeat || (bar - 1) % barStep != 0))
            return;
        const auto x = juce::roundToInt(time * pixelsPerSecond) - scroll;
        g.setColour(labels ? grid.brighter(0.22f) : secondary.withAlpha(downbeat ? 0.32f : 0.17f));
        g.drawVerticalLine(x, 0.0f, static_cast<float>(height));
        if (labels)
        {
            g.setFont(13);
            g.setColour(secondary);
            auto label = juce::String(bar);
            if (showTime)
                label += "  " + elapsedTimeText(time);
            g.drawText(label, x + 6, 0, labelWidth - 6, height, juce::Justification::centredLeft);
        }
    });
}

class ScrollView final : public juce::Viewport
{
public:
    void visibleAreaChanged(const juce::Rectangle<int>& area) override { if (changed) changed(area); }
    std::function<void(juce::Rectangle<int>)> changed;
};

class TrackListArea final : public juce::Component
{
public:
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu() && menuRequested)
            menuRequested();
    }
    std::function<void()> menuRequested;
};

class TrackResizeGrip final : public juce::Component, public juce::SettableTooltipClient
{
public:
    TrackResizeGrip()
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        setUiTooltip(*this, "Drag to resize track height");
    }

    void paint(juce::Graphics& g) override
    {
        const auto handle = getLocalBounds().withSizeKeepingCentre(23, 2);
        g.setColour(isMouseOverOrDragging() && isEnabled() ? accent : grid.brighter(0.24f));
        g.fillRoundedRectangle(handle.toFloat(), 1.0f);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        active = event.mods.isLeftButtonDown() && begin != nullptr;
        if (active)
        {
            startScreenY = event.getScreenPosition().y;
            begin();
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (active && resize)
            resize(event.getScreenPosition().y - startScreenY);
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        const auto wasActive = std::exchange(active, false);
        repaint();
        if (wasActive && finished) finished();
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (isEnabled() && event.mods.isLeftButtonDown() && !event.mods.isPopupMenu() && doubleClicked)
            doubleClicked();
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }

    std::function<void()> begin;
    std::function<void()> finished;
    std::function<void()> doubleClicked;
    std::function<void(int)> resize;

private:
    int startScreenY = 0;
    bool active = false;
};

class TrackIcon final : public juce::Button
{
public:
    enum class Kind {
        mute, solo, arm, settings, fx, eq, up, down, load, edit, remove, bypass, options, quantize, trash,
        eqWave, eqSpectrum, eqFlat, eqBassBoost, eqMidCut, eqMidBoost, eqTrebleBoost, monitor,
        curveLinear, curveStepped, curveSmooth, add, polarity, quickCompression, compressor, limiter,
        takeAudition, takeStar, takeComp, instrumentSelect, pianoView, guitarView, noteNames, scaleDegrees, notesAndDegrees, sourceNotes, scaleNotes, chordDegree,
        guitarFretboard, horizontalChordShapes, triadChord, seventhChord, easyChordShapes, compactRows, expandRows, showRows,
        referenceSource, songOverview, newFolder, noteGrid, drumView, drumTools, refresh, ideas, previousFret, nextFret
    };

    TrackIcon(Kind icon, const juce::String& label, const juce::String& hint)
        : juce::Button(label), kind(icon)
    {
        setUiTitle(*this, label);
        setUiTooltip(*this, hint);
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
        if (kind == Kind::mute || kind == Kind::solo || kind == Kind::arm || kind == Kind::fx ||
            kind == Kind::eq || kind == Kind::bypass || kind == Kind::eqWave || kind == Kind::eqSpectrum ||
            kind == Kind::monitor || kind == Kind::polarity || kind == Kind::referenceSource || kind == Kind::songOverview ||
            (kind >= Kind::pianoView && kind <= Kind::easyChordShapes) ||
            (kind >= Kind::curveLinear && kind <= Kind::curveSmooth))
            setToggleable(true);
    }

    void setChannelEffect(bool configured, bool chainEnabled, const juce::String& action);
    void setPanelOpen(bool open);
    static void drawEffect(juce::Graphics&, juce::Rectangle<int>, Kind, bool configured, bool bypassed,
                           bool enabled, bool hovered, bool pressed, bool open);

    void setWarning(bool value)
    {
        if (warning != value)
        {
            warning = value;
            repaint();
        }
    }

    void paintButton(juce::Graphics& g, bool hovered, bool pressed) override
    {
        const auto bounds = getLocalBounds();
        const auto hasTint = kind == Kind::chordDegree && isColourSpecified(juce::TextButton::buttonOnColourId);
        const auto tint = hasTint ? findColour(juce::TextButton::buttonOnColourId) : juce::Colour();
        if (kind == Kind::fx || kind == Kind::eq)
            drawEffect(g, bounds, kind, getToggleState(), bypassed, isEnabled(), hovered, pressed, panelOpen);
        else
            draw(g, bounds, kind, getToggleState(), isEnabled(), hovered, pressed, warning, getButtonText(), tint);
        if (hasKeyboardFocus(false))
        {
            g.setColour(accent);
            g.drawRoundedRectangle(bounds.toFloat().reduced(0.75f), 4, 1.5f);
        }
        if (kind == Kind::options)
        {
            auto label = bounds.reduced(4, 0);
            const auto arrow = label.removeFromRight(9).getCentre().toFloat();
            g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawFittedText(getButtonText(), label, juce::Justification::centred, 1);
            juce::Path triangle;
            triangle.addTriangle(arrow.x - 3.0f, arrow.y - 1.5f, arrow.x + 3.0f, arrow.y - 1.5f, arrow.x, arrow.y + 2.0f);
            g.fillPath(triangle);
        }
    }

    static void draw(juce::Graphics& g, juce::Rectangle<int> bounds, Kind kind, bool on,
                     bool enabled, bool hovered, bool pressed, bool warning = false,
                     const juce::String& caption = {}, juce::Colour tint = {})
    {
        if (kind == Kind::fx || kind == Kind::eq)
            return drawEffect(g, bounds, kind, on, kind == Kind::fx && !on, enabled, hovered, pressed, false);
        const auto fill = drawFace(g, bounds, kind, on, enabled, hovered, pressed, tint);
        const auto box = bounds.toFloat();
        const auto ink = (kind == Kind::arm && on && isLightScheme() ? juce::Colours::white
                           : warning || (kind == Kind::arm && !on) ? red : studio::text)
                             .withMultipliedAlpha(enabled ? 1.0f : 0.45f);
        g.setColour(ink);
        const auto x = box.getCentreX(), y = box.getCentreY();
        if (kind == Kind::solo)
        {
            g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
            g.drawText("S",
                       bounds, juce::Justification::centred);
        }
        else if (kind == Kind::referenceSource)
        {
            g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
            g.drawText(caption, bounds, juce::Justification::centred);
        }
        else if (kind == Kind::scaleNotes)
        {
            for (int note = 0; note < 3; ++note)
            {
                const auto left = x - 6.4f + 4.3f * note;
                const auto head = y + 3.0f - 2.8f * note;
                g.fillEllipse(left, head, 3.8f, 2.7f);
                g.drawLine(left + 3.2f, head + 1.3f, left + 3.2f, head - 3.1f, 1.15f);
            }
        }
        else if (kind == Kind::chordDegree)
        {
            if (on && !tint.isTransparent()) g.setColour(fill.contrasting());
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawFittedText(caption, bounds.reduced(1, 0), juce::Justification::centred, 1);
        }
        else if (kind == Kind::instrumentSelect)
        {
            drawBadgeGlyph(g, bounds, TrackBadge::piano, {});
        }
        else if (kind == Kind::guitarFretboard || kind == Kind::horizontalChordShapes)
        {
            const auto diagram = juce::Rectangle<float>(14.0f, 8.0f).withCentre({x, y});
            const auto dot = [&](float fret, float string) { return diagram.getRelativePoint(fret, string); };
            g.drawRect(diagram, 0.9f);
            g.drawLine({dot(0.33f, 0.0f), dot(0.33f, 1.0f)}, 0.8f);
            g.drawLine({dot(0.67f, 0.0f), dot(0.67f, 1.0f)}, 0.8f);
            g.drawLine({dot(0.0f, 0.5f), dot(1.0f, 0.5f)}, 0.8f);
            if (kind == Kind::horizontalChordShapes)
            {
                g.fillEllipse(juce::Rectangle<float>(2.6f, 2.6f).withCentre(dot(0.17f, 0.0f)));
                g.fillEllipse(juce::Rectangle<float>(2.6f, 2.6f).withCentre(dot(0.50f, 0.5f)));
                g.fillEllipse(juce::Rectangle<float>(2.6f, 2.6f).withCentre(dot(0.83f, 1.0f)));
            }
        }
        else if (kind == Kind::triadChord || kind == Kind::seventhChord)
        {
            const auto count = kind == Kind::triadChord ? 3 : 4;
            constexpr float spacing = 3.6f;
            const auto top = y - (count - 1) * spacing * .5f;
            g.drawLine(x + 3.0f, top - 2.0f, x + 3.0f, y + (count - 1) * spacing * .5f, 1.3f);
            for (int note = 0; note < count; ++note)
                g.fillEllipse(x - 3.35f, top + note * spacing - 1.4f, 6.7f, 2.8f);
        }
        else if (kind == Kind::easyChordShapes)
        {
            const auto diagram = juce::Rectangle<float>(12.f, 10.f).withCentre({x, y + 1.5f});
            const auto point = [&](float string, float fret) { return diagram.getRelativePoint(string, fret); };
            g.drawRect(diagram, 1.f);
            g.drawLine({point(0.33f, 0), point(0.33f, 1)}, .8f);
            g.drawLine({point(0.67f, 0), point(0.67f, 1)}, .8f);
            g.drawLine({point(0, .5f), point(1, .5f)}, .8f);
            g.drawEllipse(juce::Rectangle<float>(2.5f, 2.5f).withCentre({diagram.getX(), y - 6.f}), .85f);
            g.fillEllipse(juce::Rectangle<float>(2.8f, 2.8f).withCentre(point(.33f, .75f)));
            g.fillEllipse(juce::Rectangle<float>(2.8f, 2.8f).withCentre(point(.67f, .75f)));
        }
        else if (kind >= Kind::pianoView && kind <= Kind::easyChordShapes)
        {
            if (kind == Kind::notesAndDegrees)
            {
                g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
                g.drawText("A", bounds.withHeight(10), juce::Justification::centred);
                g.drawText("iv", bounds.withTrimmedTop(9), juce::Justification::centred);
                return;
            }
            if (kind == Kind::pianoView || kind == Kind::guitarView || kind == Kind::sourceNotes)
            {
                const auto symbol = kind == Kind::pianoView ? TrackBadge::piano :
                    kind == Kind::guitarView ? TrackBadge::acousticGuitar : TrackBadge::midi;
                drawBadgeGlyph(g, bounds, symbol, {});
                if (kind == Kind::sourceNotes && on)
                {
                    g.setColour(juce::Colour(0xffe9b462));
                    g.fillEllipse(box.getRight() - 6, box.getY() + 2, 4, 4);
                }
            }
            else
            {
                g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
                g.drawText(kind == Kind::noteNames ? "A" : kind == Kind::scaleDegrees ? "iv" : "A / iv",
                           bounds, juce::Justification::centred);
            }
        }
        else if (kind == Kind::arm)
        {
            g.fillEllipse(x - 4.4f, y - 4.4f, 8.8f, 8.8f);
        }
        else if (kind == Kind::monitor)
        {
            juce::Path headband;
            headband.startNewSubPath(x - 5.2f, y + 2.0f);
            headband.cubicTo(x - 5.2f, y - 7.1f, x + 5.2f, y - 7.1f, x + 5.2f, y + 2.0f);
            g.strokePath(headband, juce::PathStrokeType(1.45f));
            for (const auto offset : {-6.4f, 3.2f})
                g.fillRoundedRectangle(x + offset, y, 3.2f, 5.5f, 1.1f);
        }
        else if (kind == Kind::polarity)
        {
            g.drawEllipse(x - 4.2f, y - 4.2f, 8.4f, 8.4f, 1.25f);
            g.drawLine(x - 4.0f, y + 5.3f, x + 4.0f, y - 5.3f, 1.25f);
        }
        else if (kind == Kind::eqWave)
        {
            juce::Path wave;
            wave.startNewSubPath(x - 6.5f, y);
            wave.cubicTo(x - 4.3f, y - 6.0f, x - 2.2f, y - 6.0f, x, y);
            wave.cubicTo(x + 2.2f, y + 6.0f, x + 4.3f, y + 6.0f, x + 6.5f, y);
            g.strokePath(wave, juce::PathStrokeType(1.35f));
        }
        else if (kind == Kind::eqSpectrum)
        {
            for (int i = 0; i < 5; ++i)
            {
                constexpr std::array heights {4.0f, 7.0f, 11.0f, 8.0f, 5.0f};
                const auto height = heights[static_cast<size_t>(i)];
                g.fillRect(x - 6.5f + 2.75f * i, y + 5.5f - height, 2.0f, height);
            }
        }
        else if (kind >= Kind::curveLinear && kind <= Kind::curveSmooth)
        {
            juce::Path curve;
            curve.startNewSubPath(x - 5.5f, y + 4.0f);
            if (kind == Kind::curveSmooth)
                curve.cubicTo(x + 1.5f, y + 4.0f, x - 1.5f, y - 4.0f, x + 5.5f, y - 4.0f);
            else
            {
                if (kind == Kind::curveStepped)
                {
                    curve.lineTo(x, y + 4.0f);
                    curve.lineTo(x, y - 4.0f);
                }
                curve.lineTo(x + 5.5f, y - 4.0f);
            }
            g.strokePath(curve, juce::PathStrokeType(1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else if (kind == Kind::takeAudition)
        {
            if (on) g.fillRoundedRectangle(x - 4, y - 4, 8, 8, 1.0f);
            else
            {
                juce::Path play;
                play.addTriangle(x - 3.5f, y - 5, x + 5.0f, y, x - 3.5f, y + 5);
                g.fillPath(play);
            }
        }
        else if (kind == Kind::takeStar)
        {
            juce::Path star;
            star.addStar({x, y}, 5, 2.6f, 6.0f);
            if (on) g.fillPath(star);
            else g.strokePath(star, juce::PathStrokeType(1.15f, juce::PathStrokeType::curved));
        }
        else if (kind == Kind::takeComp)
        {
            g.drawLine(x - 5.0f, y - 5.5f, x + 5.0f, y - 5.5f, 1.35f);
            g.drawLine(x, y + 5.0f, x, y - 2.0f, 1.35f);
            g.drawLine(x - 3.5f, y + 1.0f, x, y - 2.5f, 1.35f);
            g.drawLine(x + 3.5f, y + 1.0f, x, y - 2.5f, 1.35f);
        }
        else if (kind == Kind::quickCompression || kind == Kind::compressor || kind == Kind::limiter)
        {
            juce::Path glyph;
            if (kind == Kind::quickCompression)
            {
                glyph.startNewSubPath(x + 1.5f, y - 6.5f);
                glyph.lineTo(x - 4, y + 0.5f);
                glyph.lineTo(x + 0.5f, y + 0.5f);
                glyph.lineTo(x - 1.5f, y + 6.5f);
                glyph.lineTo(x + 4, y - 1.0f);
                glyph.lineTo(x - 0.5f, y - 1.0f);
                glyph.closeSubPath();
                g.fillPath(glyph);
            }
            else
            {
                glyph.startNewSubPath(x - 6.0f, y + 5.0f);
                glyph.lineTo(x, y - 2.0f);
                glyph.lineTo(x + 6.0f, y - (kind == Kind::limiter ? 2.0f : 5.0f));
                g.strokePath(glyph, juce::PathStrokeType(1.55f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }
        else if (kind >= Kind::eqFlat && kind <= Kind::eqTrebleBoost)
        {
            constexpr std::array<std::array<float, 5>, 5> curves {{
                {0, 0, 0, 0, 0}, {-3, -3, 0, 0, 0}, {0, 0, 3.5f, 0, 0},
                {0, 0, -3.5f, 0, 0}, {0, 0, 0, -3, -3}
            }};
            const auto& curve = curves[static_cast<size_t>(static_cast<int>(kind) - static_cast<int>(Kind::eqFlat))];
            juce::Path glyph;
            glyph.startNewSubPath(x - 6.5f, y + curve.front());
            for (size_t i = 1; i < curve.size(); ++i)
                glyph.lineTo(x - 6.5f + 3.25f * static_cast<float>(i), y + curve[i]);
            g.strokePath(glyph, juce::PathStrokeType(1.35f));
        }
        else if (kind == Kind::mute)
        {
            juce::Path speaker;
            speaker.startNewSubPath(x - 5.5f, y - 2);
            speaker.lineTo(x - 2.7f, y - 2);
            speaker.lineTo(x + 2.3f, y - 5.3f);
            speaker.lineTo(x + 2.3f, y + 5.3f);
            speaker.lineTo(x - 2.7f, y + 2);
            speaker.lineTo(x - 5.5f, y + 2);
            speaker.closeSubPath();
            g.fillPath(speaker);
            const juce::Line<float> slash(x - 5.8f, y - 5.8f, x + 5.8f, y + 5.8f);
            g.setColour(fill);
            g.drawLine(slash, 3.0f);
            g.setColour(ink);
            g.drawLine(slash, 1.25f);
        }
        else if (kind == Kind::settings)
            drawSettingsGlyph(g, x, y);
        else if (kind == Kind::newFolder)
        {
            juce::Path folder;
            folder.startNewSubPath(x - 6.5f, y - 5.5f);
            folder.lineTo(x - 1.5f, y - 5.5f);
            folder.lineTo(x + 0.5f, y - 3.5f);
            folder.lineTo(x + 6.5f, y - 3.5f);
            folder.lineTo(x + 6.5f, y + 5.5f);
            folder.lineTo(x - 6.5f, y + 5.5f);
            folder.closeSubPath();
            g.strokePath(folder, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved));
            g.drawLine(x - 2.5f, y + 1.0f, x + 2.5f, y + 1.0f, 1.3f);
            g.drawLine(x, y - 1.5f, x, y + 3.5f, 1.3f);
        }
        else if (kind == Kind::songOverview)
        {
            g.drawRoundedRectangle(x - 6.0f, y - 4.5f, 12.0f, 9.0f, 1.0f, 1.2f);
            g.drawLine(x - 3.5f, y - 1.5f, x + 3.5f, y - 1.5f, 1.0f);
            g.drawLine(x - 3.5f, y + 1.5f, x + 1.5f, y + 1.5f, 1.0f);
        }
        else if (kind == Kind::compactRows || kind == Kind::expandRows || kind == Kind::showRows)
        {
            if (kind == Kind::showRows)
            {
                juce::Path eye;
                eye.startNewSubPath(x - 6.0f, y);
                eye.quadraticTo(x, y - 7.0f, x + 6.0f, y);
                eye.quadraticTo(x, y + 7.0f, x - 6.0f, y);
                g.strokePath(eye, juce::PathStrokeType(1.15f));
                g.fillEllipse(x - 1.65f, y - 1.65f, 3.3f, 3.3f);
            }
            else
            {
                const auto tip = kind == Kind::compactRows ? 2.0f : 5.0f;
                const auto base = kind == Kind::compactRows ? 5.0f : 2.0f;
                for (const auto side : {-1.f, 1.f})
                {
                    g.drawLine(x - 3.5f, y + side * base, x, y + side * tip, 1.35f);
                    g.drawLine(x, y + side * tip, x + 3.5f, y + side * base, 1.35f);
                }
            }
        }
        else if (kind == Kind::up || kind == Kind::down || kind == Kind::load)
        {
            const auto direction = kind == Kind::up ? -1.0f : 1.0f;
            const auto midpoint = kind == Kind::load ? y - 1.5f : y;
            g.drawLine(x, midpoint - 4.0f * direction, x, midpoint + 4.0f * direction, 1.4f);
            g.drawLine(x - 3.5f, midpoint + 0.5f * direction, x, midpoint + 4.0f * direction, 1.4f);
            g.drawLine(x, midpoint + 4.0f * direction, x + 3.5f, midpoint + 0.5f * direction, 1.4f);
            if (kind == Kind::load)
                g.drawLine(x - 5.0f, y + 5.0f, x + 5.0f, y + 5.0f, 1.3f);
        }
        else if (kind == Kind::edit)
        {
            g.drawLine(x - 3.8f, y + 3.8f, x + 3.3f, y - 3.3f, 3.3f);
            g.drawLine(x - 5.0f, y + 5.0f, x - 3.0f, y + 4.5f, 1.2f);
            g.drawLine(x + 2.0f, y - 3.8f, x + 3.8f, y - 2.0f, 0.8f);
        }
        else if (kind == Kind::remove)
        {
            g.drawLine(x - 3.5f, y - 3.5f, x + 3.5f, y + 3.5f, 1.5f);
            g.drawLine(x + 3.5f, y - 3.5f, x - 3.5f, y + 3.5f, 1.5f);
        }
        else if (kind == Kind::add)
        {
            g.drawLine(x - 4.0f, y, x + 4.0f, y, 1.5f);
            g.drawLine(x, y - 4.0f, x, y + 4.0f, 1.5f);
        }
        else if (kind == Kind::previousFret || kind == Kind::nextFret)
        {
            const auto sign = kind == Kind::previousFret ? -1.f : 1.f;
            g.drawLine(x - sign * 2, y - 5, x + sign * 2, y, 1.6f);
            g.drawLine(x + sign * 2, y, x - sign * 2, y + 5, 1.6f);
        }
        else if (kind == Kind::refresh)
        {
            juce::Path arrow;
            arrow.addCentredArc(x, y, 5, 5, 0, 1.55f, 7.1f, true);
            g.strokePath(arrow, juce::PathStrokeType(1.4f));
            arrow.clear();
            arrow.addTriangle(x + 5, y - 6, x + 5, y - 1, x, y - 2);
            g.fillPath(arrow);
        }
        else if (kind == Kind::ideas)
        {
            g.drawEllipse(x - 4.2f, y - 6, 8.4f, 8.4f, 1.3f);
            g.drawLine(x - 2.5f, y + 4, x + 2.5f, y + 4, 1.2f);
            g.drawLine(x - 1.6f, y + 6, x + 1.6f, y + 6, 1.2f);
        }
        else if (kind == Kind::noteGrid)
        {
            for (int i : {-5, 0, 5})
            {
                g.drawLine(x + i, y - 5.5f, x + i, y + 5.5f, 1.0f);
                g.drawLine(x - 5.5f, y + i, x + 5.5f, y + i, 1.0f);
            }
        }
        else if (kind == Kind::drumView || kind == Kind::drumTools)
            drawBadgeGlyph(g, bounds, kind == Kind::drumTools ? TrackBadge::drumMachine :
                           on ? TrackBadge::piano : TrackBadge::drums, {});
        else if (kind == Kind::quantize)
        {
            for (const auto line : {-5.0f, 0.0f, 5.0f})
                g.drawLine(x + line, y - 5.5f, x + line, y + 5.5f, 0.85f);
            g.fillRoundedRectangle(x - 5.0f, y - 3.5f, 4.0f, 2.5f, 0.7f);
            g.fillRoundedRectangle(x, y + 1.0f, 4.0f, 2.5f, 0.7f);
        }
        else if (kind == Kind::trash)
        {
            g.drawLine(x - 4.5f, y - 3.0f, x + 4.5f, y - 3.0f, 1.3f);
            g.drawLine(x - 1.5f, y - 5.3f, x + 1.5f, y - 5.3f, 1.3f);
            g.drawRoundedRectangle(x - 3.5f, y - 2.0f, 7.0f, 7.2f, 0.9f, 1.15f);
        }
        else if (kind == Kind::bypass)
        {
            juce::Path power;
            power.addCentredArc(x, y + 0.6f, 4.4f, 4.4f, 0, 0.62f, 5.66f, true);
            g.strokePath(power, juce::PathStrokeType(1.3f));
            g.drawLine(x, y - 5.2f, x, y - 0.2f, 1.4f);
        }
    }

    static void drawClipFade(juce::Graphics& g, juce::Rectangle<int> bounds, FadeShape shape, bool fadeOut,
                             bool selected, bool enabled, bool hovered, bool pressed)
    {
        drawFace(g, bounds, Kind::curveLinear, selected, enabled, hovered, pressed);
        const auto area = bounds.toFloat().withSizeKeepingCentre(8.5f, 7.5f);
        juce::Path line;
        const auto point = [&](float fraction) {
            return juce::Point<float>(juce::jmap(fadeOut ? 1.0f - fraction : fraction, area.getX(), area.getRight()),
                                     juce::jmap(fadeAmplitude(shape, fraction), area.getBottom(), area.getY()));
        };
        line.startNewSubPath(point(0.0f));
        constexpr auto steps = 12;
        for (int step = 1; step <= steps; ++step)
            line.lineTo(point(static_cast<float>(step) / steps));
        g.setColour(studio::text.withMultipliedAlpha(enabled ? 1.0f : 0.45f));
        g.strokePath(line,
                     juce::PathStrokeType(1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    static void drawSettingsGlyph(juce::Graphics& g, float x, float y)
    {
        g.drawEllipse(x - 5, y - 5, 10, 10, 1.7f);
        g.fillEllipse(x - 1.4f, y - 1.4f, 2.8f, 2.8f);
        for (int tooth = 0; tooth < 8; ++tooth)
        {
            const auto angle = tooth * juce::MathConstants<float>::twoPi / 8;
            const auto dx = std::cos(angle), dy = std::sin(angle);
            g.drawLine(x + dx * 5, y + dy * 5, x + dx * 7, y + dy * 7, 1.7f);
        }
    }

private:
    static juce::Colour drawFace(juce::Graphics& g, juce::Rectangle<int> bounds, Kind kind,
                                 bool on, bool enabled, bool hovered, bool pressed, juce::Colour tint = {})
    {
        const auto activeFill = kind == Kind::arm ? juce::Colour(0xff963e42) : interfaceColours.active;
        return drawChannelButtonFace(g, bounds, on, enabled, hovered, pressed, tint.isTransparent() ? activeFill : tint);
    }

    Kind kind;
    bool warning = false, bypassed = false, panelOpen = false;
};

class InsertList final : public juce::ListBox, private juce::ListBoxModel, private juce::Timer
{
public:
    explicit InsertList(bool compact = false);
    bool showKeyboardMenu();
    bool keyPressed(const juce::KeyPress&) override;

    ~InsertList() override { setModel(nullptr); }

    void update(const std::vector<PluginSlot>& plugins, bool canEdit, int selection = -2, bool newTrack = false)
    {
        if (newTrack || editable != canEdit || slots != plugins)
        {
            cancelDrag();
            ++revision;
            editable = canEdit;
            slots = plugins;
            updateContent();
        }
        if (newTrack)
        {
            deselectAllRows();
            getViewport()->setViewPosition(0, 0);
        }
        if (selection >= 0)
            selectRow(selection);
        else if (selection == -1)
            deselectAllRows();
        repaint();
    }

    std::function<void(int, InsertAction)> requested;
    std::function<void(int, int)> reordered;

private:
    class Row;

    static juce::String stateSuffix(const PluginSlot& slot)
    {
        const auto* state = !insertAvailable(slot) ? "Unavailable" : slot.bypassed ? "Bypassed" : !slot.live ? "Unloaded"
                           : !slot.live->canProcess() ? "Delay limit" : nullptr;
        return state ? "  [" + tr(state) + "]" : juce::String{};
    }

    int getNumRows() override { return static_cast<int>(slots.size()); }
    int controlsWidth() const;

    juce::Rectangle<int> dropArea()
    {
        auto* viewport = getViewport();
        return viewport->getBounds().withWidth(viewport->getViewWidth());
    }

    void updateDropPosition()
    {
        const auto next = dropArea().contains(dragPointer) ? getInsertionIndexForPosition(dragPointer.x, dragPointer.y) : -1;
        if (std::exchange(dropBefore, next) != next) repaint();
    }

    void cancelDrag()
    {
        dragFrom = -1;
        stopTimer();
        if (std::exchange(dropBefore, -1) >= 0) repaint();
    }

    void timerCallback() override
    {
        if (!juce::Desktop::getInstance().getMainMouseSource().isDragging()) return cancelDrag();
        if (!dropArea().contains(dragPointer)) return;
        auto* viewport = getViewport();
        const auto inside = dragPointer - viewport->getPosition();
        if (viewport->autoScroll(inside.x, inside.y, getRowHeight(), std::max(2, getRowHeight() / 3)))
        {
            updateDropPosition();
            repaint();
        }
    }

    void paintOverChildren(juce::Graphics& g) override
    {
        juce::ListBox::paintOverChildren(g);
        if (dropBefore < 0 || dropBefore == dragFrom || dropBefore == dragFrom + 1) return;
        drawLaneInsertionLine(g, dropArea(), getRowPosition(dropBefore, true).getY());
    }

    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;

    juce::Component* refreshComponentForRow(int row, bool, juce::Component* existing) override;

    void invoke(int row, InsertAction action)
    {
        if (!editable || !requested || !canRunInsertAction(slots, row, action))
            return;
        selectRow(row);
        requested(row, action);
    }

    void showMenu(int row, juce::Point<int> position)
    {
        if (!editable || !juce::isPositiveAndBelow(row, getNumRows()))
            return;
        UiMenu menu;
        const auto item = [&](InsertAction action, const char* label) {
            menu.addItem(static_cast<int>(action), label, canRunInsertAction(slots, row, action));
        };
        item(InsertAction::load, "Load");
        item(InsertAction::edit, "Edit...");
        if (allowAutomation) item(InsertAction::automation, "Automate parameters...");
        if (allowAutomation && canRunInsertAction(slots, row, InsertAction::sidechain))
            item(InsertAction::sidechain, "Plug-in sidechain...");
        item(InsertAction::bypass, slots[static_cast<size_t>(row)].bypassed ? "Enable" : "Bypass");
        menu.addSeparator();
        item(InsertAction::up, "Move up");
        item(InsertAction::down, "Move down");
        menu.addSeparator();
        item(InsertAction::remove, "Remove");
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetScreenArea({position.x, position.y, 1, 1}),
            [safe = juce::Component::SafePointer<InsertList>(this), row, current = revision](int result) {
                if (auto* list = safe.getComponent(); list && result != 0 && list->revision == current)
                    list->invoke(row, static_cast<InsertAction>(result));
            });
    }

public:
    bool allowAutomation = false;

private:
    const bool compactRows;
    bool editable = false;
    unsigned int revision = 0;
    int dragFrom = -1, dropBefore = -1;
    juce::Point<int> dragPointer;
    std::vector<PluginSlot> slots;
};

class TrackInsertPanel final : public juce::Component
{
public:
    explicit TrackInsertPanel(bool console = false) : consoleLayout(console)
    {
        for (auto* label : {&title, &empty})
        {
            label->setColour(juce::Label::textColourId, secondary);
            label->setFont(juce::FontOptions(11.0f));
            label->setBorderSize(juce::BorderSize<int>(0));
            label->setInterceptsMouseClicks(false, false);
        }
        title.setFont(juce::FontOptions(trackCaptionFontSize));
        setUiCaption(title, "Inserts");
        setUiCaption(empty, "No inserts");
        setUiTitle(*this, "VST3 inserts");
        addAndMakeVisible(title);
        addAndMakeVisible(list);
        addAndMakeVisible(empty);
        addAndMakeVisible(add);
    }

    void update(const Track& track, bool editable)
    {
        list.update(track.plugins, editable, -2, std::exchange(owner, track.id) != track.id);
        add.setEnabled(editable && track.plugins.size() < PluginRuntime::maxSlots);
        empty.setVisible(track.plugins.empty());
    }

    void paint(juce::Graphics& g) override;
    void resized() override;

    InsertList list {true};
    TrackIcon add {TrackIcon::Kind::add, "Add insert", "Add VST3 insert"};

private:
    const bool consoleLayout;
    juce::Label title, empty;
    juce::Uuid owner = juce::Uuid::null();
};

inline const char* trackRecordingProblem(const Track& track, const juce::String& inputProblem, bool computerMidi = false)
{
    if (track.isGroup) return "Group buses receive audio from tracks.";
    if (track.frozen) return "Unfreeze this track to record.";
    if (track.editLock != EditLock::none) return "Unlock this track to record.";
    if (computerMidi || track.hasOnScreenMidiInput()) return nullptr;
    if (!track.hasInternalInput() && (track.isMidi ? track.midiInput : track.inputDevice).isEmpty())
        return "Choose a recording input in Track Settings.";
    if (inputProblem.isNotEmpty()) return "Choose an available recording input in Track Settings.";
    return nullptr;
}

inline bool hasInstrumentEditor(const Track& track)
{
    return track.instrument || track.synth || track.sampleInstrument || track.drumKit;
}

class TrackHeader final : public juce::Component, public juce::TooltipClient, public juce::DragAndDropTarget
{
    static constexpr int panLabelOverhang = 7;
    static constexpr int gainGap = 6, expandedGainHeight = 18, compactFaderHeight = 14, meterGap = 5, meterHeight = 8;
    static constexpr int effectRowHeight = 22, inputRowHeight = 15;
    static constexpr int superCompactPanPadding = 4;

    juce::String deviceDropHint;
    bool deviceDropAllowed = false;

public:
    std::function<juce::String(const DeviceDrag&, bool copy, bool commit)> deviceDrop;
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragMove(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;
    void paintOverChildren(juce::Graphics&) override;



    static constexpr int settingsHeight(bool master)
    {
        const auto rows = master ? 7 : 8;
        return rows * SettingsGrid::rowHeight + (rows - 1) * SettingsGrid::padding;
    }

    explicit TrackHeader(int track, bool inSettings = false, bool standalone = false)
        : index(track), embeddedSettings(inSettings), standaloneInput(standalone)
    {
        name.setInterceptsMouseClicks(false, true);
        styleChannelTitle(name);
        if (index >= 0)
        {
            setUiTitle(name, "Track name");
            name.setColour(juce::Label::backgroundWhenEditingColourId, background);
            name.setColour(juce::Label::textWhenEditingColourId, text);
            name.setColour(juce::Label::outlineWhenEditingColourId, accent.withAlpha(0.6f));
        }
        name.onTextChange = [this] { if (renamed) renamed(index, displayedTrack, name.getText()); };
        name.onEditorShow = [this] {
            if (auto* edit = name.getCurrentTextEditor())
                edit->setInputRestrictions(120);
        };
        addAndMakeVisible(name);
        addAndMakeVisible(badgeButton);
        badgeButton.setBufferedToImage(true);
        pan.setBufferedToImage(true);
        setUiTooltip(badgeButton, "Choose track icon");
        badgeButton.onClick = [this] {
            if (!badgeChanged)
                return;
            if (selected) selected(index);
            auto picker = std::make_unique<TrackBadgePicker>(trackBadge, initial, tint);
            picker->chosen = [safe = juce::Component::SafePointer<TrackHeader>(this)](TrackBadge choice) {
                if (auto* header = safe.getComponent(); header && header->badgeChanged)
                    header->badgeChanged(header->index, choice);
            };
            auto& popup = juce::CallOutBox::launchAsynchronously(std::move(picker), badgeButton.getScreenBounds(), nullptr);
            popup.setColour(DawLookAndFeel::calloutSurfaceColourId, panel);
        };
        for (auto* button : { &mute, &solo, &arm, &fx, &settings })
            addAndMakeVisible(*button);
        if (index >= 0)
            addChildComponent(monitor);
        addAndMakeVisible(equalizer);
        equalizer.onClick = [this] { if (openEqualizer) openEqualizer(index); };
        if (!inSettings)
        {
            insertPanel = std::make_unique<TrackInsertPanel>();
            addChildComponent(*insertPanel);
        }
        if (!inSettings && index >= 0)
        {
            styleButton(takeStack);
            takeStack.setToggleable(true);
            takeStack.setMouseClickGrabsKeyboardFocus(false);
            setUiTitle(takeStack, "Take lanes");
            takeStack.onClick = [this] { if (toggleTakeStack) toggleTakeStack(index); };
            addChildComponent(takeStack);
            addChildComponent(instrumentSelect);
            addChildComponent(instrumentEdit);
            instrumentSelect.onClick = [this] { if (chooseInstrument) chooseInstrument(index); };
            instrumentEdit.onClick = [this] { if (editInstrument) editInstrument(index); };
        }
        for (auto* label : {&inputLabel, &source})
        {
            label->setColour(juce::Label::textColourId, secondary);
            label->setFont(juce::FontOptions(insertPanel ? trackCaptionFontSize : 12.0f));
            label->setBorderSize(juce::BorderSize<int>(0));
            label->setInterceptsMouseClicks(false, false);
            addChildComponent(*label);
        }
        setUiCaption(inputLabel, "Input");
        mute.onClick = [this] { change(Toggle::mute); };
        solo.onClick = [this] { change(Toggle::solo); };
        arm.onClick = [this] { change(Toggle::arm); };
        monitor.onClick = [this] { change(Toggle::monitor); };
        fx.onClick = [this] { change(Toggle::fx); };
        settings.onClick = [this] { if (openSettings) openSettings(index); };
        prepareSlider(gain, gainLabel, "Gain", -36, 6, 0.1, " dB", Fader::gain);
        prepareSlider(pan, panLabel, panControlLabel(index < 0), -100, 100, 1, "%", Fader::balance);
        prepareSlider(tone, toneLabel, "Tone", -12, 12, 0.1, " dB", Fader::tone);
        prepareSlider(reverb, reverbLabel, "Reverb", 0, 100, 1, "%", Fader::reverb);
        prepareSlider(compression, compressionLabel, "Comp.", 0, 100, 1, "%", Fader::compression);
        pan.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        faderLook.centreArcOnZero(pan);
        setUiTooltip(pan, panControlLabel(index < 0));
        panLabel.setJustificationType(juce::Justification::centred);
        setMouseClickGrabsKeyboardFocus(false);
        if (index < 0)
        {
            tint = masterTint;
            badgeButton.update(BusBadge::output, tint);
            badgeButton.setInterceptsMouseClicks(false, false);
            badgeButton.setEnabled(false);
            setUiCaption(name, "Master");
            setUiTooltip(mute, "Mute the master output");
            setUiTooltip(fx, "Enable or bypass all master effects");
            setUiTitle(settings, "Master settings");
            setUiTooltip(settings, "Master settings");
            setUiTitle(gain, "Master gain");
            setUiTitle(pan, "Master balance");
            for (auto* button : { &solo, &arm }) button->setVisible(false);
        }
        if (inSettings)
        {
            settings.setVisible(false);
            SettingsGrid::styleLabel(settingsNameLabel, "Name");
            SettingsGrid::styleLabel(settingsActionsLabel, "Channel controls");
            SettingsGrid::styleLabel(settingsMeterLabel, "Signal level");
            for (auto* label : {&settingsNameLabel, &settingsActionsLabel, &settingsMeterLabel})
                addAndMakeVisible(*label);
            name.setFont(settingsNameLabel.getFont());
            name.setBorderSize({0, 7, 0, 7});
            name.setJustificationType(juce::Justification::centredLeft);
            for (auto* label : {&gainLabel, &toneLabel, &reverbLabel, &compressionLabel, &inputLabel, &source})
            {
                label->setFont(settingsNameLabel.getFont());
                label->setBorderSize({0, SettingsGrid::checkboxInset, 0, 0});
                label->setColour(juce::Label::textColourId, text);
            }
            setUiCaption(compressionLabel, "Compression");
            SettingsGrid::styleLabel(compressionModeLabel, "Dynamics");
            addChildComponent(compressionModeLabel);
            dynamicsShortcut.onClick = [this] { if (openDynamics) openDynamics(index); };
            addAndMakeVisible(dynamicsShortcut);
            if (index >= 0)
            {
                name.setInterceptsMouseClicks(true, true);
                name.setEditable(true, true, false);
                setUiTooltip(name, "Click to rename this track");
            }
        }
        if (standaloneInput)
        {
            arm.setVisible(false);
            solo.setVisible(false);
            setUiTitle(monitor, "Monitor");
        }
        else if (!inSettings)
        {
            addAndMakeVisible(resizeGrip);
            if (index < 0)
                setUiTooltip(resizeGrip, "Drag up to make the Master taller");
            resizeGrip.begin = [this] {
                initialHeight = getHeight();
                if (selected) selected(index);
            };
            resizeGrip.resize = [this](int delta) {
                if (resizeTrack) resizeTrack(index, initialHeight + (index < 0 ? -delta : delta));
            };
        }
        resized();
    }

    ~TrackHeader() override
    {
        for (auto* slider : {&gain, &pan, &tone, &reverb, &compression})
            slider->setLookAndFeel(nullptr);
    }

    void update(const Track& track, bool isSelected, bool armed, bool taking, const juce::String& inputProblem = {},
                bool computerMidi = false)
    {
        if (displayedTrack != track.id)
        {
            name.hideEditor(true);
            displayedTrack = track.id;
        }
        highlighted = isSelected;
        setTitle(track.name);
        for (auto* control : std::array<juce::Component*, 12>{&gain, &pan, &tone, &reverb, &compression, &mute, &solo, &arm, &monitor, &fx,
                                                              &equalizer, &settings})
            control->setDescription(track.name);
        if (insertPanel)
        {
            insertPanel->setDescription(track.name);
            insertPanel->update(track, !taking && !track.frozen);
            instrumentSelect.setEnabled(!taking && !track.frozen);
            instrumentEdit.setEnabled(!taking && !track.frozen &&
                                      hasInstrumentEditor(track));
            for (auto* button : {&instrumentSelect, &instrumentEdit})
                button->setDescription(track.name);
            if (instrumentSelect.isVisible() != track.isMidi)
            {
                instrumentSelect.setVisible(track.isMidi);
                instrumentEdit.setVisible(track.isMidi);
                resized();
            }
        }
        tint = trackColour(track);
        name.setEnabled(index < 0 || !taking);
        if (!name.isBeingEdited())
            name.setText(track.name, juce::dontSendNotification);
        name.setTooltip(track.editLock == EditLock::none ? track.name :
                        track.name + "\n" + tr(track.editLock == EditLock::position ? "Position locked" : "Editing locked"));
        const auto trimmed = track.name.trimStart();
        initial = trimmed.isEmpty() ? juce::String(index + 1) : trimmed.substring(0, 1).toUpperCase();
        trackBadge = track.badge;
        badgeButton.update(trackBadge, initial, tint);
        badgeButton.setEnabled(!taking);
        auto route = track.inputDevice.isEmpty() ? tr("None")
                    : trf("{0}  /  Ch {1}", {recordingRouteLabel(track.inputDevice), juce::String(track.inputChannel + 1)});
        if (track.duplicateInput)
            route += " (" + tr("L + R") + ")";
        else if (track.stereoInput)
            route += (track.inputDevice.isEmpty() ? juce::String{} : " + " + juce::String(track.inputChannel + 2)) +
                     " (" + tr("Stereo") + ")";
        setUiCaption(inputLabel, track.isMidi ? "MIDI" : "Input");
        const auto assigned = track.isMidi ? track.midiInput.isNotEmpty() :
            track.hasInternalInput() || (!track.isGroup && track.inputDevice.isNotEmpty());
        if (track.hasInternalInput())
            route = tr(track.stereoInput ? "Internal input / Stereo" : "Internal input / Mono");
        if (track.isMidi)
            route = !assigned ? tr("None") : track.midiInputName.isNotEmpty() ? track.midiInputName : track.midiInput;
        if (track.isGroup)
            route = tr("Group bus");
        const auto keyboardInput = computerMidi && (!assigned || inputProblem.isNotEmpty());
        if (keyboardInput)
            route = tr("Virtual Keyboard");
        else if (inputProblem.isNotEmpty())
            route += " (" + tr(inputProblem) + ")";
        const auto inputColour = inputStatusColour(assigned || keyboardInput,
            (armed && !standaloneInput) || (!keyboardInput && inputProblem.isNotEmpty()));
        inputLabel.setColour(juce::Label::textColourId, inputColour);
        source.setColour(juce::Label::textColourId, inputColour);
        source.setText(route, juce::dontSendNotification);
        source.setTooltip(route);
        settings.setTooltip(trf("Track settings | Input: {0}", {route}));
        settings.setWarning(!keyboardInput && inputProblem.isNotEmpty());
        updateMix(track.mix, armed, taking, track.hasGainAutomation());
        if (monitor.getParentComponent())
        {
            const auto hasAudioInput = track.acceptsAudio();
            const auto loopback = RecordingDevices::isLoopback(track.inputDevice);
            showMonitor = hasAudioInput;
            const auto visible = hasAudioInput && !isSuperCompact();
            if (monitor.isVisible() != visible)
            {
                monitor.setVisible(visible);
                resized();
            }
            monitor.setToggleState(track.monitor, juce::dontSendNotification);
            monitor.setEnabled(hasAudioInput && !taking && !track.frozen && !loopback && !track.hasInternalInput());
            setUiTooltip(monitor, track.hasInternalInput() ? "Listen through the internal source mix." : loopback ? "Input monitoring is unavailable for loopback audio." : standaloneInput
                ? "Hear the looper input through its effects." : "Hear this armed track's input through uDAW.");
        }
        const auto* armProblem = trackRecordingProblem(track, inputProblem, computerMidi);
        arm.setEnabled(!taking && (armProblem == nullptr || (armed && !track.isGroup && !track.frozen)));
        setUiTooltip(arm, armProblem ? armProblem : "Arm this track for the main Record button");
        if (!track.activeAutomation(AutomationParameter::tone).empty() && !track.mix.graphicEq.enabled)
        {
            tone.setEnabled(false);
            setUiTooltip(tone, "Tone automation");
        }
        const auto setAutomatedFader = [&](juce::Slider& slider, AutomationParameter field) {
            const auto active = !track.activeAutomation(field).empty();
            if (active) slider.setEnabled(false);
            slider.setTooltip(active ? trf("{0} automation", {slider.getTitle()}) : slider.getTitle());
        };
        setAutomatedFader(reverb, AutomationParameter::reverb);
        if (track.mix.dynamics.usesQuickCompression())
            setAutomatedFader(compression, AutomationParameter::compression);
        if (track.frozen)
        {
            fx.setEnabled(false);
            dynamicsShortcut.setEnabled(false);
            setUiTooltip(dynamicsShortcut, "Unfreeze this track to edit its effects or record.");
            for (auto* slider : {&tone, &reverb, &compression}) slider->setEnabled(false);
        }
        repaint();
    }

    void updateMaster(const Track& master, bool taking, bool isSelected = false)
    {
        const auto colour = master.colourPreset >= 0 ? paletteColour(master.colourPreset) : masterTint;
        if (tint != colour)
        {
            tint = colour;
            badgeButton.update(BusBadge::output, tint);
            repaint();
        }
        if (highlighted != isSelected)
        {
            highlighted = isSelected;
            repaint();
        }
        if (insertPanel)
        {
            insertPanel->setDescription(tr("Master"));
            insertPanel->update(master, !taking);
        }
        updateMix(master.mix, false, taking, master.hasGainAutomation());
        mute.setEnabled(true);
    }

    bool hasMasterLayout() const;

    bool hasExpandedControls() const
    {
        return visibleExtraRows() == (index < 0 ? 3 : 4);
    }

    int visibleExtraRows() const
    {
        return static_cast<int>(tone.isVisible()) + static_cast<int>(reverb.isVisible()) +
               static_cast<int>(compression.isVisible() || (embeddedSettings && compressionModeLabel.isVisible())) +
               static_cast<int>(source.isVisible());
    }

    bool hasHeaderLayout() const;

    bool hasAlignedFxSliders() const;

    bool hasAlignedInput(const juce::String& route) const;

    void showLevels(const TrackLevels& updated)
    {
        if (levels.stereo != updated.stereo) trail = {};
        const bool moving = trail.advance({meterFraction(updated.stereo ? updated.peaks[0] : updated.maximum()),
                                           meterFraction(updated.peaks[1])}, meterAppearance.effect,
                                          juce::Time::getMillisecondCounterHiRes());
        if (updated == levels && !moving) return;
        const auto oldBounds = gaugeBounds();
        if (index >= 0 && updated.stereo != levels.stereo)
        {
            const auto* label = panControlLabel(updated.stereo);
            setUiCaption(panLabel, label);
            setUiTitle(pan, label);
            setUiTooltip(pan, label);
        }
        const bool meterHeightChanged = updated.stereo != levels.stereo && !smallTrackIcon &&
                                        !embeddedSettings && !standaloneInput && !isCompact();
        levels = updated;
        if (meterHeightChanged) resized();
        repaint(oldBounds.getUnion(gaugeBounds()).expanded(1));
    }

    void rename() { name.showEditor(); }
    void finishRename() { name.hideEditor(false); }
    juce::String getTooltip() override
    {
        if (getHeight() >= collapsedTrackHeight && canRenameFromHeader() && name.isEnabled() && renameHit(getMouseXYRelative()))
            return name.getTooltip() + "\n" + tr("Double-click to rename this track");
        if (isSuperCompact()) return index < 0 ? tr("Master") : name.getText();
        return wavTooltip ? wavTooltip() : juce::String{};
    }

    bool isSuperCompact() const { return !embeddedSettings && !standaloneInput && getHeight() < compactTrackHeight; }

    bool hasSuperCompactLayout() const;

    void setFolderIndent(int indent)
    {
        if (std::exchange(folderIndent, indent) != indent) resized();
    }

    void setChildLaneAttachment(bool attached)
    {
        if (std::exchange(childLaneAttached, attached) != attached)
            repaint();
    }

    juce::Colour childLaneTint() const { return tint; }
    juce::Rectangle<int> trackIconBounds() const { return badgeButton.isVisible() ? badge : name.getBounds().withWidth(1); }

    void setTakeStack(int count, bool expanded, bool enabled, bool recordedVersions = false)
    {
        const auto changed = takeCount != count;
        takeCount = count;
        takeStack.setToggleState(expanded && count > 0, juce::dontSendNotification);
        takeStack.setEnabled(enabled);
        if (recordedVersions)
            takeStack.setTooltip(tr("Switch recorded take"));
        else if (count > 0)
            takeStack.setTooltip(count == 1 ? tr(expanded ? "Hide take lane" : "Show take lane") :
                trf(expanded ? "Hide {0} take lanes" : "Show {0} take lanes", {juce::String(count)}));
        if (changed) resized();
    }

    int automationControlStart() const { return mute.getX(); }

    void setSmallTrackIcon(bool enabled)
    {
        if (std::exchange(smallTrackIcon, enabled) != enabled) resized();
    }
    bool usesTrackLayout() const { return !embeddedSettings && !standaloneInput && !isSuperCompact(); }
    bool usesLargeTrackIcon() const { return !smallTrackIcon && usesTrackLayout(); }
    TrackInsertPanel* inserts() const { return insertPanel.get(); }

    void paint(juce::Graphics& g) override;

    void resized() override;

    void mouseDown(const juce::MouseEvent& event) override
    {
        marqueeGesture = event.mods.isLeftButtonDown() && event.mods.isShiftDown() && !event.mods.isPopupMenu();
        marqueeActive = false;
        reorderGesture = event.mods.isLeftButtonDown() && !event.mods.isShiftDown() &&
                         !event.mods.isCtrlDown() && !event.mods.isAltDown() && !event.mods.isPopupMenu();
        reorderActive = false;
        if (event.mods.isPopupMenu() && menuRequested)
            menuRequested();
        else if (selectionRequested)
            selectionRequested(index, event.mods);
        else if (selected)
            selected(index);
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!event.mouseWasDraggedSinceMouseDown()) return;
        if (marqueeGesture && trackMarquee)
        {
            marqueeActive = true;
            trackMarquee(event);
        }
        else if (reorderGesture && reorderLane)
        {
            reorderActive = true;
            reorderLane(index, event, false);
        }
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        marqueeGesture = reorderGesture = false;
        if (std::exchange(marqueeActive, false) && trackMarqueeEnded) trackMarqueeEnded();
        if (std::exchange(reorderActive, false) && reorderLane) reorderLane(index, event, true);
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (!event.mods.isLeftButtonDown() || event.mods.isPopupMenu()) return;
        if (getHeight() >= collapsedTrackHeight && canRenameFromHeader() && name.isVisible() && renameHit(event.getPosition()))
        {
            if (name.isEnabled()) rename();
            return;
        }
        if (cycleView) cycleView(index);
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (scroll) scroll(wheel);
    }

    enum class Toggle { mute, solo, arm, monitor, fx };

    static std::optional<Toggle> menuToggle(int command)
    {
        switch (command)
        {
            case trackMute: return Toggle::mute;
            case trackSolo: return Toggle::solo;
            case trackArm: return Toggle::arm;
            case trackMonitor: return Toggle::monitor;
            default: return {};
        }
    }

    const TrackIcon& toggleControl(Toggle kind) const
    {
        switch (kind)
        {
            case Toggle::mute: return mute;
            case Toggle::solo: return solo;
            case Toggle::arm: return arm;
            case Toggle::monitor: return monitor;
            case Toggle::fx: return fx;
        }
        jassertfalse;
        return mute;
    }

    bool menuToggleEnabled(Toggle kind) const { return toggleControl(kind).isEnabled(); }
    bool menuToggleChecked(Toggle kind) const { return toggleControl(kind).getToggleState(); }
    void invokeMenuToggle(Toggle kind) { if (menuToggleEnabled(kind)) change(kind); }
    using Fader = MixSettings::Fader;

    static void setMixValue(MixSettings& mix, Fader field, float value)
    {
        MixSettings::setMixValue(mix, field, value);
    }

    void showFaders(const MixSettings& mix)
    {
        if (dragging) return;
        gain.setValue(juce::Decibels::gainToDecibels(mix.gain), juce::dontSendNotification);
        pan.setValue(100 * mix.pan, juce::dontSendNotification);
        tone.setValue(mix.eq, juce::dontSendNotification);
        reverb.setValue(100 * mix.reverb, juce::dontSendNotification);
        compression.setValue(100 * mix.compression, juce::dontSendNotification);
    }

    std::function<void(int)> selected;
    std::function<bool(int)> showSelection;
    std::function<void(int, juce::ModifierKeys)> selectionRequested;
    std::function<void(const juce::MouseEvent&)> trackMarquee;
    std::function<void()> trackMarqueeEnded;
    std::function<void(int, const juce::MouseEvent&, bool)> reorderLane;
    std::function<void(int)> cycleView;
    std::function<void(int, Toggle)> toggled;
    std::function<void(int, const juce::Uuid&, const juce::String&)> renamed;
    std::function<void(int, TrackBadge)> badgeChanged;
    std::function<void(int)> openSettings, toggleTakeStack, chooseInstrument, editInstrument;
    std::function<void(int)> openEqualizer;
    std::function<void(int)> openDynamics;
    std::function<void(int, int)> resizeTrack;
    std::function<void(int, Fader, float, bool)> adjusted;
    std::function<void()> menuRequested;
    std::function<juce::String()> wavTooltip;
    std::function<void(const juce::MouseWheelDetails&)> scroll;

private:
    int folderIndent = 0;
    bool smallTrackIcon = false;
    bool canRenameFromHeader() const { return index >= 0 && !embeddedSettings && !standaloneInput && renamed != nullptr; }
    bool renameHit(juce::Point<int> point) const
    {
        return (isSuperCompact() ? name.getBounds().withY(0).withHeight(getHeight()) :
                                   name.getBounds()).contains(point);
    }

    void layoutSettings();

    void updateMix(const MixSettings& mix, bool armed, bool taking, bool gainAutomated)
    {
        mute.setToggleState(mix.muted, juce::dontSendNotification);
        solo.setToggleState(mix.solo, juce::dontSendNotification);
        arm.setToggleState(armed, juce::dontSendNotification);
        fx.setChannelEffect(mix.effectsEnabled, mix.effectsEnabled,
                            tr(index < 0 ? "Enable or bypass all master effects" : "Enable or bypass all track effects"));
        equalizer.setChannelEffect(mix.graphicEq.enabled, mix.effectsEnabled, tr("Open graphic equalizer"));
        showFaders(mix);
        setUiTooltip(gain, gainAutomated ? "Set the level after Gain automation." : "Gain");
        for (auto* button : { &mute, &solo, &fx, &settings }) button->setEnabled(!taking);
        for (auto* slider : { &gain, &pan, &tone, &reverb, &compression }) slider->setEnabled(!taking);
        equalizer.setEnabled(!taking);
        tone.setEnabled(!taking && !mix.graphicEq.enabled);
        setUiTooltip(tone, mix.graphicEq.enabled ? "EQ in use" : "Tone");
        const auto quickComp = mix.dynamics.usesQuickCompression();
        compression.setEnabled(!taking && quickComp);
        setUiTooltip(compression, quickComp ? "Comp." : "Set Dynamics in Track Settings");
        if (embeddedSettings)
        {
            setUiCaption(compressionModeLabel, mix.dynamics.caption());
            compressionModeLabel.setVisible(!quickComp);
            compression.setVisible(quickComp);
            dynamicsShortcut.setEnabled(!taking);
            setUiTooltip(dynamicsShortcut, "Open the compressor, limiter, and gate.");
        }
        resizeGrip.setEnabled(!taking);
    }

    void layoutInstrumentButtons(juce::Rectangle<int>& row);

    void layoutSuperCompact();

    void layoutCompactMeter();

    juce::Rectangle<int> gainRail() const;

    juce::Rectangle<int> channelBounds() const;

    bool isCompact() const;

    juce::Rectangle<int> gaugeBounds() const;

    void change(Toggle toggle) { if (toggled) toggled(index, toggle); }

    void prepareSlider(juce::Slider& control, juce::Label& label, const juce::String& labelText,
                       double minimum, double maximum, double interval, const juce::String& suffix, Fader fader)
    {
        setUiCaption(label, labelText);
        label.setColour(juce::Label::textColourId, secondary);
        label.setFont(juce::FontOptions(insertPanel ? trackCaptionFontSize : 12.0f));
        label.setJustificationType(juce::Justification::centredLeft);
        label.setBorderSize(juce::BorderSize<int>(0));
        addAndMakeVisible(label);
        control.setSliderStyle(juce::Slider::LinearHorizontal);
        control.setLookAndFeel(&faderLook);
        control.setRange(minimum, maximum, interval);
        control.setTextValueSuffix(suffix);
        control.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        control.setPopupDisplayEnabled(true, true, nullptr);
        control.setDoubleClickReturnValue(true, 0);
        control.setTitle(labelText);
        control.onDragStart = [this] { dragging = true; changed = false; };
        control.onDragEnd = [this] { dragging = false; };
        control.onValueChange = [this, &control, fader] {
            const auto value = static_cast<float>(control.getValue());
            if (adjusted) adjusted(index, fader, value, !dragging || !std::exchange(changed, true));
        };
        addAndMakeVisible(control);
    }

    const int index;
    const bool embeddedSettings, standaloneInput;
    juce::Uuid displayedTrack = juce::Uuid::null();
    juce::Rectangle<int> badge, levelGauge;
    TrackBadgeButton badgeButton;
    TrackBadge trackBadge = TrackBadge::initial;
    juce::String initial;
    juce::Colour tint = accent;
    juce::Label name, gainLabel, panLabel, toneLabel, reverbLabel, compressionLabel, source;
    juce::Label settingsNameLabel, settingsActionsLabel, settingsMeterLabel, compressionModeLabel;
    juce::Label inputLabel {{}, "Input"};
    TrackIcon mute { TrackIcon::Kind::mute, "Mute", "Mute this track" },
        solo { TrackIcon::Kind::solo, "Solo", "Play only soloed tracks" },
        arm { TrackIcon::Kind::arm, "Record arm", "Arm this track for the main Record button" },
        monitor { TrackIcon::Kind::monitor, "Monitor when armed", "Hear this armed track's input through uDAW." },
        fx { TrackIcon::Kind::fx, "Track FX", "Enable or bypass all track effects" },
        equalizer { TrackIcon::Kind::eq, "Graphic EQ", "Open graphic equalizer" },
        settings { TrackIcon::Kind::settings, "Track settings", "Track settings" },
        instrumentSelect { TrackIcon::Kind::instrumentSelect, "Select instrument", "Select instrument" },
        instrumentEdit { TrackIcon::Kind::edit, "Edit instrument", "Edit instrument" },
        dynamicsShortcut { TrackIcon::Kind::compressor, "Dynamics", "Open the compressor, limiter, and gate." };
    std::unique_ptr<TrackInsertPanel> insertPanel;
    struct HeaderFaderLook final : juce::LookAndFeel_V4
    {
        int getSliderThumbRadius(juce::Slider&) override;
        void drawLinearSlider(juce::Graphics&, int, int, int, int, float, float, float,
                              juce::Slider::SliderStyle, juce::Slider&) override;
    };
    juce::SharedResourcePointer<HeaderFaderLook> headerFaders;
    FaderLook faderLook {FaderLook::RotaryScale::channel, juce::Colour(0xff55c6ff)}, compactGainLook {false};
    ValueHintSlider gain, pan, tone, reverb, compression;
    TrackResizeGrip resizeGrip;
    juce::TextButton takeStack;
    int takeCount = 0;
    int initialHeight = collapsedTrackHeight;
    MeterTrail trail;
    TrackLevels levels {{}, index < 0};
    bool highlighted = false, dragging = false, changed = false, childLaneAttached = false;
    bool showMonitor = false, superCompactLayout = false;
    bool marqueeGesture = false, marqueeActive = false, reorderGesture = false, reorderActive = false;
};

}
