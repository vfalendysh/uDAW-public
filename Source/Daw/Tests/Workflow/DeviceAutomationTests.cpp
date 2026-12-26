#include "WorkflowCases.h"
#include "../../AutomationTargets.h"
#include "../../Bounce.h"
#include "../../PluginHost.h"

#include <iostream>

namespace workflow_tests
{
namespace
{
bool pointsAt(const Envelope& lane, std::initializer_list<double> times)
{
    return lane.size() == times.size() && std::equal(lane.begin(), lane.end(), times.begin(),
        [](const auto& point, double time) { return near(point.time, time, 1.0e-8); });
}

std::shared_ptr<AudioSource> sourceAudio(double seconds)
{
    auto source = std::make_shared<AudioSource>();
    source->name = "Touch write fixture";
    source->rate = rate;
    source->samples.setSize(1, static_cast<int>(rate * seconds));
    auto* samples = source->samples.getWritePointer(0);
    for (int i = 0; i < source->samples.getNumSamples(); ++i)
        samples[i] = static_cast<float>(0.1 * std::sin(juce::MathConstants<double>::twoPi * 440 * i / rate));
    Session::buildPeaks(*source);
    return source;
}

bool crossTrackFollow(const juce::PluginDescription& description)
{
    Session session;
    if (session.addTrack("Source") != 0 || session.addTrack("Compatible") != 1 || session.addTrack("Other") != 2) return false;
    const auto audio = sourceAudio(0.4);
    int index = -1;
    if (session.pasteClip({audio, 0, 0, 0.4}, 0, 1, index).isNotEmpty()) return false;
    juce::String error;
    PluginSlot source {description.name, description.createXml()->toString()};
    source.live = PluginRuntime::load(source, rate, false, error);
    if (!source.live) return false;
    const auto fields = source.live->automatableParameters();
    if (fields.empty()) return false;
    source.automation = {{fields.front().id, {{0.2, 0.3f}, {1.05, 0.4f}, {1.22, 0.48f}, {3.7, 0.6f}}}};
    PluginSlot target {description.name, description.createXml()->toString()};
    target.live = PluginRuntime::load(target, rate, false, error);
    if (!target.live) return false;
    target.automation = {{fields.front().id, {{0.2, 0.4f}, {2.05, 0.61f}, {3.7, 0.7f}}}};
    auto project = session.arrangement();
    project.tracks[0].plugins.push_back(source);
    project.tracks[1].plugins.push_back(target);
    if (!session.setTrackSettings(0, project.tracks[0]) || !session.setTrackSettings(1, project.tracks[1])) return false;
    for (const double time : {1.05, 1.22, 3.7})
        if (!session.editAutomation(0, AutomationParameter::gain, time, 0.7f)) return false;
    if (!session.editAutomation(1, AutomationParameter::gain, 2.05, 1.1f)) return false;
    const auto opening = session.arrangement();
    const auto gainLane = static_cast<size_t>(AutomationParameter::gain);
    session.setAutomationFollowsClips(true);
    auto dropped = opening.clips[static_cast<size_t>(index)];
    dropped.track = 1;
    dropped.start = 2;
    if (!session.applyClipDrop({{index, dropped}}, ClipDropAction::keepOverlap, -1, 0, session.revision())) return false;
    auto current = session.arrangement();
    const auto& left = current.tracks[0];
    const auto& right = current.tracks[1];
    if (!pointsAt(left.automation[gainLane], {1.05, 3.7}) ||
        !pointsAt(right.automation[gainLane], {2.05, 2.22}) || !near(right.automation[gainLane].front().value, 1.1) ||
        left.plugins.front().id != source.id || right.plugins.front().id != target.id ||
        !pointsAt(left.plugins.front().automation.front().points, {0.2, 1.05, 3.7}) ||
        !pointsAt(right.plugins.front().automation.front().points, {0.2, 2.05, 2.22, 3.7}) ||
        !near(right.plugins.front().automation.front().points[1].value, 0.61) || session.takeAutomationFollowNotice())
        return false;
    std::vector<int> pasted;
    if (session.pasteClips({current.clips[static_cast<size_t>(index)]}, 2, 3, pasted, true).isNotEmpty() ||
        !session.takeAutomationFollowNotice())
        return false;
    const auto copied = session.arrangement();
    if (!pointsAt(copied.tracks[2].automation[gainLane], {3.05, 3.22}) || !copied.tracks[2].plugins.empty() ||
        copied.tracks[1].plugins.front().automation != right.plugins.front().automation ||
        !session.undo() || session.arrangement().clips != current.clips || !session.undo())
        return false;
    const auto restored = session.arrangement();
    return restored.clips == opening.clips && restored.tracks[0].plugins.front().automation == source.automation &&
           restored.tracks[1].plugins.front().automation == target.automation &&
           restored.tracks[0].automation[gainLane] == opening.tracks[0].automation[gainLane] &&
           restored.tracks[1].automation[gainLane] == opening.tracks[1].automation[gainLane];
}

bool automationFollow()
{
    Session session;
    if (session.addTrack("Audio") != 0 || session.addTrack("Keys", true) != 1 || session.addTrack("Unrelated") != 2) return false;
    session.setTempo(120);
    const auto source = sourceAudio(0.4);
    int index = -1;
    if (session.pasteClip({source, 0, 0, 0.4}, 0, 1, index).isNotEmpty()) return false;
    auto notes = std::make_shared<MidiPattern>();
    notes->beats = 2;
    notes->notes = {{0, 0.5, 60, 100, 1}};
    const auto tracks = session.arrangement().tracks;
    const MidiClip region {juce::Uuid{}, tracks[1].id, "MIDI move", 2, 2, notes};
    if (!session.putMidiClip(region)) return false;
    for (int row = 0; row < 3; ++row)
        for (const double time : {0.5, 1.05, 1.18, 1.9, 3.2})
            if (!session.editAutomation(row, AutomationParameter::gain, time, 0.7f)) return false;
    const auto initial = session.arrangement();
    const auto gain = static_cast<size_t>(AutomationParameter::gain);
    const auto current = [&](int row) { return session.arrangement().tracks[static_cast<size_t>(row)].automation[gain]; };

    auto moved = initial.clips[static_cast<size_t>(index)];
    moved.start = 2;
    const auto move = [&] {
        return session.applyClipDrop({{index, moved}}, ClipDropAction::keepOverlap, -1, 0, session.revision());
    };
    if (session.automationFollowsClips() || !move() || current(0) != initial.tracks[0].automation[gain] ||
        session.duplicate(index) < 0 || current(0) != initial.tracks[0].automation[gain] || !session.undo() || !session.undo())
        return false;
    session.setAutomationFollowsClips(true);
    if (!move() || !pointsAt(current(0), {0.5, 1.9, 2.05, 2.18, 3.2}) || current(2) != initial.tracks[2].automation[gain] ||
        !session.undo() || current(0) != initial.tracks[0].automation[gain] || !session.redo() || session.duplicate(index) < 0 ||
        !pointsAt(current(0), {0.5, 1.9, 2.05, 2.18, 2.45, 2.58, 3.2}) || !session.undo())
        return false;

    auto shifted = region;
    shifted.beat = 4;
    if (!session.editMidiClips({shifted}) || !pointsAt(current(1), {0.5, 2.05, 2.18, 2.9, 3.2})) return false;
    auto copy = shifted;
    copy.id = juce::Uuid();
    copy.beat = 6;
    if (!session.putMidiClip(copy, shifted.id) ||
        !pointsAt(current(1), {0.5, 2.05, 2.18, 2.9, 3.05, 3.18, 3.2, 3.9}) ||
        !session.undo() || !pointsAt(current(1), {0.5, 2.05, 2.18, 2.9, 3.2}) ||
        !session.undo() || current(1) != initial.tracks[1].automation[gain]) return false;
    session.setAutomationFollowsClips(false);
    return session.editMidiClips({shifted}) && current(1) == initial.tracks[1].automation[gain];
}
}

int exerciseDeviceAutomation(const juce::File& root)
{
    const auto fail = [](const char* detail) {
        std::cerr << "Device automation: " << detail << std::endl;
        return 1538;
    };
    if (!automationFollow()) return fail("opt-in move, duplicate or Undo changed the wrong track");
    const juce::ScopedJuceInitialiser_GUI gui;
    auto session = std::make_unique<Session>();
    if (session->addTrack("Touch source") != 0) return fail("could not create an audio track");
    const auto descriptions = PluginRuntime::stockEffects();
    const auto gain = std::find_if(descriptions.begin(), descriptions.end(), [](const auto& description) {
        return description.fileOrIdentifier == "udaw.gain";
    });
    if (gain == descriptions.end()) return fail("the built-in Gain insert is unavailable");
    if (!crossTrackFollow(*gain)) return fail("cross-track transfer changed a protected point or skipped a compatible target");
    PluginSlot slot {gain->name, gain->createXml()->toString()};
    juce::String error;
    slot.live = PluginRuntime::load(slot, rate, false, error);
    if (!slot.live) return fail("could not instantiate the built-in Gain insert");
    const auto fields = slot.live->automatableParameters();
    if (fields.empty()) return fail("Gain exposes no automatable parameter");
    const auto field = fields.front();
    auto channel = session->arrangement().tracks.front();
    const PluginAutomation original {field.id, {{0, 0.22f}, {2, 0.6f}, {3, 0.36f}}, AutomationShape::smooth};
    slot.automation.push_back(original);
    channel.plugins.push_back(slot);
    if (!session->setTrackSettings(0, channel)) return fail("could not add the original envelope");
    int index = -1;
    const auto audio = sourceAudio(3);
    if (session->pasteClip({audio, 0, 0, 3}, 0, 0, index).isNotEmpty()) return fail("could not place the input fixture");
    InstrumentBounce before;
    if (session->prepareRangeBounce({0, 2}, {channel.id}, true, before).isNotEmpty()) return fail("could not prepare the reference bounce");
    before.render();
    if (!before.source) return fail("could not render the reference bounce");

    auto editor = slot.live->createEditor();
    if (!editor) return fail("could not open the stock editor");
    const auto& controls = editor->getAudioProcessor()->getParameters();
    const auto parameter = std::find_if(controls.begin(), controls.end(), [&](const auto* control) {
        return control->getName(128) == field.name;
    });
    if (parameter == controls.end()) return fail("the editor did not expose its Gain parameter");
    const auto originalValue = (*parameter)->getValue();
    session->seek(0.5);
    session->togglePlayback();
    session->setDeviceTouchWrite(true);
    juce::AudioBuffer<float> block(2, 256);
    const auto render = [&](int count) { for (int i = 0; i < count; ++i) tick(*session, block, block.getNumSamples()); };
    render(2);
    const auto revision = session->revision();
    (*parameter)->beginChangeGesture();
    (*parameter)->setValueNotifyingHost(0.92f);
    render(25);
    (*parameter)->setValueNotifyingHost(0.83f);
    render(20);
    (*parameter)->endChangeGesture();
    if (!session->updateDeviceTouchWrite() || session->revision() == revision || !near((*parameter)->getValue(), originalValue))
        return fail("stock gesture did not write once and release the underlying value");
    session->stop();
    editor.reset();
    const auto current = session->arrangement().tracks.front().plugins.front();
    if (current.automation.size() != 1 || current.timelineLanes.size() != 1) return fail("touch did not expose the written lane");
    const auto written = current.automation.front();
    if (written.points.size() < 6 || !near(written.valueAt(0.59), 0.92) ||
        !near(written.valueAt(0.70), 0.83) || written.smoothSlices.size() != 2)
        return fail("the written curve has wrong point values or smooth boundaries");
    for (const auto point : original.points)
        if (std::find(written.points.begin(), written.points.end(), point) == written.points.end())
            return fail("touch changed a point outside its span");
    for (int i = 0; i < 300; ++i)
    {
        const auto time = i * 0.01;
        if ((time < 0.5 || time > 0.8) && !near(original.valueAt(time), written.valueAt(time), 0.000002))
            return fail("an untouched smooth curve changed outside the gesture");
    }
    if (!session->undo() || session->arrangement().tracks.front().plugins.front().automation != std::vector{original} ||
        !session->redo() || session->arrangement().tracks.front().plugins.front().automation != std::vector{written})
        return fail("the gesture was not one Undo/Redo transaction");

    const auto path = root.getChildFile("Device touch automation").getChildFile("Touch.mydaw");
    if (session->saveProject(path, true).isNotEmpty()) return fail("could not save the automation");
    auto reopened = std::make_unique<Session>();
    if (reopened->openProject(path).isNotEmpty() || reopened->deviceTouchWriteEnabled() ||
        reopened->automationFollowsClips() || reopened->arrangement().tracks.front().plugins.front().automation != std::vector{written})
        return fail("the curve or read-only defaults did not round-trip");
    InstrumentBounce after;
    if (reopened->prepareRangeBounce({0, 2}, {channel.id}, true, after).isNotEmpty()) return fail("could not prepare the reopened bounce");
    after.render();
    if (!after.source || after.source->samples.getMagnitude(0, 27840, 1800) <=
                         before.source->samples.getMagnitude(0, 27840, 1800) * 1.05f)
        return fail("the reopened bounce did not play the written gain");
    return 0;
}
}
