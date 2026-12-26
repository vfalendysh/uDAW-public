#include "Editor.h"

namespace studio::app
{
juce::String Editor::inputProblem(const juce::String& device, int channel, bool stereo) const
{
    if (device.isEmpty())
        return {};
    if (const auto* input = inputCatalog.find(device); input != nullptr && input->unavailableReason.isNotEmpty())
        return input->unavailableReason;
    switch (inputCatalog.availability(device, channel, appPreferences.enabledInputs, stereo))
    {
        case RecordingDevices::Availability::available: return {};
        case RecordingDevices::Availability::disabled: return "disabled in Settings";
        case RecordingDevices::Availability::unavailable: return "unavailable";
    }
    return {};
}

void Editor::stopMonitoring()
{
    session.setMonitoring({});
    captureDevices.close();
    openCapturePlan.clear();
    openCaptureRoutes.clear();
    monitorPlan.clear();
    lastMonitoringError.clear();
}

juce::String Editor::openCapture(const Arrangement& project, const std::set<int>& tracks, std::vector<RecordRoute>& routes)
{
    const auto rate = session.audioRates().recording;
    auto* playback = devices.getCurrentAudioDevice();
    const auto generation = session.playbackGeneration();
    const auto inputs = playback ? playback->getActiveInputChannels().countNumberOfSetBits() : 0;
    decltype(openCapturePlan) plan;
    for (int index : tracks)
    {
        const auto& track = project.tracks[static_cast<size_t>(index)];
        const auto* device = inputCatalog.find(track.inputDevice);
        plan.emplace_back(index, device ? device->name : track.inputDevice, track.inputChannel,
                          track.stereoInput, track.duplicateInput, rate);
    }
    if (plan != openCapturePlan || std::any_of(openCaptureRoutes.begin(), openCaptureRoutes.end(),
                                               [&](const RecordRoute& route) { return !route.available(inputs, generation); }))
    {
        stopMonitoring();
        if (!tracks.empty())
        {
            if (auto error = captureDevices.open(project, tracks, appPreferences.enabledInputs, routes, rate, playback, generation);
                error.isNotEmpty())
                return error;
            openCaptureRoutes = routes;
            openCapturePlan = std::move(plan);
            return {};
        }
    }
    routes = openCaptureRoutes;
    return {};
}

void Editor::updateMonitoring(const Arrangement& project)
{
    if (session.hasRecording())
        return;
    decltype(monitorPlan) requested;
    std::set<int> wanted;
    int tuneTrack = -1;
    tunerSource = tr("Input unavailable");
    for (size_t i = 0; i < project.tracks.size(); ++i)
    {
        const auto& track = project.tracks[i];
        // Application inputs are opened only for an explicit take. Playback,
        // tuning and arming alone must never start an application capture.
        if (studio::RecordingInput::isApplication(track.inputDevice)) continue;
        const bool meter = armed.contains(track.id);
        const bool listen = track.monitor && meter && !RecordingDevices::isLoopback(track.inputDevice);
        const bool tune = tunerTrack == track.id;
        if (track.acceptsAudio() && (meter || tune) && !track.frozen && track.inputDevice.isNotEmpty() &&
            assignedInputProblem(track).isEmpty())
        {
            requested.emplace_back(static_cast<int>(i), track.id, inputCatalog.find(track.inputDevice)->name, track.inputChannel,
                                   track.stereoInput, track.duplicateInput, listen, tune, meter);
            wanted.insert(static_cast<int>(i));
            if (tune)
            {
                tuneTrack = static_cast<int>(i);
                tunerSource = track.name + (track.usesInputPair() ? "  /  " + tr("Left input") : juce::String{});
            }
        }
    }
    if (wanted.empty())
    {
        if (!openCaptureRoutes.empty() || !monitorPlan.empty())
            stopMonitoring();
        return;
    }
    if (requested == monitorPlan)
        return;
    std::vector<RecordRoute> routes;
    lastMonitoringError = openCapture(project, wanted, routes);
    if (lastMonitoringError.isNotEmpty())
        setStatus(trf("Input monitoring unavailable. {0}", {tr(lastMonitoringError)}));
    else
    {
        for (auto& route : routes)
        {
            const auto& track = project.tracks[static_cast<size_t>(route.track)];
            route.monitorAudible = track.monitor && armed.contains(track.id) && !RecordingDevices::isLoopback(track.inputDevice);
            route.meterInput = armed.contains(track.id);
        }
        session.setMonitoring(std::move(routes), tuneTrack);
    }
    monitorPlan = std::move(requested);
}
}
