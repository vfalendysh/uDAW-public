#include "WorkflowCases.h"
#include "../../AutomationTargets.h"
#include "../../DeviceDrag.h"
#include "../../PluginHost.h"
#include "../../ProjectFiles.h"

namespace workflow_tests
{
int exerciseAutomationTargets(const juce::File& root)
{
    using namespace studio;
    const AutomationValueRange discrete{0, 1, 0.5f, 3};
    if (!near(discrete.compose(0.25f, std::nullopt), 0.5f) ||
        !near(discrete.compose(0.1f, 0.4f, 0.3f), 0.5f) ||
        !near(discrete.compose(0.1f, 0.8f, 0.4f), 1.f) ||
        !near(mixerTargetRange(AutomationParameter::balance).normalize(0.4f), 0.7f))
        return 3150;

    const auto folder = root.getChildFile("Automation Targets");
    if (folder.createDirectory().failed()) return 3151;
    auto source = std::make_shared<AudioSource>();
    source->name = "Automation Test Tone";
    source->rate = rate;
    source->samples.setSize(1, static_cast<int>(rate));
    for (int i = 0; i < rate; ++i)
        source->samples.setSample(0, i, 0.1f * std::sin(i * 0.2f));
    Session::buildPeaks(*source);

    auto session = std::make_unique<Session>();
    if (session->addTrack() != 0 || session->addTrack() != 1) return 3152;
    int clip = -1;
    if (session->pasteClip({source, 0, 0, 1}, 0, 0, clip).isNotEmpty()) return 3153;
    const auto stock = PluginRuntime::stockEffects()[5];
    const auto hosted = PluginRuntime::installedUdawPlugin("uDAW Cabinet IR Loader");
    if (!hosted || !PluginRuntime::isExternalFormat(*hosted)) return 3154;
    PluginSlot gain{stock.name, stock.createXml()->toString()};
    PluginSlot cabinet{hosted->name, hosted->createXml()->toString()};
    juce::String error;
    gain.live = PluginRuntime::load(gain, rate, false, error);
    cabinet.live = PluginRuntime::load(cabinet, rate, false, error);
    cabinet.bypassed = true;
    if (!gain.live || !cabinet.live) return 3155;
    const auto stockParameter = gain.live->describeParameters(1);
    const auto hostParameter = cabinet.live->describeParameters(1);
    if (stockParameter.empty() || hostParameter.empty()) return 3156;

    auto project = session->arrangement();
    auto first = project.tracks[0];
    const auto second = project.tracks[1].id;
    first.plugins = {gain, cabinet};
    if (!session->setTrackSettings(0, first)) return 3157;
    const auto gainKey = makePluginLaneKey(first, 0, stockParameter.front().id);
    const auto hostKey = makePluginLaneKey(first, 1, hostParameter.front().id);
    const auto gainId = deviceTarget(gainKey);
    const auto hostId = deviceTarget(hostKey);
    const auto install = [&](const PluginLaneKey& key, const PluginRuntime::ParameterDetails& metadata) {
        const PluginTimelineLane lane{metadata.id, metadata.name, metadata.value};
        const PluginAutomation curve{metadata.id, {{0, 0.25f}, {0.5, 0.25f}, {0.51, 0.75f}, {1, 0.75f}}};
        return session->setPluginTimelineLane(key, &lane, session->revision()) &&
               session->setPluginEnvelope(key, curve, session->revision());
    };
    if (!install(gainKey, stockParameter.front()) || !install(hostKey, hostParameter.front())) return 3158;
    PatchMacros macro;
    macro.values[0] = 0.8f;
    if (!session->setPatchMacros(second, macro, session->revision(), true)) return 3159;
    project = session->arrangement();
    const AutomationTargetRegistry starting(project);
    const auto mixer = starting.resolve(mixerTarget(first.id, AutomationParameter::balance));
    const auto master = starting.resolve(mixerTarget(juce::Uuid::null(), AutomationParameter::gain));
    const auto fixedMacro = starting.resolve(patchMacroTarget(second, 0));
    const auto gainMetadata = starting.resolve(gainId);
    const auto hostMetadata = starting.resolve(hostId);
    if (!mixer.available() || !master.available() || !fixedMacro.available() ||
        !near(mixer.range.normalize(mixer.base), 0.5f) || !near(master.range.defaultValue, 1) ||
        !near(fixedMacro.base, 0.8f) || !near(fixedMacro.range.defaultValue, 0.5f) ||
        !gainMetadata.available() || !hostMetadata.available() ||
        !near(gainMetadata.range.defaultValue, stockParameter.front().defaultValue) || gainMetadata.range.steps != stockParameter.front().steps ||
        !near(hostMetadata.range.defaultValue, hostParameter.front().defaultValue) || hostMetadata.range.steps != hostParameter.front().steps)
        return 3160;

    const auto gainEnvelope = project.tracks[0].plugins[0].automation.front();
    const auto hostEnvelope = project.tracks[0].plugins[1].automation.front();
    const auto baselineAudio = folder.getChildFile("Before.wav");
    if (session->exportWav(baselineAudio).isNotEmpty()) return 3161;
    session->renameTrack(0, "Renamed automation track");
    project = session->arrangement();
    first = project.tracks[0];
    std::swap(first.plugins.front(), first.plugins.back());
    if (!session->setTrackSettings(0, first)) return 3162;
    project = session->arrangement();
    if (AutomationTargetRegistry(project).resolve(gainId).device.insert != 1 ||
        AutomationTargetRegistry(project).resolve(hostId).device.insert != 0 ||
        !session->setPluginEnvelope(gainKey, gainEnvelope, session->revision()))
        return 3163;

    const DeviceDrag drag{juce::Uuid{}, first.id, cabinet.id, project.revision, cabinet.live->changes()};
    const auto move = planDeviceDrop(project, drag, DeviceDrop{second});
    if (move.error.isNotEmpty() || !session->applyProjectEdits(move.edits)) return 3164;
    if (!session->undo()) return 3174;
    project = session->arrangement();
    if (AutomationTargetRegistry(project).resolve(hostId).device.track != 0 || !session->redo()) return 3175;
    project = session->arrangement();
    const auto relocated = AutomationTargetRegistry(project).resolve(hostId);
    if (!relocated.available() || relocated.device.track != 1 || relocated.device.insert != 0 ||
        !session->setPluginEnvelope(hostKey, hostEnvelope, session->revision()))
        return 3165;

    auto secondTrack = project.tracks[1];
    const auto runtime = secondTrack.plugins[0].live;
    secondTrack.plugins[0].live.reset();
    if (!session->setTrackSettings(1, secondTrack)) return 3166;
    project = session->arrangement();
    if (AutomationTargetRegistry(project).resolve(hostId).status != AutomationTargetStatus::unavailableDevice ||
        session->setPluginEnvelope(hostKey, hostEnvelope, session->revision()) ||
        project.tracks[1].plugins[0].automation.front() != hostEnvelope)
        return 3167;
    secondTrack.plugins[0].live = runtime;
    if (!session->setTrackSettings(1, secondTrack)) return 3168;
    project = session->arrangement();
    if (!AutomationTargetRegistry(project).resolve(hostId).available()) return 3169;

    const auto manifest = folder.getChildFile("Project").getChildFile(projectFiles::manifest);
    auto reopened = std::make_unique<Session>();
    if (session->saveProject(manifest).isNotEmpty() || reopened->openProject(manifest).isNotEmpty()) return 3170;
    const auto restored = reopened->arrangement();
    const AutomationTargetRegistry after(restored);
    if (!after.resolve(gainId).available() || !after.resolve(hostId).available() ||
        after.resolve(hostId).device.track != 1 || after.resolve(gainId).device.track != 0 ||
        !near(after.resolve(gainId).base, gainMetadata.base) || !near(after.resolve(hostId).base, hostMetadata.base) ||
        restored.tracks[0].plugins[0].automation.front() != gainEnvelope ||
        restored.tracks[1].plugins[0].automation.front() != hostEnvelope)
        return 3171;
    const auto afterAudio = folder.getChildFile("After.wav");
    if (reopened->exportWav(afterAudio).isNotEmpty()) return 3172;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto peakAt = [&](const juce::File& wave, int position) {
        std::unique_ptr<juce::AudioFormatReader> input(formats.createReaderFor(wave));
        juce::AudioBuffer<float> samples(2, 1024);
        return input && input->read(&samples, 0, 1024, position, true, true) ? samples.getMagnitude(0, 1024) : -1.f;
    };
    const auto early = peakAt(baselineAudio, 4000), late = peakAt(baselineAudio, 40000);
    if (early <= 0 || late < early * 2 || !near(early, peakAt(afterAudio, 4000), 0.001) ||
        !near(late, peakAt(afterAudio, 40000), 0.001)) return 3173;
    return 0;
}
}
