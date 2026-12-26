#include "StudioCases.h"
#include "../../Bounce.h"
#include "../../HardwareInsert.h"
#include "../../SelectedRender.h"
#include "../../TrackImport.h"

namespace studio_tests
{
namespace
{
constexpr int roundTrip = 613, pulse = 1000, mediaFrames = 6400;

class Loopback
{
public:
    explicit Loopback(Session& owner) : session(owner) {}

    void block(int frames, bool overload = false, int disconnected = 0)
    {
        for (int lane = 0; lane < 2; ++lane)
            for (int i = 0; i < frames; ++i)
                input.setSample(lane + 2, i, overload ? 1.f : (disconnected & (1 << lane)) ? 0.f : delayed[static_cast<size_t>(lane)][slot(clock + i - roundTrip)]);
        session.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 4, output.getArrayOfWritePointers(), 8, frames, {});
        for (int lane = 0; lane < 2; ++lane)
            for (int i = 0; i < frames; ++i)
                delayed[static_cast<size_t>(lane)][slot(clock + i)] = output.getSample(lane + 6, i);
        clock += frames;
    }

    juce::AudioBuffer<float> input{4, 256}, output{8, 256};

private:
    static size_t slot(int frame) { return static_cast<size_t>((frame + 1024) % 1024); }
    Session& session;
    int clock = 0;
    std::array<std::array<float, 1024>, 2> delayed {};
};

bool addPulse(Session& session, int row, float left, float right)
{
    auto audio = std::make_shared<AudioSource>();
    audio->name = "Pulse";
    audio->rate = testRate;
    audio->samples.setSize(2, mediaFrames);
    audio->samples.clear();
    audio->samples.setSample(0, pulse, left);
    audio->samples.setSample(1, pulse, right);
    Session::buildPeaks(*audio);
    int clip = -1;
    return session.pasteClip({audio, 0, 0, audio->duration()}, row, 0, clip).isEmpty();
}
}

int exerciseHardwareInsert()
{
    using namespace studio;
    auto session = std::make_unique<Session>();
    TestDevice device(testRate, 8, 4, "Synthetic hardware interface");
    session->audioDeviceAboutToStart(&device);
    if (session->addTrack({}, false, false, false, 0, false, false, "Hardware source") != 0 ||
        session->addTrack({}, false, false, false, 0, false, false, "Dry source") != 1 ||
        !addPulse(*session, 0, 0.5f, 0.25f) || !addPulse(*session, 1, 0.2f, -0.1f))
        return 3700;
    auto project = session->arrangement();
    project.tracks[1].cueSends[0].level = .5f;
    if (!session->setCueMixes(project.tracks, {1.f, 1.f}, project.revision)) return 3701;
    project = session->arrangement();
    const auto key = HardwareOutputLayout::key(device);
    const auto target = project.tracks.front().id;
    if (!session->setMonitorDestination({key, 4})) return 3702;
    HardwareInsertSettings choice{target, key, 2, 2, true, {}};
    if (session->setHardwareInsert(choice, session->revision()).isEmpty()) return 3703;
    choice.send = 4;
    if (session->setHardwareInsert(choice, session->revision()).isEmpty()) return 3704;
    choice.send = 6;
    auto occupied = choice;
    occupied.input = 3;
    if (session->setHardwareInsert(occupied, session->revision()).isEmpty() ||
        session->setHardwareInsert(choice, session->revision()).isNotEmpty() ||
        session->hardwareInsertSnapshot().status != HardwareStatus::unverified ||
        session->armHardwareInsert().isEmpty())
        return 3705;

    Loopback loop(*session);
    loop.input.clear();
    loop.block(256);
    if (loop.output.getMagnitude(6, 0, 256) != 0 ||
        session->startHardwareCalibration().isNotEmpty())
        return 3706;
    int calibrationFrames = 0;
    float probe = 0.f;
    const std::array blockSizes{256, 65, 211, 127};
    for (size_t i = 0; calibrationFrames < HardwareProbe::length; ++i)
    {
        const int frames = blockSizes[i % blockSizes.size()];
        loop.block(frames);
        calibrationFrames += frames;
        probe = std::max(probe, loop.output.getMagnitude(6, 0, frames));
        for (int channel = 0; channel < 6; ++channel)
            if (loop.output.getMagnitude(channel, 0, frames) != 0.f) return 3707;
    }
    if (!near(probe, hardwareProbeLevel) || session->finishHardwareCalibration().isNotEmpty() ||
        session->hardwareInsertSnapshot().latency != roundTrip ||
        session->hardwareInsertSnapshot().status != HardwareStatus::ready)
        return 3708;
    if (session->armHardwareInsert().isNotEmpty() || session->setMonitorDestination({key, 6})) return 3709;

    session->togglePlayback();
    int playbackFrames = 0, mixPulse = -1, sendPulse = -1, cuePulse = -1;
    for (size_t i = 0; playbackFrames < pulse + roundTrip + 256; ++i)
    {
        const int frames = blockSizes[i % blockSizes.size()];
        loop.block(frames);
        for (int n = 0; n < frames; ++n)
        {
            if (std::abs(loop.output.getSample(4, n)) > .01f)
            {
                if (!near(loop.output.getSample(4, n), .325f) || !near(loop.output.getSample(5, n), -.0375f))
                    return 3710;
                if (mixPulse >= 0) return 3710;
                mixPulse = playbackFrames + n;
            }
            if (std::abs(loop.output.getSample(6, n)) > .01f) sendPulse = playbackFrames + n;
            if (std::abs(loop.output.getSample(2, n)) > .01f) cuePulse = playbackFrames + n;
        }
        playbackFrames += frames;
    }
    if (mixPulse != pulse + roundTrip || sendPulse != pulse || cuePulse != mixPulse) return 3711;

    loop.block(256, true);
    if (session->hardwareInsertSnapshot().status != HardwareStatus::fault ||
        loop.output.getMagnitude(6, 0, 256) != 0.f) return 3712;
    session->stop();

    const juce::TemporaryFile temporary(".udaw-hardware-test");
    const auto root = temporary.getFile();
    const juce::ScopeGuard clean{[&] {
        if (root.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory))) root.deleteRecursively();
    }};
    if (root.createDirectory().failed()) return 3713;
    const auto file = root.getChildFile("Hardware.udaw");
    InstrumentBounce render;
    const TimeRange range{333 / testRate, 2600 / testRate};
    if (!session->exportWav(root.getChildFile("Blocked.wav")).contains("Print the hardware insert") ||
        session->prepareSelectedRender(range, {target}, {}, render).isEmpty() ||
        session->prepareRangeBounce(range, {target}, true, render).isEmpty())
        return 3714;

    if (session->armHardwareInsert().isNotEmpty() || session->startHardwarePrint(range).isNotEmpty()) return 3715;
    loop.block(250);
    session->cancelHardwareInsert();
    int added = -1;
    if (session->finishHardwarePrint(added).isEmpty() || session->arrangement().tracks.size() != 2) return 3716;
    for (int disconnected : {1, 2, 3})
    {
        if (session->armHardwareInsert().isNotEmpty() || session->startHardwarePrint(range).isNotEmpty()) return 4523;
        for (int i = 0; i < 50 && session->hardwareInsertSnapshot().status == HardwareStatus::printing; ++i)
            loop.block(blockSizes[static_cast<size_t>(i) % blockSizes.size()], false, disconnected);
        const auto status = session->hardwareInsertSnapshot();
        if (status.status != HardwareStatus::fault || session->finishHardwarePrint(added).isEmpty()) return 4524;
    }
    if (session->armHardwareInsert().isNotEmpty() || session->startHardwarePrint(range).isNotEmpty()) return 3717;
    for (int i = 0; i < 50 && session->hardwareInsertSnapshot().status == HardwareStatus::printing; ++i)
        loop.block(blockSizes[static_cast<size_t>(i) % blockSizes.size()]);
    if (session->hardwareInsertSnapshot().status != HardwareStatus::printReady ||
        session->finishHardwarePrint(added).isNotEmpty() || added != 2)
        return 3718;
    project = session->arrangement();
    const auto printed = project.clips.back();
    const int aligned = pulse - 333;
    if (printed.track != 2 || printed.start != range.start || !printed.source || printed.source->peaks.empty() ||
        printed.source->samples.getNumSamples() != 2600 - 333 ||
        !near(printed.source->samples.getSample(0, aligned), .125f) ||
        !near(printed.source->samples.getSample(1, aligned), .0625f) ||
        !near(printed.source->samples.getSample(0, aligned - 1), 0.f))
        return 3719;
    session->undo();
    if (session->arrangement().tracks.size() != 2) return 3720;
    session->redo();
    if (session->arrangement().tracks.size() != 3 || session->saveProject(file).isNotEmpty()) return 3721;

    auto reopened = std::make_unique<Session>();
    if (reopened->openProject(file).isNotEmpty() || reopened->arrangement().hardwareInsert != project.hardwareInsert ||
        reopened->hardwareInsertSnapshot().status != HardwareStatus::missing ||
        reopened->armHardwareInsert().isEmpty())
        return 3722;
    TrackImportCatalog catalog;
    TrackImportOptions options;
    options.selected = {target};
    const auto destination = std::make_unique<Session>();
    if (Session::inspectTrackImport(file, catalog).isNotEmpty()) return 3728;
    const auto existing = destination->arrangement();
    const auto plan = planTrackImport(catalog.project, existing, options);
    TrackImportResult transfer;
    if (!plan.warnings.joinIntoString(" ").contains("Hardware insert") ||
        prepareTrackImport(transfer, catalog, existing, plan, testRate).isNotEmpty() ||
        !transfer.arrangement.hardwareInsert.track.isNull() || transfer.arrangement.tracks.size() != 1)
        return 3729;
    TestDevice other(testRate, 8, 4, "Other interface");
    reopened->audioDeviceAboutToStart(&other);
    if (reopened->hardwareInsertSnapshot().status != HardwareStatus::missing) return 3723;
    reopened->audioDeviceAboutToStart(&device);
    if (reopened->hardwareInsertSnapshot().status != HardwareStatus::ready ||
        reopened->hardwareInsertSnapshot().latency != roundTrip ||
        !near(reopened->arrangement().clips.back().source->samples.getSample(0, aligned), .125f))
        return 3724;
    reopened->audioDeviceStopped();
    auto bypass = reopened->arrangement().hardwareInsert;
    bypass.enabled = false;
    if (reopened->setHardwareInsert(bypass, reopened->revision()).isNotEmpty() ||
        reopened->exportWav(root.getChildFile("Printed.wav"), 48000, 32).isNotEmpty())
        return 3725;

    HardwareProbe silent({48000, 256, 0});
    silent.returns.clear();
    silent.frames = HardwareProbe::length;
    if (silent.measure()) return 3726;
    for (int lane = 0; lane < 2; ++lane)
        for (int frame = roundTrip; frame < HardwareProbe::length; ++frame)
            silent.returns.setSample(lane, frame, HardwareProbe::sample(1 - lane, frame - roundTrip));
    if (silent.measure()) return 3727;
    return 0;
}
}
