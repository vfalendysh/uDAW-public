#include "../../Editor/Editor.h"
#include "../../AutomationTargets.h"

namespace studio::app
{
bool Editor::testDeviceTouchWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* detail) {
        std::fprintf(stderr, "Device Touch window: %s\n", detail);
        return false;
    };
    const auto description = PluginRuntime::installedUdawPlugin("uDAW Bloom Reverb");
    if (!description) return fail("the packaged VST3 fixture is unavailable");
    const auto row = session.addTrack("Device Touch");
    if (row < 0) return fail("could not add an audio track");
    PluginSlot slot {description->name, description->createXml()->toString()};
    juce::String error;
    slot.live = PluginRuntime::load(slot, session.sampleRate(), false, error);
    if (!slot.live) return fail("could not load the VST3 fixture");
    const auto fields = slot.live->automatableParameters();
    const auto wet = std::find_if(fields.begin(), fields.end(), [](const auto& parameter) {
        return parameter.name == "Effect level";
    });
    if (wet == fields.end()) return fail("the effect level is not automatable");
    auto track = session.arrangement().tracks[static_cast<size_t>(row)];
    const PluginAutomation initial {wet->id, {{0.15, 0.18f}, {1.5, 0.65f}, {2.5, 0.36f}}, AutomationShape::linear};
    slot.automation.push_back(initial);
    track.plugins.push_back(slot);
    if (!session.setTrackSettings(row, track)) return fail("could not add the VST3 and its envelope");
    auto source = std::make_shared<AudioSource>();
    source->name = "Touch automation input";
    source->rate = session.sampleRate();
    source->samples.setSize(1, static_cast<int>(3 * source->rate));
    for (int i = 0; i < source->frameCount(); ++i)
        source->samples.setSample(0, i, static_cast<float>(0.2 * std::sin(i * 0.04)));
    Session::buildPeaks(*source);
    int clip = -1;
    if (session.pasteClip({source, 0, 0, 3}, row, 0, clip).isNotEmpty()) return fail("could not place the audio fixture");
    midiEdited();
    selectTrack(row);

    auto editor = slot.live->createEditor();
    if (!editor) return fail("the hosted editor did not open");
    const auto& controls = editor->getAudioProcessor()->getParameters();
    const auto parameter = std::find_if(controls.begin(), controls.end(), [&](const auto* control) {
        return control->getName(128) == wet->name;
    });
    if (parameter == controls.end()) return fail("the VST3 editor did not expose the control");
    juce::AudioBuffer<float> block(2, 256);
    const auto render = [&](int count) {
        for (int i = 0; i < count; ++i)
            session.audioDeviceIOCallbackWithContext(nullptr, 0, block.getArrayOfWritePointers(), 2, block.getNumSamples(), {});
    };
    const auto curves = [&] { return session.arrangement().tracks[static_cast<size_t>(row)].plugins.front().automation; };
    const auto touch = [&](float value) {
        (*parameter)->beginChangeGesture();
        (*parameter)->setValueNotifyingHost(value);
        render(25);
        (*parameter)->endChangeGesture();
    };
    session.seek(0.50);
    session.togglePlayback();
    render(3);
    const auto before = session.revision();
    touch(0.89f);
    if (session.updateDeviceTouchWrite() || session.revision() != before || curves() != std::vector{initial})
        return fail("an unarmed device gesture wrote automation");

    session.seek(0.52);
    runCommand(transportWriteDeviceTouch);
    if (!checkedCommand(transportWriteDeviceTouch)) return fail("the Transport command did not arm Touch");
    render(3);
    const auto prior = (*parameter)->getValue();
    (*parameter)->beginChangeGesture();
    (*parameter)->setValueNotifyingHost(0.95f);
    render(27);
    (*parameter)->setValueNotifyingHost(0.82f);
    render(21);
    (*parameter)->endChangeGesture();
    if (!session.updateDeviceTouchWrite() || !juce::approximatelyEqual((*parameter)->getValue(), prior))
        return fail("the hosted control did not commit and release through real gesture events");
    session.stop();
    midiEdited();
    const auto written = curves();
    if (written.size() != 1 || written.front().points.size() < 6 ||
        std::abs(written.front().valueAt(0.62) - 0.95f) > 0.01f ||
        std::abs(written.front().valueAt(0.76) - 0.82f) > 0.01f ||
        std::abs(written.front().valueAt(1.02) - initial.valueAt(1.02)) > 0.00001f)
        return fail("written host cadence or release envelope was incorrect");
    const auto shown = timeline.pluginLaneBounds(row, 0, wet->id);
    if (shown.getHeight() < 50)
        return fail("Touch did not show the device lane in the timeline");
    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_DEVICE_TOUCH_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(folder))
    {
        const juce::File output(folder);
        if (output.createDirectory().failed()) return fail("could not create the screenshot folder");
        auto area = getLocalArea(&timeline, shown.withY(timeline.trackTop(row)).withBottom(shown.getBottom()))
            .withX(0).withWidth(std::min(getWidth(), 1180)).getIntersection(getLocalBounds());
        auto stream = output.getChildFile("device-touch-lane.png").createOutputStream();
        if (area.isEmpty() || !stream || !stream->setPosition(0) || !stream->truncate().wasOk() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(area), *stream))
            return fail("could not capture the rendered Touch lane");
        std::fprintf(stderr, "Touch device lane: %dx%d, screenshot crop %dx%d\n",
                    shown.getWidth(), shown.getHeight(), area.getWidth(), area.getHeight());
    }

    const auto commit = session.revision();
    touch(0.15f);
    if (session.updateDeviceTouchWrite() || session.revision() != commit || curves() != written)
        return fail("a stopped control edit wrote the lane");
    runCommand(editUndo);
    if (curves() != std::vector{initial}) return fail("one Undo did not restore the original device lane");
    runCommand(editRedo);
    if (curves() != written) return fail("Redo did not restore the touch-written lane");
    runCommand(editAutomationFollowsClips);
    if (!checkedCommand(editAutomationFollowsClips)) return fail("the Edit switch did not opt into automation follow");
    runCommand(editAutomationFollowsClips);
    runCommand(transportWriteDeviceTouch);
    if (checkedCommand(editAutomationFollowsClips) || checkedCommand(transportWriteDeviceTouch))
        return fail("the menu switches did not return to read-only automation");
   #endif
    return true;
}
}
