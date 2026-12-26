#pragma once

#include "TimelineControls.h"

namespace studio
{
namespace scoreLane
{
constexpr int height = 124, staffTop = 46, lineGap = 8, step = lineGap / 2;
constexpr int staffBottom = staffTop + lineGap * 4;

inline constexpr int staffPitch(int pitch)
{
    constexpr std::array<int, 12> diatonic{0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
    return 7 * (pitch / 12 - 1) + diatonic[static_cast<size_t>(pitch % 12)];
}

struct WrittenPitch
{
    int relative, octaves;
    bool sharp;
};

inline WrittenPitch guitarPitch(int pitch)
{
    constexpr std::array<int, 5> sharps{1, 3, 6, 8, 10};
    auto written = pitch + 12;
    int octaves = 0;
    while (written < 52) { written += 12; --octaves; }
    while (written > 83) { written -= 12; ++octaves; }
    return {staffPitch(written) - staffPitch(64), octaves, std::find(sharps.begin(), sharps.end(), pitch % 12) != sharps.end()};
}

inline void drawNote(juce::Graphics& g, WrittenPitch pitch, int accidental, float x, float top,
                     double quarters, juce::Colour paper)
{
    constexpr std::array<double, 10> lengths{0.125, 0.25, 0.375, 0.5, 0.75, 1, 1.5, 2, 3, 4};
    const auto rhythm = *std::min_element(lengths.begin(), lengths.end(), [quarters](double a, double b) {
        return std::abs(a - quarters) < std::abs(b - quarters);
    });
    const auto dotted = rhythm == 0.375 || rhythm == 0.75 || rhythm == 1.5 || rhythm == 3;
    const auto open = rhythm >= 2;
    const auto relative = pitch.relative, octaves = pitch.octaves;
    const auto y = top + staffBottom - relative * step;
    for (int line = -2; line >= relative; line -= 2)
        g.drawLine(x - 7.0f, top + staffBottom - line * step, x + 7.0f, top + staffBottom - line * step, 1.0f);
    for (int line = 10; line <= relative; line += 2)
        g.drawLine(x - 7.0f, top + staffBottom - line * step, x + 7.0f, top + staffBottom - line * step, 1.0f);

    if (accidental != 0)
    {
        g.setFont(juce::FontOptions("Segoe UI Symbol", 13.0f, juce::Font::plain));
        g.drawText(juce::String::charToString(accidental > 0 ? 0x266f : 0x266e),
                   juce::roundToInt(x) - 15, juce::roundToInt(y) - 7, 9, 14, juce::Justification::centred);
    }
    const juce::Rectangle<float> head{x - 4.75f, y - 3.15f, 9.5f, 6.3f};
    if (open)
    {
        g.setColour(paper);
        g.fillEllipse(head);
        g.setColour(text);
        g.drawEllipse(head, 1.25f);
    }
    else
        g.fillEllipse(head);
    if (dotted) g.fillEllipse(x + 7.0f, y - 1.2f - (relative % 2 == 0 ? step : 0), 2.4f, 2.4f);

    if (rhythm < 4)
    {
        const auto goesUp = relative < 4;
        const auto stemX = x + (goesUp ? 4.1f : -4.1f);
        const auto end = y + (goesUp ? -23.0f : 23.0f);
        g.drawLine(stemX, y, stemX, end, 1.2f);
        const auto flags = rhythm < 0.25 ? 3 : rhythm < 0.5 ? 2 : rhythm < 1 ? 1 : 0;
        for (int flag = 0; flag < flags; ++flag)
        {
            const auto direction = goesUp ? 1.0f : -1.0f;
            const auto hook = end + direction * 4 * flag;
            juce::Path path;
            path.startNewSubPath(stemX, hook);
            path.cubicTo(stemX + 1, hook + direction * 4, stemX + 9, hook + direction * 5,
                         stemX + 6, hook + direction * 11);
            g.strokePath(path, juce::PathStrokeType(1.2f));
        }
    }
    if (octaves != 0)
    {
        const auto displacement = std::abs(octaves) * 7 + 1;
        g.setFont(9.0f);
        g.drawText(juce::String(displacement) + (octaves > 0 ? "va" : "vb"),
                   juce::Rectangle<int>{juce::roundToInt(x) - 10, juce::roundToInt(y) + (octaves > 0 ? -15 : 5), 20, 10},
                   juce::Justification::centred);
    }
}

inline void paint(juce::Graphics& g, juce::Rectangle<int> bounds, juce::Colour tint, const AutoScore& score,
                  TempoMap timing, double pixelsPerSecond)
{
    const auto visible = g.getClipBounds().getIntersection(bounds);
    if (visible.isEmpty()) return;
    const juce::Graphics::ScopedSaveState restore(g);
    g.reduceClipRegion(visible);
    const auto paper = trackLaneBodyColour(tint);
    const auto top = static_cast<float>(bounds.getY());
    g.setColour(paper);
    g.fillRect(visible);
    g.setColour(trackLaneBorderColour(tint));
    g.drawRect(bounds);
    g.setColour(secondary.withAlpha(0.55f));
    for (int i = 0; i < 5; ++i)
        g.drawHorizontalLine(bounds.getY() + staffTop + i * lineGap,
                             static_cast<float>(visible.getX()), static_cast<float>(visible.getRight()));

    const auto from = std::max(0.0, (visible.getX() - 18) / pixelsPerSecond);
    const auto to = (visible.getRight() + 18) / pixelsPerSecond;
    for (auto bar = std::floor(timing.barAtTime(from)); timing.timeAtBar(bar) < to; ++bar)
    {
        const auto x = static_cast<float>(timing.timeAtBar(bar) * pixelsPerSecond);
        g.drawVerticalLine(juce::roundToInt(x), top + staffTop, top + staffBottom);
    }

    g.setColour(text);
    // Read the start of the first visible bar so accidentals stay the same when scrolling.
    auto bar = std::floor(timing.barAtTime(from));
    auto nextBar = timing.timeAtBar(bar + 1);
    const auto first = std::lower_bound(score.begin(), score.end(), timing.timeAtBar(bar) - 1.0e-9,
        [](const ScoreNote& note, double time) { return note.start < time; });
    constexpr auto lowestStep = staffPitch(52) - staffPitch(64);
    std::array<bool, staffPitch(83) - staffPitch(52) + 1> altered {};
    for (auto it = first; it != score.end() && it->start <= to; ++it)
    {
        if (it->start >= nextBar - 1.0e-9)
        {
            bar = std::floor(timing.barAtTime(it->start) + 1.0e-9);
            nextBar = timing.timeAtBar(bar + 1);
            altered.fill(false);
        }
        const auto pitch = guitarPitch(it->pitch);
        auto& wasSharp = altered[static_cast<size_t>(pitch.relative - lowestStep)];
        const auto accidental = wasSharp == pitch.sharp ? 0 : pitch.sharp ? 1 : -1;
        wasSharp = pitch.sharp;
        if (it->start < from) continue;
        const auto x = std::max(5.0f, static_cast<float>(it->start * pixelsPerSecond));
        const auto quarters = timing.quarterAtTime(it->end) - timing.quarterAtTime(it->start);
        drawNote(g, pitch, accidental, x, top, quarters, paper);
    }
}
}

class AutoScoreHeader final : public juce::Component
{
public:
    AutoScoreHeader()
    {
        styleChannelTitle(title);
        setUiCaption(title, "Auto score");
        addAndMakeVisible(title);
        for (auto* button : {&generate, &close})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        setUiCaption(generate, "Regenerate");
        setUiTooltip(generate, "Regenerate the score from the current audio");
        setUiCaption(close, "Hide");
        setUiTooltip(close, "Hide auto score");
    }

    void update(juce::Colour colour, bool moreLanes, bool canGenerate, bool canHide)
    {
        tint = colour;
        continues = moreLanes;
        generate.setEnabled(canGenerate);
        close.setEnabled(canHide);
        repaint();
    }

    void setContinues(bool value) { if (std::exchange(continues, value) != value) repaint(); }

    void setSmallTrackIcon(bool enabled)
    {
        if (std::exchange(smallTrackIcon, enabled) == enabled) return;
        resized();
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(trackLaneHeaderColour(tint));
        g.setColour(trackLaneBorderColour(tint));
        g.drawRect(getLocalBounds());
        const auto badge = trackLaneBadgeBounds(laneBadgeCentre, smallTrackIcon);
        drawTrackLaneLink(g, tint, 0, badge.getY(), smallTrackIcon);
        if (continues) drawTrackLaneLink(g, tint, badge.getBottom(), getHeight(), smallTrackIcon);
        drawBadgeFrame(g, badge, tint);
        drawBadgeGlyph(g, badge, TrackBadge::midi, {});
        const auto clef = getLocalBounds().removeFromRight(43).withY(scoreLane::staffTop - 15).withHeight(59);
        g.setColour(secondary.withAlpha(0.55f));
        for (int line = 0; line < 5; ++line)
            g.drawHorizontalLine(scoreLane::staffTop + line * scoreLane::lineGap,
                                 static_cast<float>(clef.getX()), static_cast<float>(clef.getRight()));
        g.setColour(text);
        g.setFont(juce::FontOptions("Segoe UI Symbol", 38.0f, juce::Font::plain));
        g.drawText(juce::String::charToString(0x1d11e), clef, juce::Justification::centred);
        g.setFont(10.0f);
        g.drawText("8", clef.withY(scoreLane::staffBottom + 10).withHeight(16), juce::Justification::centred);
    }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedLeft(trackLaneTitleX(smallTrackIcon)).withTrimmedTop(laneFrameInset);
        auto row = area.removeFromTop(channelButtonSize).withTrimmedRight(laneFrameInset);
        close.setBounds(row.removeFromRight(56));
        row.removeFromRight(channelButtonGap);
        title.setBounds(row);
        area.removeFromTop(leftPanelPadding);
        generate.setBounds(area.removeFromTop(channelButtonSize).removeFromLeft(102));
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu() && menuRequested) menuRequested();
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (scroll) scroll(wheel);
    }

    juce::TextButton generate, close;
    std::function<void()> menuRequested;
    std::function<void(const juce::MouseWheelDetails&)> scroll;

private:
    juce::Label title;
    bool smallTrackIcon = false;
    juce::Colour tint;
    bool continues = false;
};
}
