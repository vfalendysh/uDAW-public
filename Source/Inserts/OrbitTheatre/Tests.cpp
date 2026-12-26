#include "../DeviceEditorChecks.h"
#include "../CreativeEditorChecks.h"
#include "OrbitTheatrePresets.h"
#include "OrbitTheatreVisual.h"
#include <cmath>
#include <stdexcept>

namespace
{
using Orbit = studio::OrbitTheatre;
using Audio = juce::AudioBuffer<float>;

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

struct Host
{
    std::unique_ptr<Orbit> effect {static_cast<Orbit*>(createPluginFilter())};
    juce::MidiBuffer midi;
    int rate, channels;

    explicit Host(int sampleRate = 48000, int channelCount = 2) : rate(sampleRate), channels(channelCount)
    {
        const auto layout = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        require(effect->setBusesLayout({{layout}, {layout}}), "Missing mono or stereo layout");
        effect->setRateAndBufferSizeDetails(rate, 512);
        effect->prepareToPlay(rate, 512);
        require(effect->getLatencySamples() == 0, "Orbit introduced reported host latency");
    }

    void set(Orbit::Control id, float value) const
    {
        auto& parameter = effect->control(id);
        parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
    }

    void set(Orbit::Sound values) const
    {
        const auto normalized = effect->normalized(values);
        for (size_t i = 0; i < values.size(); ++i) effect->control(i).setValueNotifyingHost(normalized[i]);
    }

    juce::MemoryBlock state() const
    {
        juce::MemoryBlock data;
        effect->getStateInformation(data);
        return data;
    }

    Audio tone(int count, float hz = 0.f, float amplitude = .15f, int offset = 0) const
    {
        Audio audio(channels, count);
        constexpr auto period = juce::MathConstants<double>::twoPi;
        for (int i = 0; i < count; ++i)
        {
            const auto t = period * (offset + i) / rate;
            const float left = hz == 0.f
                ? amplitude * static_cast<float>(.46 * std::sin(220 * t) + .35 * std::sin(659.255 * t) + .19 * std::sin(1760 * t))
                : amplitude * static_cast<float>(std::sin(hz * t));
            audio.setSample(0, i, left);
            if (channels == 2) audio.setSample(1, i, (hz == 0.f
                ? amplitude * static_cast<float>(.46 * std::sin(220 * t) + .32 * std::cos(329.628 * t) + .22 * std::sin(1396.91 * t))
                : left));
        }
        return audio;
    }

    void render(Audio& audio, int step = 257, bool bypass = false)
    {
        for (int i = 0; i < audio.getNumSamples(); i += step)
        {
            Audio block(audio.getArrayOfWritePointers(), channels, i, std::min(step, audio.getNumSamples() - i));
            if (bypass) effect->processBlockBypassed(block, midi);
            else effect->processBlock(block, midi);
        }
        for (int channel = 0; channel < channels; ++channel)
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto sample = audio.getSample(channel, i);
                require(std::isfinite(sample) && std::abs(sample) < 32.f, "Non-finite or excessive audio output");
            }
    }
};

float difference(const Audio& a, const Audio& b)
{
    float peak = 0.f;
    for (int channel = 0; channel < a.getNumChannels(); ++channel)
        for (int i = 0; i < a.getNumSamples(); ++i)
            peak = std::max(peak, std::abs(a.getSample(channel, i) - b.getSample(channel, i)));
    return peak;
}

void checkAudio()
{
    for (const int rate : {32000, 44100, 48000, 96000, 192000})
    {
        const int frames = rate / 4;
        Host host(rate, rate == 32000 ? 1 : 2);
        const auto dry = host.tone(frames);
        auto wet = dry;
        host.render(wet);
        require(difference(wet, dry) > .015f && wet.getRMSLevel(0, frames / 2, frames / 2) > .015f,
                "Factory motion was inaudible");
        if (host.channels == 2)
        {
            auto mono = wet;
            mono.addFrom(0, 0, wet, 1, 0, frames);
            mono.applyGain(0, 0, frames, .5f);
            require(mono.getRMSLevel(0, frames / 2, frames / 2) > .026f, "Stereo orbit collapsed when folded to mono");
        }

        host.set(Orbit::mix, 0);
        host.set(Orbit::output, 12);
        host.effect->reset();
        wet = dry;
        host.render(wet);
        require(difference(wet, dry) == 0.f, "Zero mix or output gain changed the dry signal");
        host.set(Orbit::mix, 100);
        wet = dry;
        host.render(wet, 197, true);
        require(difference(wet, dry) == 0.f, "Bypass changed input samples");
        Audio silence(host.channels, frames);
        silence.clear();
        host.effect->reset();
        host.render(silence);
        require(silence.getMagnitude(0, frames) == 0.f, "Reset left a signal or generated audio on silence");

        host.set(Orbit::radius, 100);
        host.set(Orbit::focus, 100);
        host.set(Orbit::distance, 100);
        host.set(Orbit::output, 0);
        const auto bass = host.tone(frames, 32.f);
        wet = bass;
        host.effect->reset();
        host.render(wet);
        for (int channel = 0; channel < host.channels; ++channel)
        {
            const float retained = wet.getRMSLevel(channel, frames / 2, frames / 2) /
                                   bass.getRMSLevel(channel, frames / 2, frames / 2);
            require(retained > .78f && retained < 1.25f, "Orbit failed to anchor the original bass");
        }
    }
}

void checkSpatialCues()
{
    Host host;
    host.set(Orbit::radius, 100);
    host.set(Orbit::spread, 100);
    host.set(Orbit::focus, 100);
    const auto impulse = [] {
        Audio signal(2, 4096);
        signal.clear();
        signal.setSample(0, 0, .50f);
        return signal;
    };
    host.set(Orbit::reflections, 0);
    host.effect->reset();
    auto direct = impulse();
    host.render(direct);
    require(direct.getSample(0, 0) > .02f, "The dry bed introduced latency");
    require(direct.getMagnitude(1, 0, 29) > .025f, "A single input did not spatialize into the other ear");

    host.set(Orbit::reflections, 100);
    host.effect->reset();
    auto room = impulse();
    host.render(room);
    room.addFrom(0, 0, direct, 0, 0, room.getNumSamples(), -1);
    require(room.getMagnitude(0, 0, 400) < .00001f && room.getMagnitude(0, 400, 1200) > .001f,
            "Reflections did not arrive after the direct source");
    require(room.getMagnitude(0, 3000, 1000) < .00001f, "Reflections rang beyond the declared short tail");

    host.set(Orbit::focus, 0);
    host.set(Orbit::reflections, 0);
    host.effect->reset();
    auto speaker = impulse();
    host.render(speaker);
    require(difference(direct, speaker) > .015f, "Focus did not control cue intensity");
}

void checkAdaptiveMotionAndBank()
{
    Host host;
    const auto responseTest = [&](float hz, float response) {
        host.set(Orbit::response, response);
        host.effect->reset();
        auto signal = host.tone(22000, hz, .24f);
        host.render(signal);
        return host.effect->motion();
    };
    const auto low = responseTest(120.f, 100.f), bright = responseTest(6500.f, 100.f);
    require(bright.brightness > low.brightness + .30f && bright.energy > .3f,
            "Scene ignored the measured brightness or input energy");
    require(std::abs(low.sources[0].y - bright.sources[0].y) > .01f,
            "Brightness did not change the spatial trajectory");
    const auto lockedLow = responseTest(120.f, 0.f), lockedBright = responseTest(6500.f, 0.f);
    require(std::abs(lockedLow.sources[0].x - lockedBright.sources[0].x) < 1e-6f &&
            std::abs(lockedLow.sources[0].y - lockedBright.sources[0].y) < 1e-6f,
            "Response at zero did not decouple the orbit from input analysis");

    Host reopened;
    reopened.effect->setNonRealtime(true);
    std::vector<juce::MemoryBlock> seen;
    for (const auto& preset : studio::orbitTheatre::factory)
    {
        host.set(preset.values);
        host.effect->reset();
        const auto state = host.state();
        require(!state.isEmpty() && std::find(seen.begin(), seen.end(), state) == seen.end(),
                "Factory patches must save distinct state");
        seen.push_back(state);
        reopened.effect->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        reopened.effect->reset();
        require(reopened.state() == state, "Reopened preset state changed");
        auto live = host.tone(9600);
        auto exported = live;
        host.render(live, 191);
        reopened.render(exported, 499);
        require(live.getRMSLevel(0, 2400, 7200) > .012f && difference(live, exported) < 1e-6f,
                "Preset became inaudible or differed across block partition and offline mode");
    }
}

void checkSlowSweep()
{
    Host host(192000);
    host.set(Orbit::speed, .02f);
    host.set(Orbit::response, 0.f);
    host.effect->reset();
    Audio silence(2, host.rate * 3);
    silence.clear();
    host.render(silence, 512);
    const auto scene = host.effect->motion();
    const auto expected = Orbit::positionAt(0, .10f + 3.f * .02f, scene);
    require(std::abs(scene.sources[0].x - expected.x) < 1.e-5f &&
            std::abs(scene.sources[0].z - expected.z) < 1.e-5f, "Slow orbit drift at high sample rates");
}

void checkLiveDisplay(const char* imagePath)
{
    Host host;
    const auto editor = std::unique_ptr<juce::AudioProcessorEditor>(host.effect->createEditor());
    require(editor != nullptr, "Orbit editor did not open");
    editor->setVisible(true);
    const auto before = editor->createComponentSnapshot(editor->getLocalBounds());
    for (int step = 0; step < 14; ++step)
    {
        auto chord = host.tone(2048, 0.f, .24f, step * 2048);
        host.render(chord);
        juce::Thread::sleep(35);
        juce::Timer::callPendingTimersSynchronously();
    }
    const auto current = host.effect->motion();
    require(current.energy > .2f && current.brightness > .04f, "Display lost its audio analysis data");
    const auto after = editor->createComponentSnapshot(editor->getLocalBounds());
    require(studio::deviceChecks::differentPixels(before, after) > 350, "Live Orbit display did not visibly update");
    if (imagePath)
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(imagePath)
            .getSiblingFile("OrbitTheatre-live.png");
        juce::MemoryOutputStream png;
        require(juce::PNGImageFormat().writeImageToStream(after, png) &&
                file.replaceWithData(png.getData(), png.getDataSize()), "Could not write the live Orbit screenshot");
    }
}
}

int main(int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto* screenshot = argc > 1 ? argv[1] : nullptr;
    try
    {
        require(studio::deviceChecks::verifyEditor(screenshot), "Shared editor verification failed");
        checkAudio();
        checkSpatialCues();
        checkAdaptiveMotionAndBank();
        studio::verifyCreativeEditor<Orbit>(studio::orbitTheatre::factory);
        checkSlowSweep();
        checkLiveDisplay(screenshot);
        std::puts("Orbit Theatre: stereo and mono, adaptive motion, short reflections, 30 presets and live display passed.");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "Orbit Theatre test: %s\n", error.what());
        return 1;
    }
}
