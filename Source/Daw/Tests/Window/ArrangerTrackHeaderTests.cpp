#include "../../Editor/Editor.h"
#include "../../TrackSettings.h"
#include "../../SidebarLayout.h"
#include "../../Application/AppHelpers.h"
#include "FindSettingsControl.h"
#include "DispatchWindowMessages.h"
#ifdef small
 #undef small
#endif

namespace studio
{
bool TrackHeader::hasSuperCompactLayout() const
{
    const auto& children = getChildren();
    return isSuperCompact() && getHeight() == 26 && name.isVisible() &&
           (name.getX() == laneFrameInset || name.getX() == laneFrameInset - 1) &&
           !badgeButton.isVisible() && gain.isVisible() && pan.isVisible() && gain.isHorizontal() && pan.isHorizontal() &&
           name.getBounds().getCentreY() == gain.getBounds().getCentreY() &&
           gain.getBounds().getCentreY() == 13 &&
           (!instrumentSelect.isVisible() || (name.getRight() <= instrumentSelect.getX() &&
              instrumentEdit.getRight() <= gain.getX() && instrumentEdit.getBottom() < getHeight())) &&
           gain.getY() == pan.getY() && gain.getHeight() == pan.getHeight() &&
           gain.getWidth() > 2 * faderInset && pan.getWidth() == trackBadgeSize + 2 * superCompactPanPadding &&
           name.getRight() <= gain.getX() && gain.getRight() <= pan.getX() &&
           pan.getBounds().getCentreX() == getWidth() - leftPanelPadding - trackBadgeSize / 2 &&
           levelGauge.getX() == gainRail().getX() && levelGauge.getWidth() == gainRail().getWidth() &&
           levelGauge.getCentreY() == gainRail().getCentreY() &&
           std::none_of(children.begin(), children.end(), [&](const auto* child) {
               return child->isVisible() && child != &name && child != &gain && child != &pan &&
                      child != &instrumentSelect && child != &instrumentEdit && child != &badgeButton;
           });
}

bool TrackHeader::hasMasterLayout() const
{
    return badgeButton.getTitle() == "Master output" && name.getText() == "Master" &&
           !solo.isVisible() && !arm.isVisible() && !monitor.isVisible() && hasHeaderLayout();
}

bool TrackHeader::hasHeaderLayout() const
{
    const auto rail = gainRail();
    constexpr int top = 13;
    if (badge != juce::Rectangle<int>(13, top, 36, 36) || !pan.isVisible() ||
        pan.getBounds() != juce::Rectangle<int>(getWidth() - 49, top, 36, 36) ||
        name.getX() != gainLabel.getX() - (juce::GlyphArrangement::getStringWidthInt(name.getFont(), name.getText()) <= name.getWidth() ? 1 : 0) ||
        gainLabel.getX() != badge.getRight() + 12 ||
        name.getRight() >= mute.getX() || name.getBounds().getCentreY() != top + 10 ||
        !mute.isVisible() || !fx.isVisible() || !equalizer.isVisible() || !settings.isVisible() ||
        (index >= 0 && (!solo.isVisible() || !arm.isVisible()))) return false;
    int right = pan.getX() - 12;
    for (auto* button : {&settings, &equalizer, &fx, &monitor, &arm, &solo, &mute})
    {
        if (!button->isVisible()) continue;
        if (button->getBounds() != juce::Rectangle<int>(right - 20, top, 20, 20)) return false;
        right -= 21;
    }
    return gain.isVisible() && gain.getBounds().getCentreY() == 51 &&
           gain.getBounds().getCentreY() - 6 - settings.getBottom() == 12 &&
           (getHeight() != compactTrackHeight || (getHeight() - gain.getBounds().getCentreY() - 6 - 1 == 12 && !panLabel.isVisible())) &&
           (isCompact() || panLabel.isVisible()) && panLabel.getY() - pan.getBottom() == 12 &&
           levelGauge.getX() == rail.getX() && levelGauge.getWidth() == rail.getWidth() &&
           levelGauge.getRight() == settings.getRight() &&
           (isCompact() ? levelGauge.getCentreY() == rail.getCentreY()
                        : levelGauge.getY() == rail.getCentreY() + 18 && gaugeBounds().getHeight() == 12);
}

bool TrackHeader::hasAlignedInput(const juce::String& route) const
{
    return inputLabel.isVisible() && source.isVisible() && inputLabel.getText() == "Input" &&
           inputLabel.getX() == gainLabel.getX() && source.getX() == gainRail().getX() &&
           source.getRight() == gainRail().getRight() && source.getY() == inputLabel.getY() &&
           inputLabel.getBounds().getCentreY() - compressionLabel.getBounds().getCentreY() == 24 &&
           inputLabel.getHeight() == trackCaptionRowHeight && inputLabel.getFont().getHeight() == trackCaptionFontSize &&
           source.getText() == route;
}

bool TrackHeader::hasAlignedFxSliders() const
{
    const auto aligned = [&](const juce::Label& label, const juce::Slider& slider) {
        return label.getX() == gainLabel.getX() && label.getBounds().getCentreY() == slider.getBounds().getCentreY() &&
               label.getHeight() == trackCaptionRowHeight && label.getFont().getHeight() == trackCaptionFontSize &&
               slider.getX() == gain.getX() && slider.getWidth() == gain.getWidth();
    };
    const int priorCaption = index < 0 ? compressionLabel.getBounds().getCentreY() : inputLabel.getBounds().getCentreY();
    if (insertPanel && insertPanel->isVisible() &&
        insertPanel->getY() + insertPanel->add.getBounds().getCentreY() - priorCaption != 24) return false;
    return aligned(toneLabel, tone) && aligned(reverbLabel, reverb) && aligned(compressionLabel, compression) &&
           compressionLabel.getText() == "Comp." && tone.getBounds().getCentreY() == gaugeBounds().getBottom() + 18 &&
           reverb.getY() - tone.getY() == 24 && compression.getY() - reverb.getY() == 24 &&
           pan.getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag && gain.getTextBoxPosition() == juce::Slider::NoTextBox;
}
}

namespace studio::app
{
bool testLargeTrackHeaders(int width)
{
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_OVERVIEW_SCREENSHOT", {});
    const auto capture = [&](juce::Component& component, const juce::String& prefix) {
        if (!juce::File::isAbsolutePath(path)) return true;
        const auto file = juce::File(path).getSiblingFile(prefix + "-" + juce::String(width) + "-" +
                                                          juce::String(component.getHeight()) + ".png");
        auto output = file.createOutputStream();
        return output && output->setPosition(0) && output->truncate().wasOk() &&
               juce::PNGImageFormat().writeImageToStream(component.createComponentSnapshot(component.getLocalBounds()), *output);
    };
    if (restoredTrackHeight(50, false) != 70 || restoredTrackHeight(86, false) != 94 ||
        restoredTrackHeight(62, false) != 70 || restoredTrackHeight(92, false) != 94 ||
        restoredTrackHeight(195, false, true) != 219 || restoredTrackHeight(224, false) != 243 ||
        restoredTrackHeight(214, false, true) != 219 || restoredTrackHeight(238, false) != 243 ||
        restoredTrackHeight(218, false, true) != 219 || restoredTrackHeight(242, false) != 243 ||
        restoredTrackHeight(153, false) != 153) return false;
    Track track;
    track.name = "Back Guitar";
    track.badge = TrackBadge::waveform;
    for (const bool master : {false, true})
    {
        TrackHeader row(master ? -1 : 0);
        row.setVisible(true);
        if (master) row.updateMaster(track, false);
        else row.update(track, false, false, false);
        for (const int height : {compactTrackHeight, collapsedTrackHeight, defaultExpandedTrackHeight})
        {
            row.setSize(width, height);
            row.showLevels({{}, master});
            if (height == defaultExpandedTrackHeight)
            {
                auto* rack = row.inserts();
                if (!rack || !rack->isVisible() || width - rack->getRight() != 13 ||
                    height - rack->getBottom() != 13 ||
                    rack->add.getBounds() != juce::Rectangle<int>(rack->getWidth() - 20, 0, 20, 20) ||
                    rack->getComponentAt(rack->getWidth() - 1, 10) != &rack->add ||
                    rack->list.getHeight() < rack->list.getRowHeight() ||
                    rack->list.getY() != rack->add.getBottom() + 3 || rack->list.getRowHeight() != 21 ||
                    rack->list.getBounds().expanded(1).getBottomRight() !=
                        rack->getLocalBounds().getBottomRight())
                {
                    std::fprintf(stderr, "Insert bounds failed at width %d, master %d.\n", width, master);
                    return false;
                }
            }
            if (!(master ? row.hasMasterLayout() : row.hasHeaderLayout()) ||
                (height == defaultExpandedTrackHeight && (!row.hasExpandedControls() || !row.hasAlignedFxSliders())) ||
                !capture(row, master ? "large-master" : "large-track"))
            {
                std::fprintf(stderr, "Large header failed: %d x %d, master %d.\n", width, height, master);
                return false;
            }
            // A centred pan leaves both arcs neutral and the ring uniform.
            const auto grip = row.createComponentSnapshot({width / 2, master ? 0 : height - 8, 1, 8});
            const int gap = height == compactTrackHeight ? 1 : 2;
            for (int y = 1; y <= gap + 3; ++y)
                if ((grip.getPixelAt(0, master ? y : 7 - y) == grid.brighter(0.24f)) != (y > gap && y <= gap + 2))
                    return false;
            const auto dial = row.createComponentSnapshot({width - 49, 13, 36, 36});
            const auto blue = [](juce::Colour c) { return int(c.getBlue()) - int(c.getRed()); };
            if (blue(dial.getPixelAt(3, 17)) > 35 || blue(dial.getPixelAt(32, 17)) > 35 ||
                std::abs(int(dial.getPixelAt(0, 17).getRed()) - int(dial.getPixelAt(35, 17).getRed())) > 5)
                return false;
            const auto* gain = findSlider(row, master ? "Master gain" : "Gain");
            if (!gain) return false;
            const auto oldGain = gain->getBounds();
            row.setSmallTrackIcon(true);
            if (row.trackIconBounds() != juce::Rectangle<int>(13, 13, 24, 24) ||
                gain->getBounds() != oldGain.translated(-12, 0).withRight(oldGain.getRight()) ||
                !capture(row, master ? "small-master" : "small-track")) return false;
            row.setSmallTrackIcon(false);
        }
        row.showLevels({{}, !master});
        if (!row.hasAlignedFxSliders()) return false;
        for (const bool small : {false, true})
        {
            row.setSmallTrackIcon(small);
            row.setSize(width, compactTrackHeight);
            const auto* gain = findSlider(row, master ? "Master gain" : "Gain");
            if (!gain) return false;
            const auto expected = gain->getBounds();
            row.setSize(width, superCompactTrackHeight);
            const auto checkGain = [&](const char* prefix) {
                return row.hasSuperCompactLayout() && gain->getX() == expected.getX() &&
                       gain->getRight() == expected.getRight() && capture(row, prefix);
            };
            if (!checkGain(master ? "super-master" : "super-track")) return false;
            const auto label = row.createComponentSnapshot({0, 1, 20, row.getHeight() - 2});
            int firstLetter = label.getWidth();
            for (int y = 0; y < label.getHeight(); ++y)
                for (int x = 1; x < firstLetter; ++x)
                    if (label.getPixelAt(x, y) != label.getPixelAt(1, y)) firstLetter = x;
            if (firstLetter != 13)
            {
                std::fprintf(stderr, "Minimized name x=%d, small=%d, master=%d.\n", firstLetter, small, master);
                return false;
            }
            if (!master)
            {
                auto midi = track;
                midi.isMidi = true;
                midi.name = "Electric Piano";
                row.update(midi, false, false, false);
                if (!checkGain(small ? "super-midi-small" : "super-midi")) return false;
                for (const auto height : {compactTrackHeight, collapsedTrackHeight, defaultExpandedTrackHeight})
                {
                    row.setSize(width, height);
                    const auto caption = [&]() -> juce::Label* {
                        for (auto* child : row.getChildren())
                            if (auto* label = dynamic_cast<juce::Label*>(child);
                                label && label->isVisible() && label->getText() == tr("Gain"))
                                return label;
                        return nullptr;
                    }();
                    if (!caption || !gain->isVisible() || !gain->isEnabled() ||
                        !row.getLocalBounds().contains(caption->getBounds()) ||
                        !row.getLocalBounds().contains(gain->getBounds()) ||
                        row.getComponentAt(gain->getBounds().getCentre()) != gain ||
                        gain->getX() != expected.getX() || gain->getRight() != expected.getRight() ||
                        !capture(row, small ? "midi-small" : "midi-large"))
                        return false;
                }
                row.update(track, false, false, false);
            }
        }
    }
    AnalysisLaneHeader analysis;
    analysis.setVisible(true);
    analysis.setSize(width, AnalysisPanelLayout::minimumHeight);
    if (analysis.hide.getBounds() != juce::Rectangle<int>(width - 33, 13, 20, 20) ||
        analysis.reset.getBounds() != analysis.hide.getBounds().translated(-21, 0) ||
        analysis.off.getY() - analysis.hide.getBottom() != 12 ||
        analysis.off.getWidth() != 20 || analysis.off.getHeight() != 20) return false;
    auto previous = analysis.off.getBounds();
    for (int i = 0; i < AnalysisLane::modeCount; ++i)
    {
        const auto* mode = analysis.findChildWithID("analysis-mode-" + juce::String(i));
        if (!mode || mode->getWidth() != 20 || mode->getHeight() != 20 ||
            mode->getBottom() > analysis.grip.getY()) return false;
        if (previous.getY() == mode->getY())
        {
            if (mode->getX() - previous.getRight() != 1) return false;
        }
        else if (mode->getY() - previous.getBottom() != 1 || width - previous.getRight() != 13) return false;
        previous = mode->getBounds();
    }
    return capture(analysis, "large-analysis");
}

bool testSmallCompactHeader(int width)
{
    Track track;
    track.name = "Back Guitar";
    track.badge = TrackBadge::waveform;
    track.mix.gain = 1.0f;
    TrackHeader header(0);
    header.setVisible(true);
    header.setSize(width, compactTrackHeight);
    header.update(track, false, false, false);
    const auto largeBadge = header.trackIconBounds();
    header.setSmallTrackIcon(true);
    header.setSize(width, compactTrackHeight);
    const auto* title = findSettingsControl<juce::Label>(header, "Track name");
    const auto* gain = findSlider(header, "Gain");
    const auto* pan = findSlider(header, "Pan");
    if (!title || !pan || !gain || header.getHeight() != 70 ||
        header.trackIconBounds() != juce::Rectangle<int>(13, 13, 24, 24) ||
        pan->getBounds() != juce::Rectangle<int>(width - 49, 13, 36, 36) ||
        gain->getY() != 42 || gain->getBottom() - 3 != header.getHeight() - 13 ||
        gain->getRight() > pan->getX()) return false;

    std::vector<int> positions;
    for (auto* child : header.getChildren())
        if (auto* action = dynamic_cast<TrackIcon*>(child); action && action->isVisible())
        {
            if (action->getWidth() != 20 || action->getHeight() != 20 || action->getY() != 13 ||
                title->getBounds().getCentreY() != action->getBounds().getCentreY() ||
                gain->getY() + 3 - action->getBottom() != 12 ||
                header.getComponentAt(action->getBounds().getCentre()) != action) return false;
            positions.push_back(action->getX());
        }
    std::sort(positions.begin(), positions.end());
    if (positions.size() != 7 || pan->getX() - positions.back() - 20 != 12) return false;
    for (size_t i = 1; i < positions.size(); ++i)
        if (positions[i] - positions[i - 1] != 21) return false;

    const auto image = header.createComponentSnapshot(header.getLocalBounds());
    const auto fill = image.getPixelAt(39, 17);
    juce::Rectangle<int> letters;
    for (int y = title->getY(); y < title->getBottom(); ++y)
        for (int x = header.trackIconBounds().getRight(); x < title->getRight(); ++x)
            if (image.getPixelAt(x, y) != fill)
                letters = letters.getUnion({x, y, 1, 1});
    if (letters.getX() - header.trackIconBounds().getRight() != 12 ||
        std::abs(letters.getCentreY() - title->getBounds().getCentreY()) > 1) return false;

    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_OVERVIEW_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(path))
    {
        const auto capture = juce::File(path).getSiblingFile("compact-header-" + juce::String(width) + ".png");
        auto output = capture.createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(image, *output))
            return false;
    }

    header.setSize(width, collapsedTrackHeight);
    if (header.trackIconBounds() != juce::Rectangle<int>(13, 13, 24, 24)) return false;
    header.setSmallTrackIcon(false);
    header.setSize(width, compactTrackHeight);
    return header.getHeight() == 70 && header.trackIconBounds() == largeBadge && header.hasHeaderLayout();
}

bool Editor::testArrangerTrackHeaders()
{
    auto& first = *trackHeaders[0];
    TrackIcon* monitorButton = nullptr;
    for (auto* child : first.getChildren())
        if (auto* button = dynamic_cast<TrackIcon*>(child); button && button->getTitle() == "Monitor when armed")
            monitorButton = button;
    if (!monitorButton || !monitorButton->isVisible() || !monitorButton->isEnabled() || monitorButton->getTooltip().isEmpty())
        return false;
    const auto recordingTrack = session.arrangement().tracks.front();
    const auto wasArmed = armed.contains(recordingTrack.id);
    monitorButton->onClick();
    if (session.arrangement().tracks.front().monitor == recordingTrack.monitor ||
        monitorButton->getToggleState() == recordingTrack.monitor || armed.contains(recordingTrack.id) != wasArmed)
        return false;
    monitorButton->onClick();
    if (session.arrangement().tracks.front().monitor != recordingTrack.monitor)
        return false;
    selectTrack(0);
    const auto* standardGain = findSlider(first, "Gain");
    if (!standardGain) return false;
   #if JUCE_WINDOWS
    const auto clickCaption = [&](TrackHeader& header, int modifier) {
        const auto* fader = findSlider(header, "Gain");
        if (!fader) return false;
        const juce::Point<int> point(fader->getX() - 6, fader->getBounds().getCentreY() + 4);
        auto* hit = header.getComponentAt(point);
        if (hit != &header || header.getComponentAt(fader->getBounds().getCentre()) != fader) return false;
        const auto when = juce::Time::getCurrentTime();
        const juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(), point.toFloat(),
            juce::ModifierKeys(modifier), 0, 0, 0, 0, 0, hit, hit, when, point.toFloat(), when, 1, false);
        hit->mouseDown(event);
        hit->mouseUp(event);
        if (modifier != juce::ModifierKeys::rightButtonModifier) return true;
        if (!juce::Component::getCurrentlyModalComponent()) return false;
        juce::PopupMenu::dismissAllActiveMenus();
        return dispatchWindowMessagesUntil([] { return !juce::Component::getCurrentlyModalComponent(); });
    };
    selectTrack(1);
    if (!clickCaption(first, juce::ModifierKeys::leftButtonModifier) || timeline.selectedTrack != 0 ||
        !clickCaption(*trackHeaders[1], juce::ModifierKeys::rightButtonModifier) || timeline.selectedTrack != 1 ||
        !clickCaption(first, juce::ModifierKeys::rightButtonModifier) || timeline.selectedTrack != 0)
    {
        std::fprintf(stderr, "Gain caption selection / inactive track popup failed.\n");
        return false;
    }
   #endif
    first.showLevels({{0.0f, 0.0f}, false});
    const juce::Rectangle<int> standardRailSample(standardGain->getX() + faderInset + 6,
                                                  standardGain->getBounds().getCentreY(), 1, 1);
    const auto standardRail = first.createComponentSnapshot(standardRailSample).getPixelAt(0, 0);
    runCommand(trackSuperCompact);
    if (first.getHeight() != superCompactTrackHeight || !first.hasSuperCompactLayout() || !checkedCommand(trackSuperCompact) ||
        checkedCommand(trackCompact) || timeline.trackHeight(1) != collapsedTrackHeight) return false;
    const auto edge = first.createComponentSnapshot({0, first.getHeight() / 2, 5, 1});
    if (edge.getPixelAt(0, 0) != grid) return false;
    // Selection now paints beneath the controls in TrackHeader itself.
    // The first column is the frame. A second inner stripe must never appear.
    const auto selectedFill = panel.overlaidWith(sidebar::selectionOverlay());
    for (int x = 1; x < edge.getWidth(); ++x)
        if (edge.getPixelAt(x, 0) != selectedFill)
        {
            std::fprintf(stderr, "Unexpected selected header fill at x=%d.\n", x);
            return false;
        }
    {
        const auto previousWidth = first.getWidth();
        const auto height = first.getHeight();
        const juce::ScopeGuard restoreWidth{[&] { first.setSize(previousWidth, height); }};
        first.setSize(AppPreferences::minimumTrackSidebarWidth, height);
        const auto* name = findSettingsControl<juce::Label>(first, "Track name");
        const auto* gain = findSlider(first, "Gain");
        const auto* pan = findSlider(first, "Pan");
        if (!name || !gain || !pan || gain->getX() != trackLaneTitleX(false) + channelLabelWidth ||
            pan->getBounds().getCentreX() != first.getWidth() - leftPanelPadding - trackBadgeSize / 2 ||
            gain->getX() <= name->getRight() || gain->getRight() > pan->getX()) return false;
    }
    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_TRACK_HEADER_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(screenshot))
    {
        auto output = juce::File(screenshot).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(first.createComponentSnapshot(first.getLocalBounds()), *output))
            return false;
    }
    auto* superGain = findSlider(first, "Gain");
    auto* superPan = findSlider(first, "Pan");
    if (!superPan) superPan = findSlider(first, "Balance");
    if (!superGain || !superPan || superPan->getTooltip().isEmpty()) return false;
    const auto originalMix = session.arrangement().tracks.front().mix;
    const auto targetDb = superGain->getValue() > -9 ? -12.0f : -6.0f;
    const auto targetPan = superPan->getValue() > 0 ? -35.0f : 35.0f;
    superGain->setValue(targetDb, juce::sendNotificationSync);
    superPan->setValue(targetPan, juce::sendNotificationSync);
    const auto updatedMix = session.arrangement().tracks.front().mix;
    if (std::abs(updatedMix.gain - juce::Decibels::decibelsToGain(targetDb)) > 1.0e-6f ||
        std::abs(updatedMix.pan - targetPan / 100.0f) > 1.0e-6f || !session.undo() || !session.undo()) return false;
    const auto restoredMix = session.arrangement().tracks.front().mix;
    if (restoredMix.gain != originalMix.gain || restoredMix.pan != originalMix.pan) return false;
    refreshDirty();
    updateControls();
    const juce::Rectangle<int> meterSample(superGain->getX() + faderInset + 6,
                                           superGain->getBounds().getCentreY(), 1, 1);
    first.showLevels({{0.0f, 0.0f}, false});
    const auto meterUnlit = first.createComponentSnapshot(meterSample).getPixelAt(0, 0);
    if (meterUnlit != standardRail) return false;
    first.showLevels({{1.0f, 0.0f}, false});
    if (first.createComponentSnapshot(meterSample).getPixelAt(0, 0) == meterUnlit) return false;
    first.showLevels(session.meters().tracks.front());
    const auto superGainBounds = superGain->getBounds();
    auto* titleLabel = findSettingsControl<juce::Label>(first, "Track name");
    if (!titleLabel) return false;
    const auto titleTime = juce::Time::getCurrentTime();
    const auto doubleClickHeaderAt = [&](juce::Point<int> location) {
        const auto point = location.toFloat();
        first.mouseDoubleClick(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &first, &first,
            titleTime, point, titleTime, 2, false));
    };
    const auto originalName = session.arrangement().tracks.front().name;
    doubleClickHeaderAt({titleLabel->getBounds().getCentreX(), 1});
    if (first.getHeight() != compactTrackHeight || titleLabel->getCurrentTextEditor() ||
        first.visibleExtraRows() != 0 || !first.hasHeaderLayout() || !checkedCommand(trackCompact) ||
        timeline.trackHeight(1) != collapsedTrackHeight) return false;
    const auto* compactGain = findSlider(first, "Gain");
    if (!compactGain || compactGain->getX() != superGainBounds.getX() || compactGain->getWidth() != superGainBounds.getWidth() ||
        compactGain->getRight() != first.getWidth() - 54) return false;
    const juce::Rectangle<int> sample(compactGain->getX() + faderInset + 6, compactGain->getBounds().getCentreY(), 1, 1);
    const auto unlit = first.createComponentSnapshot(sample).getPixelAt(0, 0);
    first.showLevels({{1.0f, 0.0f}, false});
    if (first.createComponentSnapshot(sample).getPixelAt(0, 0) == unlit) return false;
    first.showLevels(session.meters().tracks.front());
    doubleClickHeaderAt(titleLabel->getBounds().getCentre());
    if (first.getHeight() != collapsedTrackHeight || titleLabel->getCurrentTextEditor()) return false;
    const auto largeIcon = first.trackIconBounds();
    const auto largeName = titleLabel->getX();
    runCommand(viewSmallTrackIcons);
    if (!checkedCommand(viewSmallTrackIcons) || !preferences.read().settings.smallTrackIcons ||
        first.trackIconBounds() != juce::Rectangle<int>(13, 13, 24, 24) ||
        titleLabel->getX() - first.trackIconBounds().getRight() != 11 || titleLabel->getBounds().getCentreY() != 23) return false;
    runCommand(viewSmallTrackIcons);
    if (first.trackIconBounds() != largeIcon || titleLabel->getX() != largeName) return false;
    doubleClickHeaderAt(titleLabel->getBounds().getCentre());
    auto* titleEditor = titleLabel->getCurrentTextEditor();
    if (!titleEditor || titleEditor->getHighlightedText() != originalName) return false;
    titleEditor->setText("Edited from header");
    const auto renameScreenshot = juce::SystemStats::getEnvironmentVariable("UDAW_TRACK_RENAME_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(renameScreenshot))
    {
        const juce::File file(renameScreenshot);
        if (file.getParentDirectory().createDirectory().failed()) return false;
        auto output = file.createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(first.createComponentSnapshot(first.getLocalBounds(), true, 2.f), *output))
            return false;
    }
    first.finishRename();
    if (session.arrangement().tracks.front().name != "Edited from header") return false;
    doubleClickHeaderAt(titleLabel->getBounds().getCentre());
    titleEditor = titleLabel->getCurrentTextEditor();
    if (!titleEditor) return false;
    titleEditor->setText("Discarded");
    titleLabel->hideEditor(true);
    if (session.arrangement().tracks.front().name != "Edited from header" || !session.undo() ||
        session.arrangement().tracks.front().name != originalName) return false;
    refreshDirty();
    updateControls();
    doubleClickHeaderAt(titleLabel->getBounds().getCentre());
    titleEditor = titleLabel->getCurrentTextEditor();
    if (!titleEditor) return false;
    titleEditor->setText("Pending before header reuse");
    const auto renameProject = session.arrangement();
    const auto& otherTrack = renameProject.tracks[1];
    first.update(otherTrack, false, false, false);
    session.renameTrack(0, "Stale row", otherTrack.id);
    if (titleLabel->getCurrentTextEditor() || titleLabel->getText() != otherTrack.name ||
        session.arrangement().revision != renameProject.revision)
        return false;
    updateControls();
    runCommand(trackNormal);
    if (!checkedCommand(trackNormal))
        return false;
    const auto now = juce::Time::getCurrentTime();
    const juce::Point<float> point(2, 24);
    const juce::MouseEvent doubleClick(juce::Desktop::getInstance().getMainMouseSource(), point,
        juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &first, &first, now, point, now, 2, false);
    if (first.getWidth() != headers.getWidth() || first.getHeight() != collapsedTrackHeight ||
        first.getComponentAt(point.toInt()) != &first)
        return false;
    first.mouseDoubleClick(doubleClick);
    if (!first.hasExpandedControls() || !first.hasAlignedFxSliders() || !first.hasHeaderLayout() || !first.hasAlignedInput("None") ||
        trackHeaders[1]->hasExpandedControls())
        return false;
    auto* insertPanel = first.inserts();
    if (!insertPanel || !insertPanel->isVisible() || !insertPanel->add.isEnabled() || !testInlineInserts(*insertPanel))
        return false;
    const auto expandedHeight = first.getHeight();
    first.setSize(first.getWidth(), minimumInsertRackTrackHeight);
    const auto rackFits = insertPanel->list.getHeight() >= insertPanel->list.getRowHeight();
    first.setSize(first.getWidth(), expandedHeight);
    if (!rackFits || restoredTrackHeight(minimumExpandedTrackHeight, false) != minimumInsertRackTrackHeight)
        return false;
    runCommand(trackExpand);
    if (!checkedCommand(trackExpand) || first.getHeight() != defaultExpandedTrackHeight)
        return false;
    auto assigned = session.arrangement().tracks.front();
    assigned.inputDevice = "USB interface";
    assigned.inputChannel = 1;
    first.update(assigned, false, false, false);
    if (!first.hasAlignedInput("USB interface  /  Ch 2"))
        return false;
    updateControls();
    for (int i = 1; i < 5; ++i)
        setTrackViewHeight(i, timeline.expandedHeight);
    if (!trackHeaders[1]->hasExpandedControls() || timeline.trackAt(timeline.trackTop(2) - 1) != 1)
        return false;
    first.mouseDoubleClick(doubleClick);
    if (trackHeaders[0]->hasExpandedControls() || !trackHeaders[1]->hasExpandedControls() || insertPanel->isVisible() ||
        timeline.trackTop(1) != collapsedTrackHeight)
        return false;
    for (const auto height : {compactTrackHeight, superCompactTrackHeight, compactTrackHeight,
                             collapsedTrackHeight, defaultExpandedTrackHeight, collapsedTrackHeight})
    {
        first.mouseDoubleClick(doubleClick);
        if (first.getHeight() != height || timeline.trackTop(1) != height ||
            (height == superCompactTrackHeight ? !first.hasSuperCompactLayout() : !first.hasHeaderLayout()))
            return false;
    }
    auto* resizeGrip = dynamic_cast<TrackResizeGrip*>(first.getComponentAt(first.getWidth() / 2, first.getHeight() - 3));
    if (resizeGrip == nullptr)
        return false;
    const auto gripStart = resizeGrip->localPointToGlobal(juce::Point<int>(10, 3));
    const auto gripEvent = [&](int delta, bool dragged) {
        const auto local = resizeGrip->getLocalPoint(nullptr, gripStart.withY(gripStart.y + delta)).toFloat();
        const auto start = resizeGrip->getLocalPoint(nullptr, gripStart).toFloat();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), local,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, resizeGrip, resizeGrip, now, start, now, 1, dragged);
    };
    resizeGrip->mouseDown(gripEvent(0, false));
    resizeGrip->mouseDrag(gripEvent(compactTrackHeight - collapsedTrackHeight - 10, true));
    if (first.getHeight() != compactTrackHeight || !first.hasHeaderLayout() || !checkedCommand(trackCompact))
        return false;
    resizeGrip->mouseDrag(gripEvent(-4, true));
    if (first.getHeight() != collapsedTrackHeight - 4 || !first.hasHeaderLayout() ||
        compactGain->getY() != 42)
        return false;
    int visibleRows = 0;
    first.showLevels({{}, false});
    // The 12 px meter and three 10 px handles retain the same padding in mono and stereo.
    constexpr std::array thresholds {121, 145, 169, 193};
    for (const auto threshold : thresholds)
    {
        resizeGrip->mouseDrag(gripEvent(threshold - collapsedTrackHeight - 1, true));
        if (first.getHeight() != threshold - 1 || first.visibleExtraRows() != visibleRows)
            return false;
        resizeGrip->mouseDrag(gripEvent(threshold - collapsedTrackHeight, true));
        if (first.getHeight() != threshold || first.visibleExtraRows() != ++visibleRows)
            return false;
    }
    resizeGrip->mouseDrag(gripEvent(thresholds[1] - collapsedTrackHeight, true));
    if (first.visibleExtraRows() != 2)
        return false;
    resizeGrip->mouseDrag(gripEvent(0, true));
    resizeGrip->mouseUp(gripEvent(0, true));
    if (first.getHeight() != collapsedTrackHeight || first.hasExpandedControls())
        return false;
    const auto original = session.arrangement().tracks.front().id;
    viewport.setViewPosition(viewport.getViewPositionX(), 0);
    const juce::Point<float> dragStart(44, 43);
    const juce::Point<float> dragEnd(29, static_cast<float>(timeline.trackTop(1) + timeline.trackHeight(1) * 3 / 4));
    const auto dragEvent = [&](juce::Point<float> at, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &first, &first, now, dragStart, now, 1, dragged);
    };
    first.mouseDown(dragEvent(dragStart, false));
    first.mouseDrag(dragEvent(dragEnd, true));
    if (!trackLaneDrag || !trackLaneDrag->drop || trackLaneDrag->drop->y != timeline.trackTop(2) ||
        session.arrangement().tracks.front().id != original)
        return false;
    const auto lineY = headers.getY() + trackLaneDrag->drop->y - viewport.getViewPositionY();
    const auto insertion = createComponentSnapshot({viewport.getBounds().getCentreX(), lineY - 3, 1, 6});
    for (int y = 0; y < 6; ++y)
        if ((insertion.getPixelAt(0, y) == accent) != (y >= 1 && y <= 4)) return false;
    if (!trackLaneDrag->preview.isValid()) return false;
    if (juce::File::isAbsolutePath(screenshot))
    {
        auto output = juce::File(screenshot).getSiblingFile("drag-reorder.png").createOutputStream();
        auto bounds = laneDropArea().withLeft(0);
        bounds.setHeight(std::min(bounds.getHeight(), lineY - bounds.getY() + 48));
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(bounds), *output)) return false;
    }
    const auto trackCheckFailed = [](int line) {
        std::fprintf(stderr, "Track settings and reorder check failed at ArrangerTrackHeaderTests.cpp:%d.\n", line);
        return false;
    };
    first.mouseUp(dragEvent(dragEnd, true));
    if (trackLaneDrag) return trackCheckFailed(__LINE__);
    if (timeline.selectedTrack != 1 || timeline.isExpanded(1) || !timeline.isExpanded(0) ||
        session.arrangement().tracks[1].id != original)
        return trackCheckFailed(__LINE__);
    stepHistory(false);
    if (timeline.selectedTrack != 0 || timeline.isExpanded(0) || !timeline.isExpanded(1) ||
        session.arrangement().tracks.front().id != original)
        return trackCheckFailed(__LINE__);
    runCommand(trackRemove);
    if (trackHeaders.size() != 4 || session.arrangement().tracks.front().id == original)
        return trackCheckFailed(__LINE__);
    stepHistory(false);
    if (trackHeaders.size() != 5 || session.arrangement().tracks.front().id != original)
        return trackCheckFailed(__LINE__);
    runCommand(trackAdd);
    if (trackHeaders.size() != 6 || timeline.selectedTrack != 5)
        return trackCheckFailed(__LINE__);
    stepHistory(false);
    if (trackHeaders.size() != 5)
        return trackCheckFailed(__LINE__);
    const auto startingScale = timeline.pixelsPerSecond;
    for (int i = 0; i < 25; ++i) zoomOut.onClick();
    if (timeline.pixelsPerSecond != 6.25 || std::abs(timeline.timeAt(2662) - 425.92) > 1.e-6)
        return trackCheckFailed(__LINE__);
    timeline.pixelsPerSecond = bar.scale = startingScale;
    fitTimeline();
    zoomIn.onClick();
    if (timeline.pixelsPerSecond <= startingScale)
        return trackCheckFailed(__LINE__);
    zoomOut.onClick();
    if (std::abs(timeline.pixelsPerSecond - startingScale) > 1.0e-6)
        return trackCheckFailed(__LINE__);
    zoomIn.onClick();
    session.seek(9);
    fitTimeline();
    followPlayhead();
    viewport.setViewPosition(viewport.getViewPositionX(), 78);
    const auto view = viewport.getViewPosition();
    const auto beforeSettings = session.revision();
    selectTrack(1);
    runCommand(trackSettings);
    if (settingsWindow == nullptr || dynamic_cast<TrackSettings*>(settingsWindow->getContentComponent()) == nullptr)
        return trackCheckFailed(__LINE__);
    auto* form = settingsWindow->getContentComponent();
    auto* strip = findSettingsControl<TrackHeader>(*form);
    if (!testChannelSettingsLayout(*form, true))
        return trackCheckFailed(__LINE__);
    if (strip == nullptr || !strip->hasExpandedControls())
        return trackCheckFailed(__LINE__);
    auto* trackDynamics = findSettingsControl<TrackIcon>(*strip, "Dynamics");
    if (!trackDynamics || !trackDynamics->isVisible() || !trackDynamics->isEnabled()) return trackCheckFailed(__LINE__);
    trackDynamics->onClick();
    auto* trackDynamicsDialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* trackDynamicsForm = trackDynamicsDialog ? dynamic_cast<DynamicsView*>(trackDynamicsDialog->getContentComponent()) : nullptr;
    if (!trackDynamicsForm) return trackCheckFailed(__LINE__);
    const auto* trackCompressor = findSettingsControl<juce::TextButton>(*trackDynamicsForm, "Compressor");
    const auto compressorAvailable = trackCompressor && trackCompressor->isVisible() && trackCompressor->isEnabled();
    trackDynamicsDialog->closeButtonPressed();
    if (!compressorAvailable) return trackCheckFailed(__LINE__);
    TrackIcon* settingsEq = nullptr;
    TrackIcon* settingsArm = nullptr;
    TrackIcon* settingsMonitor = nullptr;
    for (auto* component : strip->getChildren())
    {
        if (auto* slider = dynamic_cast<juce::Slider*>(component); slider != nullptr && slider->getTitle() == "Pan")
            slider->setValue(25, juce::sendNotificationSync);
        if (auto* button = dynamic_cast<TrackIcon*>(component); button != nullptr && button->getTitle() == "Record arm")
            settingsArm = button;
        if (auto* button = dynamic_cast<TrackIcon*>(component); button && button->getTitle() == "Monitor when armed")
            settingsMonitor = button;
        if (auto* button = dynamic_cast<TrackIcon*>(component); button && button->getTitle() == "Graphic EQ")
            settingsEq = button;
    }
    if (session.arrangement().tracks[1].mix.pan != 0.25f || !armed.empty())
        return trackCheckFailed(__LINE__);
    if (!settingsEq || !settingsEq->isVisible() || !settingsArm || settingsArm->isEnabled())
        return trackCheckFailed(__LINE__);
    if (!settingsMonitor || !settingsMonitor->isVisible() || !settingsMonitor->isEnabled() ||
        settingsMonitor->getX() != settingsArm->getRight() + channelButtonGap)
        return trackCheckFailed(__LINE__);
    const auto previousMonitor = settingsMonitor->getToggleState();
    settingsMonitor->onClick();
    if (settingsMonitor->getToggleState() == previousMonitor || session.arrangement().tracks[1].monitor == previousMonitor)
        return trackCheckFailed(__LINE__);
    settingsEq->onClick();
    auto* eqDialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* eqPanel = eqDialog ? dynamic_cast<EqualizerView*>(eqDialog->getContentComponent()) : nullptr;
    if (!eqPanel)
        return trackCheckFailed(__LINE__);
    TrackIcon* useEq = nullptr;
    TrackIcon* bassBoost = nullptr;
    for (auto* component : eqPanel->getChildren())
        if (auto* button = dynamic_cast<TrackIcon*>(component))
        {
            if (button->getTitle() == "Use EQ") useEq = button;
            if (button->getTitle() == "Bass Boost") bassBoost = button;
        }
    if (!useEq || !bassBoost)
        return trackCheckFailed(__LINE__);
    useEq->setToggleState(true, juce::dontSendNotification);
    useEq->onClick();
    bassBoost->onClick();
    eqDialog->exitModalState(0);
    if (!session.arrangement().tracks[1].mix.graphicEq.enabled)
        return trackCheckFailed(__LINE__);
    auto* settingsTabs = findSettingsControl<juce::TabbedComponent>(*form);
    if (!settingsTabs) return trackCheckFailed(__LINE__);
    settingsTabs->setCurrentTabIndex(settingsTabs->getTabNames().indexOf("Recording Input"));
    auto* mode = findSettingsControl<juce::ComboBox>(*form, "Recording mode");
    if (!mode || !mode->isVisible() || mode->getText() != "Mono")
        return trackCheckFailed(__LINE__);
    mode->setSelectedId(2, juce::sendNotificationSync);
    if (!session.arrangement().tracks[1].stereoInput || session.revision() != beforeSettings)
        return trackCheckFailed(__LINE__);
    for (auto* component : form->getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*>(component); button != nullptr && button->getButtonText() == "OK")
        {
            button->onClick();
            break;
        }
    const auto edited = session.arrangement().tracks[1];
    if (edited.mix.pan != 0.25f || armed.contains(edited.id) || edited.monitor == previousMonitor ||
        !edited.stereoInput || edited.inputDevice.isNotEmpty() ||
        !edited.mix.graphicEq.enabled || edited.mix.graphicEq.gains.front() != 4)
        return trackCheckFailed(__LINE__);
    auto inputFixture = edited;
    inputFixture.plugins.resize(PluginRuntime::maxSlots, {"Effect", "<PLUGIN/>", {}, {}, false});
    TrackSettings inputForm(pluginCatalog, 0, inputFixture, false, {{"Fixture", "Fixture", {"Left", "Right", "Aux"}, {}, {}},
                                                     {"Mono fixture", "Mono fixture", {"Mic"}, {}, {}}},
                            session.sampleRate(), mixerView.channelStripHeight());
    inputForm.setSize(inputForm.getWidth(), 400);
    // The preceding edit enabled Graphic EQ, which takes over from Tone.
    const auto* disabledTone = findSettingsControl<juce::Slider>(inputForm, "Tone");
    if (!disabledTone || disabledTone->isEnabled() || disabledTone->getWantsKeyboardFocus())
        return trackCheckFailed(__LINE__);
    auto* generalScroll = findSettingsControl<juce::Viewport>(inputForm);
    if (!generalScroll || !generalScroll->getVerticalScrollBar().isVisible() || !testChannelSettingsLayout(inputForm, true))
        return trackCheckFailed(__LINE__);
    auto* compactTabs = findSettingsControl<juce::TabbedComponent>(inputForm);
    compactTabs->setCurrentTabIndex(compactTabs->getTabNames().indexOf("Inserts"));
    auto* compactRack = findSettingsControl<InsertList>(*compactTabs);
    if (!compactRack || !compactRack->getViewport()->getVerticalScrollBar().isVisible())
        return trackCheckFailed(__LINE__);
    compactRack->scrollToEnsureRowIsOnscreen(PluginRuntime::maxSlots - 1);
    if (compactRack->getViewport()->getViewPositionY() == 0)
        return trackCheckFailed(__LINE__);
    const auto* inputArm = findSettingsControl<juce::Button>(*compactTabs->getTabContentComponent(0), "Record arm");
    compactTabs->setCurrentTabIndex(compactTabs->getTabNames().indexOf("Recording Input"));
    mode = findSettingsControl<juce::ComboBox>(inputForm, "Recording mode");
    auto* inputDevice = findSettingsControl<juce::ComboBox>(inputForm, "Input device");
    auto* inputChannel = findSettingsControl<juce::ComboBox>(inputForm, "Stereo input");
    if (!mode || !inputDevice || !inputChannel || !inputArm || inputArm->isEnabled() || mode->getText() != "Stereo")
        return trackCheckFailed(__LINE__);
    Track inputPreview;
    inputForm.editSettings = [&](const Track& track, bool, Session::AutoLooperOptions, bool, std::span<const PluginHistoryEdit>) {
        inputPreview = track;
        return juce::String{};
    };
    inputDevice->setSelectedId(2, juce::sendNotificationSync);
    if (inputChannel->getNumItems() != 5 || !inputChannel->getText().startsWith("Stereo 1 + 2") ||
        !inputArm->isEnabled() || !inputArm->getWantsKeyboardFocus())
        return trackCheckFailed(__LINE__);
    inputChannel->setSelectedItemIndex(4, juce::sendNotificationSync);
    if (inputChannel->getText() != "Duplicate Aux (L + R)" || !inputPreview.stereoInput ||
        !inputPreview.duplicateInput || inputPreview.inputChannel != 2)
        return trackCheckFailed(__LINE__);
    mode->setSelectedId(1, juce::sendNotificationSync);
    if (inputChannel->getNumItems() != 3 || inputChannel->getText() != "Aux" || inputPreview.stereoInput || inputPreview.duplicateInput)
        return trackCheckFailed(__LINE__);
    inputDevice->setSelectedId(3, juce::sendNotificationSync);
    mode->setSelectedId(2, juce::sendNotificationSync);
    if (inputChannel->getNumItems() != 1 || inputChannel->getText() != "Duplicate Mic (L + R)" ||
        !inputPreview.duplicateInput || inputPreview.inputChannel != 0 || !inputArm->isEnabled())
        return trackCheckFailed(__LINE__);
    const juce::Uuid returnBus;
    inputForm.addBusSends({{returnBus, "FX return"}});
    const int sendsIndex = compactTabs->getTabNames().indexOf("Sends");
    if (sendsIndex != 3) return trackCheckFailed(__LINE__);
    compactTabs->setCurrentTabIndex(sendsIndex);
    auto* sendPage = compactTabs->getCurrentContentComponent();
    if (!sendPage) return trackCheckFailed(__LINE__);
    auto* bus = findSettingsControl<juce::ComboBox>(*sendPage, "Send 1");
    auto* otherBus = findSettingsControl<juce::ComboBox>(*sendPage, "Send 2");
    auto* sendLevel = findSettingsControl<juce::Slider>(*sendPage, "Send 1 / Level");
    if (!bus || !otherBus || !sendLevel || sendLevel->isEnabled()) return trackCheckFailed(__LINE__);
    auto* sendScroll = sendLevel->findParentComponentOfClass<juce::Viewport>();
    if (!sendScroll) return trackCheckFailed(__LINE__);
    const auto& sendBar = sendScroll->getVerticalScrollBar();
    const auto contentRight = sendScroll->getLocalArea(sendLevel, sendLevel->getLocalBounds()).getRight();
    if (contentRight != (sendBar.isVisible() ? sendBar.getX() - SettingsPanel::padding : sendScroll->getWidth()))
        return trackCheckFailed(__LINE__);
    bus->setSelectedId(2, juce::sendNotificationSync);
    sendLevel->setValue(50, juce::sendNotificationSync);
    if (otherBus->isItemEnabled(2) || inputPreview.sends[0] != BusSend{returnBus, 0.5f}) return trackCheckFailed(__LINE__);
    bus->setSelectedId(1, juce::sendNotificationSync);
    if (!otherBus->isItemEnabled(2) || sendLevel->isEnabled() || !inputPreview.sends[0].bus.isNull()) return trackCheckFailed(__LINE__);
    const auto restored = timeline.pixelsPerSecond > startingScale && view.getX() > 0 && view.getY() > 0 &&
           trackHeaders.size() == 5 && trackHeaders.front()->getY() == -view.getY() &&
           viewport.getRight() == getWidth() && masterHeader.getY() >= viewport.getBottom() &&
           masterHeader.hasMasterLayout() && masterHeader.getRight() == masterOutput.getX() &&
           masterOutput.getY() == masterHeader.getY() && masterOutput.getHeight() == masterHeader.getHeight();
    return restored || trackCheckFailed(__LINE__);
}
}
