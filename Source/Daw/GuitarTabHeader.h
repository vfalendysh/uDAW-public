#pragma once

#include "TimelineControls.h"

namespace studio::guitartab
{
class Header final : public juce::Component
{
public:
    explicit Header(bool music = false);
    static constexpr int stringSpacing = 25;
    void setContinues(bool);
    void refreshColours();
    void update(juce::Colour tint, bool midi, int tuningIndex, int capoFret, bool chords, bool ready, int position = 0);
    void setSmallTrackIcon(bool);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;

    std::function<void()> select, menuRequested, close, refresh, showSheet;
    std::function<void(int, int, bool)> change;
    std::function<void(int)> changePosition;
    std::function<void(const juce::MouseWheelDetails&)> scroll;

private:
    const bool score;
    enum class Field { tuning, capo, mode, position };
    void choose(Field, TrackIcon&);
    void request(std::function<void()> action);

    juce::Label title, tuningLabel, capoLabel, modeLabel, positionLabel;
    TrackIcon sheetButton {TrackIcon::Kind::songOverview, "Open tablature and export", "Open tablature and export"};
    TrackIcon refreshButton {TrackIcon::Kind::refresh, "Refresh", "Analyze the selected track again."};
    TrackIcon hideButton {TrackIcon::Kind::remove, "Hide guitar tabs", "Hide guitar tabs"};
    TrackIcon tuningButton {TrackIcon::Kind::options, "Tuning", "Guitar tuning"};
    TrackIcon capoButton {TrackIcon::Kind::options, "Capo", "Capo"};
    TrackIcon positionButton {TrackIcon::Kind::options, "Position", "Preferred first fret. Auto follows the phrase."};
    TrackIcon modeButton {TrackIcon::Kind::options, "Detection mode", "Detection mode"};
    juce::Colour tint = accent;
    bool smallTrackIcon = false, continues = false, midi = false, chords = false;
    int tuningIndex = 0, capoFret = 0, preferred = 0;
};
}
