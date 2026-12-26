#include "../../Editor/Editor.h"
#include "../Studio/StudioFixtures.h"
#include "../../AutoLooperView.h"
#include "../../LevelMetersView.h"
#include "../../RecordingToolsView.h"
#include "../../ReferenceComparison.h"
#include "../../TunerView.h"
#include "FindSettingsControl.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool testMasterVisualScenes(MasterVisualizer&, const juce::File&);

bool Editor::testFaderGestures()
{
    juce::TemporaryFile config(".json");
    studio_tests::TestDevice device(48000);
    auto fixture = std::make_unique<Editor>(config.getFile(), false);
    fixture->setSize(1440, 980);
    auto& engine = fixture->session;
    PreparedProject project;
    auto source = std::make_shared<AudioSource>();
    source->rate = 48000;
    source->samples.setSize(2, 48000 * 4);
    source->samples.clear();
    for (int i = 0; i < 64; ++i)
    {
        auto& track = project.arrangement.tracks.emplace_back();
        track.name = "Fader " + juce::String(i + 1);
        Clip clip {source, 0, 0, source->duration()};
        clip.track = i;
        clip.gainEnvelope.resize(Clip::maxGainPoints);
        for (size_t k = 0; k < clip.gainEnvelope.size(); ++k)
            clip.gainEnvelope[k] = {k * 0.01, 0.9f};
        project.arrangement.clips.push_back(std::move(clip));
    }
    if (engine.installProject(std::move(project), false).isNotEmpty()) return false;
    engine.audioDeviceAboutToStart(&device);
    const juce::ScopeGuard stop{[&] { engine.stop(); engine.audioDeviceStopped(); }};
    fixture->setMixerVisible(true);
    fixture->updateControls();
    if (fixture->trackHeaders.size() != 64) return false;
    const auto gainOf = [](juce::Component& component) -> juce::Slider* {
        for (auto* child : component.getChildren())
            if (auto* slider = dynamic_cast<juce::Slider*>(child); slider && (slider->getTitle() == tr("Gain") || slider->getTitle() == tr("Master gain")))
                return slider;
        return nullptr;
    };
    juce::AudioBuffer<float> block(2, 256);
    for (bool running : {false, true})
    {
        if (running) engine.togglePlayback();
        const auto baseline = fixture->controlRefreshCount;
        std::vector<double> times;
        for (int index : {-1, 0})
        {
            auto* strip = gainOf(fixture->mixerView.testFaderStrip(index));
            auto* header = gainOf(index < 0 ? fixture->masterHeader : *fixture->trackHeaders.front());
            if (!strip || !header || !strip->isEnabled() || !header->isEnabled()) return false;
            for (auto* from : {strip, header})
            {
                auto* mirror = from == strip ? header : strip;
                from->onDragStart();
                for (int i = 0; i < 120; ++i)
                {
                    const double db = (from == strip ? -24.0 : -12.0) + i * 0.1;
                    const auto before = juce::Time::getMillisecondCounterHiRes();
                    from->setValue(db, juce::sendNotificationSync);
                    times.push_back(juce::Time::getMillisecondCounterHiRes() - before);
                    if (std::abs(mirror->getValue() - db) > 0.001) return false;
                    if (running)
                        engine.audioDeviceIOCallbackWithContext(nullptr, 0, block.getArrayOfWritePointers(), 2, 256, {});
                }
                from->onDragEnd();
            }
        }
        if (engine.isPlaying() != running || fixture->controlRefreshCount != baseline ||
            !fixture->saveButton.getToggleState()) return false;
        std::sort(times.begin(), times.end());
        std::fprintf(stderr, "64-channel %s faders, %zu updates, 0 full refreshes, p95 %.3f ms, max %.3f ms.\n",
                     running ? "playing" : "stopped", times.size(), times[times.size() * 95 / 100], times.back());
    }
    engine.stop();
    if (!engine.undo() || !juce::approximatelyEqual(engine.arrangement().tracks[0].mix.gain,
                                                    juce::Decibels::decibelsToGain(-12.1f))) return false;
    return engine.redo() && juce::approximatelyEqual(engine.arrangement().tracks[0].mix.gain,
                                                      juce::Decibels::decibelsToGain(-0.1f));
}

bool Editor::testArranger()
{
    // Measure the idle arrangement. The save workflow checks both active notice layouts.
    const juce::ScopedValueSetter noNotices(appPreferences.notificationPosition, AppPreferences::NotificationPosition::off);
    fileToast.hide();
    toast.hide();
    if (!testArrangerPedalboard()) return false;

    const auto priorTransport = preferences.read().looperTransport;
    constexpr double projectTempo = 98.0;
    auto manualTransport = priorTransport;
    manualTransport.useProjectTempo = false;
    manualTransport.tempo = 110.0;
    if (!preferences.saveLooperTransport(manualTransport)) return false;
    {
        const juce::ScopedValueSetter tempoAtPlayhead(bar.bpm, projectTempo);
        const juce::ScopedValueSetter noOverrides(bar.tempoChanges, std::vector<TempoChange>{});
        autoLooperButton.onClick();
    }
    if (!preferences.saveLooperTransport(priorTransport)) return false;
    if (!checkedCommand(viewAutoLooper) || !autoLooperWindow->isCurrentlyModal() || autoLooperWindow->isAlwaysOnTop() ||
        !isCurrentlyBlockedByAnotherModalComponent() ||
        dynamic_cast<AutoLooperView*>(autoLooperWindow->getContentComponent()) == nullptr)
        return false;
    const auto looperSetup = looperSession.arrangement();
    if (looperSetup.tracks.size() != 1 || looperSetup.tracks.front().name != "Auto Looper" ||
        looperSetup.tracks.front().inputDevice.isNotEmpty() || looperSetup.bpm != projectTempo ||
        !looperUsesProjectTempo || autoLooper().transportSettings(true).tempo != projectTempo)
        return false;
    const auto looperChildren = autoLooper().getChildren();
    const auto looperControl = [&](const char* title) -> juce::Component* {
        for (auto* child : looperChildren)
            if (child->getTitle() == tr(title)) return child;
        return nullptr;
    };
    auto* looperStop = dynamic_cast<TransportButton*>(looperControl("Stop"));
    auto* looperSettings = dynamic_cast<TransportButton*>(looperControl("Looper Settings"));
    const auto* looperInput = dynamic_cast<juce::Label*>(looperControl("Input"));
    const TransportClock* looperTempo = nullptr;
    const juce::Label* looperStatus = nullptr;
    for (auto* child : looperChildren)
    {
        if (auto* tempo = dynamic_cast<TransportClock*>(child)) looperTempo = tempo;
        if (auto* label = dynamic_cast<juce::Label*>(child); label && label != looperInput) looperStatus = label;
    }
    if (!looperStop || !looperSettings || !looperInput || looperStop->getWidth() != stop.getWidth() ||
        looperStop->getHeight() != stop.getHeight() || looperSettings->getWidth() != stop.getWidth() ||
        looperSettings->getHeight() != stop.getHeight() || looperInput->getY() <= looperSettings->getBottom() ||
        looperStop->getY() <= looperInput->getBottom() || looperInput->getBounds().getCentreX() != autoLooper().getWidth() / 2 ||
        looperStop->getTooltip().isEmpty() || looperSettings->getTooltip().isEmpty())
        return false;
    if (!looperTempo || !looperStatus || looperTempo->getY() != looperSettings->getY()) return false;
    for (auto* child : looperChildren)
        if (dynamic_cast<TransportButton*>(child) && (!autoLooper().getLocalBounds().contains(child->getBounds()) ||
            (child->getY() != looperSettings->getY() && child->getY() != looperStop->getY()))) return false;
    const auto looperImage = autoLooper().createComponentSnapshot(autoLooper().getLocalBounds());
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_AUTO_LOOPER_SCREENSHOT", {});
        juce::File::isAbsolutePath(path))
    {
        auto image = juce::File(path).createOutputStream();
        if (!image || !image->setPosition(0) || image->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(looperImage, *image)) return false;
    }
    const auto left = looperTempo->getX(), right = looperSettings->getRight();
    const auto isPanel = [&](int x, int y) { return looperImage.getPixelAt(x, y) == AudioToolStyle::displayBackground; };
    constexpr auto looperPadding = SettingsPanel::padding;
    const auto panelTop = looperSettings->getBottom() + looperPadding;
    const auto panelBottom = looperStatus->getY() - looperPadding;
    const auto panelCentre = looperInput->getBounds().getCentreX();
    const auto* loopGain = dynamic_cast<juce::Slider*>(looperControl("Loop output level"));
    const auto* performanceGain = dynamic_cast<juce::Slider*>(looperControl("Performance output level"));
    const auto dialCentre = (panelTop + panelBottom) / 2;
    const auto diameter = std::min(224.0f, 0.5f * (right - left - 3 * AudioToolStyle::displayPadding));
    const auto readoutLift = juce::roundToInt(diameter / 8.0f);
    constexpr auto captionHeight = 20, textGap = 7;
    const auto statusBottom = dialCentre - readoutLift + AudioToolStyle::readoutHeight / 2 + textGap + captionHeight;
    if (!loopGain || !performanceGain || loopGain->getY() - statusBottom != textGap ||
        loopGain->getY() != performanceGain->getY() || loopGain->getRight() >= panelCentre ||
        performanceGain->getX() <= panelCentre)
        return false;
    // Check the dial interiors independently of the surrounding panel and ring.
    for (const auto scheme : {AppPreferences::ColourScheme::studioSand, AppPreferences::ColourScheme::windowsLight,
                              AppPreferences::ColourScheme::oceanBlue})
    {
        const auto index = static_cast<size_t>(scheme);
        const juce::ScopedValueSetter palette(interfaceColours, colourPalettes[index]);
        AutoLooperView preview;
        preview.setTransportWidths(stop.getWidth(), meterMenu.getWidth(), stop.getWidth());
        preview.setTransport(autoLooper().transportSettings(true));
        preview.setInput("Audio 1", true, true);
        const auto frame = preview.createComponentSnapshot(preview.getLocalBounds());
        for (const auto* gain : {loopGain, performanceGain})
        {
            const auto inside = frame.getPixelAt(gain->getBounds().getCentreX() + 55, dialCentre + 24);
            if (std::abs(inside.getPerceivedBrightness() - background.getPerceivedBrightness()) > 0.16f)
                return false;
        }
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_AUTO_LOOPER_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(path))
        {
            const auto output = juce::File(path).getSiblingFile(
                juce::String("looper-") + juce::String(static_cast<int>(index)) + ".png").createOutputStream();
            if (!output || !output->setPosition(0) || output->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(frame, *output)) return false;
        }
    }
    const auto inputY = looperInput->getY();
    // The panel and status row are unchanged. Both rows of controls now use 36 px keys.
    constexpr int looperHeight = 356 + 2 * 36 + AudioToolStyle::statusHeight + 5 * looperPadding;
    if (autoLooper().getHeight() != looperHeight || left != looperPadding || autoLooper().getWidth() - right != looperPadding ||
        looperTempo->getY() != looperPadding || autoLooper().getHeight() - looperStop->getBottom() != looperPadding ||
        looperStop->getY() - looperStatus->getBottom() != looperPadding ||
        panelBottom - looperInput->getBottom() != looperPadding ||
        isPanel(left - 1, inputY) || isPanel(right, inputY) ||
        !isPanel(left + 2, inputY) || !isPanel(right - 3, inputY) ||
        isPanel(panelCentre, panelTop - 1) || isPanel(panelCentre, panelBottom) ||
        !isPanel(panelCentre, panelTop + 2) || !isPanel(panelCentre, panelBottom - 3) ||
        !isPanel(left + 4, panelTop + 4)) return false;
    const auto inputColour = [&] { return looperInput->findColour(juce::Label::textColourId); };
    if (inputColour() != inputStatusColour(false, false)) return false;
    autoLooper().setInput("Test input", true, true);
    for (const auto phase : {Session::AutoLooperPhase::countIn, Session::AutoLooperPhase::recordingLoop,
                             Session::AutoLooperPhase::recordingPerformance, Session::AutoLooperPhase::idle})
    {
        Session::AutoLooperProgress state;
        state.phase = phase;
        autoLooper().update(state, phase != Session::AutoLooperPhase::idle);
        const auto recording = phase == Session::AutoLooperPhase::recordingLoop ||
                               phase == Session::AutoLooperPhase::recordingPerformance;
        if (inputColour() != inputStatusColour(true, recording)) return false;
        if (recording)
        {
            state.busPeaks = phase == Session::AutoLooperPhase::recordingLoop ? std::array{0.5f, 0.0f} : std::array{0.0f, 0.5f};
            autoLooper().update(state, true);
            const auto meters = autoLooper().createComponentSnapshot(autoLooper().getLocalBounds());
            const auto lit = [&](const juce::Slider& gain) {
                const auto rail = gain.getBounds().reduced(faderInset, 0);
                for (int x = rail.getX(); x < rail.getRight(); ++x)
                {
                    const auto colour = meters.getPixelAt(x, rail.getBottom() + 7);
                    // An unlit Ocean segment is already green relative to red.
                    // The active lamp is brighter for every meter palette.
                    if (colour.getBrightness() > 0.68f) return true;
                }
                return false;
            };
            if (lit(*loopGain) != (state.busPeaks[0] > 0) || lit(*performanceGain) != (state.busPeaks[1] > 0))
                return false;
        }
    }
    autoLooper().setInput("No input selected", false, false);
    showAutoLooperSettings();
    if (!looperSettingsWindow || !looperSettingsWindow->isCurrentlyModal() ||
        !autoLooperWindow->isCurrentlyBlockedByAnotherModalComponent() || !isCurrentlyBlockedByAnotherModalComponent() ||
        !testChannelSettingsLayout(*looperSettingsWindow->getContentComponent(), true, true))
        return false;
    auto& looperForm = *looperSettingsWindow->getContentComponent();
    const auto originalOptions = looperSession.getAutoLooperOptions();
    findSettingsControl<juce::TabbedComponent>(looperForm)->setCurrentTabIndex(2);
    auto* clickAfterLoop = findSettingsControl<juce::ToggleButton>(looperForm, "Turn off metronome after the base loop");
    auto* performanceLead = findSettingsControl<juce::ToggleButton>(looperForm, "Count in before performance");
    auto* align = findSettingsControl<juce::ToggleButton>(looperForm, "Align first strum");
    auto* fit = findSettingsControl<juce::ToggleButton>(looperForm, "Fit loop timing");
    auto* smooth = findSettingsControl<juce::ToggleButton>(looperForm, "Smooth loop join");
    auto* cancelLooperSettings = findSettingsControl<juce::TextButton>(looperForm, "Cancel");
    if (!clickAfterLoop || !performanceLead || !cancelLooperSettings || !align || !fit || !smooth ||
        !align->isEnabled() || !fit->isEnabled() || !smooth->isEnabled()) return false;
    clickAfterLoop->setToggleState(!originalOptions.stopMetronome, juce::dontSendNotification);
    clickAfterLoop->onClick();
    performanceLead->setToggleState(!originalOptions.countInPerformance, juce::dontSendNotification);
    performanceLead->onClick();
    smooth->setToggleState(!originalOptions.cleanup.smoothJoin, juce::dontSendNotification);
    smooth->onClick();
    const auto previewed = looperSession.getAutoLooperOptions();
    if (previewed.stopMetronome == originalOptions.stopMetronome || previewed.countInPerformance == originalOptions.countInPerformance ||
        previewed.cleanup.smoothJoin == originalOptions.cleanup.smoothJoin)
        return false;
    cancelLooperSettings->onClick();
    const auto reverted = looperSession.getAutoLooperOptions();
    if (reverted.stopMetronome != originalOptions.stopMetronome || reverted.countInPerformance != originalOptions.countInPerformance ||
        reverted.cleanup != originalOptions.cleanup)
        return false;
    auto* looperCountIn = dynamic_cast<juce::Button*>(looperControl("Count-in"));
    auto* performanceCountIn = dynamic_cast<juce::Button*>(looperControl("Performance count-in"));
    const auto* performanceBars = looperControl("Performance count-in duration");
    const auto* looperMetronome = looperControl("Metronome");
    const auto* metronomeOptions = looperControl("Metronome options");
    const auto* loopLength = looperControl("Loop length");
    const auto* layers = looperControl("Overdub layers");
    if (!looperCountIn || !performanceCountIn || !performanceBars || !looperMetronome || !metronomeOptions || !loopLength || !layers ||
        !(looperTempo->getX() < looperMetronome->getX() && looperMetronome->getX() < loopLength->getX() &&
          loopLength->getX() < layers->getX() && layers->getX() < looperCountIn->getX() &&
          looperCountIn->getX() < performanceCountIn->getX() && performanceCountIn->getX() < performanceBars->getX()))
        return false;
    const auto dropdownWidth = metronomeOptions->getWidth();
    for (const auto* control : std::initializer_list<const juce::Component*>{looperControl("Tempo"), looperMetronome,
            loopLength, layers, looperControl("Overdub layer count"), looperControl("Loop count-in duration"), looperCountIn,
            performanceCountIn, performanceBars})
        if (!control || control->getWidth() != dropdownWidth || control->getY() != metronomeOptions->getY()) return false;
    for (const auto* control : looperChildren)
        if (control != loopLength && control->getTitle() == tr("Loop length") &&
            (control->getWidth() != dropdownWidth || control->getX() != loopLength->getRight())) return false;
    autoLooper().setPerformanceCountIn(false, 2);
    if (performanceCountIn->getToggleState() || !performanceBars->isEnabled()) return false;
    auto* performanceDropdown = dynamic_cast<juce::Button*>(looperControl("Performance count-in duration"));
    auto* layerDropdown = dynamic_cast<juce::Button*>(looperControl("Overdub layer count"));
    if (!performanceDropdown || performanceDropdown->getButtonText() != "2br" ||
        !performanceDropdown->getTooltip().contains(TransportMenu::bars(2)) ||
        !layerDropdown || !layerDropdown->getButtonText().endsWith("lr")) return false;
    autoLooper().setPerformanceCountIn(true, 2);
    if (!performanceCountIn->getToggleState() || !performanceBars->isEnabled()) return false;
    autoLooper().setPerformanceCountIn(originalOptions.countInPerformance,
        originalOptions.performanceCountInBars > 0 ? originalOptions.performanceCountInBars : 1);
    const auto rememberedTransport = preferences.read().looperTransport;
    const auto countInWasOn = looperCountIn->getToggleState();
    looperCountIn->setToggleState(!countInWasOn, juce::dontSendNotification);
    looperCountIn->onClick();
    const auto savedCountIn = preferences.read().looperTransport.countInEnabled;
    looperCountIn->setToggleState(countInWasOn, juce::dontSendNotification);
    looperCountIn->onClick();
    if (!preferences.saveLooperTransport(rememberedTransport) || savedCountIn == countInWasOn) return false;
    if (!autoLooperWindow->isCurrentlyModal() || autoLooperWindow->isCurrentlyBlockedByAnotherModalComponent())
        return false;
    autoLooper().setTempo(manualTransport.tempo);
    autoLooper().onTempo(manualTransport.tempo);
    if (looperUsesProjectTempo || looperSession.arrangement().bpm != manualTransport.tempo) return false;
    autoLooperButton.onClick();
    if (checkedCommand(viewAutoLooper) || autoLooperWindow->isCurrentlyModal() || isCurrentlyBlockedByAnotherModalComponent())
        return false;
    const auto reopenedTempo = bar.timing().bpmAtTime(session.position());
    autoLooperButton.onClick();
    if (!looperUsesProjectTempo || looperSession.arrangement().bpm != reopenedTempo ||
        autoLooper().transportSettings(true).tempo != reopenedTempo) return false;
    autoLooperButton.onClick();
    AudioToolWindow tunerPreview("Tuner", *this, std::make_unique<TunerView>());
    tunerPreview.openCentredOn(*this);
    if (!tunerPreview.isCurrentlyModal() || !isCurrentlyBlockedByAnotherModalComponent() ||
        tunerPreview.getWidth() != AudioToolStyle::contentWidth ||
        tunerPreview.getWidth() >= autoLooperWindow->getWidth()) return false;
    auto& tunerContent = *tunerPreview.getContentComponent();
    juce::Component* tunerInput = nullptr;
    for (auto* child : tunerContent.getChildren())
        if (child->getTitle() == tr("Input")) tunerInput = child;
    if (!tunerInput || tunerInput->getBounds().getCentreX() != tunerContent.getWidth() / 2)
        return false;
    for (auto* child : tunerContent.getChildren())
        if (dynamic_cast<TransportButton*>(child) && (tunerContent.getHeight() - child->getBottom() != looperPadding ||
            child->getY() - tunerInput->getBottom() != 2 * looperPadding)) return false;
    const auto tunerPanelY = 2 * looperPadding + AudioToolStyle::readoutHeight;
    const auto tunerImage = tunerContent.createComponentSnapshot(tunerContent.getLocalBounds());
    const auto tunerCentre = tunerContent.getWidth() / 2;
    if (tunerContent.getHeight() != 359 || tunerImage.getPixelAt(tunerCentre, tunerPanelY - 1) == AudioToolStyle::displayBackground ||
        tunerImage.getPixelAt(tunerCentre, tunerPanelY + 2) != AudioToolStyle::displayBackground ||
        tunerImage.getPixelAt(looperPadding + 4, tunerPanelY + 4) != AudioToolStyle::displayBackground) return false;
    auto& tunerView = static_cast<TunerView&>(tunerContent);
    PitchTuner::Snapshot signal {std::vector<float>(8192), 48000};
    for (size_t i = 0; i < signal.samples.size(); ++i)
        signal.samples[i] = static_cast<float>(0.4 * std::sin(2 * std::numbers::pi * 445 * i / signal.rate));
    tunerView.update("A4", signal);
    int selectorCount = 0;
    for (auto* child : tunerView.getChildren())
        if (auto* selector = dynamic_cast<TunerStyleButton*>(child))
        {
            if (selector->getBounds().isEmpty() || !selector->onClick) return false;
            selector->onClick();
            if (!selector->getToggleState() || std::count_if(tunerView.getChildren().begin(), tunerView.getChildren().end(),
                [](auto* item) { auto* b = dynamic_cast<TunerStyleButton*>(item); return b && b->getToggleState(); }) != 1)
                return false;
            const auto frame = tunerView.createComponentSnapshot(tunerView.getLocalBounds());
            if (!frame.isValid()) return false;
            ++selectorCount;
        }
    if (selectorCount != static_cast<int>(tunerStyles.size())) return false;
    const auto tunerCapture = juce::SystemStats::getEnvironmentVariable("UDAW_TUNER_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(tunerCapture))
    {
        tunerView.setStyle(static_cast<int>(TunerStyle::needle));
        const juce::File destination(tunerCapture);
        if (destination.getParentDirectory().createDirectory().failed()) return false;
        auto output = destination.createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(tunerView.createComponentSnapshot(tunerView.getLocalBounds()), *output))
            return false;
    }
    // Check actual glyph pixels against the same row of the button gradient.
    for (size_t i = 0; i < colourPalettes.size(); ++i)
    {
        const juce::ScopedValueSetter palette(interfaceColours, colourPalettes[i]);
        TunerView example;
        example.update("Audio 1", {});
        for (const auto selected : {false, true})
            for (auto* child : example.getChildren())
                if (auto* button = dynamic_cast<TunerStyleButton*>(child))
                {
                    button->setToggleState(selected, juce::dontSendNotification);
                    const auto image = button->createComponentSnapshot(button->getLocalBounds());
                    const int centre = image.getWidth() / 2;
                    int visiblePixels = 0;
                    for (int y = 4; y < image.getHeight() - 4; ++y)
                    {
                        const auto face = image.getPixelAt(6, y).getPerceivedBrightness();
                        for (int x = centre - 8; x < centre + 8; ++x)
                            if (std::abs(image.getPixelAt(x, y).getPerceivedBrightness() - face) >= 0.28f)
                                ++visiblePixels;
                    }
                    if (visiblePixels < 6)
                    {
                        std::fprintf(stderr, "Tuner icon %s, scheme %zu, selected %d: only %d visible pixels.\n",
                                     button->getName().toRawUTF8(), i, selected, visiblePixels);
                        return false;
                    }
                }
        if (juce::File::isAbsolutePath(tunerCapture))
        {
            example.setStyle(static_cast<int>(TunerStyle::bubble));
            // Restore the individual buttons after testing both states.
            const auto destination = juce::File(tunerCapture).getSiblingFile(
                juce::String("tuner-") + juce::String(static_cast<int>(i)) + ".png");
            auto output = destination.createOutputStream();
            if (!output || !output->setPosition(0) || output->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(example.createComponentSnapshot(example.getLocalBounds()), *output))
                return false;
        }
    }
    tunerPreview.closeButtonPressed();
    if (isCurrentlyBlockedByAnotherModalComponent()) return false;
    runCommand(viewLevelMeters);
    if (!checkedCommand(viewLevelMeters) ||
        dynamic_cast<LevelMetersView*>(levelMeterWindow->getContentComponent()) == nullptr ||
        levelMeterWindow->isCurrentlyModal())
        return false;
    runCommand(viewLevelMeters);
    if (checkedCommand(viewLevelMeters))
        return false;
    if (!testSignalPath())
        return false;
    juce::Component hintParent;
    hintParent.setSize(400, 400);
    for (const auto style : {juce::Slider::LinearHorizontal, juce::Slider::LinearVertical})
    {
        ValueHintSlider slider;
        slider.setSliderStyle(style);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        slider.setRange(0, 1);
        slider.setPopupDisplayEnabled(true, false, &hintParent);
        hintParent.addAndMakeVisible(slider);
        slider.setBounds(style == juce::Slider::LinearHorizontal ? juce::Rectangle<int>(80, 180, 240, 40)
                                                                : juce::Rectangle<int>(180, 80, 40, 240));
        const auto position = slider.getLocalBounds().getCentre().toFloat();
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent press(juce::Desktop::getInstance().getMainMouseSource(), position,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &slider, &slider, now, position, now, 1, false);
        static_cast<juce::Component&>(slider).mouseDown(press);
        auto* hint = slider.getCurrentPopupDisplay();
        if (!hint || hint->findColour(juce::BubbleComponent::backgroundColourId) != panel.brighter(0.2f))
            return false;
        slider.setValue(0.25, juce::sendNotificationSync);
        const auto low = hint->getBounds().getCentre();
        slider.setValue(0.75, juce::sendNotificationSync);
        const auto high = hint->getBounds().getCentre();
        static_cast<juce::Component&>(slider).mouseUp(press);
        if ((style == juce::Slider::LinearHorizontal ? high.x - low.x : low.y - high.y) < 80)
            return false;
    }
    mixerButton.onClick();
    if (!testMixingConsole()) return false;
    if (!testFaderGestures()) { std::fprintf(stderr, "Fader gesture check failed.\n"); return false; }
    if (!MixerView::testPeakHold() || !testMixerVisibility(true) || !checkedCommand(viewMixer) || mixerTitle.getText() != "Mixer" ||
        mixerBadge.getTitle() != "Mixer" || mixerBadge.getX() != 19 ||
        mixerBadge.getY() - mixerView.getY() != 13 || mixerBadge.getWidth() != 36 || mixerBadge.getHeight() != 36 ||
        mixerTitle.getX() - mixerBadge.getRight() != leftPanelPadding ||
        mixerTitle.getY() != mixerBadge.getY() || mixerTitle.getHeight() != 20 ||
        mixerView.getX() != masterOutput.getX() || mixerView.getX() != viewport.getX() ||
        mixerView.getY() != timelineAreaBottom() || mixerView.getParentComponent() != this)
        return false;
    const auto dividerX = viewport.getX() - 1;
    const auto hasDividerAt = [this, dividerX](int y) {
        const auto sample = createComponentSnapshot({dividerX, y, 2, 1});
        const auto colour = trackSidebarDivider.highlighted() ? accent : grid.interpolatedWith(secondary, 0.32f);
        return sample.getPixelAt(0, 0) == colour && sample.getPixelAt(1, 0) == colour;
    };
    if (!hasDividerAt(bar.getY()) || !hasDividerAt(viewport.getBounds().getCentreY()) ||
        !hasDividerAt(masterOutput.getBounds().getCentreY()) || !hasDividerAt(mixerView.getBottom() - 1))
        return false;
    const auto hasTransportSeparators = [this] {
        const auto originalPosition = appPreferences.transportAtBottom;
        const juce::ScopeGuard restore{[this, originalPosition] {
            appPreferences.transportAtBottom = originalPosition;
            resized();
        }};
        const auto colour = grid.interpolatedWith(accent, 0.32f);
        for (const bool atBottom : {false, true})
        {
            appPreferences.transportAtBottom = atBottom;
            resized();
            const auto edge = atBottom ? (mixerView.isVisible() ? mixerView.getBottom() : timelineAreaBottom())
                                       : bar.getY();
            const auto line = createComponentSnapshot({0, edge - (atBottom ? 0 : 1), getWidth(), 1});
            if (line.getPixelAt(0, 0) != colour || line.getPixelAt(viewport.getX(), 0) != colour ||
                line.getPixelAt(getWidth() - 1, 0) != colour) return false;
        }
        return true;
    };
    if (!hasTransportSeparators() || !testTrackSidebarResize()) return false;
    const auto* stripViewport = dynamic_cast<const juce::Viewport*>(mixerView.getChildComponent(0));
    if (!stripViewport || stripViewport->getBounds() != mixerView.getLocalBounds().withTrimmedLeft(1).withTrimmedTop(1).reduced(12) ||
        masterVisualizer.getX() != 19 || masterVisualizer.getRight() != mixerView.getX() - 13 ||
        masterVisualizer.getBottom() != mixerView.getBottom() - 12 || !masterVisualizer.wantsSignal())
        return false;
    const auto popupEvent = [](juce::Component& area) {
        const auto at = area.getLocalBounds().getCentre().toFloat();
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
            juce::ModifierKeys::rightButtonModifier, 0, 0, 0, 0, 0, &area, &area, now, at, now, 1, false);
    };
    mouseDown(popupEvent(masterVisualizer));
    if (!juce::PopupMenu::dismissAllActiveMenus()) return false;
    mixerView.mouseDown(popupEvent(mixerView));
    if (!juce::PopupMenu::dismissAllActiveMenus()) return false;
    MasterSpectrum::Snapshot masterSignal;
    masterSignal.rate = 48000;
    for (size_t i = 0; i < MasterSpectrum::frames; ++i)
    {
        masterSignal.channels[0][i] = 0.5f * std::sin(static_cast<float>(i) * 0.07f);
        masterSignal.channels[1][i] = 0.3f * std::cos(static_cast<float>(i) * 0.11f);
    }
    const auto trace = MasterSpectrum::analyse(masterSignal);
    const auto analyzerFixture = AnalyzerRender::testFixture();
    if (!analyzerFixture)
    {
        std::fputs("Analyzer render did not find the expected attacks, pitch classes, section levels, or band preview.\n", stderr);
        return false;
    }
    auto gridTimes = std::make_shared<std::vector<double>>();
    for (double time = 0; time < 8.0; time += 0.5) gridTimes->push_back(time);
    std::set<uint64_t> images;
    const auto screenshotPath = juce::SystemStats::getEnvironmentVariable("UDAW_VISUALIZER_SCREENSHOTS", {});
    const auto screenshots = screenshotPath.isNotEmpty() && juce::File::isAbsolutePath(screenshotPath)
        ? juce::File(screenshotPath) : juce::File{};
    if (screenshots != juce::File{} && screenshots.createDirectory().failed()) return false;
    auto* lastVisualizerIcon = findSettingsControl<juce::Button>(masterVisualizer,
        MasterVisualizer::modes[MasterVisualizer::mixerModeCount - 1]);
    if (lastVisualizerIcon == nullptr || !lastVisualizerIcon->onClick ||
        findSettingsControl<juce::ComboBox>(masterVisualizer))
        return false;
    auto savedVisualizerChange = std::move(masterVisualizer.changed);
    auto selectedVisualizer = -1;
    masterVisualizer.changed = [&](int mode, bool active) { if (active) selectedVisualizer = mode; };
    masterVisualizer.configure(0, true);
    lastVisualizerIcon->onClick();
    masterVisualizer.changed = std::move(savedVisualizerChange);
    if (selectedVisualizer != AppPreferences::masterVisualizationCount - 1 || !lastVisualizerIcon->getToggleState())
        return false;
    for (int mode = 0; mode < AppPreferences::masterVisualizationCount; ++mode)
    {
        masterVisualizer.configure(mode, true);
        auto* icon = findSettingsControl<juce::Button>(masterVisualizer,
            MasterVisualizer::modes[static_cast<size_t>(mode)]);
        if (!icon || !icon->getToggleState() || !icon->isVisible() || icon->getBounds().isEmpty() || icon->getTooltip().isEmpty())
            return false;
        const auto visual = static_cast<MasterVisualizer::Mode>(mode);
        if (masterVisualizer.wantsSpectrum() != (mode == 3 || mode == 4 || mode == 9 ||
            visual == MasterVisualizer::Mode::compare || visual == MasterVisualizer::Mode::stereoMap ||
            MasterVisualizer::isReactiveScene(visual))) return false;
        MasterSpectrum::Detail spatial;
        MasterSpectrum::analyse(masterSignal, &spatial);
        masterVisualizer.update(masterSignal, &trace, &spatial);
        if (visual == MasterVisualizer::Mode::compare)
        {
            auto other = masterSignal;
            other.channels[0] = masterSignal.channels[1];
            for (auto& sample : other.channels[1]) sample *= 0.32f;
            masterVisualizer.setComparison(MasterSpectrum::analyse(other), "Audio 2", "Audio 1");
        }
        masterVisualizer.setRendered(analyzerFixture, {0, 8}, 2.4, false, {}, gridTimes);
        const auto image = masterVisualizer.createComponentSnapshot(masterVisualizer.getLocalBounds().withTrimmedTop(
            SettingsGrid::rowHeight + SettingsGrid::padding));
        uint64_t hash = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                hash = hash * 31 + image.getPixelAt(x, y).getARGB();
        if (!images.insert(hash).second) return false;
        if (screenshots != juce::File{} && !captureVisualizerExample(screenshots, mode, visual < MasterVisualizer::Mode::compare))
            return false;
    }
    if (!testMasterVisualScenes(masterVisualizer, screenshots)) return false;
    auto* off = findSettingsControl<juce::Button>(masterVisualizer, "Off");
    const auto* firstMode = findSettingsControl<juce::Button>(masterVisualizer, MasterVisualizer::modes.front());
    if (!off || !off->onClick || !firstMode || off->getRight() + 1 != firstMode->getX() ||
        off->getY() != firstMode->getY() || masterVisualizer.getX() + off->getX() < mixerTitle.getX() ||
        off->getWidth() != lastVisualizerIcon->getWidth() || off->getHeight() != lastVisualizerIcon->getHeight() ||
        masterVisualizer.getY() + off->getY() - mixerClose.getBottom() != 12)
        return false;
    {
        const juce::Component::SafePointer<juce::Component> originalFocus(juce::Component::getCurrentlyFocusedComponent());
        const auto restoreFocus = juce::ScopeGuard{[&] {
            if (originalFocus && originalFocus->isShowing()) originalFocus->grabKeyboardFocus();
        }};
        off->grabKeyboardFocus();
        if (!off->hasKeyboardFocus(false)) return false;
        off->moveKeyboardFocusToSibling(true);
        if (!firstMode->hasKeyboardFocus(false)) return false;
        if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_OVERVIEW_SCREENSHOT", {});
            juce::File::isAbsolutePath(path))
        {
            auto output = juce::File(path).getSiblingFile("mixer-mode-keyboard-focus.png").createOutputStream();
            if (!output || !output->setPosition(0) || output->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(masterVisualizer.createComponentSnapshot(
                    masterVisualizer.getLocalBounds()), *output))
                return false;
        }
    }
    const auto* previousMode = firstMode;
    for (const auto* modeName : MasterVisualizer::modes)
    {
        const auto* next = findSettingsControl<juce::Button>(masterVisualizer, modeName);
        if (!next || (next->getY() > previousMode->getY() &&
            (next->getX() != off->getX() || next->getY() - previousMode->getBottom() != 1))) return false;
        previousMode = next;
    }
    {
        auto savedChange = std::exchange(masterVisualizer.changed, {});
        const juce::ScopeGuard restoreChange {[&] { masterVisualizer.changed = std::move(savedChange); }};
        off->onClick();
        if (!off->getToggleState() || !lastVisualizerIcon->getToggleState() || masterVisualizer.wantsSignal())
            return false;
        off->onClick();
        if (off->getToggleState() || !lastVisualizerIcon->getToggleState() || !masterVisualizer.wantsSignal())
            return false;
    }
    masterVisualizer.configure(3, false);
    if (masterVisualizer.wantsSignal() || masterVisualizer.wantsSpectrum()) return false;
    masterVisualizer.configure(appPreferences.masterVisualization, appPreferences.showMasterVisualization);
    const auto initialRulerTop = bar.getY();
    {
        auto effects = PluginRuntime::stockEffects();
        effects.addArray(PluginRuntime::stockInstruments());
        PluginLibraryView library(effects, {{"Shimmer Pad", "Keys", "Soft synth texture", {}, TrackPatchType::synth, 0}},
                                  true, true, true);
        auto* category = findSettingsControl<juce::TextButton>(library, "Library category");
        if (!category || !category->onClick || !category->getWantsKeyboardFocus() ||
            category->getButtonText() != tr("All types")) return false;
        auto* search = findSettingsControl<juce::TextEditor>(library, "Search library");
        auto* use = findSettingsControl<juce::Button>(library, "Use");
        bool selected = false;
        library.choose = [&](PluginLibraryView::Item item) {
            if (auto* patch = std::get_if<TrackPatchEntry>(&item)) selected = patch->name == "Shimmer Pad";
        };
        if (!search || !use || !use->onClick) return false;
        if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_PLUGIN_LIBRARY_SCREENSHOT", {});
            juce::File::isAbsolutePath(path))
        {
            search->setText(tr("Built-in"), false);
            search->onTextChange();
            auto stream = juce::File(path).getSiblingFile("library-built-in.png").createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(library.createComponentSnapshot(library.getLocalBounds()), *stream))
                return false;
            search->setText({}, false);
            search->onTextChange();
        }
        addAndMakeVisible(library);
        library.setTopLeftPosition(0, 0);
        category->grabKeyboardFocus();
        if (!static_cast<juce::Component&>(*category).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) ||
            !dispatchWindowMessagesUntil([] { return juce::Component::getCurrentlyModalComponent() != nullptr; }))
            return false;
        auto* popup = juce::Component::getCurrentlyModalComponent();
        if (!popup->keyPressed(juce::KeyPress(juce::KeyPress::upKey)) ||
            !popup->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) ||
            !dispatchWindowMessagesUntil([&] {
                return category->getButtonText() == tr("Track patches") && category->hasKeyboardFocus(false);
            }))
        {
            juce::PopupMenu::dismissAllActiveMenus();
            std::fprintf(stderr, "Library category: keyboard selection or focus return failed (%s).\n",
                         category->getButtonText().toRawUTF8());
            return false;
        }
        if (!static_cast<juce::Component&>(*category).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) ||
            !dispatchWindowMessagesUntil([] { return juce::Component::getCurrentlyModalComponent() != nullptr; }))
            return false;
        popup = juce::Component::getCurrentlyModalComponent();
        popup->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        if (!dispatchWindowMessagesUntil([&] {
                return !juce::Component::getCurrentlyModalComponent() && category->hasKeyboardFocus(false);
            }) || category->getButtonText() != tr("Track patches")) return false;
        search->setText("shimmer", false);
        if (search->onTextChange) search->onTextChange();
        if (!use->isEnabled()) return false;
        use->onClick();
        if (!selected) return false;
        search->setText({}, false);
        if (search->onTextChange) search->onTextChange();
        if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_PLUGIN_LIBRARY_SCREENSHOT", {});
            juce::File::isAbsolutePath(path))
        {
            auto stream = juce::File(path).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(library.createComponentSnapshot(library.getLocalBounds()), *stream))
                return false;
        }
    }
    {
        runCommand(viewEffectsRack);
        if (!checkedCommand(viewEffectsRack) || effectsRack.getHeight() != EffectsRack::height ||
            viewport.getBottom() > effectsRack.getY()) return false;
        EffectsRack rack;
        Track fixture {"Mix bus"};
        const auto effects = PluginRuntime::stockEffects();
        for (int i = 0; i < std::min(3, effects.size()); ++i)
        {
            PluginSlot slot {effects[i].name, effects[i].createXml()->toString()};
            juce::String error;
            slot.live = PluginRuntime::load(slot, 48000, false, error);
            if (!slot.live) return false;
            fixture.plugins.push_back(std::move(slot));
        }
        rack.setSize(760, EffectsRack::height);
        rack.update(fixture, true);
        const auto square = juce::Rectangle<int>(channelButtonSize, channelButtonSize);
        if (rack.add.getLocalBounds() != square) return false;
        auto* knob = findSettingsControl<juce::Slider>(rack);
        auto* parent = knob ? knob->getParentComponent() : nullptr;
        auto* bypass = parent ? parent->findChildWithID("rack-device-bypass") : nullptr;
        auto* open = parent ? parent->findChildWithID("rack-device-open") : nullptr;
        if (!bypass || !open || bypass->getLocalBounds() != square || open->getLocalBounds() != square ||
            bypass->getY() != open->getY() || open->getX() - bypass->getRight() != channelButtonGap)
            return false;
        if (!knob || knob->getWidth() != 44 || knob->getHeight() < 32 || !knob->onValueChange)
        {
            std::fputs("Effects rack quick control was missing or had invalid dimensions.\n", stderr);
            return false;
        }
        bool changed = false;
        rack.changeParameter = [&](int index, const std::shared_ptr<PluginRuntime>& plugin,
                                   const juce::String& parameter, float value, const juce::MemoryBlock* opening) {
            if (index == 0 && plugin == fixture.plugins.front().live && !opening)
                changed = plugin->setPatchParameter(parameter, value);
        };
        knob->setValue(knob->getValue() > 0.5 ? 0.25 : 0.75, juce::sendNotificationSync);
        if (!changed)
        {
            std::fputs("Effects rack quick control did not update the plug-in parameter.\n", stderr);
            return false;
        }
        if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_EFFECTS_RACK_SCREENSHOT", {});
            juce::File::isAbsolutePath(path))
        {
            auto stream = juce::File(path).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(rack.createComponentSnapshot(rack.getLocalBounds()), *stream))
                return false;
        }
        runCommand(viewEffectsRack);
        if (checkedCommand(viewEffectsRack)) return false;
    }
    {
        ReferenceComparisonView form;
        auto* compare = findSettingsControl<juce::Button>(form, "Play reference");
        if (!compare || compare->isEnabled() || compare->getBounds().isEmpty()) return false;
        form.ready({}, juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Reference.wav"));
        if (!compare->isEnabled()) return false;
        if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_REFERENCE_COMPARISON_SCREENSHOT", {});
            juce::File::isAbsolutePath(path))
        {
            auto stream = juce::File(path).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(form.createComponentSnapshot(form.getLocalBounds()), *stream))
                return false;
        }
    }
    {
        AudioToMidiView form;
        auto* mode = findSettingsControl<juce::ComboBox>(form, "Detection mode");
        auto* convert = findSettingsControl<juce::Button>(form, "Convert");
        bool chords = false;
        form.submit = [&](TranscriptionSettings settings) { chords = settings.polyphonic; return false; };
        if (!mode || !convert || !convert->onClick || mode->getBounds().isEmpty()) return false;
        mode->setSelectedItemIndex(1, juce::dontSendNotification);
        convert->onClick();
        if (!chords) return false;
        if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_CHORD_TRANSCRIPTION_SCREENSHOT", {});
            juce::File::isAbsolutePath(path))
        {
            auto stream = juce::File(path).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(form.createComponentSnapshot(form.getLocalBounds()), *stream))
                return false;
        }
    }
    auto& overviewToggle = trackQuickActions.back();
    overviewToggle.onClick();
    const auto hasOverviewDivider = [this] {
        const auto y = appPreferences.transportAtBottom ? songOverview.getY() - 13 : songOverview.getBottom() + 12;
        return createComponentSnapshot({getWidth() - 2, y, 1, 1}).getPixelAt(0, 0) ==
            grid.interpolatedWith(accent, 0.32f);
    };
    if (!checkedCommand(viewAnalyzerOverview) || !overviewToggle.getToggleState() || !songOverview.isShowing() ||
        !preferences.read().settings.showAnalyzerOverview || !mixerView.isVisible() ||
        songOverview.getBottom() + 12 != transportEdge || songOverview.getX() != 19 || getWidth() - songOverview.getRight() != 12 ||
        bar.getY() != initialRulerTop || !hasOverviewDivider() || !testAnalyzerOverview()) return false;
    {
        const juce::ScopedValueSetter position(appPreferences.transportAtBottom, false);
        resized();
        if (songOverview.getY() != transportEdge + 12 || songOverview.getBottom() + 13 != bar.getY() || !hasOverviewDivider())
            return false;
    }
    resized();
    const auto controlsCapture = juce::SystemStats::getEnvironmentVariable("UDAW_TIMELINE_CONTROLS_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(controlsCapture))
    {
        auto stream = juce::File(controlsCapture).createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *stream)) return false;
    }
    if (!mixerClose.isVisible() || !mixerClose.onClick ||
        mixerView.getX() - mixerClose.getRight() != 13 || mixerClose.getY() - mixerView.getY() != 13 ||
        mixerReference.getRight() + 22 != mixerClose.getX() ||
        mixerMix.getRight() + channelButtonGap != mixerReference.getX() ||
        mixerMix.getBounds().translated(channelButtonSize + channelButtonGap, 0) != mixerReference.getBounds() ||
        mixerReference.getBounds().translated(42, 0) != mixerClose.getBounds() ||
        !testMixerReferenceControls()) return false;
    for (const auto& button : trackQuickActions)
        if (button.getBounds().getCentreY() != bar.getBounds().getCentreY() ||
            button.getRight() > bar.getX() - smallTrackFrameWidth - 6) return false;
    auto* museClose = findSettingsControl<TrackIcon>(muse, "Hide Muse");
    if (!museClose || !museClose->onClick) return false;
    mixerClose.onClick();
    if (!songOverview.isShowing() || songOverview.getBottom() + 12 != transportEdge) return false;
    runCommand(viewAnalyzerOverview);
    if (checkedCommand(viewAnalyzerOverview) || overviewToggle.getToggleState() || songOverview.isShowing() ||
        preferences.read().settings.showAnalyzerOverview || bar.getY() != initialRulerTop) return false;
    if (checkedCommand(viewMixer) || !testMixerVisibility(false) || !hasTransportSeparators() || !hasDividerAt(masterOutput.getBottom() - 1) ||
        masterVisualizer.wantsSignal())
        return false;

    return testArrangerTrackOrganization();
}
}
