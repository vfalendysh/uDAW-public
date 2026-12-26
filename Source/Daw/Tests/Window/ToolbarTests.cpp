#include "../../Editor/Editor.h"
#include "FindSettingsControl.h"

namespace studio::app
{
bool Editor::testTrackSidebarResize()
{
    const auto size = getLocalBounds();
    const auto originalWidth = preferredTrackSidebarWidth;
    const auto navigatorVisible = arrangementNavigator.isVisible();
    auto* const originalSide = visibleSidePanel();
    const juce::ScopeGuard restore{[&] {
        preferredTrackSidebarWidth = originalWidth;
        arrangementNavigator.setVisible(navigatorVisible);
        assistant.setVisible(originalSide == &assistant);
        projectHistory.setVisible(originalSide == &projectHistory);
        setSize(size.getWidth(), size.getHeight());
        saveTrackSidebarWidth();
    }};
    setSize(1350, size.getHeight());
    const auto aligned = [&](int width) {
        return headers.getX() == 6 && headers.getWidth() == width - 6 && headers.getRight() == viewport.getX() && bar.getX() == viewport.getX() &&
               (!overrideLane.isVisible() || overrideLane.getX() == viewport.getX()) &&
               (!chordLane.isVisible() || chordLane.getX() == viewport.getX()) &&
               masterHeader.getRight() == viewport.getX() && masterOutput.getX() == viewport.getX() &&
               mixerView.getX() == viewport.getX() && masterVisualizer.getRight() == viewport.getX() - 13 &&
               trackSidebarDivider.getRight() == viewport.getX() + TrackSidebarDivider::timelineEdge &&
               getComponentAt(viewport.getX(), trackSidebarDivider.getBounds().getCentreY()) == &trackSidebarDivider;
    };
    const auto origin = trackSidebarDivider.localPointToGlobal(trackSidebarDivider.getLocalBounds().getCentre());
    const auto when = juce::Time::getCurrentTime();
    const auto pointer = [&](int dx, bool dragged, int clicks = 1) {
        const auto current = trackSidebarDivider.getLocalPoint(nullptr, origin.translated(dx, 0)).toFloat();
        const auto first = trackSidebarDivider.getLocalPoint(nullptr, origin).toFloat();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), current,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &trackSidebarDivider, &trackSidebarDivider,
            when, first, when, clicks, dragged);
    };
    const auto checkRulerHeaders = [&](bool smallIcons) {
        const auto hadOverrides = overrideLane.isVisible();
        const auto hadChords = chordLane.isVisible();
        const auto originalIcons = appPreferences.smallTrackIcons;
        const juce::ScopeGuard restoreRulers{[&] {
            overrideLane.setVisible(hadOverrides);
            chordLane.setVisible(hadChords);
            appPreferences.smallTrackIcons = originalIcons;
            resized();
        }};
        appPreferences.smallTrackIcons = smallIcons;
        const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_RULER_HEADER_SCREENSHOTS", {});
        const auto width = headers.getRight();
        const auto top = bar.getBottom();
        const auto titleX = trackLaneTitleX(smallIcons);
        const auto check = [&](bool overrides, bool chords, const juce::String& suffix) {
            overrideLane.setVisible(overrides);
            chordLane.setVisible(chords);
            resized();
            const auto height = (overrides ? OverrideLane::height : 0) + (chords ? ChordLane::height : 0);
            if (!aligned(width) || (overrides && overrideLane.getY() != top) ||
                (chords && chordLane.getY() != top + height - ChordLane::height)) return false;
            const auto image = createComponentSnapshot({0, top, width, height});
            const auto hasHeading = [&](const juce::Component& lane) {
                const auto y = lane.getY() - top;
                const auto centre = y + lane.getHeight() / 2;
                const auto badge = trackLaneBadgeBounds(centre, smallIcons);
                const auto fill = image.getPixelAt(width - 16, centre);
                if (image.getPixelAt(width - 16, y) == fill ||
                    image.getPixelAt(badge.getX() + 3, centre) == fill) return false;
                for (int x = titleX; x < titleX + 24; ++x)
                    if (image.getPixelAt(x, centre) != fill) return true;
                return false;
            };
            if ((overrides && !hasHeading(overrideLane)) || (chords && !hasHeading(chordLane))) return false;
            if (juce::File::isAbsolutePath(capture))
            {
                const auto name = juce::String(smallIcons ? "compact-" : "regular-") + suffix + ".png";
                auto output = juce::File(capture).getChildFile(name).createOutputStream();
                const auto shot = createComponentSnapshot({0, bar.getY(), width + 194, bar.getHeight() + height + 40});
                if (!output || !output->setPosition(0) || output->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(shot, *output)) return false;
            }
            return true;
        };
        return check(false, true, "chords") && check(true, true, "both") &&
               check(true, false, "overrides") && check(true, true, "reverse");
    };
    if (!aligned(originalWidth) || !checkRulerHeaders(false)) return false;
    trackSidebarDivider.mouseDown(pointer(0, false));
    trackSidebarDivider.mouseDrag(pointer(-500, true));
    if (!aligned(AppPreferences::minimumTrackSidebarWidth) || !checkRulerHeaders(true)) return false;
    trackSidebarDivider.mouseDrag(pointer(72, true));
    trackSidebarDivider.mouseUp(pointer(72, true));
    const auto widened = originalWidth + 72;
    if (!aligned(widened) || preferences.read().trackSidebarWidth != widened) return false;
    if (!originalSide) assistant.setVisible(true);
    arrangementNavigator.setVisible(true);
    setSize(955, size.getHeight());
    if (!aligned(AppPreferences::minimumTrackSidebarWidth) || viewport.getWidth() < 215 ||
        preferredTrackSidebarWidth != widened || preferences.read().trackSidebarWidth != widened) return false;
    setSize(1350, size.getHeight());
    if (!aligned(widened)) return false;
    trackSidebarDivider.mouseDoubleClick(pointer(0, false, 2));
    return aligned(AppPreferences::defaultTrackSidebarWidth) &&
           preferences.read().trackSidebarWidth == AppPreferences::defaultTrackSidebarWidth;
}

void Editor::useColourScheme(AppPreferences::ColourScheme scheme)
{
    appPreferences.colourScheme = scheme;
    applyColourScheme();
}

bool Editor::testTransportDeck()
{
    using Scheme = AppPreferences::ColourScheme;
    const auto original = getBounds();
    const auto prefs = appPreferences;
    const juce::ScopeGuard restore{[&] {
        appPreferences = prefs;
        useColourScheme(prefs.colourScheme);
        setBounds(original);
        resized();
    }};
    const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_DECK_SCREENSHOTS", {});
    for (const auto width : {939, 1220, 1359, 1360, 1440, 1499, 1500, 1600, 1920, 1499})
    {
        setSize(width, original.getHeight());
        const bool narrow = width < narrowTransportWidth;
        for (const bool bottom : {true, false})
        {
            appPreferences.transportAtBottom = bottom;
            useColourScheme(bottom ? Scheme::oceanBlue : Scheme::studioSand);
            for (const int flags : {0, 1, 2, 3})
            {
                appPreferences.showTransportTimeBar = (flags & 1) != 0;
                appPreferences.showPerformanceStats = (flags & 2) != 0;
                resized();
                const int top = bottom ? transportEdge + 1 : 0;
                const int end = bottom ? getHeight() : transportEdge - 1;
                const auto last = std::max({back.getBottom(), performance.isVisible() ? performance.getBottom() : 0,
                                            songTimeBar.isVisible() ? songTimeBar.getBottom() : 0});
                if (outputFace.getY() - top != 12 || end - last != 12 || saveButton.getX() != 12 ||
                    width - assistantButton.getRight() != 12 || !clock.tempoFits() ||
                    back.getY() != outputFace.getY() + (narrow ? 48 : 0) ||
                    clock.getX() - record.getRight() != 12 || clickButton.getX() - clock.getRight() != 12 ||
                    countInButton.getX() != meterMenu.getRight() + 12 || snapButton.getX() != countInMenu.getRight() + 12 ||
                    meterMenu.getX() != clickButton.getRight() || countInMenu.getX() != countInButton.getRight() ||
                    snapMenu.getX() != snapButton.getRight() || outputFace.getRight() + 12 > zoomOut.getX() ||
                    (!narrow && (snapMenu.getRight() + 12 != outputFace.getX() || back.getX() < autoLooperButton.getRight() + 12)) ||
                    (songTimeBar.isVisible() && songTimeBar.getY() != clock.getBottom() + 12))
                    return false;
                const auto hitArea = [this](const DeckButton& button, int expectedWidth, int expectedHeight, int expectedY) {
                    const auto box = button.getBounds();
                    return box.getWidth() == expectedWidth && box.getHeight() == expectedHeight && box.getY() == expectedY &&
                           getComponentAt(box.getCentre()) == &button && getComponentAt(box.getTopLeft()) == &button &&
                           getComponentAt(box.getBottomRight().translated(-1, -1)) == &button;
                };
                const int side = width >= 1500 ? 36 : 24;
                if (outputFace.getWidth() != (narrow ? 200 : 168) ||
                    (width >= 1500 && std::abs(back.getX() - (width - snapMenu.getRight())) > 1))
                    return false;
                for (const auto* button : {&saveButton, &mixerButton, &consoleButton, &museButton, &tunerButton, &autoLooperButton,
                                           &zoomOut, &zoomIn, &followButton, &assistantButton})
                    if (!hitArea(*button, side, side, top + 12)) return false;
                const auto spacing = [](std::initializer_list<const DeckButton*> buttons, int gap) {
                    int next = (*buttons.begin())->getX();
                    for (auto* button : buttons)
                    {
                        if (button->getX() != next ||
                            button->isConnectedOnLeft() != (gap == 0 && button != *buttons.begin()) ||
                            button->isConnectedOnRight() != (gap == 0 && button != *(buttons.end() - 1)))
                            return false;
                        next = button->getRight() + gap;
                    }
                    return true;
                };
                if (!spacing({&saveButton, &mixerButton, &consoleButton, &museButton, &tunerButton, &autoLooperButton}, 2) ||
                    !spacing({&zoomOut, &zoomIn, &followButton, &assistantButton}, 2) ||
                    !spacing({&back, &forward, &stop, &play, &record}, 0) ||
                    !spacing({&clickButton, &meterMenu}, 0) || !spacing({&countInButton, &countInMenu}, 0) ||
                    !spacing({&snapButton, &snapMenu}, 0))
                    return false;
                for (const auto* button : {&back, &forward, &stop, &play, &record, &clickButton, &meterMenu,
                                           &countInButton, &countInMenu, &snapButton, &snapMenu})
                    if (!hitArea(*button, 36, 36, clock.getY())) return false;
                if (flags == 3 && width == 1440)
                {
                    // Render the four combinations. The two choices must never change one another's pixels.
                    const auto deckBounds = back.getBounds().getUnion(record.getBounds());
                    const auto displayBounds = clock.getBounds();
                    juce::Image faces[4], displays[4], volumes[4];
                    for (int style = 0; style < 4; ++style)
                    {
                        appPreferences.deckButtons = (style & 2) != 0;
                        appPreferences.digitalDisplay = (style & 1) != 0;
                        resized();
                        if (back.getBounds().getUnion(record.getBounds()) != deckBounds || clock.getBounds() != displayBounds ||
                            play.deckStyle != appPreferences.deckButtons || countInMenu.deckStyle != appPreferences.deckButtons ||
                            outputFace.digital != appPreferences.digitalDisplay || outputFaderLook.digital != appPreferences.digitalDisplay)
                            return false;
                        faces[style] = createComponentSnapshot(deckBounds);
                        displays[style] = createComponentSnapshot(displayBounds);
                        volumes[style] = createComponentSnapshot(outputFace.getBounds());
                        if (juce::File::isAbsolutePath(directory))
                        {
                            auto name = juce::String(appPreferences.deckButtons ? "deck-" : "classic-")
                                      + (appPreferences.digitalDisplay ? "digital" : "classic") + (bottom ? "-dark.png" : "-light.png");
                            auto out = juce::File(directory).getChildFile(name).createOutputStream();
                            const auto strip = deckBounds.getUnion(outputFace.getBounds()).expanded(leftPanelPadding);
                            if (!out || !out->setPosition(0) || out->truncate().failed() ||
                                !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(strip), *out)) return false;
                        }
                    }
                    const auto equalPixels = [](const juce::Image& a, const juce::Image& b) {
                        if (a.getBounds() != b.getBounds()) return false;
                        for (int y = 0; y < a.getHeight(); ++y)
                            for (int x = 0; x < a.getWidth(); ++x)
                                if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return false;
                        return true;
                    };
                    if (!equalPixels(faces[0], faces[1]) || !equalPixels(faces[2], faces[3]) || equalPixels(faces[0], faces[2]))
                        return false;
                    for (const auto* group : {displays, volumes})
                        if (!equalPixels(group[0], group[2]) || !equalPixels(group[1], group[3]) || equalPixels(group[0], group[1]))
                            return false;

                    // Exercise all ten digits in the editable label without modifying the session.
                    TransportClock sample;
                    sample.setSize(TransportClock::width, clock.getHeight());
                    sample.setVisible(true);
                    sample.update(7392.34, {120.0, {}, {}}, 4);
                    auto* readout = dynamic_cast<juce::Label*>(sample.getComponentAt(sample.getWidth() - 50, 22));
                    if (!readout || !readout->isEditableOnSingleClick()) return false;
                    std::array<juce::Image, 10> numerals;
                    for (size_t digit = 0; digit < numerals.size(); ++digit)
                    {
                        sample.setTempo(120.0 + digit);
                        auto& image = numerals[digit];
                        image = readout->createComponentSnapshot(readout->getLocalBounds());
                        for (size_t prior = 0; prior < digit; ++prior)
                        {
                            int differences = 0;
                            for (int y = 0; y < image.getHeight(); ++y)
                                for (int x = 0; x < image.getWidth(); ++x)
                                    if (image.getPixelAt(x, y) != numerals[prior].getPixelAt(x, y)) ++differences;
                            if (differences < 4) return false;
                        }
                    }
                    sample.setTempo(299.9);
                    if (readout->getText() != "299.9" || !sample.tempoFits()) return false;
                    if (juce::File::isAbsolutePath(directory))
                    {
                        const auto file = juce::File(directory).getChildFile(bottom ? "display-dark.png" : "display-light.png");
                        if (file.getParentDirectory().createDirectory().failed()) return false;
                        auto out = file.createOutputStream();
                        if (!out || !out->setPosition(0) || out->truncate().failed() ||
                            !juce::PNGImageFormat().writeImageToStream(sample.createComponentSnapshot(sample.getLocalBounds(), true, 2.0f), *out))
                            return false;
                    }

                    // Exercise the real faces without starting a recording or changing the project.
                    DeckButton samplePlay(Action::play, "Play", "Play");
                    DeckButton sampleRecord(Action::record, "Record", "Record");
                    DeckButton sampleStop(Action::stop, "Stop", "Stop");
                    const auto key = play.getWidth();
                    juce::Image sheet(juce::Image::RGB, 3 * (key + 4) + 12, 2 * (key + 4) + 12, true, juce::SoftwareImageType{});
                    sheet.clear(sheet.getBounds(), panel);
                    int x = 8;
                    for (auto* button : {&samplePlay, &sampleRecord, &sampleStop})
                    {
                        button->setSize(key, key);
                        for (bool on : {false, true})
                        {
                            juce::Graphics output(sheet);
                            output.setOrigin(x, on ? key + 12 : 8);
                            if (button != &sampleStop) button->setActive(on);
                            button->paintButton(output, false, on && button == &sampleStop);
                        }
                        // A pressed bevel changes vertically. Only the mark may light up.
                        const int row = key + 12 + key / 2;
                        const auto cap = sheet.getPixelAt(x + 4, row);
                        const auto lamp = sheet.getPixelAt(x + key / 2 - 4, row);
                        if (sheet.getPixelAt(x + 9, row) != cap || sheet.getPixelAt(x + key - 5, row) != cap ||
                            lamp.getSaturation() < cap.getSaturation() + 0.1f ||
                            sheet.getPixelAt(x + 4, 10) == sheet.getPixelAt(x + 4, key + 14))
                        {
                            std::fprintf(stderr, "Transport mark or pressed bevel failed at x=%d, scheme %d.\n",
                                         x, int(appPreferences.colourScheme));
                            return false;
                        }
                        x += key + 4;
                    }
                    if (juce::File::isAbsolutePath(directory))
                    {
                        const auto file = juce::File(directory).getChildFile(bottom ? "keys-dark.png" : "keys-light.png");
                        if (file.getParentDirectory().createDirectory().failed()) return false;
                        auto stream = file.createOutputStream();
                        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                            !juce::PNGImageFormat().writeImageToStream(sheet, *stream)) return false;
                    }
                }
                if (flags == 3 && juce::File::isAbsolutePath(directory))
                {
                    const auto file = juce::File(directory).getChildFile(juce::String(width) + (bottom ? "-dark.png" : "-light.png"));
                    if (file.getParentDirectory().createDirectory().failed()) return false;
                    auto stream = file.createOutputStream();
                    const auto row = getLocalBounds().withTop(bottom ? transportEdge : 0).withBottom(bottom ? getHeight() : transportEdge);
                    if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                        !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(row), *stream)) return false;
                }
            }
        }
    }
    return true;
}

bool Editor::testSaveButton()
{
    const auto fitsToolbar = [this] {
        const auto width = meterMenu.getWidth();
        for (const auto* control : {&clickButton, &countInButton, &countInMenu, &snapButton, &snapMenu})
            if (control->getWidth() != width || control->getY() != meterMenu.getY() ||
                control->getHeight() != meterMenu.getHeight()) return false;
        const bool narrow = getWidth() < narrowTransportWidth;
        for (const auto* button : {&back, &forward, &stop, &play, &record})
        {
            if (button->getWidth() != 36 || button->getHeight() != 36 ||
                button->getWidth() != play.getWidth() || button->getY() != back.getY() ||
                getComponentAt(button->getBounds().getCentre()) != button)
                return false;
        }
        const auto yAligned = narrow ? back.getY() - outputFace.getBottom() == leftPanelPadding
                                     : back.getY() == outputFace.getY();
        const auto outputClear = narrow
            ? !outputFace.getBounds().intersects(snapMenu.getBounds())
            : outputFace.getX() - snapMenu.getRight() == leftPanelPadding &&
              zoomOut.getX() - outputFace.getRight() >= leftPanelPadding;
        const auto performanceClear = !performance.isVisible() || (narrow
            ? performance.getX() - autoLooperButton.getRight() >= leftPanelPadding &&
              outputFace.getX() - performance.getRight() >= leftPanelPadding
            : performance.getY() - outputFace.getBottom() >= leftPanelPadding &&
              (appPreferences.transportAtBottom ? getHeight() : transportEdge) - performance.getBottom() >= leftPanelPadding);
        return yAligned && outputClear && performanceClear && clock.tempoFits() &&
               mixerButton.getRight() + 2 == consoleButton.getX() && consoleButton.getRight() + 2 == museButton.getX() &&
               museButton.getRight() + 2 == tunerButton.getX() &&
               tunerButton.getRight() + 2 == autoLooperButton.getX() &&
               outputVolume.getWidth() >= 120 && zoomOut.getX() - outputFace.getRight() >= leftPanelPadding &&
               outputDeviceLabel.getY() == outputVolume.getBottom() && outputFace.getY() == saveButton.getY() &&
               outputDeviceLabel.getRight() < outputLevelLabel.getX();
    };
    using Position = AppPreferences::NotificationPosition;
    const auto initialBounds = getBounds();
    const auto checkToolbar = [&] {
        if (fitsToolbar()) return true;
        std::fprintf(stderr, "Transport at %d px: mixer %d, eye %d-%d, tuner %d-%d, looper %d-%d, back %d, "
                     "snap %d, output %d-%d (slider %d), zoom %d.\n",
                     getWidth(), mixerButton.getRight(), museButton.getX(), museButton.getRight(),
                     tunerButton.getX(), tunerButton.getRight(), autoLooperButton.getX(), autoLooperButton.getRight(),
                     back.getX(), snapMenu.getRight(), outputFace.getX(), outputFace.getRight(), outputVolume.getWidth(),
                     zoomOut.getX());
        return false;
    };
    const auto transportImages = juce::SystemStats::getEnvironmentVariable("UDAW_TRANSPORT_WIDTH_SCREENSHOTS", {});
    const auto originalStats = performance.getText();
    const auto originalRoute = outputDeviceLabel.getTitle();
    for (const int width : {939, 1220, narrowTransportWidth - 1, narrowTransportWidth, 1499, 1500, 1600, 1920})
    {
        setSize(width, initialBounds.getHeight());
        if (!checkToolbar()) return false;
        const juce::String route = "Out 1-2 (MOTU studio interface nearfield outputs MAIN)";
        const auto alternate = route.dropLastCharacters(5) + "ALT2)";
        outputDeviceLabel.setTitle(route);
        updateOutputRouteCaption();
        updateOutputTooltip();
        const auto shown = outputDeviceLabel.getText();
        if (!shown.startsWith("Out 1-2") ||
            shown == outputRouteCaption(alternate, outputDeviceLabel.getFont(), outputDeviceLabel.getWidth()) ||
            !outputDeviceLabel.getTooltip().startsWith(route) ||
            juce::GlyphArrangement::getStringWidthInt(outputDeviceLabel.getFont(), shown) > outputDeviceLabel.getWidth())
            return false;
        constexpr std::array stats {
            std::pair{"idle", "MEM 31 MiB   CPU 0.0%"},
            std::pair{"busy", "MEM 1497 MiB   CPU 27.4%"},
            std::pair{"maximum", "MEM 12345678 MiB   CPU 100.0%"},
            std::pair{"restored", "MEM 47 MiB   CPU 1.2%"},
        };
        const auto statsBounds = performance.getBounds();
        for (const auto& [state, readout] : stats)
        {
            performance.setText(readout, juce::dontSendNotification);
            const auto inkWidth = juce::GlyphArrangement::getStringWidthInt(performance.getFont(), performance.getText());
            if (!performance.isVisible() || performance.getText() != readout || performance.getBounds() != statsBounds ||
                inkWidth > statsBounds.getWidth() - performance.getBorderSize().getLeftAndRight() || !checkToolbar())
            {
                std::fprintf(stderr, "Transport readout at %d px (%s): text %d px, label %d px.\n",
                             width, state, inkWidth, statsBounds.getWidth());
                return false;
            }
            const auto maximum = juce::String(state) == "maximum";
            if (juce::File::isAbsolutePath(transportImages) &&
                (maximum || width == 939 || width == narrowTransportWidth - 1 || width == narrowTransportWidth))
            {
                const auto stem = maximum ? juce::String(width) : juce::String(width) + "-stats-" + state;
                const auto path = juce::File(transportImages).getChildFile(stem + ".png");
                if (path.getParentDirectory().createDirectory().failed()) return false;
                auto output = path.createOutputStream();
                const auto row = getLocalBounds().withY(outputFace.getY() - 8)
                    .withBottom(std::max({back.getBottom(), performance.getBottom(),
                                          songTimeBar.isVisible() ? songTimeBar.getBottom() : 0}) + 8)
                    .getIntersection(getLocalBounds());
                if (!output || !output->setPosition(0) || output->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(row), *output))
                    return false;
            }
        }
    }
    performance.setText(originalStats, juce::dontSendNotification);
    outputDeviceLabel.setTitle(originalRoute);
    updateOutputTooltip();
    setBounds(initialBounds);
    if (!checkToolbar()) return false;
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_MAIN_TRANSPORT_SCREENSHOT", {});
        juce::File::isAbsolutePath(path))
    {
        auto output = juce::File(path).createOutputStream();
        const auto row = getLocalBounds().withY(outputFace.getY() - 8)
            .withBottom(std::max(back.getBottom(), performance.getBottom()) + 8).getIntersection(getLocalBounds());
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(row), *output)) return false;
    }
    const auto originalVolume = outputVolume.getValue();
    outputVolume.setValue(originalVolume == 42.0 ? 43.0 : 42.0, juce::sendNotificationSync);
    const auto showedVolumeHint = outputVolumeHint.isVisible() && outputVolumeHint.getAlpha() == 1.0f &&
        outputVolumeHint.findColour(juce::BubbleComponent::backgroundColourId) == panel.brighter(0.2f) &&
        outputLevelLabel.getText() == outputVolume.getTextFromValue(outputVolume.getValue());
    outputVolume.setValue(originalVolume, juce::sendNotificationSync);
    volumeChangeTime.reset();
    outputVolumeHint.setVisible(false);
    if (!showedVolumeHint)
        return false;
    if (saveButton.getToggleState() || saveButton.getX() != leftPanelPadding || saveButton.getY() != followButton.getY() ||
        !testMixerVisibility(false) || !performance.isVisible() ||
        !toast.isVisible() ||
        toast.getY() != notificationArea.getY())
    {
        std::fprintf(stderr, "Save controls at %d px: status %d, mixer hidden %d, performance %d, toast %d.\n",
                     getWidth(), saveButton.getToggleState(), testMixerVisibility(false), performance.isVisible(), toast.isVisible());
        return false;
    }
    const juce::String memo = "Saved from the toolbar";
    session.updateProjectSettings(memo, false);
    refreshDirty();
    if (!saveButton.getToggleState())
        return false;
    const auto workspace = [this] {
        return std::array{bar.getBounds(), headers.getBounds(), viewport.getBounds(), masterHeader.getBounds(),
                          mixerView.getBounds(), songOverview.getBounds(), saveButton.getBounds()};
    };
    toast.hide();
    fileToast.hide();
    const auto idle = workspace();
    const juce::String hint = "Touch a plug-in control to show its automation lane.";
    setStatus(hint);
    if (workspace() != idle) return false;
    saveButton.onClick();
    if (!waitForProjectSaveTest()) return false;
    auto* reveal = findSettingsControl<juce::TextButton>(fileToast, "Show in folder");
    auto* open = findSettingsControl<juce::TextButton>(fileToast, "Open");
    auto* close = findSettingsControl<juce::TextButton>(fileToast, "Close");
    const auto projectName = projectFile.getParentDirectory().getFileName();
    if (workspace() != idle || !fileToast.isVisible() || fileToast.lastMessage() != savedFileMessage(projectName) ||
        fileToast.getY() != notificationArea.getY() || fileToast.getHeight() != StatusToast::height ||
        !reveal || !open || !close || !reveal->onClick || !open->onClick || !close->onClick ||
        open->getX() - reveal->getRight() != 6 || close->getX() - open->getRight() != 6 ||
        fileToast.getWidth() - close->getRight() != 8)
        return false;
    {
        const auto position = juce::ScopedValueSetter(appPreferences.notificationPosition, Position::transport);
        for (const auto atBottom : {false, true})
        {
            const auto transport = juce::ScopedValueSetter(appPreferences.transportAtBottom, atBottom);
            resized();
            const auto edge = songOverview.isVisible()
                ? (atBottom ? songOverview.getY() : songOverview.getBottom()) : transportEdge;
            const int divider = songOverview.isVisible() ? 1 : 0;
            if ((atBottom ? edge - fileToast.getBottom() : fileToast.getY() - edge) != leftPanelPadding + divider)
                return false;
        }
    }
    resized();
    const auto saveToastScreenshot = juce::SystemStats::getEnvironmentVariable("UDAW_SAVE_NOTIFICATION_SCREENSHOT", {});
    const auto captureToast = [&](const juce::Image& image, const juce::String& suffix = {}) {
        if (!image.isValid()) return false;
        if (!juce::File::isAbsolutePath(saveToastScreenshot)) return true;
        const juce::File base(saveToastScreenshot);
        const auto file = suffix.isEmpty() ? base : base.getSiblingFile(base.getFileNameWithoutExtension() + suffix + ".png");
        auto output = file.createOutputStream();
        return output && output->setPosition(0) && output->truncate().wasOk() &&
               juce::PNGImageFormat().writeImageToStream(image, *output);
    };
    if (juce::File::isAbsolutePath(saveToastScreenshot))
    {
        const auto crop = fileToast.getBounds().expanded(26, 12).getIntersection(getLocalBounds());
        if (!captureToast(createComponentSnapshot(crop))) return false;
    }
    {
        const juce::ScopedValueSetter position(appPreferences.notificationPosition, Position::bottom);
        if (!toast.isVisible() || toast.lastMessage() != hint)
        {
            std::fprintf(stderr, "Concurrent save hint replaced by %s.\n", toast.lastMessage().toRawUTF8());
            return false;
        }
        setMixerVisible(true, false);
        for (const auto narrow : {false, true})
        {
            if (narrow) setSize(939, 560);
            resized();
            const auto visible = workspace();
            const auto labelPoint = fileToast.getPosition().translated(20, StatusToast::height / 2);
            const auto hintPoint = toast.getBounds().getCentre();
            auto* underLabel = getComponentAt(labelPoint);
            auto* underHint = getComponentAt(hintPoint);
            const auto canClick = [&](juce::Component* action) {
                return getComponentAt(getLocalPoint(action, action->getLocalBounds().getCentre())) == action;
            };
            if (toast.getX() - fileToast.getRight() != leftPanelPadding ||
                toast.getY() != fileToast.getY() || fileToast.getBottom() != notificationArea.getBottom() ||
                !canClick(reveal) || !canClick(open) || !canClick(close) ||
                underLabel == &fileToast || underHint == &toast)
            {
                std::fprintf(stderr, "Notification overlay at %d x %d. Row %s, file %s, hint %s, mixer %s.\n",
                             getWidth(), getHeight(), notificationArea.toString().toRawUTF8(),
                             fileToast.getBounds().toString().toRawUTF8(), toast.getBounds().toString().toRawUTF8(),
                             mixerView.getBounds().toString().toRawUTF8());
                return false;
            }
            const auto capture = juce::SystemStats::getEnvironmentVariable(
                narrow ? "UDAW_NOTIFICATION_NARROW_SCREENSHOT" : "UDAW_NOTIFICATION_FULL_SCREENSHOT", {});
            if (juce::File::isAbsolutePath(capture))
            {
                auto output = juce::File(capture).createOutputStream();
                if (!output || !output->setPosition(0) || output->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *output))
                    return false;
            }
            close->onClick();
            if (fileToast.isVisible() || !toast.isVisible() || workspace() != visible) return false;
            toast.hide();
            if (workspace() != visible || getComponentAt(labelPoint) != underLabel ||
                getComponentAt(hintPoint) != underHint) return false;
            if (!narrow)
            {
                setStatus(hint);
                showFileSaved(savedFileMessage(projectName), projectFile, true);
                if (workspace() != visible) return false;
            }
        }
        setMixerVisible(false, false);
        setBounds(initialBounds);
    }
    {
        const auto previousLanguage = appPreferences.language;
        const juce::ScopeGuard restoreLanguage{[previousLanguage] { setUiLanguage(previousLanguage); }};
        const juce::String name = "Save As";
        if (savedFileMessage(name) != juce::String::fromUTF8("Saved \xe2\x80\x9cSave As\xe2\x80\x9d")) return false;
        const auto quotedName = juce::String::fromUTF8("Save 'As' \"\xe9\x9f\xb3\xe6\xa5\xbd\" {0} ") + juce::String::repeatedString("Long Name ", 20);
        const auto filenameMessage = savedFileMessage(quotedName);
        if (filenameMessage != juce::String::fromUTF8("Saved \xe2\x80\x9c") + quotedName +
                               juce::String::fromUTF8("\xe2\x80\x9d")) return false;
        setUiLanguage("fr");
        const auto savedMessage = savedFileMessage(quotedName);
        if (savedMessage != juce::String::fromUTF8("\xc2\xab\xc2\xa0") + quotedName +
                            juce::String::fromUTF8("\xc2\xa0\xc2\xbb enregistr\xc3\xa9")) return false;
        showFileSaved(savedMessage, projectFile, true);
        if (fileToast.lastMessage() != savedMessage || fileToast.getWidth() > notificationArea.getWidth())
            return false;
        fileToast.hide();

        // Use a short literal filename so both surrounding marks and the embedded
        // quote pair fit in the painted toast without ellipsis.
        const auto reviewName = juce::String::fromUTF8("Mix 'A' \"\xe9\x9f\xb3\xe6\xa5\xbd\" {0}");
        for (const auto* language : {"en", "fr"})
        {
            setUiLanguage(language);
            showFileSaved(savedFileMessage(reviewName), projectFile, true);
            const auto idealWidth = fileToast.fitMessage(getWidth()).x;
            if (!fileToast.isVisible() || !fileToast.lastMessage().contains(reviewName) || fileToast.getWidth() < idealWidth)
                return false;
            for (const auto [scale, tag] : {std::pair{1.f, "100"}, std::pair{1.5f, "150"}})
            {
                const auto image = fileToast.createComponentSnapshot(fileToast.getLocalBounds(), true, scale);
                if (!captureToast(image, juce::String("-quoted-") + language + "-" + tag)) return false;
            }
            // Render the real toast with alternate installed defaults, keeping
            // the application look and feel unchanged outside this fixture.
            if (juce::File::isAbsolutePath(saveToastScreenshot))
            {
                const auto installed = juce::Font::findAllTypefaceNames();
                for (const auto* family : {"Segoe UI", "Arial", "Georgia"})
                {
                    if (!installed.contains(family)) continue;
                    juce::LookAndFeel_V4 sampleLook;
                    sampleLook.setDefaultSansSerifTypefaceName(family);
                    auto* original = &juce::LookAndFeel::getDefaultLookAndFeel();
                    juce::LookAndFeel::setDefaultLookAndFeel(&sampleLook);
                    const juce::ScopeGuard restoreLook{[original] {
                        // JUCE caches the alternate family under the default sans-serif alias.
                        // Switching looks alone leaves the last toast font in later windows.
                        juce::Typeface::clearTypefaceCache();
                        juce::LookAndFeel::setDefaultLookAndFeel(original);
                    }};
                    for (const auto& title : {juce::String("Save As"), reviewName})
                    {
                        StatusToast sample(true);
                        sample.show(savedFileMessage(title));
                        const auto size = sample.fitMessage(getWidth());
                        sample.setSize(size.x, size.y);
                        if (!sample.lastMessage().contains(title)) return false;
                        for (const auto [scale, tag] : {std::pair{1.f, "100"}, std::pair{1.5f, "150"}})
                        {
                            const auto shot = sample.createComponentSnapshot(sample.getLocalBounds(), true, scale);
                            if (!captureToast(shot, juce::String("-font-") + juce::String(family).removeCharacters(" ") +
                                              "-" + language + (title == reviewName ? "-mixed-" : "-plain-") + tag))
                                return false;
                        }
                    }
                }
            }
            fileToast.hide();
        }
    }
    {
        const juce::ScopedValueSetter position(appPreferences.notificationPosition, Position::off);
        showFileSaved("Hidden confirmation", projectFile, true);
        setStatus("Hidden status");
        if (fileToast.isVisible() || toast.isVisible()) return false;
    }
    Session saved;
    return !saveButton.getToggleState() && saved.openProject(projectFile).isEmpty() && saved.projectMemo() == memo;
}
}
