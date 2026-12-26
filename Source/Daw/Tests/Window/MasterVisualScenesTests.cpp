#include "../../PluginHost.h"
#include "../../MasterVisualizer.h"
#include "../../Session.h"
#include "../Studio/StudioFixtures.h"
#include <cstdio>

namespace studio::app
{
namespace
{
constexpr auto rate = 48000;
constexpr int frames = 12000;

float capturedBeat(int frame, float pan)
{
    const auto time = frame / static_cast<float>(rate);
    const auto phase = juce::MathConstants<float>::twoPi * time;
    const auto beat = std::fmod(time * 16.f, 1.f);
    const auto decay = std::exp(-4.5f * beat);
    return .53f * decay * std::sin(phase * 72.f) + .18f * std::sin(phase * (410.f + pan * 70.f)) +
           .06f * decay * std::sin(phase * (6820.f + pan * 350.f));
}

uint64_t checksum(const juce::Image& image)
{
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    uint64_t hash = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            hash = hash * 31 + pixels.getPixelColour(x, y).getARGB();
    return hash;
}

bool saveImage(const juce::File& folder, const juce::String& name, const juce::Image& image)
{
    if (folder == juce::File{}) return true;
    auto stream = folder.getChildFile(name + ".png").createOutputStream();
    return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
           juce::PNGImageFormat().writeImageToStream(image, *stream);
}

bool readOffline(Session& session, juce::AudioBuffer<float>& output)
{
    const juce::TemporaryFile file{".wav"};
    if (session.exportWav(file.getFile(), rate, 32).isNotEmpty()) return false;
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.getFile().createInputStream().release(), true));
    if (!reader || reader->numChannels != 2 || reader->sampleRate != rate || reader->lengthInSamples != frames) return false;
    return reader->read(&output, 0, frames, 0, true, true);
}

bool sameAudio(const juce::AudioBuffer<float>& first, const juce::AudioBuffer<float>& second)
{
    for (int ch = 0; ch < 2; ++ch)
        if (!std::equal(first.getReadPointer(ch), first.getReadPointer(ch) + frames, second.getReadPointer(ch))) return false;
    return true;
}
}

bool testMasterVisualScenes(MasterVisualizer& visualizer, const juce::File& screenshots)
{
    using Mode = MasterVisualizer::Mode;
    const auto fail = [](const char* stage) {
        std::fprintf(stderr, "Master visual scenes: %s failed.\n", stage);
        return false;
    };
    const auto openingMode = static_cast<int>(visualizer.currentMode());
    const auto openingBounds = visualizer.getBounds();
    const auto openingActive = visualizer.wantsSignal();
    const juce::ScopeGuard restore{[&] {
        visualizer.setBounds(openingBounds);
        visualizer.configure(openingMode, openingActive);
    }};

    auto source = std::make_shared<AudioSource>();
    source->name = "Visualizer stereo beats";
    source->rate = rate;
    source->samples.setSize(2, frames);
    for (int i = 0; i < frames; ++i)
    {
        source->samples.setSample(0, i, capturedBeat(i, -1.f));
        source->samples.setSample(1, i, capturedBeat(i, 1.f) * .82f);
    }
    Session::buildPeaks(*source);
    auto session = std::make_unique<Session>();
    studio_tests::TestDevice device(rate, 2, 0);
    session->audioDeviceAboutToStart(&device);
    const auto track = session->addTrack();
    int clip = -1;
    if (track != 0 || session->pasteClip({source, 0, 0, frames / static_cast<double>(rate)}, 0, 0, clip).isNotEmpty())
        return fail("beat fixture");
    juce::AudioBuffer<float> offlineBefore(2, frames), offlineAfter(2, frames);
    juce::AudioBuffer<float> direct(2, frames), metered(2, frames);
    if (!readOffline(*session, offlineBefore)) return fail("reference offline render");

    const auto play = [&](juce::AudioBuffer<float>& into, bool spectrum) {
        session->stop();
        session->enableMasterSpectrum(spectrum);
        session->togglePlayback();
        for (int offset = 0; offset < frames;)
        {
            const int count = std::min(512, frames - offset);
            float* samples[] {into.getWritePointer(0, offset), into.getWritePointer(1, offset)};
            session->audioDeviceIOCallbackWithContext(nullptr, 0, samples, 2, count, {});
            offset += count;
        }
    };
    play(direct, false);

    uint64_t ribbons = 0;
    for (const auto mode : {Mode::tidalRibbons, Mode::prismLattice})
    {
        const auto index = static_cast<int>(mode);
        const auto name = juce::String(MasterVisualizer::modes[static_cast<size_t>(index)]);
        visualizer.configure(index, true);
        visualizer.setSize(920, 318);
        if (!visualizer.wantsSpectrum() || !MasterVisualizer::usesMasterOutput(mode))
            return fail("Master spectrum routing");
        play(metered, true);
        if (!sameAudio(direct, metered)) return fail("live audio equivalence");
        const auto signal = session->masterSpectrum();
        const auto trace = MasterSpectrum::analyse(signal);
        if (signal.rate != rate || masterVisuals::read(signal, &trace).energy <= .1f)
            return fail("captured stereo beats");
        if (!readOffline(*session, offlineAfter) || offlineBefore.getMagnitude(0, frames) <= .01f ||
            !sameAudio(offlineBefore, offlineAfter))
            return fail("offline audio equivalence");

        for (const auto width : {330, 920})
        {
            visualizer.setSize(width, width == 330 ? 187 : 318);
            const auto bounds = visualizer.getLocalBounds();
            visualizer.update(signal, &trace);
            // Compare the actual scene on a fixed software surface. A full window
            // snapshot also includes live hover/focus on the child selector buttons.
            // Keep the full snapshots for screenshot review and native paint timing.
            const auto sceneHash = [&] {
                juce::Image image(juce::Image::ARGB, bounds.getWidth(), bounds.getHeight(), true, juce::SoftwareImageType{});
                {
                    juce::Graphics g(image);
                    visualizer.paint(g);
                }
                return checksum(image);
            };
            const auto hash = sceneHash();
            if (hash == 0 || !saveImage(screenshots, name + (width == 330 ? " - compact" : " - wide"),
                                        visualizer.createComponentSnapshot(bounds)))
                return fail("render or screenshot");
            if (width == 920)
            {
                if (mode == Mode::tidalRibbons) ribbons = hash;
                else if (ribbons == hash) return fail("different scene rendering");
            }

            auto next = signal;
            for (size_t i = 0; i < MasterSpectrum::frames; ++i)
            {
                next.channels[0][i] = capturedBeat(static_cast<int>(i) + 417, .5f) * .32f;
                next.channels[1][i] = capturedBeat(static_cast<int>(i) + 417, -.5f) * .14f;
            }
            const auto alternate = MasterSpectrum::analyse(next);
            visualizer.update(next, &alternate);
            if (sceneHash() == hash) return fail("response to later beat");
            visualizer.update(signal, &trace);
            if (sceneHash() != hash) return fail("deterministic repeat");

            MasterSpectrum::Snapshot silence {};
            silence.rate = rate;
            visualizer.update(silence, nullptr);
            const auto rest = sceneHash();
            if (rest == hash || (width == 920 && !saveImage(screenshots, name + " - silent",
                                                                  visualizer.createComponentSnapshot(bounds))))
                return fail("signal to silence");
            visualizer.update({}, nullptr);
            if (sceneHash() != rest) return fail("stable silence");
        }

        // Measure actual paint at the wide size. The 15 Hz UI scheduler has a
        // 66.7 ms interval. Fixed geometry takes the same number of operations at every size.
        constexpr int passes = 24;
        const auto bounds = visualizer.getLocalBounds();
        const auto before = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < passes; ++i)
        {
            visualizer.update(signal, &trace);
            if (!visualizer.createComponentSnapshot(bounds).isValid()) return fail("repeated paint");
        }
        const auto ms = (juce::Time::getMillisecondCounterHiRes() - before) / passes;
        std::fprintf(stdout, "%s: %.2f ms per %dx%d snapshot; exact live and offline audio.\n",
            name.toRawUTF8(), ms, bounds.getWidth(), bounds.getHeight());
        if (!std::isfinite(ms) || ms >= 66.7) return fail("paint budget");
        visualizer.setSize(90, 40);
        if (visualizer.wantsSignal() || !visualizer.createComponentSnapshot(visualizer.getLocalBounds()).isValid())
            return fail("collapsed bounds");
    }
    return true;
}
}
