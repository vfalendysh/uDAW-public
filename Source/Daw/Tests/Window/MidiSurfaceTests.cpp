#include "../../Editor/Editor.h"
#include "../../AutoLooperView.h"
#include "../../MidiSurfaceView.h"
#include <cstdio>

namespace studio::app
{
namespace
{
bool feedbackUsesOnlyActiveChannels()
{
    Session project;
    PreparedProject prepared;
    auto& arrangement = prepared.arrangement;
    arrangement.tracks.resize(9);
    arrangement.master.mix.gain = 0.8f;
    auto& channel = arrangement.tracks[8];
    channel.mix.gain = 0.6f;
    channel.mix.pan = -0.3f;
    channel.mix.muted = true;
    const auto id = channel.id;
    const auto source = std::make_shared<AudioSource>();
    source->rate = 48000;
    source->samples.setSize(1, 480);
    source->samples.clear();
    constexpr int clipCount = 4096;
    for (int i = 0; i < clipCount; ++i)
        arrangement.clips.push_back({source, i * 0.01, 0, 0.01});
    if (project.installProject(std::move(prepared), true).isNotEmpty()) return false;

    const auto stopped = project.surfaceFeedback(16, 8);
    if (stopped.playing || stopped.taking || stopped.looping || stopped.firstTrack != 8 || stopped.lastBank != 8 ||
        stopped.masterGain != 0.8f || !stopped.selected || stopped.selected->id != id || !stopped.bank[0] ||
        stopped.bank[1] || stopped.bank[0]->gain != 0.6f || stopped.bank[0]->pan != -0.3f || !stopped.bank[0]->muted)
        return false;
    project.togglePlayback();
    auto mix = project.arrangement().tracks[8].mix;
    mix.gain = 0.4f;
    project.setTrackMix(8, mix, false);

    constexpr int ticks = 100;
    const auto start = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < ticks; ++i)
    {
        const auto feedback = project.surfaceFeedback(8, -1);
        if (!feedback.playing || feedback.selected || !feedback.bank[0] || feedback.bank[0]->gain != 0.4f) return false;
    }
    const auto elapsed = juce::Time::getMillisecondCounterHiRes() - start;
    std::fprintf(stderr, "MIDI feedback: %d bank reads with %d clips took %.3f ms\n", ticks, clipCount, elapsed);
    project.stop();
    return !project.surfaceFeedback(8, -1).playing;
}

bool controlSurfacesHandleBursts()
{
    const SurfaceKey fader {1, 11}, stop {1, 12, true}, mute {1, 13, true}, jog {1, 14, true};
    MidiSurfaceSettings settings;
    settings.input = "burst fixture";
    settings.bindings = {{fader, SurfaceAction::gain, 0}, {stop, SurfaceAction::stop},
                         {mute, SurfaceAction::mute, 0}, {jog, SurfaceAction::jogForward}};
    MidiSurfaceQueue midi;
    midi.configure(settings);
    const auto receive = [&](SurfaceKey key, int value) { return midi.receive(settings.input, key.message(value)); };
    receive(mute, 127);
    if (midi.take().size() != 1) return false;
    for (int i = 0; i <= 127; ++i) receive(fader, i);
    auto signals = midi.take();
    if (signals.size() != 1 || signals.front().control != fader || signals.front().value != 127) return false;
    for (int i = 0; i < 500; ++i) receive(jog, 127);
    receive(stop, 127);
    receive(stop, 0);
    receive(mute, 0);
    size_t dropped = 0;
    signals = midi.take(&dropped);
    if (dropped == 0 || signals.size() < 3) return false;
    const auto last = signals.end() - 3;
    if (last[0].control != stop || last[0].value != 127 || last[1].control != stop || last[1].value != 0 ||
        last[2].control != mute || last[2].value != 0 ||
        std::count_if(signals.begin(), signals.end(), [&](const auto& signal) { return signal.control == stop; }) != 2)
        return false;
    receive(mute, 127);
    signals = midi.take(&dropped);
    if (dropped != 0 || signals.size() != 1 || signals.front().control != mute || signals.front().value != 127)
        return false;

    OscControlQueue osc;
    for (int i = 0; i < 300; ++i) osc.push({OscControlCommand::gain, 0, -36.0f});
    osc.push({OscControlCommand::gain, 0, 6.0f});
    auto commands = osc.take(&dropped);
    if (dropped != 0 || commands.size() != 1 || commands.front().value != 6.0f) return false;
    for (int i = 0; i < 300; ++i) osc.push({OscControlCommand::forward});
    osc.push({OscControlCommand::stop});
    osc.push({OscControlCommand::arm, 0, 0});
    commands = osc.take(&dropped);
    if (dropped == 0 || commands.size() < 2 || commands[commands.size() - 2].action != OscControlCommand::stop ||
        commands.back().action != OscControlCommand::arm || commands.back().value != 0 ||
        std::count_if(commands.begin(), commands.end(), [](const auto& command) {
            return command.action == OscControlCommand::stop;
        }) != 1)
        return false;
    osc.push({OscControlCommand::arm, 0, 1});
    commands = osc.take(&dropped);
    return dropped == 0 && commands.size() == 1 && commands.front().value == 1;
}
}

bool Editor::testMidiSurface()
{
    if (!controlSurfacesHandleBursts() || !feedbackUsesOnlyActiveChannels()) return false;
    const auto saved = appPreferences.surface;
    MidiSurfaceView settings(saved, {}, {});
    settings.setVisible(true);
    const auto* page = dynamic_cast<SettingsPage*>(settings.getChildComponent(0));
    const auto* scroll = page ? dynamic_cast<juce::Viewport*>(page->getChildComponent(3)) : nullptr;
    const auto* sections = scroll ? scroll->getViewedComponent() : nullptr;
    const auto* connection = sections ? dynamic_cast<SettingsPanel*>(sections->getChildComponent(0)) : nullptr;
    const auto* mappings = sections ? dynamic_cast<SettingsPanel*>(sections->getChildComponent(1)) : nullptr;
    constexpr auto padding = SettingsPanel::padding;
    if (!connection || !mappings || connection->getTitle() != "Connection" || mappings->getTitle() != "Mappings" ||
        mappings->getY() - connection->getBottom() != padding || mappings->getBottom() != scroll->getHeight())
        return false;
    const juce::ListBox* mappingList = nullptr;
    for (const auto* section : {connection, mappings})
        for (auto* child : section->getChildren())
        {
            if (const auto* list = dynamic_cast<juce::ListBox*>(child)) mappingList = list;
            if (const auto* choice = dynamic_cast<juce::ComboBox*>(child);
                choice && (choice->getHeight() != SettingsPanel::rowHeight ||
                           choice->getX() != SettingsPanel::labelWidth + 2 * padding ||
                           choice->getRight() != section->getWidth() - padding))
                return false;
        }
    if (!mappingList || mappingList->getHeight() != 4 * SettingsPanel::rowHeight ||
        mappings->getHeight() - mappingList->getBottom() != padding)
        return false;
    const auto* apply = dynamic_cast<juce::TextButton*>(settings.getComponentAt(settings.getWidth() - padding - 5,
                                                                                 settings.getHeight() - padding - 5));
    if (!apply || apply->getButtonText() != "Apply" || apply->getWidth() != settingsButtonWidth ||
        apply->getHeight() != settingsFooterHeight || apply->getRight() != settings.getWidth() - padding ||
        apply->getY() - page->getLocalArea(scroll, scroll->getLocalBounds()).getBottom() != padding)
        return false;
    const auto originalTracks = session.arrangement().tracks.size();
    for (auto i = originalTracks; i < 9; ++i)
        if (session.addTrack({}, true) < 0)
            return false;
    appPreferences.surface.input = "test surface";
    appPreferences.surface.bindings = {
        {{1, 11, false}, SurfaceAction::gain, 0},
        {{1, 40, true}, SurfaceAction::mute, 0},
        {{1, 41, true}, SurfaceAction::nextBank, -1}
    };
    if (!applyFourSwitchPreset(appPreferences.surface) || appPreferences.surface.bindings.size() != 7)
        return false;
    configureMidiSurface();
    updateControls();
    const auto send = [&](int key, bool note, int value) {
        SurfaceKey input {1, key, note};
        if (surfaceQueue.receive("test surface", input.message(value)))
            processSurfaceEvents();
    };
    seekPlayhead(0);
    send(21, false, 127);
    send(21, false, 127);
    send(21, false, 0);
    if (std::abs(session.position() - 0.1) > 0.001)
        return false;
    send(20, false, 127);
    send(20, false, 0);
    if (std::abs(session.position()) > 0.001)
        return false;
    if (!session.editAutomation(0, AutomationParameter::gain, 0, 0.5f))
        return false;
    send(11, false, 127);
    if (session.arrangement().tracks.front().mix.gain != juce::Decibels::decibelsToGain(6.0f))
        return false;
    auto gainLane = session.arrangement().tracks.front().automationLanes[0];
    gainLane.bypassed = true;
    if (!session.setAutomationLaneSettings(0, AutomationParameter::gain, gainLane))
        return false;
    const auto initialMute = session.arrangement().tracks.front().mix.muted;
    showAutoLooper();
    if (!autoLooperWindow || !autoLooperWindow->isCurrentlyModal())
        return false;
    send(40, true, 127);
    if (session.arrangement().tracks.front().mix.muted != initialMute)
        return false;
    send(40, true, 0);
    autoLooperWindow->closeButtonPressed();
    {
        const auto restoreLanguage = juce::ScopeGuard{[&] {
            setUiLanguage(appPreferences.language);
            refreshUiTranslations(*this);
        }};
        setUiLanguage("uk");
        refreshUiTranslations(*this);
        showAutoLooper();
        const auto title = autoLooperWindow->getName();
        autoLooper().showMessage("Saved to Loops", "Session 1");
        const auto readLooperStatus = [&]() -> juce::String {
            for (const auto* child : autoLooper().getChildren())
                if (const auto* label = dynamic_cast<const juce::Label*>(child); label && label->getTitle().isEmpty())
                    return label->getText();
            return {};
        };
        const auto ukrainian = readLooperStatus();
        autoLooperWindow->closeButtonPressed();
        if (title != tr("Auto Looper") || title == "Auto Looper" ||
            ukrainian != tr("Saved to Loops") + "   /   Session 1")
            return false;
        setUiLanguage("en");
        refreshUiTranslations(*this);
        showAutoLooper();
        const auto english = readLooperStatus();
        autoLooperWindow->closeButtonPressed();
        if (english != "Saved to Loops   /   Session 1" || english == ukrainian)
            return false;
    }
    send(11, false, 127);
    send(40, true, 127);
    send(40, true, 100);
    const auto first = session.arrangement();
    if (!first.tracks[0].mix.muted || first.tracks[0].mix.gain < 1.9f)
        return false;
    send(40, true, 0);
    send(41, true, 127);
    send(11, false, 86);
    const auto second = session.arrangement();
    if (surfaceBank != 8 || timeline.selectedTrack != 8 || second.tracks[8].mix.gain >= 0.9f ||
        second.tracks[0].mix != first.tracks[0].mix)
        return false;
    gainLane.bypassed = false;
    if (!session.removeAutomation(0, AutomationParameter::gain, 0) ||
        !session.setAutomationLaneSettings(0, AutomationParameter::gain, gainLane))
        return false;
    for (auto i = std::max<size_t>(originalTracks, 9); i > originalTracks; --i)
        session.removeTrack(static_cast<int>(i - 1));
    auto exact = session.arrangement().tracks.front().mix;
    exact.gain = 1;
    exact.muted = false;
    session.setTrackMix(0, exact, false);
    appPreferences.surface = saved;
    configureMidiSurface();
    timeline.select(-1, -1);
    fitTimeline();
    return true;
}

bool Editor::testInlineTakeLanes()
{
    const auto audioRow = session.addTrack("Guitar");
    const auto midiRow = session.addTrack("Keys", true);
    if (audioRow != 0 || midiRow != 1) return false;
    const auto tracks = session.arrangement().tracks;
    const auto audio = tracks[0].id, instrument = tracks[1].id;
    auto source = std::make_shared<AudioSource>();
    source->name = "Guitar pass";
    source->rate = 48000;
    source->samples.setSize(1, 48000);
    source->samples.clear();
    int index = -1;
    if (session.pasteClip({source, 0, 0, 1}, audioRow, 0, index).isNotEmpty()) return false;
    auto clip = session.snapshot()[static_cast<size_t>(index)];
    clip.lane = 1;
    if (!session.editClips({{index, clip}})) return false;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0.6, 0.2, 62, 100, 1}};
    MidiClip first{juce::Uuid(), instrument, "First", 0, 4, pattern};
    first.takeLane = 1;
    auto second = first;
    second.id = juce::Uuid();
    second.takeLane = 2;
    second.name = "Second";
    if (!session.putMidiClip(first) || !session.putMidiClip(second)) return false;
    midiEdited();
    const TakeLaneKey guitarTake{audio, 1}, keysTake{instrument, 2};
    if (takeHeaders.size() != 3 || !timeline.showsTakes(midiRow) || timeline.takeLaneCount(midiRow) != 2) return false;
    juce::TextButton* count = nullptr;
    for (auto* child : trackHeaders[1]->getChildren())
        if (child->getTitle() == tr("Take lanes")) count = dynamic_cast<juce::TextButton*>(child);
    if (!count || !count->isVisible() || !count->getToggleState()) return false;
    count->onClick();
    if (timeline.showsTakes(midiRow) || count->getToggleState() || !count->isVisible() || takeHeaders.contains(keysTake)) return false;
    count->onClick();
    if (!takeHeaders.contains(keysTake) || !count->getToggleState()) return false;
    auto& keysHeader = *takeHeaders.at(keysTake);
    const auto bounds = timeline.takeLaneBounds(midiRow, 2);
    if (keysHeader.getY() != bounds.getY() - viewport.getViewPositionY() || keysHeader.getHeight() != bounds.getHeight() ||
        keysHeader.star.getX() - keysHeader.audition.getRight() != channelButtonGap ||
        keysHeader.comp.getX() - keysHeader.star.getRight() != channelButtonGap) return false;
    keysHeader.star.onClick();
    const auto rated = findMidiClip(second.id), unrated = findMidiClip(first.id);
    if (!keysHeader.star.getToggleState() || !rated || !rated->starred || !unrated || unrated->starred) return false;
    changeRange({0.25, 0.75});
    if (!keysHeader.comp.isEnabled()) return false;
    keysHeader.comp.onClick();
    const auto promoted = session.arrangement().midiClips.back();
    if (promoted.takeLane != 0 || promoted.compSource != CompSource{second.id, 2, 0.5} ||
        promoted.pattern->notes.empty() || timeline.takeLaneCount(midiRow) != 2) return false;
    auto& guitarHeader = *takeHeaders.at(guitarTake);
    guitarHeader.star.onClick();
    if (!session.snapshot()[static_cast<size_t>(index)].starred) return false;
    guitarHeader.comp.onClick();
    const auto promotedAudio = session.snapshot().back();
    if (promotedAudio.lane != 0 || !promotedAudio.compSource || promotedAudio.compSource->lane != 1 ||
        promotedAudio.start != 0.25 || promotedAudio.end() != 0.75) return false;
    changeRange({3, 4});
    return !guitarHeader.audition.isEnabled() && !guitarHeader.comp.isEnabled() && guitarHeader.star.isEnabled();
}
}
