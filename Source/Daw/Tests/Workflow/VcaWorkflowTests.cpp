#include "WorkflowCases.h"
#include "../../Bounce.h"
#include "../../Mixer.h"
#include "../../ProjectFiles.h"
#include <cstdio>

namespace workflow_tests
{
namespace
{
std::array<float, 2> vcaPeaks(const Arrangement& mix)
{
    auto mixer = std::make_unique<Mixer>(rate, mix.tracks.size());
    juce::AudioBuffer<float> output(2, 4096);
    mixer->render(mix, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0);
    return {output.getMagnitude(0, 1024, 2048), output.getMagnitude(1, 1024, 2048)};
}
}

int exerciseVcaGroups(const juce::File& root)
{
    const auto fail = [](const char* step) { std::fprintf(stderr, "VCA groups: %s failed.\n", step); return 3221; };
    auto session = std::make_unique<Session>();
    for (int i = 0; i < 5; ++i)
        if (session->addTrack({}, false, i >= 2) != i) return fail("channels");
    auto tone = std::make_shared<AudioSource>();
    tone->rate = rate;
    tone->name = "VCA fixture";
    tone->samples.setSize(1, static_cast<int>(rate));
    for (int i = 0; i < tone->samples.getNumSamples(); ++i)
        tone->samples.setSample(0, i, static_cast<float>(.08 * std::sin(i * juce::MathConstants<double>::twoPi * 300 / rate)));
    Session::buildPeaks(*tone);
    auto tracks = session->arrangement().tracks;
    for (int i = 0; i < 2; ++i)
    {
        int index = -1;
        auto& track = tracks[i];
        track.mix.pan = i ? 1.f : -1.f;
        track.mix.gain = i ? .5f : 1.f;
        if (!session->setTrackSettings(i, track) || !session->setTrackOutput(track.id, tracks[2 + i].id) ||
            session->pasteClip({tone, 0, 0, 1}, i, 0, index).isNotEmpty()) return fail("independent routes");
    }
    const auto dry = vcaPeaks(session->arrangement());
    if (dry[1] < .01f || !near(dry[0], dry[1] * 2, .001)) return fail("stereo fixture");
    studio::VcaBank bank;
    bank[0].members = {tracks[0].id, tracks[1].id};
    const auto write = [&] { return session->setVcaGroups(bank, session->revision()); };
    if (!write()) return fail("assignment");
    bank[0].decibels = -6;
    if (!write() || !session->undo() || session->arrangement().vcaGroups[0].decibels != 0 ||
        !session->undo() || !session->arrangement().vcaGroups[0].members.empty() ||
        !session->redo() || !session->redo()) return fail("assignment and gain history");
    const auto project = session->arrangement();
    const auto reduced = vcaPeaks(project);
    const auto trim = juce::Decibels::decibelsToGain(-6.f);
    for (int i = 0; i < 2; ++i)
        if (!near(reduced[i], dry[i] * trim) || project.tracks[i].outputGroup != tracks[i + 2].id)
            return fail("level or routing");
    auto sent = project;
    sent.tracks[0].sends[0] = {tracks[4].id, .5f, BusSend::Point::postFader};
    const auto post = vcaPeaks(sent);
    sent.tracks[0].sends[0].point = BusSend::Point::preFader;
    const auto pre = vcaPeaks(sent);
    if (pre[0] <= post[0] || !near(post[0] - reduced[0], (pre[0] - reduced[0]) * trim)) return fail("send taps");
    bank[1].members.insert(tracks[0].id);
    bank[1].decibels = -6;
    if (!write() || !near(vcaPeaks(session->arrangement())[0], reduced[0] * trim)) return fail("stack");
    bank[1].muted = true;
    if (!write() || vcaPeaks(session->arrangement())[0] > .0001f || !session->undo() || !session->undo()) return fail("mute");
    bank = project.vcaGroups;
    bank[2].members.insert(tracks[2].id);
    if (!write() || !session->removeTrack(2) || !session->arrangement().vcaGroups[2].members.empty() ||
        !session->undo() || session->arrangement().vcaGroups != bank) return fail("group deletion");
    const auto folder = root.getChildFile("VCA");
    const auto file = folder.getChildFile("Project").getChildFile(studio::projectFiles::manifest);
    const auto wav = folder.getChildFile("VCAs.wav");
    auto reopened = std::make_unique<Session>();
    if (folder.createDirectory().failed() || session->saveProject(file, true).isNotEmpty() ||
        reopened->openProject(file).isNotEmpty() || reopened->arrangement().vcaGroups != bank ||
        reopened->exportWav(wav).isNotEmpty()) return fail("save, reopen or export");
    SampleInstrument rendered;
    if (Session::readSampleInstrument(wav, reopened->audioMemoryAvailable(), rendered).isNotEmpty()) return fail("WAV");
    auto bounce = std::make_unique<InstrumentBounce>();
    if (reopened->prepareRangeBounce({0, .5}, {tracks[0].id, tracks[1].id}, true, *bounce).isNotEmpty())
        return fail("prepare bounce");
    bounce->render();
    if (bounce->error.isNotEmpty() || !bounce->source) return fail("render");
    for (int ch = 0; ch < 2; ++ch)
        if (!near(rendered.source->samples.getMagnitude(ch, 1024, 2048), reduced[ch], .001) ||
            !near(bounce->source->samples.getMagnitude(ch, 1024, 2048), reduced[ch], .001))
            return fail("mixdown or range bounce");
    return 0;
}
}
