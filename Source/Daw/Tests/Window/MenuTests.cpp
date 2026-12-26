#include "../../Editor/Editor.h"
#include "../../PluginBrowser.h"
#include "../../SynthView.h"
#include "../../AutomationTargets.h"
#include "../../AutoBassView.h"
#include "../../AutoPianoView.h"
#include "../../DrummerView.h"
#include "../../GuitarPatches.h"
#include "FindSettingsControl.h"
#include "DispatchWindowMessages.h"

namespace studio::guitartab { bool testGuitarTabs(); }

namespace studio::app
{
bool Editor::testPluginTimelineAutomation()
{
    const auto fail = [](const char* stage) {
        std::fprintf(stderr, "Plug-in timeline automation: %s failed.\n", stage);
        return false;
    };
    const auto description = PluginRuntime::installedUdawPlugin("uDAW Bloom Reverb");
    if (!description) return false;
    const auto index = session.addTrack("Vocal");
    if (index < 0) return false;
    auto project = session.arrangement();
    const auto before = project.tracks[static_cast<size_t>(index)];
    PluginSlot slot {description->name, description->createXml()->toString()};
    juce::String error;
    slot.live = PluginRuntime::load(slot, session.sampleRate(), false, error);
    if (!slot.live) return false;
    const auto parameters = slot.live->automatableParameters();
    const auto mix = std::find_if(parameters.begin(), parameters.end(), [](const auto& parameter) { return parameter.name == "Effect level"; });
    if (mix == parameters.end()) return false;
    auto track = before;
    track.plugins.push_back(slot);
    if (!session.setTrackSettings(index, track)) return false;
    auto source = std::make_shared<AudioSource>();
    source->name = "Vocal take";
    source->rate = 48000;
    source->samples.setSize(1, 120000);
    for (int i = 0; i < source->samples.getNumSamples(); ++i)
        source->samples.setSample(0, i, .45f * std::sin(i * .028f) * std::abs(std::sin(i * .00014f)));
    Session::buildPeaks(*source);
    int clip = -1;
    if (session.pasteClip({source, 0, 0, 2.5}, index, 0, clip).isNotEmpty()) return false;
    midiEdited();
    selectTrack(index);
    armPluginLaneTouch(track.id);
    {
        auto editor = slot.live->createEditor();
        if (!editor) return false;
        const auto& controls = editor->getAudioProcessor()->getParameters();
        const auto parameter = std::find_if(controls.begin(), controls.end(), [&](const auto* control) {
            return control->getName(128) == mix->name;
        });
        if (parameter == controls.end()) return fail("hosted parameter");
        (*parameter)->beginChangeGesture();
        (*parameter)->endChangeGesture();
        revealTouchedPluginLane();
    }
    const auto key = makePluginLaneKey(track, 0, mix->id);
    const auto area = timeline.pluginLaneBounds(index, 0, mix->id);
    if (area.isEmpty() || !pluginLaneHeaders.contains(key) ||
        !session.arrangement().tracks[static_cast<size_t>(index)].plugins.front().automation.empty())
        return fail("touch reveal");

    const auto now = juce::Time::getCurrentTime();
    const auto editPoint = [&](juce::Point<int> from, juce::Point<int> to) {
        const auto event = [&](juce::Point<int> point, bool held, bool dragged) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point.toFloat(),
                held ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys::noModifiers,
                0, 0, 0, 0, 0, &timeline, &timeline, now, from.toFloat(), now, 1, dragged);
        };
        timeline.mouseDown(event(from, true, false));
        if (to != from) timeline.mouseDrag(event(to, true, true));
        timeline.mouseUp(event(to, false, to != from));
    };
    const auto first = juce::Point<int>(timeline.xAt(0.5), area.getBottom() - 20);
    const auto second = juce::Point<int>(timeline.xAt(1.5), area.getY() + 16);
    editPoint(first, first);
    editPoint(second, second);
    auto current = session.arrangement().tracks[static_cast<size_t>(index)].plugins.front();
    if (current.automation.size() != 1 || current.automation.front().points.size() != 2 ||
        current.automation.front().points.front().value >= current.automation.front().points.back().value)
        return fail("add points");
    const auto startingCurve = current.automation;
    editPoint(second.withX(timeline.xAt(startingCurve.front().points.back().time)), second.translated(0, 14));
    current = session.arrangement().tracks[static_cast<size_t>(index)].plugins.front();
    if (current.automation.front().points.back().value >= startingCurve.front().points.back().value ||
        !session.undo() || session.arrangement().tracks[static_cast<size_t>(index)].plugins.front().automation != startingCurve)
        return fail("point edit and undo");
    midiEdited();
    const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_PLUGIN_LANE_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(capture))
    {
        const juce::File file(capture);
        if (file.getParentDirectory().createDirectory().failed()) return false;
        const auto shown = timeline.pluginLaneBounds(index, 0, mix->id);
        auto captureArea = getLocalArea(&timeline, shown.withY(timeline.trackTop(index)).withBottom(shown.getBottom()))
            .withX(0).withWidth(std::min(getWidth(), 1180)).getIntersection(getLocalBounds());
        auto output = file.createOutputStream();
        if (captureArea.isEmpty() || !output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(captureArea), *output))
            return false;
    }

    const juce::TemporaryFile folder(".udaw-plugin-lane-test");
    const auto path = folder.getFile().getChildFile("Project.udaw");
    const juce::ScopeGuard cleanup{[&] {
        if (folder.getFile().isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)))
            folder.getFile().deleteRecursively();
    }};
    auto loaded = std::make_unique<Session>();
    if (session.saveProject(path).isNotEmpty() || loaded->openProject(path, nullptr, {}, true).isNotEmpty()) return false;
    const auto reopened = loaded->arrangement().tracks[static_cast<size_t>(index)].plugins.front();
    if (reopened.timelineLanes != current.timelineLanes || reopened.automation != startingCurve) return fail("round trip");
    runCommand(viewCompactAutomation);
    if (timeline.pluginLaneBounds(index, 0, mix->id).getHeight() != 50)
        return fail("compact all lanes");
    runCommand(viewHideAutomation);
    if (!timeline.pluginLaneBounds(index, 0, mix->id).isEmpty() ||
        session.arrangement().tracks[static_cast<size_t>(index)].plugins.front().automation != startingCurve)
        return fail("hide all lanes");
    runCommand(viewShowAutomation);
    if (timeline.pluginLaneBounds(index, 0, mix->id).getHeight() != 50)
        return fail("show all lanes");
    runCommand(viewExpandAutomation);
    if (timeline.pluginLaneBounds(index, 0, mix->id).getHeight() != AutomationLaneSettings::defaultHeight)
        return fail("expand all lanes");
    if (!session.removePluginTimelineLane(key, session.revision())) return fail("delete lane");
    midiEdited();
    const auto deleted = session.arrangement().tracks[static_cast<size_t>(index)].plugins.front();
    if (!deleted.timelineLanes.empty() || !deleted.automation.empty() || !session.undo())
        return fail("delete affected visibility and points");
    const auto restored = session.arrangement().tracks[static_cast<size_t>(index)].plugins.front();
    if (restored.timelineLanes != current.timelineLanes || restored.automation != startingCurve)
        return fail("undo lane deletion");
    session.removeTrack(index);
    midiEdited();
    return true;
}

bool Editor::testTrackInstrumentShortcuts()
{
    const auto audio = session.addTrack();
    const auto midi = session.addTrack({}, true);
    if (audio < 0 || midi < 0) return false;
    updateControls();
    fitTimeline();
    const auto findButton = [&](int row, const char* title) {
        return findSettingsControl<TrackIcon>(*trackHeaders[static_cast<size_t>(row)], title);
    };
    auto* select = findButton(midi, "Select instrument");
    auto* edit = findButton(midi, "Edit instrument");
    auto* audioSelect = findButton(audio, "Select instrument");
    if (!select || !edit || !audioSelect || audioSelect->isVisible() || !select->isVisible() || !select->isEnabled() ||
        !edit->isVisible() || edit->isEnabled() || edit->getX() != select->getRight() + channelButtonGap)
    {
        std::fprintf(stderr, "MIDI instrument shortcuts: invalid initial button state.\n");
        return false;
    }

    const auto findWindow = [](const juce::String& title) -> juce::DialogWindow* {
        auto& desktop = juce::Desktop::getInstance();
        for (int i = 0; i < desktop.getNumComponents(); ++i)
            if (auto* window = dynamic_cast<juce::DialogWindow*>(desktop.getComponent(i));
                window && window->getName() == title && window->isShowing())
                return window;
        return nullptr;
    };
    select->onClick();
    auto* picker = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* browser = picker ? dynamic_cast<PluginBrowser*>(picker->getContentComponent()) : nullptr;
    if (!browser || !browser->chosen || picker->getName() != tr("Choose an Instrument"))
    {
        std::fprintf(stderr, "MIDI instrument shortcuts: instrument picker did not open.\n");
        return false;
    }
    browser->chosen({}, 4);

    const auto updated = session.arrangement();
    if (!updated.tracks[static_cast<size_t>(midi)].synth || !edit->isEnabled() ||
        updated.tracks[static_cast<size_t>(audio)].synth)
    {
        std::fprintf(stderr, "MIDI instrument shortcuts: selection did not update the MIDI track.\n");
        return false;
    }

    auto& header = *trackHeaders[static_cast<size_t>(midi)];
    for (const auto height : {superCompactTrackHeight, compactTrackHeight, collapsedTrackHeight})
    {
        header.setSize(AppPreferences::minimumTrackSidebarWidth, height);
        if (!select->isVisible() || !edit->isVisible() ||
            edit->getX() != select->getRight() + channelButtonGap ||
            !header.getLocalBounds().contains(select->getBounds().getUnion(edit->getBounds())))
        {
            std::fprintf(stderr, "MIDI instrument shortcuts: invalid controls at height %d.\n", height);
            return false;
        }
    }
    edit->onClick();
    auto* synth = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    if (!synth || !dynamic_cast<SynthView*>(synth->getContentComponent()) || findWindow("Track Settings"))
    {
        std::fprintf(stderr, "MIDI instrument shortcuts: the synth editor did not open directly.\n");
        return false;
    }
    synth->closeButtonPressed();
    return session.revision() == updated.revision;
}

bool Editor::testMidiGeneratorMenu()
{
    if (!isContextMenuKey(juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)) ||
        isContextMenuKey(juce::KeyPress(juce::KeyPress::F10Key, 0, 0)) ||
        isContextMenuKey(juce::KeyPress(juce::KeyPress::F10Key, shortcuts::ctrl | shortcuts::shift, 0)))
        return false;
    const auto mouseOptions = juce::PopupMenu::Options{}.withTargetScreenArea({15, 20, 1, 1});
    {
        const KeyboardMenuAnchor anchor({50, 60});
        if (KeyboardMenuAnchor::apply(mouseOptions).getTargetScreenArea() != juce::Rectangle<int>(50, 60, 1, 1))
            return false;
    }
    if (KeyboardMenuAnchor::apply(mouseOptions).getTargetScreenArea() != mouseOptions.getTargetScreenArea())
        return false;
    const auto audio = session.addTrack();
    const auto instrument = session.addTrack({}, true);
    if (audio < 0 || instrument < 0) return false;
    if (session.arrangement().chords.empty() && !session.setChord({0, 0, 0})) return false;
    updateControls();
    fitTimeline();
    selectTrack(audio);
    if (enabledCommand(trackGenerateDrummer) || enabledCommand(trackGenerateBass) || enabledCommand(trackCleanMidi) ||
        enabledCommand(trackToggleRoll) || enabledCommand(trackGuitarTabs)) return false;
    for (const auto command : {trackMute, trackSolo})
    {
        if (!enabledCommand(command)) return false;
        const auto before = checkedCommand(command);
        runCommand(command);
        if (before == checkedCommand(command)) return false;
        runCommand(command);
        if (before != checkedCommand(command)) return false;
    }
    selectTrack(instrument);
    const auto randomizerFailure = [](int line) {
        std::fprintf(stderr, "Randomizer or Slicer drop check failed at MenuTests.cpp:%d\n", line);
        return false;
    };
    const auto baseline = session.arrangement().midiClips.size();
    runCommand(trackMidiRandomizer);
    if (!midiGeneratorWindow) return randomizerFailure(__LINE__);
    auto* randomizer = midiGeneratorWindow->getContentComponent();
    if (!randomizer || randomizer->getComponentID() != "midi-randomizer") return randomizerFailure(__LINE__);
    auto* bars = findSettingsControl<juce::ComboBox>(*randomizer, tr("Bars"));
    auto* roll = findSettingsControl<juce::TextButton>(*randomizer, tr("New seed"));
    auto* preview = findSettingsControl<juce::TextButton>(*randomizer, tr("Preview"));
    auto* stop = findSettingsControl<juce::TextButton>(*randomizer, tr("Stop"));
    auto* cancel = findSettingsControl<juce::TextButton>(*randomizer, tr("Cancel"));
    if (!bars || !roll || !preview || !stop || !cancel ||
        preview->getX() - roll->getRight() != 12 || stop->getX() - preview->getRight() != 12) return randomizerFailure(__LINE__);
    const auto* panelFrame = roll->findParentComponentOfClass<SettingsPanel>();
    if (!panelFrame) return randomizerFailure(__LINE__);
    const auto left = panelFrame->getLocalArea(roll, roll->getLocalBounds());
    const auto right = panelFrame->getLocalArea(stop, stop->getLocalBounds());
    if (left.getX() != 13 || right.getRight() + 13 != panelFrame->getWidth() ||
        left.getBottom() + 13 != panelFrame->getHeight()) return randomizerFailure(__LINE__);
    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_RANDOMIZER_SCREENSHOT", {});
    if (screenshot.isNotEmpty())
    {
        auto stream = juce::File(screenshot).createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(randomizer->createComponentSnapshot(randomizer->getLocalBounds()), *stream)) return randomizerFailure(__LINE__);
    }
    roll->onClick();
    preview->onClick();
    stop->onClick();
    cancel->onClick();
    midiGeneratorWindow = nullptr;
    if (session.arrangement().midiClips.size() != baseline) return randomizerFailure(__LINE__);
    runCommand(trackMidiRandomizer);
    if (!midiGeneratorWindow) return randomizerFailure(__LINE__);
    randomizer = midiGeneratorWindow->getContentComponent();
    bars = findSettingsControl<juce::ComboBox>(*randomizer, tr("Bars"));
    auto* apply = findSettingsControl<juce::TextButton>(*randomizer, tr("Apply"));
    if (!bars || !apply) return randomizerFailure(__LINE__);
    bars->setSelectedId(2, juce::sendNotificationSync);
    apply->onClick();
    midiGeneratorWindow = nullptr;
    const auto printed = session.arrangement();
    if (printed.midiClips.size() != baseline + 1 || printed.midiClips.back().track != printed.tracks[static_cast<size_t>(instrument)].id ||
        printed.midiClips.back().pattern->notes.empty() || !session.undo()) return randomizerFailure(__LINE__);
    // A detected octave outlier and a weak note exercise the real menu and dialog.
    MidiPattern raw;
    raw.notes = {{0, .4, 60}, {.5, .4, 62}, {1, .4, 98}, {1.5, .4, 64}, {2, .4, 65},
                 {2.5, .4, 67}, {3, .4, 64}, {3.5, .4, 60}, {3.95, .02, 73, 3}};
    juce::Uuid cleanupClip;
    if (!session.placeLoopPattern("Voice", raw, 0, printed.tracks[static_cast<size_t>(instrument)].id, false,
                                  session.revision(), cleanupClip)) return randomizerFailure(__LINE__);
    selectTrack(instrument);
    midiEdited();
    if (!studio::guitartab::testGuitarTabs() || !enabledCommand(trackGuitarTabs))
        return randomizerFailure(__LINE__);
   #if JUCE_WINDOWS
    if (!testGuitarTabLane(instrument, audio, cleanupClip, -1)) return randomizerFailure(__LINE__);
   #endif
    // Deliver the actual popup result both after changing selection and with the original target intact.
    for (const bool stale : {true, false})
    {
        timeline.selectMidi(cleanupClip, instrument);
        if (!enabledCommand(editDelete)) return randomizerFailure(__LINE__);
        showMidiMenu(instrument, cleanupClip, 0);
        juce::Component::SafePointer<juce::Component> popup(juce::Component::getCurrentlyModalComponent());
        if (!popup) return randomizerFailure(__LINE__);
        if (stale) timeline.select(-1, instrument);
        popup->exitModalState(editDelete);
        if (!dispatchWindowMessagesUntil([&] { return !popup; }) || findMidiClip(cleanupClip).has_value() != stale)
            return randomizerFailure(__LINE__);
    }
    if (!session.undo() || !findMidiClip(cleanupClip)) return randomizerFailure(__LINE__);
    midiEdited();
    const auto cleanRevision = session.revision();
    for (const bool save : {false, true})
    {
        runCommand(trackCleanMidi);
        if (!midiGeneratorWindow) return randomizerFailure(__LINE__);
        auto* tool = midiGeneratorWindow->getContentComponent();
        if (!tool || tool->getComponentID() != "midi-cleanup") return randomizerFailure(__LINE__);
        auto* source = findSettingsControl<juce::ComboBox>(*tool, tr("Source track"));
        auto* velocity = findSettingsControl<juce::Slider>(*tool, tr("Minimum velocity"));
        auto* action = findSettingsControl<juce::TextButton>(*tool, tr(save ? "Apply" : "Cancel"));
        auto* original = findSettingsControl<juce::TextButton>(*tool, tr("Original"));
        auto* cleaned = findSettingsControl<juce::TextButton>(*tool, tr("Cleaned"));
        auto* halt = findSettingsControl<juce::TextButton>(*tool, tr("Stop"));
        if (!source || source->getSelectedId() != instrument + 1 || !velocity || !action || !original || !cleaned ||
            !halt || cleaned->getX() - original->getRight() != 12 || halt->getX() - cleaned->getRight() != 12)
            return randomizerFailure(__LINE__);
        velocity->setValue(10, juce::sendNotificationSync);
        if (!action->isEnabled()) return randomizerFailure(__LINE__);
        const auto shot = juce::SystemStats::getEnvironmentVariable("UDAW_MIDI_CLEANUP_SCREENSHOT", {});
        if (save && shot.isNotEmpty())
        {
            auto stream = juce::File(shot).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(tool->createComponentSnapshot(tool->getLocalBounds()), *stream))
                return randomizerFailure(__LINE__);
        }
        if (!save)
        {
            original->onClick();
            cleaned->onClick();
            halt->onClick();
        }
        action->onClick();
        midiGeneratorWindow = nullptr;
        if (!save && session.revision() != cleanRevision) return randomizerFailure(__LINE__);
    }
    const auto cleanNotes = session.arrangement().midiClips.back().pattern;
    if (cleanNotes->notes.size() != 8 || cleanNotes->notes[2].key > 70 ||
        !session.undo() || *session.arrangement().midiClips.back().pattern != raw ||
        !session.redo() || *session.arrangement().midiClips.back().pattern != *cleanNotes ||
        !session.undo() || !session.undo() || session.arrangement().midiClips.size() != baseline)
        return randomizerFailure(__LINE__);
    selectTrack(instrument);
    midiEdited();
    fitTimeline();
    viewport.setViewPosition(0, 0);
    scrollTrackIntoView(instrument);
    const juce::TemporaryFile dropped(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("uDAW Vocal Slicer " + juce::Uuid{}.toString() + ".mid"));
    {
        juce::MidiMessageSequence sequence;
        sequence.addEvent(juce::MidiMessage::noteOn(1, 36, 1.0f), 0);
        sequence.addEvent(juce::MidiMessage::noteOff(1, 36), 215);
        sequence.addEvent(juce::MidiMessage::endOfTrack(), 1920);
        juce::MidiFile file;
        file.setTicksPerQuarterNote(480);
        file.addTrack(sequence);
        auto out = dropped.getFile().createOutputStream();
        if (!out || !file.writeTo(*out, 0)) return randomizerFailure(__LINE__);
    }
    const auto point = getLocalPoint(&timeline, juce::Point<int>{timeline.xAt(0.5),
        timeline.trackTop(instrument) + timeline.trackHeight(instrument) / 2});
    if (!viewport.getLocalBounds().contains(viewport.getLocalPoint(this, point)) ||
        timeline.trackAt(timeline.getLocalPoint(this, point).y) != instrument) return randomizerFailure(__LINE__);
    filesDropped({dropped.getFile().getFullPathName()}, point.x, point.y);
    const auto placed = session.arrangement();
    if (placed.tracks.size() != printed.tracks.size()) return randomizerFailure(__LINE__);
    if (placed.midiClips.size() != baseline + 1) return randomizerFailure(__LINE__);
    if (placed.midiClips.back().track != printed.midiClips.back().track) return randomizerFailure(__LINE__);
    if (placed.midiClips.back().pattern->beats != 4) return randomizerFailure(__LINE__);
    if (placed.midiClips.back().pattern->notes.empty() ||
        placed.midiClips.back().pattern->notes.front().key != 36) return randomizerFailure(__LINE__);
    if (!session.undo()) return randomizerFailure(__LINE__);
    selectTrack(instrument);
    runCommand(trackGenerateDrummer);
    if (!midiGeneratorWindow || !dynamic_cast<DrummerView*>(midiGeneratorWindow->getContentComponent())) return false;
    midiGeneratorWindow->closeButtonPressed();
    midiGeneratorWindow = nullptr;
    runCommand(trackGenerateBass);
    if (!midiGeneratorWindow || !dynamic_cast<AutoBassView*>(midiGeneratorWindow->getContentComponent())) return false;
    midiGeneratorWindow->closeButtonPressed();
    midiGeneratorWindow = nullptr;
    session.seek(0);
    changeRange({0, 2});
    runCommand(trackGeneratePiano);
    if (!midiGeneratorWindow) return false;
    auto* piano = dynamic_cast<AutoPianoView*>(midiGeneratorWindow->getContentComponent());
    auto* generate = piano ? findSettingsControl<juce::TextButton>(*piano, "Generate") : nullptr;
    if (!generate || !generate->onClick) return false;
    generate->onClick();
    const auto project = session.arrangement();
    return std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& clip) {
        return clip.track == project.tracks[static_cast<size_t>(instrument)].id && clip.name == "Auto Piano";
    });
}

bool Editor::testRecordReady()
{
    Arrangement fixture;
    RecordReadyView view(fixture, juce::Uuid::null(),
        {{"fixture", "Fixture input", {"Left", "Right"}, {}, {}}}, {"Cue test", {}}, "Fixture playback", 1073741824, true);
    const auto find = [](const auto& self, juce::Component& parent, const juce::String& id) -> juce::Component* {
        if (parent.getComponentID() == id) return &parent;
        for (auto* child : parent.getChildren())
            if (auto* result = self(self, *child, id)) return result;
        return nullptr;
    };
    const auto* input = dynamic_cast<const juce::ComboBox*>(find(find, view, "record-ready-device"));
    auto* tone = dynamic_cast<juce::ComboBox*>(find(find, view, "record-ready-tone"));
    auto* arm = dynamic_cast<juce::Button*>(view.findChildWithID("record-ready-arm"));
    auto* record = dynamic_cast<juce::Button*>(view.findChildWithID("record-ready-record"));
    if (!input || !tone || !arm || !record || input->getSelectedId() != 1 || !arm->isEnabled() || !record->isEnabled())
        return false;
    constexpr auto grit = guitarPatchPresetBase + firstBassDiPatch + 2;
    tone->setSelectedId(grit, juce::dontSendNotification);
    int dispatched = 0;
    view.onApply = [&](const RecordReadyView::Choice& settings, bool start) {
        if (settings.track.isNull() && settings.input == "fixture" && settings.channel == 0 && settings.patch == grit)
            dispatched |= start ? 2 : 1;
    };
    arm->onClick();
    record->onClick();
    return dispatched == 3;
}

bool Editor::testColourSchemes()
{
    const auto opening = appPreferences.colourScheme;
    const juce::ScopeGuard restore{[this, opening] {
        appPreferences.colourScheme = opening;
        applyColourScheme();
    }};
    const auto luminance = [](juce::Colour colour) {
        const auto linear = [](float value) {
            return value < 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
        };
        return 0.2126f * linear(colour.getFloatRed()) + 0.7152f * linear(colour.getFloatGreen()) +
               0.0722f * linear(colour.getFloatBlue());
    };
    ArrangementNavigator navigator;
    navigator.setSize(200, 260);
    Arrangement project;
    auto& track = project.tracks.emplace_back();
    track.colourPreset = 0;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 4;
    project.midiClips.push_back({juce::Uuid{}, track.id, {}, 0, 4, std::move(pattern)});
    using Scheme = AppPreferences::ColourScheme;
    for (auto scheme : {Scheme::windowsLight, Scheme::studioSand, Scheme::slateMist})
    {
        appPreferences.colourScheme = scheme;
        applyColourScheme();
        juce::Label label;
        SettingsPanel::styleLabel(label, "Color scheme");
        const auto& look = juce::LookAndFeel::getDefaultLookAndFeel();
        const auto clipColour = trackColour(track);
        navigator.update(project, {{0, "Theme fixture", clipColour, false}}, 0);
        const auto minimapPixel = navigator.createComponentSnapshot({32, 52, 1, 1}).getPixelAt(0, 0);
        const auto readable = [&](int colour, double minimum) {
            const auto ink = background.overlaidWith(look.findColour(colour));
            return (luminance(background) + 0.05f) / (luminance(ink) + 0.05f) >= minimum;
        };
        if (!readable(juce::Slider::backgroundColourId, 2.0) ||
            !readable(juce::ComboBox::arrowColourId, 3) ||
            !readable(juce::ToggleButton::tickDisabledColourId, 3) ||
            !readable(juce::ToggleButton::tickColourId, 3) ||
            !readable(juce::ToggleButton::textColourId, 4.5) ||
            !readable(juce::Label::textColourId, 4.5) ||
            !readable(juce::TextButton::textColourOnId, 4.5)) return false;
        if (!isLightScheme() || label.findColour(juce::Label::textColourId) != text ||
            look.findColour(juce::PopupMenu::backgroundColourId) != panel ||
            look.findColour(juce::PopupMenu::highlightedTextColourId) != text ||
            (luminance(panel) + 0.05f) / (luminance(secondary) + 0.05f) < 4.5f ||
            (luminance(interfaceColours.active) + 0.05f) / (luminance(text) + 0.05f) < 4.5f ||
            outputLevelLabel.findColour(juce::Label::textColourId) != accent || minimapPixel != clipColour)
            return false;
    }
    return true;
}
}
