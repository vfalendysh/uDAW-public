#include "StudioCases.h"
#include "../../PluginHost.h"

namespace studio_tests
{
namespace
{
bool installReference(Session& session, const juce::File& file)
{
    juce::WavAudioFormat wav;
    {
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}
            .withSampleRate(testRate).withNumChannels(2).withBitsPerSample(32)
            .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        juce::AudioBuffer<float> reference(2, 1024);
        juce::FloatVectorOperations::fill(reference.getWritePointer(0), 0.1f, 1024);
        juce::FloatVectorOperations::fill(reference.getWritePointer(1), 0.3f, 1024);
        if (!writer || !writer->writeFromAudioSampleBuffer(reference, 0, 1024)) return false;
    }

    const auto effects = PluginRuntime::stockEffects();
    const auto match = std::find_if(effects.begin(), effects.end(),
        [](const auto& effect) { return effect.fileOrIdentifier == "udaw.reference-ab"; });
    if (match == effects.end()) return false;
    PluginSlot slot{match->name, match->createXml()->toString()};
    auto data = std::make_shared<juce::MemoryBlock>();
    {
        juce::MemoryOutputStream state(*data, false);
        state.writeInt(1);
        state.writeFloat(0.0f);
        state.writeFloat(1.0f);
        state.writeFloat(2.0f / 3.0f);
        state.writeString(file.getFullPathName());
    }
    slot.savedState = std::move(data);
    juce::String error;
    slot.live = PluginRuntime::load(slot, session.sampleRate(), false, error);
    if (!slot.live || slot.live->referenceListening() != false) return false;
    auto master = session.arrangement().master;
    master.plugins.push_back(std::move(slot));
    return session.setMasterSettings(master);
}

struct Exported
{
    juce::File mix, stem;
};

bool exportPair(Session& session, const juce::File& directory, Exported& saved)
{
    if (directory.createDirectory().failed()) return false;
    saved.mix = directory.getChildFile("Mix.wav");
    juce::File stems;
    if (session.exportWav(saved.mix, 48000, 32).isNotEmpty() ||
        session.exportStems(directory, {}, {0.0, 0.08}, 48000, 32, stems).isNotEmpty())
        return false;
    saved.stem = stems.getChildFile("01 Monitor Source.wav");
    return saved.stem.existsAsFile();
}

bool sameAudio(const juce::File& a, const juce::File& b)
{
    juce::WavAudioFormat wav;
    const auto open = [&wav](const juce::File& file) {
        return std::unique_ptr<juce::AudioFormatReader>(wav.createReaderFor(file.createInputStream().release(), true));
    };
    const auto first = open(a), second = open(b);
    if (!first || !second || first->numChannels != 2 || second->numChannels != 2 ||
        first->sampleRate != second->sampleRate || first->lengthInSamples <= 0 ||
        first->lengthInSamples != second->lengthInSamples)
        return false;
    juce::AudioBuffer<float> before(2, 4096), after(2, 4096);
    for (int64_t at = 0; at < first->lengthInSamples; at += before.getNumSamples())
    {
        const int frames = static_cast<int>(std::min<int64_t>(before.getNumSamples(), first->lengthInSamples - at));
        if (!first->read(&before, 0, frames, at, true, true) || !second->read(&after, 0, frames, at, true, true))
            return false;
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto* sample = before.getReadPointer(channel);
            if (!std::equal(sample, sample + frames, after.getReadPointer(channel))) return false;
        }
    }
    return true;
}
}

int exerciseMonitorRouting()
{
    auto session = std::make_unique<Session>();
    TestDevice device(testRate, 8), other(testRate, 6, 1, "Other test output");
    session->audioDeviceAboutToStart(&device);
    const auto key = HardwareOutputLayout::key(device);
    if (session->addTrack({}, false, false, false, 0, false, false, "Monitor Source") != 0) return 3660;
    auto program = std::make_shared<AudioSource>();
    program->name = "Monitor Source";
    program->rate = testRate;
    const int programFrames = 5 * static_cast<int>(testRate);
    program->samples.setSize(2, programFrames);
    juce::FloatVectorOperations::fill(program->samples.getWritePointer(0), 0.4f, programFrames);
    juce::FloatVectorOperations::fill(program->samples.getWritePointer(1), -0.2f, programFrames);
    Session::buildPeaks(*program);
    int clip = -1;
    if (session->pasteClip({program, 0, 0, 5.0}, 0, 0, clip).isNotEmpty()) return 3660;
    auto project = session->arrangement();
    project.tracks.front().cueSends = {{{0.5f, 0.f}, {0.25f, 0.f}}};
    if (!session->setCueMixes(project.tracks, {1.f, 1.f}, project.revision)) return 3661;

    const juce::TemporaryFile scratch(".udaw-monitor-test");
    const auto directory = scratch.getFile();
    const juce::ScopeGuard clean{[&] { directory.deleteRecursively(); }};
    if (directory.createDirectory().failed() || !installReference(*session, directory.getChildFile("Reference.wav")))
        return 3662;

    constexpr int frames = 1024;
    juce::AudioBuffer<float> block(8, frames);
    const auto play = [&] {
        session->stop();
        session->seek(0);
        session->togglePlayback();
    };
    const auto render = [&](int channels, int blocks = 1) {
        std::array<float, 8> result {};
        for (int index = 0; index < blocks; ++index)
            session->audioDeviceIOCallbackWithContext(nullptr, 0, block.getArrayOfWritePointers(), channels, frames, {});
        for (int channel = 0; channel < channels; ++channel)
            result[static_cast<size_t>(channel)] = block.getSample(channel, frames - 1);
        return result;
    };
    const auto stereo = [](const auto& result, int pair, float left, float right) {
        return near(result[static_cast<size_t>(pair)], left) && near(result[static_cast<size_t>(pair + 1)], right);
    };
    const auto cuesUnchanged = [&](const auto& result) {
        return stereo(result, 2, 0.2f, -0.1f) && stereo(result, 4, 0.1f, -0.05f);
    };

    Exported before, after;
    if (!exportPair(*session, directory.getChildFile("Before"), before)) return 3663;
    play();
    auto output = render(8, 3);
    if (!stereo(output, 0, 0.4f, -0.2f) || !cuesUnchanged(output) || !stereo(output, 6, 0.f, 0.f)) return 3664;
    if (session->setMonitorDestination({key, 2}) || session->setMonitorDestination({key, 4}) ||
        !session->setMonitorDestination({key, 6})) return 3665;
    output = render(8);
    if (!stereo(output, 0, 0.f, 0.f) || !cuesUnchanged(output) || !stereo(output, 6, 0.4f, -0.2f)) return 3666;

    session->setMonitorControls({false, true, true});
    output = render(8);
    if (!stereo(output, 6, 0.01f, 0.01f) || !cuesUnchanged(output)) return 3667;
    session->setMonitorControls({true, true, true});
    output = render(8);
    if (!stereo(output, 6, 0.f, 0.f) || !cuesUnchanged(output)) return 3668;

    session->setMonitorControls({});
    if (!session->setMonitorReference(true)) return 3669;
    output = render(8, 36);
    if (!cuesUnchanged(output) || !stereo(output, 0, 0.f, 0.f) ||
        output[6] < 0.095f || output[6] > 0.145f || std::abs(output[7] - 3.f * output[6]) > 0.0005f)
        return 3670;
    const auto loudnessMatched = output[6];
    output = render(8, 120);
    if (output[6] <= loudnessMatched + 0.01f || output[6] > 0.145f) return 3671;

    session->setMonitorControls({false, true, true});
    if (!exportPair(*session, directory.getChildFile("During"), after) ||
        !sameAudio(before.mix, after.mix) || !sameAudio(before.stem, after.stem))
        return 3672;
    session->setMonitorControls({});

    session->audioDeviceStopped();
    if (session->monitorSnapshot().available) return 3673;
    session->audioDeviceAboutToStart(&other);
    play();
    output = render(6, 2);
    if (!session->monitorSnapshot().fallback || session->monitorReference() != false ||
        !stereo(output, 0, 0.4f, -0.2f) || !cuesUnchanged(output))
        return 3674;

    session->audioDeviceStopped();
    device.activeOutputs.setRange(2, 2, false);
    session->audioDeviceAboutToStart(&device);
    auto route = session->monitorSnapshot();
    // Removing physical 3/4 repacks physical 7/8 into the active Cue B position.
    if (!route.fallback || !route.available) return 3675;
    project = session->arrangement();
    project.tracks.front().cueSends[1] = {};
    if (!session->setCueMixes(project.tracks, {1.f, 1.f}, project.revision)) return 3676;
    play();
    output = render(6, 2);
    if (session->monitorSnapshot().fallback || session->monitorReference() != false ||
        !stereo(output, 0, 0.f, 0.f) || !stereo(output, 2, 0.2f, -0.1f) || !stereo(output, 4, 0.4f, -0.2f))
        return 3677;

    session->audioDeviceStopped();
    device.activeOutputs.setRange(2, 2, true);
    session->audioDeviceAboutToStart(&device);
    project = session->arrangement();
    using Point = OutputControl::Point;
    OutputControl custom {true, key,
        {{0, 0.5f, false, {{project.tracks.front().id, Point::preFader}}},
         {2, 1.f, true, {}},
         {4, 1.f, false, {{juce::Uuid::null(), Point::postPan}}}}};
    if (!session->setOutputControl(custom, project.revision) || session->setMonitorDestination({key, 0}) ||
        session->setMonitorDestination({key, 2}) || !session->setMonitorDestination({key, 6}))
        return 3678;
    play();
    output = render(8, 2);
    if (!stereo(output, 0, 0.2f, -0.1f) || !stereo(output, 4, 0.f, 0.f) || !stereo(output, 6, 0.4f, -0.2f))
        return 3679;
    if (!session->setMonitorDestination({}) || !session->setMonitorReference(false)) return 3680;
    output = render(8);
    if (!stereo(output, 0, 0.2f, -0.1f) || !stereo(output, 4, 0.4f, -0.2f) || !stereo(output, 6, 0.f, 0.f))
        return 3681;

    custom.mixes.pop_back();
    if (!session->setOutputControl(custom, session->revision()) || session->monitorSnapshot().available) return 3682;
    session->setMonitorControls({true, true, true});
    output = render(8);
    if (!stereo(output, 0, 0.2f, -0.1f)) return 3683;
    session->stop();
    return 0;
}
}
