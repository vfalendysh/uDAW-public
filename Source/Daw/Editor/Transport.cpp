#include "Editor.h"
#include "../PlayheadDisplay.h"

namespace studio::app
{
namespace
{
using DeckAction = TransportButton::Action;

// Twelve-pixel dies for the joined keys. Relief and illumination both follow the die.
juce::Path deckMark(DeckAction action, bool active, bool overdub)
{
    juce::Path mark, outline;
    switch (action)
    {
        case DeckAction::rewind:
        case DeckAction::fastForward:
            for (float x : {0.0f, 6.0f})
            {
                const bool reverse = action == DeckAction::rewind;
                const float edge = reverse ? x + 6 : x;
                mark.addTriangle(edge, 1, edge, 11, reverse ? x : x + 6, 6);
            }
            break;
        case DeckAction::stop:
            mark.addRectangle(0.0f, 0.0f, 12.0f, 12.0f);
            break;
        case DeckAction::play:
            if (active)
            {
                mark.addRectangle(0.0f, 0.0f, 4.0f, 12.0f);
                mark.addRectangle(8.0f, 0.0f, 4.0f, 12.0f);
            }
            else mark.addTriangle(1, 0, 1, 12, 12, 6);
            break;
        case DeckAction::record:
            if (overdub)
            {
                outline.addEllipse(0.75f, 0.75f, 10.5f, 10.5f);
                outline.startNewSubPath(3.5f, 6);
                outline.lineTo(8.5f, 6);
                outline.startNewSubPath(6, 3.5f);
                outline.lineTo(6, 8.5f);
            }
            else mark.addEllipse(0, 0, 12, 12);
            break;
        case DeckAction::metronome:
            outline.startNewSubPath(0.8f, 11);
            outline.lineTo(4, 1);
            outline.lineTo(6.5f, 1);
            outline.lineTo(10, 11);
            outline.closeSubPath();
            outline.startNewSubPath(5, 8);
            outline.lineTo(11, 1);
            outline.startNewSubPath(8.5f, 1);
            outline.lineTo(11, 3.5f);
            break;
        case DeckAction::countIn:
            outline.addRoundedRectangle(0.75f, 1.5f, 10.5f, 9, 1.5f);
            for (const float x : {3.5f, 6.0f, 8.5f})
            {
                outline.startNewSubPath(x, 4.5f);
                outline.lineTo(x, 7.5f);
            }
            break;
        case DeckAction::snap:
            outline.startNewSubPath(1.5f, 1);
            outline.lineTo(1.5f, 6.5f);
            outline.cubicTo(1.5f, 12.5f, 10.5f, 12.5f, 10.5f, 6.5f);
            outline.lineTo(10.5f, 1);
            for (float x : {1.5f, 10.5f})
            {
                outline.startNewSubPath(x - 1, 3);
                outline.lineTo(x + 1, 3);
            }
            break;
        default: break;
    }
    if (!outline.isEmpty())
        juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)
            .createStrokedPath(mark, outline);
    return mark;
}

void drawDeckFace(juce::Graphics& g, juce::Rectangle<float> face, bool leftEnd, bool rightEnd,
                  bool recessed, bool hover)
{
    const auto light = isLightScheme();
    const auto white = juce::Colours::white;
    const auto black = juce::Colours::black;
    const auto base = panel.withMultipliedSaturation(0.26f).interpolatedWith(white, light ? 0.03f : 0.12f);
    const auto cap = hover ? base.interpolatedWith(white, 0.10f) : base;
    const auto edge = cap.interpolatedWith(black, light ? 0.52f : 0.73f);
    juce::Path rim;
    rim.addRoundedRectangle(0, 0, face.getWidth(), face.getHeight(), transportCornerRadius, transportCornerRadius,
                            leftEnd, rightEnd, leftEnd, rightEnd);
    juce::Graphics::ScopedSaveState clip(g);
    g.setColour(edge);
    g.fillPath(rim);
    // One shared seam, a thin top lip and a deeper lower bevel, reversed on a latched key.
    const auto body = face.reduced(1.0f).withRight(face.getRight() - (rightEnd ? 1.0f : 0.0f));
    juce::Path lip;
    constexpr float radius = transportCornerRadius - 1.0f;
    lip.addRoundedRectangle(body.getX(), body.getY(), body.getWidth(), body.getHeight(), radius, radius,
                            leftEnd, rightEnd, leftEnd, rightEnd);
    g.reduceClipRegion(lip);
    juce::ColourGradient finish(cap.interpolatedWith(recessed ? black : white, recessed ? 0.45f : 0.35f),
                                0, body.getY(), cap.interpolatedWith(recessed ? white : black, 0.22f),
                                0, body.getBottom(), false);
    finish.addColour(0.09, recessed ? cap.darker(0.22f) : cap.brighter(0.07f));
    finish.addColour(0.88, recessed ? cap : cap.darker(0.10f));
    finish.addColour(0.94, recessed ? cap.brighter(0.08f) : cap.darker(0.37f));
    g.setGradientFill(finish);
    g.fillRect(body);
    g.setColour((recessed ? black : white).withAlpha(0.16f));
    g.fillRect(body.withWidth(1.0f));
    g.setColour(black.withAlpha(0.16f));
    g.fillRect(body.withLeft(body.getRight() - 1.0f));
}
}

void Editor::DeckButton::paintButton(juce::Graphics& g, bool hovered, bool down)
{
    if (!deckStyle)
    {
        TransportButton::paintButton(g, hovered, down);
        return;
    }
    const auto bounds = getLocalBounds();
    const bool active = showsActiveState();
    const bool lit = isEnabled() && (active || down);
    const bool light = isLightScheme();
    const auto mark = deckMark(action, active, overdub);
    const bool utility = action != Action::options && mark.isEmpty();
    if (utility)
        drawChannelButtonFace(g, bounds, active, isEnabled(), hovered, down,
                              action == Action::save ? juce::Colour(0xff205939) : interfaceColours.transportActive);
    else
        drawDeckFace(g, bounds.toFloat(), !isConnectedOnLeft(), !isConnectedOnRight(), lit, hovered && isEnabled());
    if (hasKeyboardFocus(false))
    {
        g.setColour(studio::text);
        g.drawRoundedRectangle(bounds.toFloat().reduced(2.5f), 1.0f, 1.0f);
    }
    const float opacity = isEnabled() ? 1.0f : 0.44f;
    const auto ink = studio::text.withMultipliedSaturation(0.2f).withMultipliedAlpha(opacity);
    const auto lamp = action == Action::record ? red : accent;
    const auto center = bounds.getCentre().toFloat().translated(0, lit ? 1.0f : 0.0f);
    if (action == Action::options)
    {
        g.setColour(lit ? lamp : ink);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawFittedText(getButtonText(), bounds.reduced(2, 0).withY(lit ? 6 : 5).withHeight(16),
                         juce::Justification::centred, 1);
        juce::Path triangle;
        triangle.addTriangle(center.x - 3, center.y + 5, center.x + 3, center.y + 5, center.x, center.y + 8);
        g.fillPath(triangle);
        return;
    }
    if (utility)
    {
        // Retain the utility artwork, including the pending-save indicator.
        juce::Graphics::ScopedSaveState restore(g);
        const auto icon = bounds.withSizeKeepingCentre(channelButtonSize, channelButtonSize).toFloat();
        if (action != Action::assistant)
        {
            constexpr float scale = 14.0f / channelButtonSize;
            g.addTransform(juce::AffineTransform::scale(scale, scale, icon.getCentreX(), icon.getCentreY()));
        }
        paintSymbol(g, icon);
        return;
    }

    const auto position = juce::AffineTransform::translation(center.x - 6, center.y - 6);
    g.setColour(juce::Colours::black.withAlpha(0.55f * opacity));
    g.fillPath(mark, position.translated(0, 1));
    g.setColour(juce::Colours::white.withAlpha((light ? 0.75f : 0.28f) * opacity));
    g.fillPath(mark, position.translated(0, -0.75f));
    if (lit)
    {
        // The illumination is confined to the engraving. Never tint the keycap.
        const auto bright = light ? lamp.brighter(0.15f) : lamp.interpolatedWith(juce::Colours::white, 0.48f);
        g.setGradientFill(juce::ColourGradient(bright, center.x, center.y - 6, lamp, center.x, center.y + 6, false));
    }
    else g.setColour(ink);
    g.fillPath(mark, position);
}

void Editor::chooseTimeSignature()
{
    if (session.hasRecording())
        return;
    const auto selected = bar.timing().atTime(session.position()).meter;
    const auto settings = session.getClickSettings();
    const auto* output = devices.getCurrentAudioDevice();
    const bool hasSecondPair = output != nullptr && output->getActiveOutputChannels().countNumberOfSetBits() >= 4;
    auto menu = TransportMenu::metronome(selected, settings, hasSecondPair);
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(meterMenu),
        [safe = juce::Component::SafePointer<Editor>(this)](int choice) {
            if (auto* editor = safe.getComponent(); editor && choice > 0 && !editor->session.hasRecording())
            {
                auto profile = editor->session.getClickSettings();
                if (TransportMenu::applyClickOption(choice, profile))
                {
                    editor->session.setClickSettings(profile);
                    editor->rememberProjectPanels();
                    return;
                }
                editor->changeLocalTiming({}, TransportMenu::signature(choice));
            }
        });
}

void Editor::updateCountInMenu()
{
    countInMenu.setButtonText(TransportMenu::shortBars(countInBars));
    countInMenu.setTooltip(trf("Count-in: {0}", {TransportMenu::bars(countInBars)}));
}

void Editor::chooseCountIn()
{
    if (session.hasRecording())
        return;
    DawMenu menu{appPreferences.keyBindings};
    for (int bars = 1; bars <= 4; ++bars)
        menu.addItem(bars, TransportMenu::bars(bars), true, bars == countInBars);
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(countInMenu),
        [safe = juce::Component::SafePointer<Editor>(this)](int choice) {
            if (auto* editor = safe.getComponent(); editor && choice > 0 && !editor->session.hasRecording())
            {
                editor->countInBars = choice;
                editor->updateCountInMenu();
            }
        });
}

void Editor::updateSnap()
{
    snapMenu.setButtonText(snapNote == 0 ? tr("Bar") : snapLabel(snapNote));
    snapMenu.setTooltip(trf("Snap division: {0}", {snapNote == 0 ? tr("Bar lines") : snapLabel(snapNote)}));
    const auto division = snapButton.getToggleState() ? std::optional{snapNote} : std::nullopt;
    bar.snapDivision = division;
    if (timeline.snapDivision != division)
    {
        timeline.snapDivision = division;
        timeline.repaint();
    }
}

juce::String Editor::snapLabel(int note) { return note == 0 ? juce::String("Bar") : "1/" + juce::String(note); }

void Editor::chooseSnap()
{
    const std::array<int, 5> notes {0, 2, 4, 8, 16};
    DawMenu menu{appPreferences.keyBindings};
    for (size_t i = 0; i < notes.size(); ++i)
        menu.addItem(static_cast<int>(i) + 1, notes[i] == 0 ? menuCaption("Bar lines") : snapLabel(notes[i]),
                     true, snapNote == notes[i]);
    menu.addSeparator();
    menu.addItem(6, "Relative clip snap", true, timeline.relativeClipSnap);
    menu.addItem(editZeroCrossingSnap, "Snap to zero crossings", enabledCommand(editZeroCrossingSnap),
                 checkedCommand(editZeroCrossingSnap));
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(snapMenu),
        [safe = juce::Component::SafePointer<Editor>(this), notes](int item) {
            auto* editor = safe.getComponent();
            if (!editor) return;
            if (item == editZeroCrossingSnap && editor->enabledCommand(item))
                editor->runCommand(item);
            else if (item == 6)
                editor->timeline.relativeClipSnap = !editor->timeline.relativeClipSnap;
            else if (juce::isPositiveAndBelow(item - 1, static_cast<int>(notes.size())))
            {
                editor->snapNote = notes[static_cast<size_t>(item - 1)];
                editor->updateSnap();
            }
        });
}

void Editor::seekPlayhead(double value, bool follow)
{
    if (session.hasRecording())
        return;
    endInlineTakeAudition();
    session.seek(value);
    if (follow || session.isPlaying())
        followPlayhead();
    refreshPlayhead(session.position(), 0);
}

void Editor::refreshPlayhead(double position, int countIn)
{
    clock.update(position, bar.timing(), countIn);
    updateSongTime(position);
    const auto fade = playheadFade.update(session.isPlaying() || session.isRecording(),
                                          juce::Time::getMillisecondCounterHiRes());
    const auto style = visiblePlayheadStyle(appPreferences.playheadStyle, fade > 0.0f);
    const PlayheadAppearance appearance {style, appPreferences.playheadColour,
                                         visiblePlayheadStyle(style, false) == style ? 1.0f : fade};
    masterOutput.setPosition(position, appearance);
    if (bar.position != position || bar.playheadAppearance != appearance)
    {
        // Use a single transport sample for painting and invalidation, even if audio
        // advances between the timer tick and the window paint.
        const auto previous = timeline.xAt(bar.position);
        const auto current = timeline.xAt(position);
        const auto previousAppearance = bar.playheadAppearance;
        bar.position = timeline.playheadPosition = position;
        bar.playheadAppearance = timeline.playheadAppearance = appearance;
        if (previous == current && previousAppearance == appearance) return;
        timeline.repaint(playheadBounds(previous, timeline.getHeight(), previousAppearance.style));
        timeline.repaint(playheadBounds(current, timeline.getHeight(), style));
        if (pinnedOverview.isVisible())
        {
            const auto offset = headers.getRight() - viewport.getViewPositionX();
            pinnedOverview.repaint(playheadBounds(previous + offset, pinnedOverview.getHeight(), previousAppearance.style));
            pinnedOverview.repaint(playheadBounds(current + offset, pinnedOverview.getHeight(), style));
        }
        bar.repaint(playheadBounds(previous - bar.offset, bar.getHeight(), previousAppearance.style, 2));
        bar.repaint(playheadBounds(current - bar.offset, bar.getHeight(), style, 2));
    }
}

void Editor::updateSongTime(double position)
{
    if (!songTimeBar.isVisible()) return;
    const auto revision = session.revision();
    if (songTimeRevision != revision)
    {
        songTimeEnd = session.songLength();
        songTimeRevision = revision;
    }
    if (songTimeEnd == 0 || position > songTimeEnd)
        songTimeEnd = std::min(Session::maxTime, std::max(timeline.timeAt(timeline.getWidth()), position + 5.0));
    songTimeBar.update(position, songTimeEnd);
}

void Editor::fitTimeline()
{
    timeline.fit(viewport.getWidth(), viewport.getHeight(), masterOutput.duration());
    if (timeline.getWidth() > viewport.getWidth() || timeline.getHeight() > viewport.getHeight())
        timeline.fit(viewport.getMaximumVisibleWidth(), viewport.getMaximumVisibleHeight(), masterOutput.duration());
    const auto visible = viewport.getViewArea();
    const bool horizontal = visible.getWidth() > 0 && timeline.getWidth() > visible.getWidth();
    timelineScrollbar.setRangeLimits(0.0, timeline.getWidth(), juce::dontSendNotification);
    timelineScrollbar.setCurrentRange(visible.getX(), visible.getWidth(), juce::dontSendNotification);
    if (timelineScrollbar.isVisible() != horizontal)
    {
        timelineScrollbar.setVisible(horizontal);
        resized();
        return;
    }
    pianoRoll.setTimeline(bar.timing(), timeline.pixelsPerSecond);
    layoutHeaders();
    syncMasterView();
    if (arrangementNavigator.isVisible() ||
        (songOverview.isVisible() && !songOverview.isCurrent(session.revision())))
        updateNavigator(session.arrangement());
    else if (songOverview.isVisible())
        syncNavigatorPosition();
}

void Editor::syncNavigatorPosition()
{
    if (!arrangementNavigator.isVisible() && !songOverview.isVisible()) return;
    const auto left = viewport.getViewPositionX();
    const auto start = timeline.timeAt(left), end = timeline.timeAt(left + viewport.getViewWidth());
    const auto position = session.position();
    if (songOverview.isVisible()) songOverview.setView(start, end, position);
    if (arrangementNavigator.isVisible()) arrangementNavigator.setView(start, end, position);
}

void Editor::updateNavigator(const Arrangement& project)
{
    if (songOverview.isVisible()) songOverview.setProject(project);
    if (!arrangementNavigator.isVisible()) return syncNavigatorPosition();
    std::vector<ArrangementNavigator::Row> rows;
    for (int index = 0; index < static_cast<int>(project.tracks.size()); ++index)
    {
        if (timeline.trackHiddenIndividually(index)) continue;
        const auto& track = project.tracks[static_cast<size_t>(index)];
        const auto* folder = timeline.folderAt(index);
        rows.push_back({index, folder ? folder->name + " / " + track.name : track.name, trackColour(track), track.isGroup});
    }
    arrangementNavigator.update(project, std::move(rows), timeline.selectedTrack);
    syncNavigatorPosition();
}

void Editor::followPlayhead(bool force)
{
    if (!followButton.getToggleState() || viewport.getViewWidth() == 0)
        return;
    const auto x = timeline.xAt(session.position());
    const auto left = viewport.getViewPositionX();
    const auto width = viewport.getViewWidth();
    if (force || x < left || x > left + width * 4 / 5)
        viewport.setViewPosition(std::max(0, x - width / 4), viewport.getViewPositionY());
}

void Editor::jump(int bars)
{
    const auto map = bar.timing();
    const auto position = session.position();
    session.jump(map.timeAtBar(std::max(1.0, map.barAtTime(position) + bars)) - position);
    fitTimeline();
    followPlayhead();
    timerCallback();
}

void Editor::togglePlayback()
{
    if (!endInlineTakeAudition() && devices.getCurrentAudioDevice() != nullptr)
        session.togglePlayback();
    timerCallback();
}
}
