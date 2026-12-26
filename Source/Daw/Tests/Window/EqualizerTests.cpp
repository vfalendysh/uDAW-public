#include "../../Editor/Editor.h"

namespace studio::app
{
namespace
{
bool checkEqualizerRails()
{
    const auto luminance = [](juce::Colour colour) {
        const auto linear = [](double value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(colour.getFloatRed()) + 0.7152 * linear(colour.getFloatGreen()) +
               0.0722 * linear(colour.getFloatBlue());
    };
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_EQ_RAIL_IMAGES", {});
    for (size_t i = 0; i < colourPalettes.size(); ++i)
    {
        const juce::ScopedValueSetter palette(interfaceColours, colourPalettes[i]);
        for (const bool master : {false, true})
        {
            EqualizerView eq(master);
            eq.setSize(EqualizerView::preferredWidth, 277);
            MixSettings mix;
            mix.graphicEq.enabled = true;
            eq.update("Audio 5 EQ", mix, true);
            for (const bool selected : {false, true})
            {
                eq.setSelected(selected);
                const auto image = eq.createComponentSnapshot(eq.getLocalBounds());
                const auto name = juce::String(static_cast<int>(i)) + (master ? "-master" : "-track") +
                                  (selected ? "-selected" : "-idle");
                if (juce::File::isAbsolutePath(path))
                {
                    auto file = juce::File(path).getChildFile(name + ".png").createOutputStream();
                    if (!file || !file->setPosition(0) || file->truncate().failed() ||
                        !juce::PNGImageFormat().writeImageToStream(image, *file)) return false;
                }
                size_t checked = 0;
                for (auto* child : eq.getChildren())
                    if (auto* slider = dynamic_cast<juce::Slider*>(child))
                    {
                        const auto x = slider->getBounds().getCentreX(), y = slider->getY() + 10;
                        // Check the solid slot plus its contrasting bevel. The bevel
                        // distinguishes the same dark slot from dark channel panels.
                        if (image.getPixelAt(x, y) != juce::Colour(0xff0c1219)) return false;
                        const auto rail = luminance(image.getPixelAt(isLightScheme() ? x : x - 2, y));
                        const auto fill = luminance(image.getPixelAt(x + 6, y));
                        const auto ratio = (std::max(rail, fill) + 0.05) / (std::min(rail, fill) + 0.05);
                        if (ratio < 3.0)
                        {
                            std::fprintf(stderr, "EQ rail contrast %s band %zu = %.2f\n", name.toRawUTF8(), checked, ratio);
                            return false;
                        }
                        ++checked;
                    }
                if (checked != GraphicEq::frequencies.size()) return false;
            }
        }
    }
    return true;
}
}

bool Editor::testEqualizer()
{
    if (!checkEqualizerRails()) return false;
    auto fixture = session.arrangement();
    const auto originalTrack = fixture.tracks.front().mix.graphicEq;
    const auto originalMaster = fixture.master.mix.graphicEq;
    fixture.tracks.front().name = "A mixer channel name long enough to be clipped";
    fixture.tracks.front().plugins = {{"Example insert", {}, {}, {}, true}};
    fixture.tracks.front().mix.gain = fixture.master.mix.gain = 0.25f;
    MixerView sample;
    sample.update(fixture, false, {});
    auto* sampleViewport = dynamic_cast<juce::Viewport*>(sample.getChildComponent(0));
    if (!sampleViewport || !sample.hasAlignedButtons() || sample.getHeight() != MixerView::preferredHeight)
        return false;
    auto* firstStrip = sampleViewport->getViewedComponent()->getChildComponent(0);
    bool titleHint = false, insertHint = false;
    for (auto* child : firstStrip->getChildren())
    {
        if (auto* label = dynamic_cast<juce::Label*>(child); label && label->getText() == fixture.tracks.front().name)
            titleHint = label->getTooltip() == fixture.tracks.front().name;
        if (auto* button = dynamic_cast<TrackIcon*>(child); button && button->getTitle() == "FX")
            insertHint = button->getTooltip().contains("Example insert (Bypassed)");
    }
    if (!titleHint || !insertHint)
        return false;
    auto* sampleRow = sampleViewport->getViewedComponent();
    auto* masterStrip = sampleRow->getChildComponent(sampleRow->getNumChildComponents() - 1);
    const auto checkEffect = [](juce::Component* strip, const char* name, bool configured, bool bypass) {
        for (auto* child : strip->getChildren())
        {
            auto* button = dynamic_cast<TrackIcon*>(child);
            if (!button || button->getTitle() != name) continue;
            if (button->getToggleState() != configured ||
                !button->getTooltip().upToFirstOccurrenceOf("\n", false, false).endsWith(
                    bypass ? "Bypassed" : configured ? "Enabled" : "Off")) return false;
            const auto image = button->createComponentSnapshot(button->getLocalBounds());
            bool slash = false;
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x)
                    if (const auto pixel = image.getPixelAt(x, y); pixel.getRed() - pixel.getGreen() > 90) slash = true;
            return slash == bypass;
        }
        return false;
    };
    {
        const auto originalScheme = appPreferences.colourScheme;
        const juce::ScopeGuard restoreScheme {[&] { useColourScheme(originalScheme); }};
        useColourScheme(AppPreferences::ColourScheme::studioSand);
        auto example = fixture;
        example.tracks.resize(1);
        example.tracks.front().name = "Audio 8";
        MixerView comparison;
        comparison.update(example, false, {});
        auto* comparisonViewport = dynamic_cast<juce::Viewport*>(comparison.getChildComponent(0));
        auto* channels = comparisonViewport ? comparisonViewport->getViewedComponent() : nullptr;
        if (!channels || channels->getNumChildComponents() != 2) return false;
        auto* channel = channels->getChildComponent(0);
        auto* masterChannel = channels->getChildComponent(1);
        example.tracks.front().mix.graphicEq.enabled = example.master.mix.graphicEq.enabled = true;
        comparison.toggleTrackEqualizer(0, example.tracks.front());
        comparison.setMasterEqualizerOpen(true);
        for (bool trackOn : {false, true})
        {
            example.tracks.front().mix.effectsEnabled = trackOn;
            example.master.mix.effectsEnabled = !trackOn;
            comparison.update(example, false, trackOn ? 0 : -1);
            if (!checkEffect(channel, "FX", trackOn, !trackOn) ||
                !checkEffect(channel, "Track EQ", true, !trackOn) ||
                !checkEffect(masterChannel, "FX", !trackOn, trackOn) ||
                !checkEffect(masterChannel, "Master EQ", true, trackOn)) return false;
            const auto base = juce::SystemStats::getEnvironmentVariable("UDAW_LINKED_EQ_SCREENSHOT", {});
            if (juce::File::isAbsolutePath(base))
            {
                auto output = juce::File(base).getSiblingFile(trackOn ? "track-active.png" : "master-active.png").createOutputStream();
                if (!output || !output->setPosition(0) || output->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(channels->createComponentSnapshot(channels->getLocalBounds()), *output)) return false;
            }
        }
    }
    const auto normalWidth = firstStrip->getWidth();
    juce::Button* collapseStrip = nullptr;
    for (auto* child : firstStrip->getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getTooltip() == "Compact mixer strip")
            collapseStrip = button;
    if (!collapseStrip || !collapseStrip->isVisible())
        return false;
    collapseStrip->onClick();
    if (firstStrip->getWidth() >= normalWidth || masterStrip->getWidth() != normalWidth || !sample.hasAlignedButtons())
        return false;
    TrackBadgeButton* badge = nullptr;
    TrackIcon* compactSettings = nullptr;
    juce::Slider* compactGain = nullptr;
    int visibleControls = 0;
    for (auto* child : firstStrip->getChildren())
    {
        if (!child->isVisible()) continue;
        ++visibleControls;
        if (auto* icon = dynamic_cast<TrackBadgeButton*>(child)) badge = icon;
        if (auto* button = dynamic_cast<TrackIcon*>(child)) compactSettings = button;
        if (auto* slider = dynamic_cast<juce::Slider*>(child)) compactGain = slider;
    }
    if (visibleControls != 3 || !badge || badge->getTooltip() != fixture.tracks.front().name ||
        !compactGain || compactGain->getTitle() != "Gain" || !compactSettings || compactSettings->getTitle() != "Track settings")
        return false;
    {
        const juce::Component::SafePointer<juce::Component> previous(juce::Component::getCurrentlyFocusedComponent());
        sample.update(fixture, false, 0);
        addAndMakeVisible(sample);
        const juce::ScopeGuard restore {[&] {
            removeChildComponent(&sample);
            if (previous && previous->isShowing()) previous->grabKeyboardFocus();
        }};
        const auto bounds = firstStrip->getLocalBounds();
        const auto selected = firstStrip->createComponentSnapshot(bounds);
        firstStrip->grabKeyboardFocus();
        const auto focused = firstStrip->createComponentSnapshot(bounds);
        const auto marker = bounds.withHeight(12).withSizeKeepingCentre(12, 2);
        int changed = 0;
        for (int y = 0; y < bounds.getHeight(); ++y)
            for (int x = 0; x < bounds.getWidth(); ++x)
                if (selected.getPixelAt(x, y) != focused.getPixelAt(x, y))
                {
                    if (!marker.contains(x, y))
                    {
                        std::fprintf(stderr, "Compact Mixer focus changed the strip outside the marker at %d, %d.\n", x, y);
                        return false;
                    }
                    ++changed;
                }
        if (!firstStrip->hasKeyboardFocus(false) || !sample.isChannelSelected(0) || changed < 12)
        {
            std::fprintf(stderr, "Missing compact Mixer focus marker (%d pixels changed).\n", changed);
            return false;
        }
    }
    int settingsTrack = -1;
    sample.settings = [&settingsTrack](int index) { settingsTrack = index; };
    compactSettings->onClick();
    const auto now = juce::Time::getCurrentTime();
    const auto point = badge->getLocalBounds().getCentre().toFloat();
    const juce::MouseEvent doubleClick(juce::Desktop::getInstance().getMainMouseSource(), point,
        juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, badge, badge, now, point, now, 2, false);
    firstStrip->mouseDoubleClick(doubleClick);
    if (settingsTrack != 0 || !sample.allStripsCompact(false) || firstStrip->getWidth() != normalWidth)
        return false;
    sample.setAllStripWidths(true);
    ProjectView compactView;
    std::vector<juce::Uuid> ids;
    for (const auto& track : fixture.tracks) ids.push_back(track.id);
    sample.saveLayout(compactView, ids);
    const auto restoredWidths = decodeProjectView(encodeProjectView(compactView));
    if (!sample.allStripsCompact(true) || !sample.hasAlignedButtons() || !restoredWidths.compactMixerMaster ||
        restoredWidths.compactMixerTracks.size() != fixture.tracks.size() || restoredWidths != compactView)
        return false;
    sample.setAllStripWidths(false);
    sample.restoreLayout(restoredWidths);
    sample.update(fixture, false, {});
    if (!sample.allStripsCompact(true))
        return false;
    sample.setAllStripWidths(false);
    if (!sample.allStripsCompact(false) || !sample.hasAlignedButtons())
        return false;
    const auto checkMeterPixels = [](juce::Component& strip) {
        const auto picture = strip.createComponentSnapshot(strip.getLocalBounds());
        constexpr int buttonBottom = 2 * mixerPanelPadding + mixerBadgeSize + channelButtonSize;
        constexpr int gapMiddle = buttonBottom + mixerPanelPadding / 2;
        constexpr int meterX = mixerPanelPadding + mixerBadgeSize / 2;
        const auto empty = picture.getPixelAt(meterX, gapMiddle);
        int paintedButtonsEnd = gapMiddle;
        while (paintedButtonsEnd > buttonBottom - channelButtonSize && picture.getPixelAt(meterX, paintedButtonsEnd - 1) == empty)
            --paintedButtonsEnd;
        int paintedFrameStart = picture.getHeight();
        while (paintedFrameStart > gapMiddle && picture.getPixelAt(meterX, paintedFrameStart - 1) != empty)
            --paintedFrameStart;
        const auto edges = [&](int x) {
            int top = gapMiddle, bottom = paintedFrameStart;
            while (top < bottom && picture.getPixelAt(x, top) == empty)
                ++top;
            while (bottom > top && picture.getPixelAt(x, bottom - 1) == empty)
                --bottom;
            return juce::Range<int>(top, bottom);
        };
        const auto meter = edges(meterX);
        const auto rail = edges(strip.getWidth() / 2);
        return !meter.isEmpty() && meter == rail && paintedFrameStart < picture.getHeight() &&
               meter.getStart() - paintedButtonsEnd == mixerPanelPadding &&
               paintedFrameStart - meter.getEnd() == mixerPanelPadding;
    };
    if (!checkMeterPixels(*firstStrip) || !checkMeterPixels(*masterStrip))
        return false;
    sample.update(fixture, false, 0);
    if (!checkMeterPixels(*firstStrip))
        return false;
    updateControls();
    const auto findButton = [](juce::Component& component, const char* title = "Graphic EQ") -> juce::Button* {
        for (auto* child : component.getChildren())
            if (auto* button = dynamic_cast<TrackIcon*>(child); button && button->getTitle() == title && button->isVisible())
                return button;
        return nullptr;
    };
    auto* trackButton = findButton(*trackHeaders.front());
    auto* masterButton = findButton(masterHeader);
    if (!trackButton || !masterButton)
        return false;
    trackButton->onClick();
    auto* form = equalizerWindow == nullptr ? nullptr : dynamic_cast<EqualizerView*>(equalizerWindow->getContentComponent());
    if (!form || form->getWidth() != EqualizerView::preferredWidth || form->getHeight() != mixerView.channelStripHeight())
        return false;
    TrackIcon* useEq = nullptr;
    TrackIcon* useWave = nullptr;
    TrackIcon* useSpectrum = nullptr;
    TrackIcon* bass = nullptr;
    TrackIcon* flat = nullptr;
    juce::Slider* band = nullptr;
    const juce::Component* graph = nullptr;
    std::vector<TrackIcon*> controls;
    for (auto* child : form->getChildren())
    {
        if (auto* button = dynamic_cast<TrackIcon*>(child); button && button->isVisible())
        {
            controls.push_back(button);
            if (button->getTitle() == "Use EQ") useEq = button;
            if (button->getTitle() == "Wave") useWave = button;
            if (button->getTitle() == "Spectrum") useSpectrum = button;
            if (button->getTitle() == "Bass Boost") bass = button;
            if (button->getTitle() == "Flat") flat = button;
        }
        if (auto* fader = dynamic_cast<juce::Slider*>(child); fader && fader->getTitle() == "800 Hz")
            band = fader;
        if (child->getTitle() == "EQ curve")
            graph = child;
    }
    if (!useEq || !useWave || !useSpectrum || !bass || !flat || !band || band->isEnabled() || bass->isEnabled() ||
        controls.size() != 8 || form->wantsSpectrum() || !useSpectrum->isEnabled())
        return false;
    useSpectrum->setToggleState(true, juce::dontSendNotification);
    if (!form->wantsSpectrum()) return false;
    form->setSpectrumVisible(false);
    if (useEq->getX() != mixerPanelPadding || useEq->getY() != mixerBadgeSize + 2 * mixerPanelPadding)
        return false;
    if (!graph || graph->getX() != mixerPanelPadding || form->getWidth() - graph->getRight() != mixerPanelPadding ||
        graph->getY() - useEq->getBottom() != mixerPanelPadding)
        return false;
    const auto bandValue = band->getValue();
    band->setValue(0, juce::dontSendNotification);
    const auto eqRail = form->createComponentSnapshot({band->getBounds().getCentreX(), graph->getBottom(), 1,
                                                       mixerPanelPadding + 1});
    band->setValue(bandValue, juce::dontSendNotification);
    for (int y = 0; y < mixerPanelPadding; ++y)
        if (eqRail.getPixelAt(0, y) != panel)
            return false;
    if (eqRail.getPixelAt(0, mixerPanelPadding) == panel)
        return false;
    for (size_t i = 0; i < controls.size(); ++i)
        if (controls[i]->getWidth() != channelButtonSize || controls[i]->getHeight() != channelButtonSize ||
            controls[i]->getY() != useEq->getY() || controls[i]->getTooltip().isEmpty() ||
            (i > 0 && controls[i]->getX() - controls[i - 1]->getRight() != channelButtonGap))
            return false;
    useEq->setToggleState(true, juce::dontSendNotification);
    useEq->onClick();
    useWave->setToggleState(true, juce::dontSendNotification);
    band->setValue(5, juce::sendNotificationSync);
    const auto mix = session.arrangement();
    if (!mix.tracks.front().mix.graphicEq.enabled || mix.tracks.front().mix.graphicEq.gains[6] != 5 ||
        mix.tracks.front().mix.graphicEq.gains[5] != 1.0f ||
        mix.tracks.front().mix.graphicEq.gains[4] != 0.5f ||
        mix.master.mix.graphicEq != originalMaster || !trackButton->getToggleState())
        return false;
    band->onDragStart();
    for (const auto gain : {5.1, 5.2, 5.3, 5.4, 5.5})
        band->setValue(gain, juce::sendNotificationSync);
    const auto moved = session.arrangement().tracks.front().mix.graphicEq.gains;
    if (moved[6] != 5.5f || moved[5] != 1.1f || moved[4] != 0.6f)
        return false;
    band->setValue(5, juce::sendNotificationSync);
    band->onDragEnd();
    if (session.arrangement().tracks.front().mix.graphicEq != mix.tracks.front().mix.graphicEq)
        return false;
    bass->onClick();
    if (!bass->getToggleState() || session.arrangement().tracks.front().mix.graphicEq.gains.front() != 4.0f)
        return false;
    flat->onClick();
    if (!flat->getToggleState() || bass->getToggleState() ||
        session.arrangement().tracks.front().mix.graphicEq.gains != GraphicEq{}.gains)
        return false;
    equalizerWindow->exitModalState(0);
    masterButton->onClick();
    if (!mixerView.isVisible() || !mixerView.isMasterEqualizerOpen())
        return false;
    auto* mixerViewport = dynamic_cast<juce::Viewport*>(mixerView.getChildComponent(0));
    auto* mixerRows = mixerViewport != nullptr ? mixerViewport->getViewedComponent() : nullptr;
    if (mixerRows == nullptr)
        return false;
    EqualizerView* masterEq = nullptr;
    for (auto* child : mixerRows->getChildren())
        if (auto* equalizer = dynamic_cast<EqualizerView*>(child))
            masterEq = equalizer;
    if (!masterEq || masterEq->getY() != 0 || masterEq->getHeight() != mixerView.channelStripHeight() ||
        masterEq->getWidth() > EqualizerView::preferredWidth || masterEq->getWidth() < EqualizerView::minimumWidth)
        return false;
    const auto& eqControls = masterEq->getChildren();
    if (std::none_of(eqControls.begin(), eqControls.end(), [](const juce::Component* child) {
            const auto* label = dynamic_cast<const juce::Label*>(child);
            return label && label->getText() == "Master EQ" &&
                label->getX() == mixerPanelPadding + mixerBadgeSize + mixerPanelPadding / 2;
        }))
        return false;
    mixerView.setMasterSpectrumEnabled(true);
    if (!mixerView.wantsSpectrum())
        return false;
    mixerView.setMasterSpectrumEnabled(false);
    auto* mixerStrip = mixerRows->getChildComponent(0);
    auto* mixerEqButton = mixerStrip ? findButton(*mixerStrip, "Track EQ") : nullptr;
    if (!mixerEqButton)
        return false;
    auto* masterMixerStrip = mixerRows->getChildComponent(static_cast<int>(fixture.tracks.size()));
    const auto paintedLink = [mixerRows](const juce::Component& strip, int gap) {
        return mixerRows->createComponentSnapshot({strip.getRight() + gap / 2, strip.getBounds().getCentreY() - 20, 1, 41});
    };
    const auto masterEqGap = masterEq->getX() - masterMixerStrip->getRight();
    const auto masterLink = paintedLink(*masterMixerStrip, masterEqGap);
    const auto emptyTrackGap = paintedLink(*mixerStrip, masterEqGap);
    if (masterLink.getPixelAt(0, 20) == masterLink.getPixelAt(0, 0))
        return false;
    mixerEqButton->onClick();
    if ((equalizerWindow && equalizerWindow->isCurrentlyModal()) || !mixerView.isMasterEqualizerOpen())
        return false;
    EqualizerView* inlineEq = nullptr;
    for (auto* child : mixerRows->getChildren())
        if (auto* equalizer = dynamic_cast<EqualizerView*>(child); equalizer && equalizer != masterEq)
            inlineEq = equalizer;
    if (!inlineEq || inlineEq->getX() - mixerStrip->getRight() != masterEqGap ||
        inlineEq->getY() != mixerStrip->getY() || inlineEq->getHeight() != mixerStrip->getHeight())
        return false;
    const auto frameColour = [](juce::Component& eq) {
        return eq.createComponentSnapshot({eq.getWidth() / 2, 2, 1, 1}).getPixelAt(0, 0);
    };
    if (frameColour(*inlineEq) != panel.brighter(0.15f) || frameColour(*masterEq) != panel) return false;
    const auto clickEq = [&](juce::Component& target) {
        const auto now = juce::Time::getCurrentTime();
        const auto point = target.getLocalBounds().getCentre().toFloat();
        mixerView.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &target, &target, now, point, now, 1, false));
    };
    clickEq(*masterEq);
    if (!masterSelected || !mixerView.isChannelSelected(-1) ||
        frameColour(*inlineEq) != panel || frameColour(*masterEq) != panel.brighter(0.15f)) return false;
    if (!inlineEq->getNumChildComponents()) return false;
    clickEq(*inlineEq->getChildComponent(0));
    if (masterSelected || timeline.selectedTrack != 0 || !mixerView.isChannelSelected(0)) return false;
    if (frameColour(*inlineEq) != panel.brighter(0.15f) || frameColour(*masterEq) != panel) return false;
    const auto eqCapture = juce::SystemStats::getEnvironmentVariable("UDAW_LINKED_EQ_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(eqCapture))
    {
        auto stream = juce::File(eqCapture).createOutputStream();
        const auto crop = mixerStrip->getBounds().getUnion(inlineEq->getBounds());
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(mixerRows->createComponentSnapshot(crop), *stream)) return false;
    }
    {
        const auto originalScheme = appPreferences.colourScheme;
        const juce::ScopeGuard restoreScheme {[&] { useColourScheme(originalScheme); }};
        using Scheme = AppPreferences::ColourScheme;
        for (auto scheme : {Scheme::windowsLight, Scheme::studioSand, Scheme::slateMist})
        {
            useColourScheme(scheme);
            const auto active = frameColour(*inlineEq);
            if (active != frameColour(*mixerStrip) || frameColour(*masterEq) != panel ||
                active.getPerceivedBrightness() + 0.10f >= panel.getPerceivedBrightness()) return false;
            if (juce::File::isAbsolutePath(eqCapture))
            {
                const auto file = juce::File(eqCapture).getSiblingFile(scheme == Scheme::windowsLight ?
                    "eq-windows-light.png" : scheme == Scheme::studioSand ? "eq-studio-sand.png" : "eq-slate-mist.png");
                auto output = file.createOutputStream();
                const auto crop = mixerStrip->getBounds().getUnion(masterEq->getBounds());
                if (!output || !output->setPosition(0) || output->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(mixerRows->createComponentSnapshot(crop), *output))
                    return false;
            }
            clickEq(*masterEq);
            if (frameColour(*inlineEq) != panel || frameColour(*mixerStrip) != panel ||
                frameColour(*masterEq) != active || frameColour(*masterMixerStrip) != active) return false;
            clickEq(*inlineEq->getChildComponent(0));
        }
    }
    inlineEq->setSpectrumVisible(true);
    bool seesSpectrum = false;
    mixerView.forEachVisibleTrackSpectrum([&](const juce::Uuid& id, EqualizerView& view) {
        seesSpectrum |= id == fixture.tracks.front().id && &view == inlineEq;
    });
    if (!seesSpectrum) return false;
    if (paintedLink(*mixerStrip, masterEqGap).getPixelAt(0, 20) == emptyTrackGap.getPixelAt(0, 20))
        return false;
    juce::Slider* inlineBand = nullptr;
    for (auto* child : inlineEq->getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child); slider && slider->getTitle() == "800 Hz")
            inlineBand = slider;
    if (!inlineBand || !inlineBand->isEnabled())
        return false;
    inlineBand->setValue(-3, juce::sendNotificationSync);
    const auto edited = session.arrangement();
    const auto savedMixer = decodeProjectView(encodeProjectView(projectView()));
    if (edited.tracks.front().mix.graphicEq.gains[6] != -3.0f || edited.master.mix.graphicEq != originalMaster ||
        savedMixer.mixerTrackEqualizers != std::vector{edited.tracks.front().id.toString()} || !savedMixer.showMasterEq)
        return false;
    sample.restoreLayout(savedMixer);
    sample.update(edited, false, {});
    auto* restoredEq = dynamic_cast<EqualizerView*>(sampleRow->getChildComponent(sampleRow->getNumChildComponents() - 1));
    if (!restoredEq || restoredEq->getX() <= firstStrip->getRight() || restoredEq->getHeight() != firstStrip->getHeight())
        return false;
    const auto findClose = [](const EqualizerView& view) -> MixerCornerButton* {
        for (auto* child : view.getChildren())
            if (auto* button = dynamic_cast<MixerCornerButton*>(child); button && button->isVisible() &&
                button->getBounds() == juce::Rectangle<int>(view.getWidth() - 20, 4, 16, 16))
                return button;
        return nullptr;
    };
    auto* trackClose = findClose(*inlineEq);
    auto* masterClose = findClose(*masterEq);
    if (!trackClose || !masterClose)
        return false;
    selectMixerChannel(-1);
    trackClose->onClick();
    if (!mixerView.isChannelSelected(0) || !projectView().mixerTrackEqualizers.empty() ||
        paintedLink(*mixerStrip, masterEqGap).getPixelAt(0, 20) != emptyTrackGap.getPixelAt(0, 20))
        return false;
    masterClose->onClick();
    if (!mixerView.isChannelSelected(-1) || mixerView.isMasterEqualizerOpen() ||
        session.arrangement().tracks.front().mix.graphicEq.gains[6] != -3.0f)
        return false;
    setEqualizer(session.arrangement().tracks.front().id, originalTrack, true);
    return trackButton->isVisible() && masterButton->isVisible();
}
}
