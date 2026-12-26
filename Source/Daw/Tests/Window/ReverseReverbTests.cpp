#include "../../Editor/Editor.h"
#include "../../WaveformEdit.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool Editor::testReverseReverbWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* check) { std::fprintf(stderr, "Reverse reverb window: %s\n", check); return false; };
    const auto original = session.snapshot().front();
    const auto rate = session.sampleRate();
    auto audio = waveAudio(2, static_cast<int>(rate), rate);
    audio->name = "Room hit";
    for (int i = 0; i < audio->frameCount(); ++i)
    {
        const auto time = i / rate - 0.1;
        const auto amplitude = time < 0 ? 0.f : static_cast<float>(0.6 * std::exp(-24 * time));
        const auto phase = juce::MathConstants<double>::twoPi * time;
        audio->samples.setSample(0, i, amplitude * static_cast<float>(0.7 * std::sin(179 * phase) + 0.3 * std::sin(807 * phase)));
        audio->samples.setSample(1, i, amplitude * static_cast<float>(0.6 * std::sin(183 * phase) + 0.4 * std::sin(782 * phase)));
    }
    Session::buildPeaks(*audio);
    int clip = -1;
    if (session.pasteClip({audio, 0, 0.1, 0.55}, original.track, 3.0, clip).isNotEmpty()) return fail("could not stage the test clip");
    timeline.select(clip, original.track);
    const auto fixture = session.arrangement();
    const auto initialPosition = session.position();
    const auto transportInitiallyPlaying = session.isPlaying();
    if (!transportInitiallyPlaying) session.togglePlayback();
    session.seek(0.0);

    const auto find = [](auto&& self, juce::Component& item, const char* id) -> juce::Component* {
        if (item.getComponentID() == id) return &item;
        for (auto* child : item.getChildren())
            if (auto* found = self(self, *child, id)) return found;
        return nullptr;
    };
    const auto dialog = []() -> juce::DialogWindow* {
        for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
            if (auto* window = juce::TopLevelWindow::getTopLevelWindow(i);
                window && window->getComponentID() == "reverse-reverb-window" && window->isCurrentlyModal())
                return dynamic_cast<juce::DialogWindow*>(window);
        return nullptr;
    };
    const auto button = [&](const char* id) -> juce::TextButton* {
        auto* window = dialog();
        auto* view = window ? window->getContentComponent() : nullptr;
        return view ? dynamic_cast<juce::TextButton*>(find(find, *view, id)) : nullptr;
    };

    if (!enabledCommand(editReverseReverb)) return fail("the menu command was disabled");
    runCommand(editReverseReverb);
    auto* apply = button("reverse-reverb-apply");
    auto* cancel = button("reverse-reverb-cancel");
    if (!apply || !apply->isEnabled() || !cancel || !cancel->isEnabled()) return fail("Apply and Cancel were unavailable");
    apply->onClick();
    cancel->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !dialog() && !stretchBusy; }) || session.revision() != fixture.revision ||
        session.snapshot() != fixture.clips || !session.isPlaying())
        return fail("cancelling a render changed the arrangement or transport");

    runCommand(editReverseReverb);
    auto* window = dialog();
    apply = button("reverse-reverb-apply");
    if (!window || !apply || !apply->isEnabled()) return fail("the native-close test could not start rendering");
    apply->onClick();
    window->closeButtonPressed();
    if (!dispatchWindowMessagesUntil([&] { return !dialog() && !stretchBusy; }) ||
        session.revision() != fixture.revision || session.snapshot() != fixture.clips)
        return fail("a render completed after its dialog closed and changed the arrangement");

    runCommand(editReverseReverb);
    window = dialog();
    auto* view = window ? window->getContentComponent() : nullptr;
    auto* preview = button("reverse-reverb-preview");
    apply = button("reverse-reverb-apply");
    cancel = button("reverse-reverb-cancel");
    if (!view || !preview || !preview->isEnabled() || !apply || !cancel)
        return fail("the modal preview controls were unavailable");
    const auto applyBounds = apply->getScreenBounds();
    const auto cancelBounds = cancel->getScreenBounds();
    const auto client = view->getScreenBounds();
    if (applyBounds.getWidth() != settingsButtonWidth || cancelBounds.getWidth() != settingsButtonWidth ||
        applyBounds.getHeight() != settingsFooterHeight || cancelBounds.getHeight() != settingsFooterHeight ||
        applyBounds.getY() != cancelBounds.getY() || applyBounds.getX() - cancelBounds.getRight() != SettingsPanel::padding ||
        client.getRight() - applyBounds.getRight() != SettingsPanel::padding ||
        client.getBottom() - applyBounds.getBottom() != SettingsPanel::padding)
        return fail("unexpected footer bounds or gutters");
    preview->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !stretchBusy && session.isPreviewingAudio(); }) ||
        !session.isPlaying() || session.revision() != fixture.revision)
        return fail("preview changed the transport or edited the arrangement");

    juce::AudioBuffer<float> block(2, 256);
    const auto beforeTick = session.position();
    session.audioDeviceIOCallbackWithContext(nullptr, 0, block.getArrayOfWritePointers(), 2, block.getNumSamples(), {});
    if (session.position() <= beforeTick) return fail("transport stopped advancing during preview");
    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_REVERSE_REVERB_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(folder))
    {
        const juce::File output(folder);
        if (output.createDirectory().failed()) return fail("could not create the screenshot folder");
        auto image = view->createComponentSnapshot(view->getLocalBounds());
        auto stream = output.getChildFile("reverse-reverb-preview.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || !stream->truncate().wasOk() ||
            !juce::PNGImageFormat().writeImageToStream(image, *stream))
            return fail("could not capture the rendered preview");
    }

    apply->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !dialog() && !stretchBusy; }))
        return fail("the reverse reverb could not be applied");
    const auto applied = session.snapshot();
    if (applied.size() != fixture.clips.size() + 1 ||
        !std::equal(fixture.clips.begin(), fixture.clips.end(), applied.begin()) ||
        std::llround(applied.back().end() * rate) != std::llround(fixture.clips.back().start * rate))
        return fail("Apply did not add a sample-aligned swell");
    runCommand(editUndo);
    if (session.snapshot() != fixture.clips || !session.undo() || session.snapshot() != std::vector<Clip>{original})
        return fail("Apply did not create exactly one edit or Cancel added an edit");
    if (!transportInitiallyPlaying && session.isPlaying()) session.togglePlayback();
    session.seek(initialPosition);
    timeline.select(0, original.track);
    midiEdited();
   #endif
    return true;
}
}
