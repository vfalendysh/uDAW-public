#include "../../Editor/Editor.h"
#include "../../SignalPathView.h"
#include "FindSettingsControl.h"

namespace studio::app
{
bool Editor::testSignalPath()
{
    const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_SIGNAL_PATH_SCREENSHOT", {});
    const auto fail = [&](const char* step) {
        if (capture.isNotEmpty() && juce::File::isAbsolutePath(capture))
            juce::File(capture).withFileExtension("log").replaceWithText(step);
        return false;
    };
    runCommand(viewSignalPath);
    auto* view = signalPathWindow ? dynamic_cast<SignalPathView*>(signalPathWindow->getContentComponent()) : nullptr;
    if (!view || !checkedCommand(viewSignalPath) || signalPathWindow->isCurrentlyModal() ||
        signalPathWindow->getName() != tr("Signal Path")) return fail("open");
    const juce::ScopeGuard close{[this] { signalPathWindow->setVisible(false); }};
    const auto actual = session.inspectSignalPath();
    if (!actual) return fail("snapshot");
    const auto* scope = findSettingsControl<juce::ComboBox>(*view, "Channel");
    if (!scope || scope->getSelectedId() != 1 ||
        scope->getNumItems() != static_cast<int>(actual->project.tracks.size()) + 2)
        return fail("channel selection");

    Session::SignalInspection fixture;
    fixture.workingRate = fixture.recordingRate = 48000;
    fixture.playbackRate = 44100;
    auto& guitar = fixture.project.tracks.emplace_back();
    guitar.name = "Acoustic guitar";
    guitar.inputDevice = "Test Audio Interface";
    guitar.inputEffect = InputEffect::softDrive;
    guitar.mix.graphicEq.enabled = true;
    guitar.mix.dynamics.quick = false;
    guitar.mix.reverb = 0.18f;
    guitar.mix.sharedReverbSend = 0.25f;
    guitar.mix.sharedDelaySend = 0.15f;
    guitar.plugins.push_back({"Stereo Chorus", "<PLUGIN/>", {}, {}, false});
    guitar.automation[static_cast<size_t>(AutomationParameter::gain)] = {{0, 1}, {2, 0.6f}};
    const auto guitarId = guitar.id;
    auto& group = fixture.project.tracks.emplace_back();
    group.name = "Guitar bus";
    group.isGroup = true;
    fixture.project.tracks.front().outputGroup = group.id;
    auto audio = std::make_shared<AudioSource>();
    audio->name = "Guitar Take.wav";
    audio->rate = 48000;
    audio->samples.setSize(1, 480);
    Clip clip {audio, 0, 0, audio->duration()};
    clip.fadeIn = 0.001;
    clip.gain = 0.8f;
    fixture.project.clips.push_back(clip);
    fixture.monitors.set(0);
    fixture.recordings.set(0);
    SignalPath::Devices endpoints;
    endpoints.output = "Test Audio Interface";
    endpoints.channels = "Main Out L  /  Main Out R";
    endpoints.volume = 80;
    auto path = SignalPath::build(fixture, endpoints);
    const auto has = [](const SignalPath::Stage& stage, const juce::String& caption, bool dim = false) {
        return std::any_of(stage.lines.begin(), stage.lines.end(), [&](const auto& line) {
            return line.text.contains(caption) && line.dim == dim;
        });
    };
    if (path.strips.size() != 3 || path.strips[0].group != group.id || path.strips[1].id != group.id ||
        !has(path.strips[0].stages[0], "Guitar Take.wav") || !has(path.strips[0].stages[0], "Dry WAV") ||
        !has(path.strips[0].stages[0], "Live monitor") || !has(path.strips[0].stages[1], "Compressor") ||
        !has(path.strips[0].stages[1], "Stereo Chorus", true) || !has(path.strips[0].stages[2], "Gain automation") ||
        !has(path.strips[0].stages[3], "Guitar bus") || !has(path.strips[1].stages[0], "Acoustic guitar") ||
        !has(path.strips[2].stages[0], "Reverb return") || !has(path.strips[2].stages[0], "Delay return") ||
        !has(path.strips[2].stages[3], "44100 Hz") || !has(path.strips[2].stages[3], "80%"))
        return fail("active route");
    fixture.project.tracks.front().printInputEffect = true;
    fixture.project.tracks.front().mix.muted = true;
    auto changed = SignalPath::build(fixture, endpoints);
    if (!has(changed.strips[0].stages[0], "Input FX " + SignalPath::arrow() + " WAV") ||
        !has(changed.strips[0].stages[3], "Guitar bus", true) ||
        !has(changed.strips.back().stages[0], "Reverb return", true))
        return fail("inactive route");
    view->update(std::move(path));
    view->focusTrack(guitarId);
    if (scope->getText() != "Acoustic guitar") return fail("focused track");
    const auto oldSize = view->getLocalBounds();
    view->setSize(oldSize.getWidth(), 380);
    auto* diagramScroll = findSettingsControl<juce::Viewport>(*view);
    const auto* footer = findSettingsControl<juce::TextButton>(*view, "Close");
    if (!diagramScroll || !diagramScroll->getVerticalScrollBar().isVisible() || !footer ||
        view->getHeight() - footer->getBottom() != SettingsPanel::padding)
        return fail("diagram or footer layout");
    view->setSize(oldSize.getWidth(), oldSize.getHeight());
    if (capture.isNotEmpty() && juce::File::isAbsolutePath(capture))
    {
        const juce::File file(capture);
        auto output = file.createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *output))
            return fail("screenshot");
    }
    return true;
}
}
