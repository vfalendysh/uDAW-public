#include "GuitarTabHeader.h"
#include "GuitarHarmony.h"
#include "GuitarTabScore.h"
#include "KeyboardMenu.h"

namespace studio::guitartab
{
namespace
{
constexpr int pitchWidth = 30;
}

Header::Header(bool music) : score(music)
{
    setComponentID(score ? "music-score-header" : "guitar-tab-header");
    styleChannelTitle(title);
    setUiCaption(title, score ? "Music score" : "Guitar tabs");
    title.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(title);
    sheetButton.setToggleable(false);
    sheetButton.setComponentID("guitar-tab-sheet");
    refreshButton.setComponentID(score ? "music-score-refresh" : "guitar-tab-refresh");
    hideButton.setComponentID(score ? "music-score-hide" : "guitar-tab-hide");
    if (score)
    {
        setUiTitle(hideButton, "Hide music score");
        setUiTooltip(hideButton, "Hide music score");
    }
    for (auto* action : {&sheetButton, &refreshButton, &hideButton})
        if (!score || action != &sheetButton) addAndMakeVisible(*action);
    sheetButton.onClick = [this] { request(showSheet); };
    refreshButton.onClick = [this] { request(refresh); };
    hideButton.onClick = [this] { request(close); };

    auto addField = [this](Field field, juce::Label& label, TrackIcon& button, const char* name, const char* id) {
        label.setFont(juce::FontOptions(trackCaptionFontSize));
        label.setBorderSize({});
        label.setInterceptsMouseClicks(false, false);
        setUiCaption(label, name);
        addAndMakeVisible(label);
        button.setComponentID(id);
        button.onClick = [this, field, &button] { choose(field, button); };
        addAndMakeVisible(button);
    };
    if (!score)
    {
        addField(Field::tuning, tuningLabel, tuningButton, "Tuning", "guitar-tab-tuning");
        addField(Field::capo, capoLabel, capoButton, "Capo", "guitar-tab-capo");
        addField(Field::position, positionLabel, positionButton, "Position", "guitar-tab-position");
    }
    addField(Field::mode, modeLabel, modeButton, "Mode", score ? "music-score-mode" : "guitar-tab-mode");
    refreshColours();
    update(tint, false, 0, 0, false, false);
}

void Header::request(std::function<void()> action)
{
    // Selecting or closing an owner can rebuild its lane headers.
    const auto safe = juce::Component::SafePointer<Header>(this);
    if (select) select();
    if (safe && action) action();
}

void Header::choose(Field field, TrackIcon& button)
{
    const auto safe = juce::Component::SafePointer<Header>(this);
    if (select) select();
    if (!safe || !button.isVisible()) return;

    UiMenu menu;
    if (field == Field::tuning)
    {
        for (size_t i = 0; i < museTunings.size(); ++i)
            menu.addItem(static_cast<int>(i) + 1, museTunings[i].name, true, static_cast<int>(i) == tuningIndex);
    }
    else if (field == Field::position)
    {
        menu.addItem(1, "Auto", true, preferred == 0);
        for (int fret = 1; fret <= std::min(21, guitarLastFret - capoFret); ++fret)
            menu.addItem(fret + 1, juce::String(fret), true, fret == preferred);
    }
    else if (field == Field::capo)
    {
        for (int fret = 0; fret <= 12; ++fret)
            menu.addItem(fret + 1, juce::String(fret), true, fret == capoFret);
    }
    else
    {
        menu.addItem(1, "Single notes", true, !chords);
        menu.addItem(2, "Chords", true, chords);
    }
    const auto options = juce::PopupMenu::Options{}.withTargetComponent(&button).withMinimumWidth(button.getWidth());
    menu.showMenuAsync(options, [safe, field](int id) {
        if (!safe || id <= 0 || !safe->isShowing() || !safe->change || (field == Field::mode && safe->midi)) return;
        if (field == Field::position)
        {
            if (safe->changePosition && id - 1 != safe->preferred) safe->changePosition(id - 1);
            return;
        }
        const auto tuning = field == Field::tuning ? id - 1 : safe->tuningIndex;
        const auto capo = field == Field::capo ? id - 1 : safe->capoFret;
        const auto detectChords = field == Field::mode ? id == 2 : safe->chords;
        if (tuning != safe->tuningIndex || capo != safe->capoFret || detectChords != safe->chords)
            safe->change(tuning, capo, detectChords);
    });
}

void Header::refreshColours()
{
    title.setColour(juce::Label::textColourId, text);
    for (auto* field : {&tuningLabel, &capoLabel, &modeLabel, &positionLabel})
        field->setColour(juce::Label::textColourId, secondary.interpolatedWith(text, .36f));
}

void Header::setContinues(bool moreLanes)
{
    if (std::exchange(continues, moreLanes) != moreLanes) repaint();
}

void Header::update(juce::Colour colour, bool isMidi, int tuning, int capo, bool useChords, bool ready, int position)
{
    tint = colour;
    midi = isMidi;
    tuningIndex = std::clamp(tuning, 0, static_cast<int>(museTunings.size()) - 1);
    capoFret = std::clamp(capo, 0, 12);
    chords = useChords;
    preferred = position;
    positionButton.setButtonText(preferred ? juce::String(preferred) : tr("Auto"));
    modeButton.setVisible(!midi);
    modeLabel.setVisible(!midi);
    setUiCaption(tuningButton, museTunings[static_cast<size_t>(tuningIndex)].name);
    capoButton.setButtonText(juce::String(capoFret));
    setUiCaption(modeButton, chords ? "Chords" : "Single notes");
    for (auto* field : {&tuningButton, &capoButton, &modeButton, &positionButton})
        field->setDescription(field->getButtonText());
    sheetButton.setEnabled(ready);
    repaint();
}

void Header::setSmallTrackIcon(bool enabled)
{
    if (std::exchange(smallTrackIcon, enabled) == enabled) return;
    resized();
    repaint();
}

void Header::paint(juce::Graphics& g)
{
    g.fillAll(trackLaneHeaderColour(tint));
    g.setColour(trackLaneBorderColour(tint));
    g.drawRect(getLocalBounds());
    const auto badge = trackLaneBadgeBounds(laneBadgeCentre, smallTrackIcon);
    drawTrackLaneLink(g, tint, 0, badge.getY(), smallTrackIcon);
    if (continues) drawTrackLaneLink(g, tint, badge.getBottom(), getHeight(), smallTrackIcon);
    drawBadgeFrame(g, badge, tint);
    drawBadgeGlyph(g, badge, score ? TrackBadge::midi : TrackBadge::acousticGuitar, {});
    if (score) return paintClef(g, getLocalBounds());

    g.setFont(juce::FontOptions(14.f, juce::Font::bold));
    g.setColour(text);
    const auto& strings = museTunings[static_cast<size_t>(tuningIndex)].strings;
    for (int i = 0; i < static_cast<int>(strings.size()); ++i)
    {
        const auto pitch = strings[strings.size() - 1 - static_cast<size_t>(i)] + capoFret;
        const auto y = laneBadgeCentre + i * stringSpacing;
        g.drawText(juce::MidiMessage::getMidiNoteName(pitch, true, true, 4),
                   getWidth() - laneFrameInset - pitchWidth, y - channelButtonSize / 2, pitchWidth, channelButtonSize,
                   juce::Justification::centredRight);
    }
}

void Header::resized()
{
    auto area = getLocalBounds().withTrimmedTop(laneFrameInset).withTrimmedLeft(trackLaneTitleX(smallTrackIcon))
                                .withTrimmedRight(laneFrameInset + pitchWidth + leftPanelPadding);
    auto heading = SettingsGrid::nextRow(area, channelButtonSize);
    for (auto* button : {&hideButton, &refreshButton, &sheetButton})
    {
        if (score && button == &sheetButton) continue;
        button->setBounds(heading.removeFromRight(channelButtonSize));
        heading.removeFromRight(channelButtonGap);
    }
    title.setBounds(heading.withTrimmedRight(leftPanelPadding - channelButtonGap));
    auto labelWidth = channelLabelWidth;
    for (const auto* label : {&tuningLabel, &capoLabel, &modeLabel, &positionLabel})
        labelWidth = std::max(labelWidth, juce::GlyphArrangement::getStringWidthInt(label->getFont(), label->getText()));
    const auto field = [&](juce::Label& label, TrackIcon& button) {
        auto row = SettingsGrid::nextRow(area, channelButtonSize);
        label.setBounds(row.removeFromLeft(labelWidth));
        row.removeFromLeft(leftPanelPadding);
        button.setBounds(row.removeFromLeft(SettingsGrid::labelWidth));
    };
    if (!score)
    {
        field(tuningLabel, tuningButton);
        field(capoLabel, capoButton);
        field(positionLabel, positionButton);
    }
    field(modeLabel, modeButton);
}

void Header::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu()) request(menuRequested);
    else if (select) select();
}

bool Header::keyPressed(const juce::KeyPress& key)
{
    if (!isContextMenuKey(key)) return false;
    const KeyboardMenuAnchor anchor(title.getScreenBounds().getCentre());
    request(menuRequested);
    return true;
}

void Header::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (scroll) scroll(wheel);
}
}
