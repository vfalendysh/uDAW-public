#include "../../Editor/Editor.h"
#include "../../GuitarHarmony.h"
#include "FindSettingsControl.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
 #undef MessageBox
#endif

namespace studio { bool testMuseWheelGraphics(); }

namespace studio::app
{
bool Editor::testMuse()
{
    if (!testMuseWheelGraphics()) return false;
    const auto mixerWasOpen = mixerOpen;
    const auto saved = projectView();
    const juce::ScopeGuard close{[&] {
        setMixerVisible(mixerWasOpen);
        restoreMuse(session.arrangement(), saved);
        resized();
    }};
    setMixerVisible(true);
    muse.restore(juce::Uuid::null(), false);
    setMuseVisible(true);
    resized();
    const auto* badge = muse.findChildWithID("muse-badge");
    const auto* title = dynamic_cast<const juce::Label*>(muse.findChildWithID("muse-title"));
    if (!title || title->getText() != tr("Muse") || museButton.getTitle() != tr("Muse") ||
        museButton.getTooltip() != tr("Hide Muse")) return false;
    if (!badge || badge->getBounds() != juce::Rectangle<int>(13, 13, 36, 36) ||
        muse.getX() != 6 || title->getX() != badge->getRight() + 12 || title->getY() != badge->getY()) return false;
    // Inspect the composed editor so the selection strip and the Mixer are included.
    const auto frame = createComponentSnapshot(getLocalBounds());
    if (mixerView.getHeight() < 104 || mixerBadge.getBottom() > mixerView.getBottom() ||
        mixerClose.getBottom() > mixerView.getBottom()) return false;
    if (frame.isNull() || muse.getX() + badge->getX() != 19 || mixerBadge.getX() != 19) return false;
    for (int y = muse.getY(); y < muse.getBottom(); ++y)
    {
        for (int x = 0; x < 6; ++x)
            if (frame.getPixelAt(x, y) != juce::Colour(0xff303236)) return false;
        if (frame.getPixelAt(6, y) == juce::Colour(0xff303236)) return false;
    }
    const auto fullPath = juce::SystemStats::getEnvironmentVariable("UDAW_MUSE_FRAME_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(fullPath))
    {
        auto stream = juce::File(fullPath).createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(frame, *stream)) return false;
    }
    auto* closeButton = dynamic_cast<TrackIcon*>(muse.findChildWithID("muse-close"));
    const auto closeIsReachable = [&] {
        if (!closeButton || !closeButton->isShowing() ||
            !muse.getLocalBounds().contains(closeButton->getBounds()) ||
            viewport.getX() - (muse.getX() + closeButton->getRight()) != 13) return false;
        const auto point = getLocalPoint(closeButton, juce::Point<int>{1, channelButtonSize / 2});
        return getComponentAt(point) == closeButton;
    };
    if (!closeIsReachable()) return false;
    {
        const juce::ScopedValueSetter smallIcons(appPreferences.smallTrackIcons, true);
        resized();
        if (badge->getBounds() != juce::Rectangle<int>(13, 13, 24, 24) || title->getX() - badge->getRight() != 12 ||
            title->getBounds().getCentreY() != 23 || !closeIsReachable()) return false;
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_MUSE_CLOSE_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(path))
        {
            auto stream = juce::File(path).createOutputStream();
            const auto crop = muse.getBounds().withWidth(viewport.getX()).withHeight(110)
                .getIntersection(muse.getBounds());
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(crop), *stream)) return false;
        }
    }
    resized();
    {
        const auto size = getLocalBounds();
        const juce::ScopeGuard restoreSize{[&] { setSize(size.getWidth(), size.getHeight()); }};
        const juce::ScopedValueSetter tallMaster(masterHeight, maximumTrackHeight);
        setSize(955, 560);
        if (!closeIsReachable()) return false;
    }
    {
        const juce::ScopedValueSetter motion(appPreferences.smoothAnimation, true);
        closeButton->onClick();
        if (!museMotion || museButton.getToggleState() || projectView().showMuse) return false;
        finishLayoutAnimation();
        if (muse.isVisible()) return false;
        museButton.onClick();
        if (!museMotion || !projectView().showMuse) return false;
        animateLayout(museMotion->started + LayoutMotion::durationMs / 2);
        if (museProgress <= 0 || museProgress >= 1) return false;
        finishLayoutAnimation();
    }
    {
        const juce::ScopedValueSetter motion(appPreferences.smoothAnimation, false);
        closeButton->onClick();
        if (muse.isVisible() || museMotion) return false;
        museButton.onClick();
    }
    auto* scale = dynamic_cast<juce::ComboBox*>(muse.findChildWithID("muse-scale"));
    auto* source = dynamic_cast<juce::ComboBox*>(muse.findChildWithID("muse-source"));
    auto* refresh = dynamic_cast<TrackIcon*>(muse.findChildWithID("muse-refresh"));
    if (!museButton.getToggleState() || muse.getHeight() < 120 ||
        muse.getBottom() != mixerView.getY() || muse.getY() != timelineAreaBottom() ||
        !scale || scale->isVisible() || !source || source->getSelectedId() != 0 || !refresh || refresh->isEnabled())
        return false;

    Arrangement fixture;
    auto& track = fixture.tracks.emplace_back();
    track.name = "Harmony phrase";
    track.isMidi = true;
    auto pattern = std::make_shared<MidiPattern>();
    constexpr std::array keys {60, 62, 64, 65, 67, 69, 71, 72};
    for (size_t i = 0; i < keys.size(); ++i)
        pattern->notes.push_back({static_cast<double>(i) * 0.4, i + 1 == keys.size() ? 1.2 : 0.3, keys[i]});
    pattern->beats = 4.0;
    fixture.midiClips.push_back({juce::Uuid{}, track.id, "Phrase", 0, 8, pattern});
    juce::String error;
    std::atomic<bool> stopped {false};
    const auto analysis = museMatches(fixture, 0, stopped, error);
    constexpr auto cMajorPitches = (1u << 0) | (1u << 2) | (1u << 4) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 11);
    if (analysis.matches.empty() || error.isNotEmpty() || analysis.matches.front().key != MusicalKey{0, 0} ||
        analysis.matches.front().coverage != 100 || analysis.sourcePitches != cMajorPitches)
        return false;
    const auto ideasChords = guitarChordsInKey({0, 0}, true);
    juce::String scopedError;
    const auto scoped = museMatches(fixture, 0, stopped, scopedError, {0, 0.45});
    if (scopedError.isNotEmpty() || scoped.notes.size() < 2 ||
        std::any_of(scoped.notes.begin(), scoped.notes.end(), [](const auto& note) { return note.to > 0.90001; })) return false;
    const auto warm = makeMuseIdea(ideasChords, analysis.notes, 0, 8, 0);
    const auto unresolved = makeMuseIdea(ideasChords, analysis.notes, 0, 8, 2);
    const auto held = museMidiPattern(warm, false);
    const auto arpeggio = museMidiPattern(warm, true);
    const auto events = museChordEvents(warm, 2);
    const auto decoded = museDraggedSketch(museDragPayload(warm));
    if (warm.size() != 4 || unresolved.size() != 4 || warm.back().root == unresolved.back().root ||
        decoded.size() != warm.size() || !held.valid() || !arpeggio.valid() || arpeggio == held ||
        events.size() != 4 || events.back().beat != 8.0 ||
        museChordQuality(ideasChords[6].root, ideasChords[6].tones) <= ChordEvent::noChord)
        return false;
    const auto audition = Session::renderMusePreview(fixture, track.id, {0, 4}, held, 44100);
    if (!audition || audition->samples.getNumSamples() != 4 * 44100 ||
        audition->samples.getMagnitude(0, audition->samples.getNumSamples()) <= 0.01f) return false;

   #if JUCE_WINDOWS
    const auto awaitScale = [&](const juce::String& root) {
        const auto start = juce::Time::getMillisecondCounter();
        while (!scale->isVisible() && juce::Time::getMillisecondCounter() - start < 5000)
        {
            MSG message {};
            if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            else juce::Thread::sleep(1);
        }
        return scale->isVisible() && scale->getText().startsWith(root);
    };
    const auto opening = std::move(muse.requestAnalysis);
    const juce::ScopeGuard restoreAction{[&] { muse.requestAnalysis = opening; }};
    muse.requestAnalysis = [&] { muse.analyze(fixture); };
    muse.updateSources(fixture);
    source->setSelectedId(1, juce::sendNotificationSync);
    if (!refresh->isEnabled() || !awaitScale("C ")) return false;
    fixture.midiClips.front().transpose = 2;
    refresh->onClick();
    if (!awaitScale("D ")) return false;
    const auto button = [&](const char* id) { return dynamic_cast<TrackIcon*>(muse.findChildWithID(id)); };
    auto* piano = button("muse-piano");
    auto* guitar = button("muse-guitar");
    auto* both = button("muse-both-labels");
    auto* degrees = button("muse-degree-labels");
    auto* noteNames = button("muse-note-labels");
    auto* sourceNotes = button("muse-source-notes");
    auto* diagram = dynamic_cast<juce::Viewport*>(muse.findChildWithID("muse-chart"));
    auto* progression = dynamic_cast<juce::Viewport*>(muse.findChildWithID("muse-progressions"));
    auto* full = button("muse-full-chords");
    auto* triads = button("muse-triads");
    auto* easyShapes = button("muse-easy-shapes");
    auto* allNotes = button("muse-all-scale-notes");
    auto* dominant = button("muse-chord-5");
    auto* position = dynamic_cast<juce::ComboBox*>(muse.findChildWithID("muse-position"));
    auto* chip = progression && progression->getViewedComponent() ? dynamic_cast<juce::TextButton*>(
        progression->getViewedComponent()->findChildWithID("muse-progression-2")) : nullptr;
    if (!chip || !full || !triads || !allNotes || !dominant || !position || !diagram || !diagram->getViewedComponent() ||
        !allNotes->getToggleState() || dominant->getToggleState() || position->isEnabled() ||
        allNotes->getWidth() != channelButtonSize || allNotes->getHeight() != channelButtonSize ||
        diagram->getViewedComponent()->getWidth() != diagram->getWidth() ||
        !triads->getToggleState() || full->getToggleState() || chip->getButtonText() != "A") return false;
    if (!easyShapes || easyShapes->isVisible() || easyShapes->getTooltip().isEmpty() ||
        triads->getWidth() != channelButtonSize || triads->getHeight() != channelButtonSize ||
        full->getWidth() != channelButtonSize || full->getHeight() != channelButtonSize ||
        full->getX() - triads->getRight() != channelButtonGap || full->getY() != triads->getY() ||
        triads->getTooltip().isEmpty() || full->getTooltip().isEmpty()) return false;
    if (!piano || !guitar || !both || !degrees || !noteNames || !sourceNotes || !diagram ||
        !piano->getToggleState() || guitar->getToggleState() || !noteNames->getToggleState() ||
        piano->getWidth() != channelButtonSize ||
        guitar->getX() - piano->getRight() != channelButtonGap ||
        noteNames->getY() != piano->getY() || sourceNotes->getTooltip().isEmpty()) return false;
    const TrackIcon* previous = allNotes;
    for (int degree = 1; degree <= 7; ++degree)
    {
        auto* icon = dynamic_cast<TrackIcon*>(muse.findChildWithID("muse-chord-" + juce::String(degree)));
        if (!icon || !icon->isVisible() || icon->getToggleState() || icon->getTooltip().isEmpty() ||
            icon->getWidth() != channelButtonSize || icon->getHeight() != channelButtonSize ||
            icon->getX() != previous->getRight() + channelButtonGap || icon->getY() != allNotes->getY()) return false;
        previous = icon;
    }
    const auto chartHash = [&] {
        const auto bitmap = diagram->createComponentSnapshot(diagram->getLocalBounds());
        uint64_t hash = 0;
        for (int y = 0; y < bitmap.getHeight(); y += 2)
            for (int x = 0; x < bitmap.getWidth(); x += 2)
                hash = hash * 31 + bitmap.getPixelAt(x, y).getARGB();
        return hash;
    };
    const auto showsChordColour = [&](juce::Colour wanted) {
        const auto bitmap = diagram->createComponentSnapshot(diagram->getLocalBounds());
        for (int y = 0; y < bitmap.getHeight(); y += 2)
            for (int x = 0; x < bitmap.getWidth(); x += 2)
            {
                const auto pixel = bitmap.getPixelAt(x, y);
                const auto difference = std::abs(pixel.getHue() - wanted.getHue());
                if (std::min(difference, 1.0f - difference) < 0.03f &&
                    pixel.getSaturation() > 0.20f && pixel.getBrightness() > 0.65f) return true;
            }
        return false;
    };
    const auto captures = juce::SystemStats::getEnvironmentVariable("UDAW_MUSE_SCREENSHOTS", {});
    const auto capture = [&](const char* name) {
        if (!juce::File::isAbsolutePath(captures)) return true;
        const juce::File folder(captures);
        if (folder.createDirectory().failed()) return false;
        auto stream = folder.getChildFile(name).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
               juce::PNGImageFormat().writeImageToStream(muse.createComponentSnapshot(muse.getLocalBounds()), *stream);
    };
    if (both->getWidth() != 20 || both->getX() - degrees->getRight() != 1 ||
        sourceNotes->getX() - both->getRight() != 1 || piano->getHeight() != 20 ||
        allNotes->getY() != 13 || !capture("keys.png")) return false;
    {
        const auto size = muse.getLocalBounds();
        muse.setSize(2500, MuseLane::preferredHeight);
        if (!capture("wide.png")) return false;
        muse.setSize(size.getWidth(), size.getHeight());
    }
    {
        // The source is now in D major. Drive Muse's real controls, intercepting
        // audio requests and keeping fixture choices out of saved preferences.
        const auto wheelFailure = [](int line) {
            std::fprintf(stderr, "Muse wheel failed at MuseTests.cpp:%d\n", line);
            return false;
        };
        const auto revision = session.revision();
        const auto bounds = muse.getBounds();
        const auto originalAudition = std::move(muse.auditionSketch);
        const auto originalViewChange = std::exchange(muse.viewChanged, {});
        const juce::ScopeGuard restoreWheelTest{[&] {
            muse.setBounds(bounds);
            muse.auditionSketch = originalAudition;
            muse.viewChanged = originalViewChange;
        }};
        MuseSketch requested;
        muse.auditionSketch = [&](const MuseSketch& steps, bool, bool) { requested = steps; };
        muse.setSize(1220, MuseLane::preferredHeight);
        const auto originalChart = diagram->getBounds();
        auto* toggle = dynamic_cast<juce::Button*>(muse.findChildWithID("muse-wheel-toggle"));
        auto* tonic = button("muse-chord-1");
        auto* second = button("muse-chord-2");
        auto* seventh = button("muse-chord-7");
        if (!toggle || !tonic || !second || !seventh || !toggle->isVisible() || toggle->getToggleState() ||
            toggle->getBounds() != juce::Rectangle<int>(sourceNotes->getRight() + 1, sourceNotes->getY(), 20, 20))
            return wheelFailure(__LINE__);

        toggle->onClick();
        auto* wheel = dynamic_cast<MuseWheel*>(muse.findChildWithID("muse-wheel"));
        if (!wheel || !wheel->isVisible() || !toggle->getToggleState() || !tonic->getToggleState() ||
            !projectView().museWheel || wheel->getRight() + 12 != diagram->getX() || !muse.getLocalBounds().contains(wheel->getBounds()))
            return wheelFailure(__LINE__);
        auto& target = static_cast<juce::Component&>(*wheel);
        const auto step = [&](int key, const TrackIcon* expected) {
            return target.keyPressed(juce::KeyPress(key)) && expected->getToggleState();
        };
        if (!step(juce::KeyPress::leftKey, seventh) || !step(juce::KeyPress::rightKey, tonic) ||
            !step(juce::KeyPress::upKey, second) || !step(juce::KeyPress::downKey, tonic))
            return wheelFailure(__LINE__);
        auto* next = dynamic_cast<juce::Button*>(wheel->findChildWithID("muse-wheel-next"));
        if (!next || !next->isVisible() || !next->isEnabled()) return wheelFailure(__LINE__);
        next->onClick();
        if (!second->getToggleState()) return wheelFailure(__LINE__);

        const auto a = wheel->pitchCentre(9);
        const auto pressedAt = juce::Time::getCurrentTime();
        const auto clickEvent = [&](juce::ModifierKeys mods) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), a, mods, 0, 0, 0, 0, 0,
                                    wheel, wheel, pressedAt, a, pressedAt, 1, false);
        };
        target.mouseDown(clickEvent(juce::ModifierKeys::leftButtonModifier));
        target.mouseUp(clickEvent({}));
        if (!dominant->getToggleState() || position->getNumItems() != 3 || !capture("wheel-piano.png"))
            return wheelFailure(__LINE__);
        guitar->onClick();
        if (!wheel->isVisible() || !dominant->getToggleState() || !capture("wheel-guitar.png"))
            return wheelFailure(__LINE__);
        piano->onClick();
        full->onClick();
        auto* ideas = findSettingsControl<MuseIdeasView>(muse);
        auto* play = ideas ? dynamic_cast<juce::Button*>(ideas->findChildWithID("muse-play-chord")) : nullptr;
        if (!play || !play->isEnabled() || !requested.empty() || !dominant->getToggleState() ||
            position->getNumItems() != 4 || !capture("wheel-seventh.png")) return wheelFailure(__LINE__);
        play->onClick();
        const auto a7 = guitarChordsInKey({2, 0}, true)[4];
        if (requested.size() != 1 || requested.front().root != a7.root || requested.front().tones != a7.tones)
            return wheelFailure(__LINE__);

        auto* wheelMode = dynamic_cast<juce::ComboBox*>(muse.findChildWithID("muse-mode"));
        if (!wheelMode) return wheelFailure(__LINE__);
        wheelMode->setSelectedId(3, juce::sendNotificationSync); // Dorian keeps degree V but changes A7 to Am7.
        if (!dominant->getToggleState() || dominant->getTooltip() != "v  Am7") return wheelFailure(__LINE__);
        wheelMode->setSelectedId(1, juce::sendNotificationSync);
        triads->onClick();
        scale->setSelectedId(2, juce::sendNotificationSync);
        if (!tonic->getToggleState() || dominant->getToggleState()) return wheelFailure(__LINE__);
        scale->setSelectedId(1, juce::sendNotificationSync);
        allNotes->onClick();
        if (!allNotes->getToggleState() || play->isEnabled()) return wheelFailure(__LINE__);
        const juce::Component::SafePointer<juce::Component> closing(wheel);
        toggle->onClick();
        if (toggle->getToggleState() || projectView().museWheel || (closing && closing->isVisible()) ||
            diagram->getBounds() != originalChart ||
            session.revision() != revision) return wheelFailure(__LINE__);
    }
    const auto namesImage = chartHash();
    degrees->onClick();
    if (!degrees->getToggleState() || noteNames->getToggleState() || chartHash() == namesImage) return false;
    both->onClick();
    const auto bothImage = chartHash();
    if (!both->getToggleState() || bothImage == namesImage || degrees->getToggleState()) return false;
    const auto chordTint = juce::TextButton::buttonOnColourId;
    const auto triadTint = dominant->findColour(chordTint);
    if (showsChordColour(triadTint) || chip->findColour(chordTint) != triadTint) return false;
    dominant->onClick();
    if (allNotes->getToggleState() || !dominant->getToggleState() || dominant->getButtonText() != "V" ||
        dominant->getTooltip() != "V  A" || !position->isEnabled() || position->getNumItems() != 3 ||
        chartHash() == bothImage || !showsChordColour(triadTint) || !capture("piano.png")) return false;
    allNotes->onClick();
    if (!allNotes->getToggleState() || dominant->getToggleState() || position->isEnabled() ||
        chartHash() != bothImage) return false;
    full->onClick();
    if (!full->getToggleState() || triads->getToggleState() || chip->getButtonText() != "A7" ||
        dominant->getTooltip() != "V  A7") return false;
    const auto seventhTint = dominant->findColour(chordTint);
    if (seventhTint == triadTint || chip->findColour(chordTint) != seventhTint || showsChordColour(seventhTint)) return false;
    const auto hoverPoint = chip->getLocalBounds().getCentre().toFloat();
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent hover(juce::Desktop::getInstance().getMainMouseSource(), hoverPoint, juce::ModifierKeys{},
                                 0, 0, 0, 0, 0, chip, chip, now, hoverPoint, now, 0, false);
    static_cast<juce::Component&>(*chip).mouseEnter(hover);
    if (!chip->getToggleState() || chartHash() == bothImage || !showsChordColour(seventhTint)) return false;
    static_cast<juce::Component&>(*chip).mouseExit(hover);
    if (chip->getToggleState() || chartHash() != bothImage) return false;
    chip->onClick();
    if (!dominant->getToggleState() || allNotes->getToggleState() || position->getNumItems() != 4 ||
        !showsChordColour(seventhTint)) return false;
    triads->onClick();
    if (!triads->getToggleState() || chip->getButtonText() != "A" || !dominant->getToggleState() ||
        position->getNumItems() != 3) return false;
    allNotes->onClick();
    full->onClick();
    sourceNotes->onClick();
    const auto overlayImage = chartHash();
    if (!sourceNotes->getToggleState() || overlayImage == bothImage) return false;
    guitar->onClick();
    const auto* gallery = dynamic_cast<const MuseChordShapes*>(diagram->getViewedComponent());
    auto* mode = dynamic_cast<juce::ComboBox*>(muse.findChildWithID("muse-mode"));
    auto* fretboard = button("muse-fretboard-view");
    auto* shapeView = button("muse-chord-shapes-view");
    auto* previousFret = dynamic_cast<TrackIcon*>(muse.findChildWithID("muse-previous-fret"));
    auto* nextFret = dynamic_cast<TrackIcon*>(muse.findChildWithID("muse-next-fret"));
    const auto* fretLabel = dynamic_cast<const juce::Label*>(muse.findChildWithID("muse-fret-position"));
    const auto* laterProgression = progression->getViewedComponent()->findChildWithID("muse-progression-31");
    if (!guitar->getToggleState() || piano->getToggleState() || !gallery || gallery->minimumWidth() != 7 * 94 ||
        !mode || mode->getNumItems() != 8 || !fretboard || !shapeView || !shapeView->getToggleState() ||
        fretboard->getToggleState() || shapeView->getWidth() != channelButtonSize ||
        shapeView->getHeight() != channelButtonSize || shapeView->getX() != fretboard->getRight() + channelButtonGap ||
        shapeView->getTooltip().isEmpty() || muse.findChildWithID("muse-vertical-chord-shapes-view") ||
        !previousFret || !nextFret || previousFret->isEnabled() || !nextFret->isEnabled() ||
        !fretLabel || fretLabel->getText() != tr("Open position") || !laterProgression) return false;
    if (!easyShapes->isVisible() || easyShapes->getWidth() != channelButtonSize ||
        easyShapes->getHeight() != channelButtonSize || easyShapes->getY() != shapeView->getY() ||
        easyShapes->getX() - shapeView->getRight() != channelButtonGap) return false;
    const auto* ideasButton = button("muse-ideas-toggle");
    if (!ideasButton || ideasButton->getHeight() != channelButtonSize ||
        ideasButton->getBounds().intersects(refresh->getBounds()) || mode->getBounds().intersects(easyShapes->getBounds()) ||
        mode->getHeight() != SettingsPanel::rowHeight) return false;
    const auto easyWasOn = easyShapes->getToggleState();
    easyShapes->onClick();
    if (easyShapes->getToggleState() == easyWasOn) return false;
    easyShapes->onClick();
    if (easyShapes->getToggleState() != easyWasOn) return false;
    // The 12 px card insets, label rows and fretboard need at least 88 px.
    if (gallery->getHeight() < 88)
    {
        std::fprintf(stderr, "Muse fret diagram height %d in %d px lane.\n", gallery->getHeight(), muse.getHeight());
        return false;
    }
    const auto openShapes = chartHash();
    static_cast<juce::Component&>(*chip).mouseEnter(hover);
    if (!showsChordColour(seventhTint) || chartHash() == openShapes || !capture("guitar.png")) return false;
    static_cast<juce::Component&>(*chip).mouseExit(hover);
    if (chartHash() != openShapes) return false;
    nextFret->onClick();
    if (!previousFret->isEnabled() || fretLabel->getText() != trf("Frets {0}-{1}", {"1", "4"}) ||
        chartHash() == openShapes || !capture("guitar-frets.png")) return false;
    previousFret->onClick();
    if (chartHash() != openShapes || previousFret->isEnabled()) return false;
    fretboard->onClick();
    if (!fretboard->getToggleState() || shapeView->getToggleState() ||
        diagram->getViewedComponent() == gallery || previousFret->isVisible()) return false;
    auto* tuning = dynamic_cast<juce::ComboBox*>(muse.findChildWithID("muse-tuning"));
    if (!tuning || !tuning->isVisible() || tuning->getSelectedId() != 1 || !capture("fretboard.png")) return false;
    const auto standard = chartHash();
    tuning->setSelectedId(2, juce::sendNotificationSync);
    if (standard == chartHash() || decodeProjectView(encodeProjectView(projectView())).museTuning != 1 ||
        !capture("drop-d.png")) return false;
    tuning->setSelectedId(1, juce::sendNotificationSync);
    if (standard != chartHash()) return false;
    shapeView->onClick();
    if (diagram->getViewedComponent() != gallery || !shapeView->getToggleState() ||
        fretboard->getToggleState() || chartHash() != openShapes) return false;
    mode->setSelectedId(5, juce::sendNotificationSync);
    if (mode->getText() != tr("Lydian") || chartHash() == openShapes) return false;
    nextFret->onClick();
    const auto encoded = encodeProjectView(projectView());
    const auto* view = encoded.getDynamicObject();
    if (!view || !static_cast<bool>(view->getProperty("showThirdEye")) ||
        view->getProperty("thirdEyeTrack").toString() != track.id.toString()) return false;
    const auto selected = decodeProjectView(encoded);
    if (!selected.showMuse || selected.museTrack != track.id.toString() || !selected.museGuitar ||
        selected.museLabels != 2 || !selected.museSourceNotes || !selected.museFullChords ||
        !selected.museChordShapes || selected.museGuitarPosition != 1 || selected.museScaleMode != 4) return false;
    muse.restoreIdeas(true, true, {}, 0, 0, true, false);
    muse.setIdeaRange(0, 8);
    resized();
    auto* workspace = dynamic_cast<MuseIdeasView*>(muse.findChildWithID("muse-ideas"));
    if (!workspace)
        for (auto* child : muse.getChildren())
            if (auto* scroll = dynamic_cast<juce::Viewport*>(child))
                if (auto* page = dynamic_cast<MuseIdeasView*>(scroll->getViewedComponent())) workspace = page;
    auto* useIdea = workspace ? dynamic_cast<juce::TextButton*>(workspace->findChildWithID("muse-use-idea")) : nullptr;
    if (!useIdea || !useIdea->isEnabled()) return false;
    useIdea->onClick();
    const auto draftView = decodeProjectView(encodeProjectView(projectView()));
    if (!draftView.museIdeas || !draftView.museEasyShapes || !draftView.museFollowChords ||
        decodeMuseSketch(draftView.museSketch).size() != 4 || !capture("muse-ideas.png")) return false;
   #endif
    return true;
}

bool Editor::testGuitarHarmony()
{
    if (!testMuse()) return false;
    const auto revision = session.revision();
    showGuitarHarmony();
    if (!guitarHarmonyWindow || !guitarHarmonyWindow->isShowing() || guitarHarmonyWindow->isCurrentlyModal())
        return false;
    const juce::ScopeGuard close{[this] { guitarHarmonyWindow->closeButtonPressed(); }};
    auto* view = dynamic_cast<GuitarHarmonyView*>(guitarHarmonyWindow->getContentComponent());
    auto* root = view ? findSettingsControl<juce::ComboBox>(*view, "Root note") : nullptr;
    auto* scale = view ? findSettingsControl<juce::ComboBox>(*view, "Scale") : nullptr;
    if (!root || !scale) return false;
    view->setProjectKey({2, 3});
    if (root->getSelectedId() != 3 || scale->getSelectedId() != 4 || root->isEnabled()) return false;
    view->setProjectKey({});
    if (root->getSelectedId() != 1 || scale->getSelectedId() != 1 || !root->isEnabled() ||
        !checkedCommand(viewGuitarHarmony) || session.revision() != revision)
        return false;
    const auto cMajor = guitarChordsInKey({0, 0}, true);
    if (cMajor[0].label != "Cmaj7" || cMajor[1].label != "Dm7" || cMajor[4].label != "G7" ||
        cMajor[6].label != "Bm7b5") return false;
    const auto openA7 = guitarShapeAtPosition(guitarChordsInKey({2, 0}, true)[4], 0);
    if (!openA7 || std::find(openA7->begin(), openA7->end(), 0) == openA7->end()) return false;
    for (const auto& mode : MuseLane::parallelModes)
        for (const auto& chord : guitarChordsInScale(2, mode.intervals, true))
        {
            int positions = 0;
            for (int first = 0; first <= guitarMaximumPosition; ++first)
                if (const auto shape = guitarShapeAtPosition(chord, first))
                {
                    unsigned present = 0;
                    const auto last = first == 0 ? 4 : first + 3;
                    for (size_t string = 0; string < shape->size(); ++string)
                    {
                        const auto fret = (*shape)[string];
                        if (fret == -1) continue;
                        if (fret < first || fret > last) return false;
                        present |= 1u << ((guitarTuning[string] + fret) % 12);
                    }
                    if (present != chord.tones || guitarFingeringCount(*shape, guitarFretSpan(*shape).first) > 4) return false;
                    ++positions;
                }
            if (positions < 3) return false;
        }
    constexpr MusicalKey keys[] {{0, 0}, {4, 1}, {9, 2}, {2, 3}, {7, 4}};
    for (const auto key : keys)
        for (const auto& chord : guitarChordsInKey(key, true))
        {
            const auto shapes = guitarVoicings(chord);
            if (shapes.empty()) return false;
            for (const auto& shape : shapes)
            {
                unsigned present = 0;
                int bass = 128;
                for (size_t string = 0; string < shape.size(); ++string)
                    if (shape[string] >= 0)
                    {
                        const auto pitch = guitarTuning[string] + shape[string];
                        present |= 1u << (pitch % 12);
                        bass = std::min(bass, pitch);
                    }
                if (present != chord.tones || bass % 12 != chord.root) return false;
            }
        }
    return true;
}
}
