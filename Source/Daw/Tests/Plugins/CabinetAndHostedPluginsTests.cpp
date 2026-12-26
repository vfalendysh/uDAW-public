#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../Mixer.h"
#include "../../../Inserts/CabinetIR/CabinetIR.h"
#include "../../../Inserts/BloomReverb/BloomReverb.h"
#include "../../../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include "../../../Inserts/PulseGrid/PulseGrid.h"
#include "../../../Shared/Ui/UiLanguage.h"
#include <cmath>
#include <cstdio>

namespace udaw::plugin_host
{
bool configureStereoBuses(juce::AudioPluginInstance&, bool instrument, juce::String& error);
}

namespace plugin_tests
{
namespace
{
class HostLayoutFixture final : public SidechainFixture
{
public:
    explicit HostLayoutFixture(bool monoOnly, bool instrument = false, bool grooveAgent = false)
        : SidechainFixture(makeBuses(monoOnly, instrument)), monoOnly(monoOnly), grooveAgent(grooveAgent) {}

    void fillInPluginDescription(juce::PluginDescription& description) const override
    {
        SidechainFixture::fillInPluginDescription(description);
        if (grooveAgent)
        {
            description.name = "Groove Agent SE";
            description.manufacturerName = "Steinberg Media Technologies";
        }
    }

private:
    static BusesProperties makeBuses(bool monoOnly, bool instrument)
    {
        const auto layout = monoOnly ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        auto buses = BusesProperties{}.withInput("Input", layout, !instrument)
            .withInput("Sidechain", juce::AudioChannelSet::stereo(), !instrument);
        buses = buses.withOutput("Output", layout, instrument || monoOnly);
        return instrument ? buses.withOutput("Auxiliary", layout, true) : buses;
    }

    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        return !monoOnly || (layout.getMainInputChannelSet() == juce::AudioChannelSet::mono() &&
                             layout.getMainOutputChannelSet() == juce::AudioChannelSet::mono());
    }

    bool monoOnly, grooveAgent;
};
}

int PluginCases::testCabinetAndHostedPlugins()
{
    {
        using udaw::plugin_host::configureStereoBuses;
        juce::String error;
        HostLayoutFixture disabled(false);
        if (disabled.getTotalNumOutputChannels() != 0 || !configureStereoBuses(disabled, false, error) ||
            disabled.getTotalNumOutputChannels() != 2 || disabled.getTotalNumInputChannels() != 2) return 1535;

        HostLayoutFixture mono(true);
        if (configureStereoBuses(mono, false, error) || error.isEmpty() ||
            mono.getMainBusNumOutputChannels() != 1) return 1536;

        HostLayoutFixture instrument(false, true);
        HostLayoutFixture grooveAgent(false, true, true);
        if (!configureStereoBuses(instrument, true, error) || instrument.getTotalNumOutputChannels() != 2 ||
            !configureStereoBuses(grooveAgent, true, error) || grooveAgent.getTotalNumOutputChannels() != 4 ||
            grooveAgent.getTotalNumInputChannels() != 0) return 1537;
    }

    {
        using Cabinet = studio::CabinetIR;
        Cabinet cab, recovered;
        juce::MemoryBlock previous;
        for (size_t index = 0; index < Cabinet::factoryNames.size(); ++index)
        {
            if (cab.loadFactory(static_cast<Cabinet::Factory>(index)).isNotEmpty() ||
                cab.loadedName() != Cabinet::factoryNames[index]) return 1534;
            juce::MemoryBlock response, recalled;
            cab.getStateInformation(response);
            recovered.setStateInformation(response.getData(), static_cast<int>(response.getSize()));
            recovered.getStateInformation(recalled);
            if (response == previous || response != recalled || recovered.loadedName() != cab.loadedName()) return 1534;
            previous = std::move(response);
        }
    }
    {
        constexpr double rate = 48000;
        constexpr int frames = 65536;
        auto source = std::make_shared<AudioSource>();
        source->rate = rate;
        source->samples.setSize(2, frames);
        const auto wave = [](double frequency, int frame) {
            return static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * frequency * frame / rate));
        };
        for (int i = 0; i < frames; ++i)
        {
            const auto signal = (i / 8192 % 2 == 0 ? 0.85f : 0.45f);
            const auto tone = 0.21f * wave(274, i) + 0.17f * wave(450, i) + 0.27f * wave(6500, i);
            source->samples.setSample(0, i, signal * tone);
            source->samples.setSample(1, i, signal * (tone * 0.65f + 0.11f * wave(1300, i)));
        }
        juce::TemporaryFile impulse(".wav");
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream = impulse.getFile().createOutputStream();
            auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(1).withBitsPerSample(24));
            juce::AudioBuffer<float> samples(1, 256);
            samples.clear();
            samples.setSample(0, 0, 0.4f);
            samples.setSample(0, 30, 0.1f);
            if (!writer || !writer->writeFromAudioSampleBuffer(samples, 0, 256)) return 1340;
        }
        Arrangement song;
        song.tracks.resize(1);
        song.clips.push_back({source, 0, 0, source->duration()});
        const auto render = [&] {
            auto engine = std::make_unique<Mixer>(rate, 1);
            juce::AudioBuffer<float> samples(2, frames);
            for (int at = 0; at < frames; at += 512)
            {
                std::array channels {samples.getWritePointer(0, at), samples.getWritePointer(1, at)};
                engine->render(song, channels.data(), 2, 512, at);
            }
            return samples;
        };
        const auto dry = render();
        const auto difference = [&](const juce::AudioBuffer<float>& output, const juce::AudioBuffer<float>& reference) {
            double sum = 0;
            for (int channel = 0; channel < 2; ++channel)
                for (int i = 8192; i < frames; ++i)
                {
                    const auto sample = output.getSample(channel, i) - reference.getSample(channel, i);
                    sum += sample * sample;
                }
            return std::sqrt(sum / (2 * (frames - 8192)));
        };
        for (const auto& description : PluginRuntime::stockEffects())
        {
            song.tracks[0].plugins.clear();
            PluginSlot slot {description.name, description.createXml()->toString()};
            juce::String error;
            slot.live = PluginRuntime::load(slot, rate, false, error);
            if (!slot.live) return 1341;
            const auto set = [&](const char* key, float value) {
                for (int i = 0; i < slot.live->instance->getParameters().size(); ++i)
                    if (auto* control = dynamic_cast<juce::RangedAudioParameter*>(slot.live->instance->getHostedParameter(i));
                        control && control->getParameterID() == key)
                    {
                        control->setValueNotifyingHost(control->convertTo0to1(value));
                        return true;
                    }
                return false;
            };
            const auto id = description.fileOrIdentifier;
            std::optional<juce::AudioBuffer<float>> pitchDry;
            if (id == "udaw.gate" && !set("threshold", -2)) return 1342;
            if ((id == "udaw.compressor" || id == "udaw.limiter" || id == "udaw.de-esser") && !set("threshold", -42)) return 1342;
            if (id == "udaw.equalizer" && !set("band450", 10)) return 1342;
            if (id == "udaw.gain" && !set("gain", 6)) return 1342;
            if (id == "udaw.guitar-pedalboard" && !set("2-on", 1)) return 1342;
            if (id == "udaw.studio-clipper" && !set("drive", 15)) return 1342;
            if (id == "udaw.interactive-dynamic-eq" && !set("band-2-gain", 8)) return 1342;
            if (id == "udaw.parametric-eq" && !set("band-1-gain", 10)) return 1342;
            if (id == "udaw.cabinet-ir" && static_cast<studio::CabinetIR&>(*slot.live->instance).loadWav(impulse.getFile()).isNotEmpty()) return 1343;
            if (id == "udaw.pitch-correction" || id == "udaw.pitch-harmonizer")
            {
                auto pitched = std::make_shared<AudioSource>();
                pitched->rate = rate;
                pitched->samples.setSize(2, frames);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < frames; ++i) pitched->samples.setSample(c, i, 0.25f * wave(274, i));
                song.clips.front().source = pitched;
                pitchDry = render();
            }
            song.tracks[0].plugins = {slot};
            const auto processed = render();
            const auto& reference = pitchDry ? *pitchDry : dry;
            if (id == "udaw.live-loop" || id == "udaw.reference-ab" || id == "udaw.counterphrase")
            {
                // Triggered processors pass through this continuous signal. Their active paths are tested above.
                if (difference(processed, reference) > 1.0e-6) return 1345;
                continue;
            }
            if (!(difference(processed, reference) > 0.001))
            {
                std::fprintf(stderr, "%s produced no measurable change.\n", description.name.toRawUTF8());
                return 1344;
            }
            song.tracks[0].plugins.front().bypassed = true;
            if (difference(render(), reference) > 1.0e-6) return 1345;
            song.tracks[0].plugins.front().bypassed = false;
            song.tracks[0].mix.effectsEnabled = false;
            if (difference(render(), reference) > 1.0e-6) return 1346;
            song.tracks[0].mix.effectsEnabled = true;
            song.clips.front().source = source;
        }
    }
    {
        Files files;
        auto session = std::make_unique<Session>();
        if (!makeSource(files.original.getFile()) || session->importAudio(files.original.getFile(), 0).isNotEmpty()) return 1300;
        auto track = session->arrangement().tracks.front();
        track.plugins.push_back(dspFixture(std::make_unique<studio::GuitarPedalboard>()));
        track.plugins.push_back(dspFixture(std::make_unique<studio::BloomReverb>()));
        track.plugins.back().bypassed = true;
        const auto board = track.plugins.front().live;
        const auto reverb = track.plugins.back().live;
        if (!session->setTrackSettings(0, track)) return 1300;
        juce::AudioBuffer<float> buffer(2, 512);
        const auto tick = [&] {
            session->audioDeviceIOCallbackWithContext(nullptr, 0, buffer.getArrayOfWritePointers(), 2, 512, {});
            return buffer.getMagnitude(0, 0, 512);
        };
        session->togglePlayback();
        {
            auto window = board->createEditor();
            if (!window || !session->isPlaying()) return 1301;
            const auto dry = tick();
            juce::Button* blues = nullptr;
            juce::Slider* level = nullptr;
            for (auto* pedal : window->getChildren())
                for (auto* child : pedal->getChildren())
                    if (child->getTitle() == studio::tr(studio::GuitarPedalboard::names[static_cast<size_t>(studio::PedalType::blues)]))
                    {
                        blues = dynamic_cast<juce::Button*>(child);
                        for (auto* item : pedal->getChildren())
                            if (item->getTitle() == "Level") level = dynamic_cast<juce::Slider*>(item);
                    }
            if (!blues || !level || blues->getToggleState() || dry <= 0.001f) return 1302;
            const auto before = board->captureState();
            blues->setToggleState(true, juce::sendNotificationSync);
            const auto driven = tick();
            if (board->captureState() == before || std::abs(driven - dry) < 0.005f) return 1303;
            const auto enabled = board->captureState();
            level->setValue(0, juce::sendNotificationSync);
            if (board->captureState() == enabled) return 1304;
            tick();
            if (buffer.getMagnitude(0, 128, 384) > 0.005f) return 1306;
        }
        for (const auto& runtime : {board, reverb, reverb, board})
        {
            auto editor = runtime->createEditor();
            if (!editor || !session->isPlaying()) return 1305;
            tick();
        }
    }
    {
        auto session = std::make_unique<Session>();
        session->addTrack("Host transport", true);
        const auto track = session->arrangement().tracks.front().id;
        auto plugin = std::make_unique<SampleDelayPlugin>(1);
        const auto* monitor = plugin.get();
        PluginSlot slot;
        slot.live.reset(new PluginRuntime(std::move(plugin), false));
        slot.live->prepare(48000);
        if (!session->setMidiInstrument(track, slot)) return 1240;
        session->setLoopEnabled(true);
        session->setRange({0, 1});
        juce::AudioBuffer<float> output(2, 512);
        const auto tick = [&] {
            session->audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 512, {});
            return monitor->playing;
        };
        if (tick()) return 1241;
        session->togglePlayback();
        if (!tick()) return 1242;
        session->stop();
        if (tick()) return 1243;
    }
    {
        Arrangement project;
        auto& track = project.tracks.emplace_back();
        track.mix.muted = true;
        track.cueSends[1].level = 1;
        auto& effect = track.plugins.emplace_back();
        effect.live.reset(new PluginRuntime(std::make_unique<SampleDelayPlugin>(1, 0.5), false));
        effect.live->prepare(48000);
        auto source = std::make_shared<AudioSource>();
        source->rate = 48000;
        source->samples.setSize(1, 4800);
        source->samples.clear();
        project.clips.push_back({source, 0, 0, 0.1});
        if (Mixer::endFrame(project, 48000) != 4800 || Mixer::endFrame(project, 48000, -1, 0, 6) != 28800)
            return 1244;
    }
    {
        constexpr int rate = 48000;
        auto session = std::make_unique<Session>();
        session->addTrack("Program");
        session->addTrack("External key");
        const auto project = session->arrangement();
        const auto install = [](std::unique_ptr<juce::AudioPluginInstance> effect) {
            const auto description = effect->getPluginDescription();
            PluginSlot testSlot {description.name, description.createXml()->toString(), {}, {}, false};
            testSlot.live.reset(new PluginRuntime(std::move(effect), false));
            testSlot.live->prepare(rate);
            return testSlot;
        };
        auto keyed = install(std::make_unique<SidechainFixture>());
        keyed.sidechainSource = project.tracks[1].id;
        if (!keyed.live->supportsSidechain() || keyed.live->sidechainChannels() != 2) return 1215;
        auto main = project.tracks[0];
        main.plugins = {install(std::make_unique<SampleDelayPlugin>(13)), keyed};
        auto key = project.tracks[1].mix;
        key.muted = true;
        session->setTrackMix(1, key);
        const auto source = [](float left, float right) {
            auto audio = std::make_shared<AudioSource>();
            audio->name = "Sidechain test audio";
            audio->rate = rate;
            audio->samples.setSize(2, 1024);
            juce::FloatVectorOperations::fill(audio->samples.getWritePointer(0), left, 1024);
            juce::FloatVectorOperations::fill(audio->samples.getWritePointer(1), right, 1024);
            Session::buildPeaks(*audio);
            return audio;
        };
        int index = -1;
        if (!session->setTrackSettings(0, main) ||
            session->pasteClip({source(0.5f, 0.5f), 0, 0, 1024.0 / rate}, 0, 0, index).isNotEmpty() ||
            session->pasteClip({source(0.25f, 0.75f), 0, 0, 1024.0 / rate}, 1, 24.0 / rate, index).isNotEmpty()) return 1216;
        auto mixer = std::make_unique<Mixer>(rate, 2);
        juce::AudioBuffer<float> output(2, 512);
        mixer->render(session->arrangement(), output.getArrayOfWritePointers(), 2, 512, 0);
        if (output.getSample(0, 23) != 0 || std::abs(output.getSample(0, 24) - 0.125f) > 1e-5f ||
            std::abs(output.getSample(1, 24) - 0.375f) > 1e-5f) return 1217;
        Files files;
        auto restored = std::make_unique<Session>();
        if (session->saveProject(files.project).isNotEmpty() || restored->openProject(files.project, nullptr, {}, true).isNotEmpty())
            return 1218;
        const auto loaded = restored->arrangement();
        if (loaded.tracks.empty() || loaded.tracks.front().plugins.size() != main.plugins.size() ||
            loaded.tracks.front().plugins.back().sidechainSource != keyed.sidechainSource) return 1218;
    }
    {
        constexpr auto rate = 48000;
        const auto catalog = PluginRuntime::stockEffects();
        const auto gain = std::find_if(catalog.begin(), catalog.end(), [](const auto& item) { return item.fileOrIdentifier == "udaw.gain"; });
        if (gain == catalog.end()) return 1192;
        PluginSlot slot {gain->name, gain->createXml()->toString(), {}, {}, false};
        juce::String error;
        slot.live = PluginRuntime::load(slot, rate, false, error);
        if (!slot.live || slot.live->automatableParameters().size() != 1) return 1193;
        const auto parameter = slot.live->automatableParameters().front();
        slot.automation = {{parameter.id, {{0, 0.5f}, {0.025, 0.375f}}, AutomationShape::stepped}};
        const auto sessionStorage = std::make_unique<Session>();
        auto& session = *sessionStorage;
        session.addTrack();
        auto track = session.arrangement().tracks.front();
        track.plugins.push_back(slot);
        auto source = std::make_shared<AudioSource>();
        source->name = "Automation fixture";
        source->rate = rate;
        source->samples.setSize(1, 4096);
        juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), 0.1f, 4096);
        Session::buildPeaks(*source);
        int clip = -1;
        if (!session.setTrackSettings(0, track) || session.pasteClip({source, 0, 0, source->duration()}, 0, 0, clip).isNotEmpty())
            return 1194;
        Mixer renderer(rate, 1);
        juce::AudioBuffer<float> output(2, 2048);
        renderer.render(session.arrangement(), output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0);
        if (std::abs(output.getSample(0, 1199) - 0.1f) > 1e-5f ||
            std::abs(output.getSample(0, 1200) - 0.1f * juce::Decibels::decibelsToGain(-6.0f)) > 1e-5f ||
            std::abs(slot.live->automatableParameters().front().value - parameter.value) > 1e-6f)
            return 1195;
        Files files;
        const auto restoredStorage = std::make_unique<Session>();
        auto& restored = *restoredStorage;
        if (session.saveProject(files.project).isNotEmpty() || restored.openProject(files.project).isNotEmpty() ||
            restored.arrangement().tracks.front().plugins.front().automation != slot.automation)
            return 1196;
    }
    {
        constexpr double rate = 48000;
        constexpr auto tau = juce::MathConstants<double>::twoPi;
        const auto fx = PluginRuntime::stockEffects();
        const auto instruments = PluginRuntime::stockInstruments();
        constexpr std::array ids {"udaw.dynamic-eq", "udaw.tempo-ducker", "udaw.vintage-space", "udaw.volume-pattern",
                                  "udaw.master-finish", "udaw.studio-room", "udaw.spectral-tamer", "udaw.mix-enhancer"};
        const auto sessionStorage = std::make_unique<Session>();
        auto& session = *sessionStorage;
        session.addTrack();
        auto track = session.arrangement().tracks.front();
        const auto load = [&](const juce::PluginDescription& description, bool instrument = false) {
            PluginSlot slot {description.name, description.createXml()->toString(), {}, {}, false};
            juce::String error;
            slot.live = PluginRuntime::load(slot, rate, false, error, instrument);
            return slot;
        };
        for (const auto* id : ids)
        {
            const auto found = std::find_if(fx.begin(), fx.end(), [&](const auto& item) { return item.fileOrIdentifier == id; });
            if (found == fx.end()) return 1110;
            auto slot = load(*found);
            if (!slot.live || !slot.live->createEditor()) return 1111;
            track.plugins.push_back(std::move(slot));
        }
        track.plugins.push_back(dspFixture(std::make_unique<studio::BloomReverb>(), rate));
        if (!track.plugins.back().live->createEditor()) return 1111;
        std::array<float, 512> left {}, right {};
        const auto render = [&](size_t index, auto fill, auto measure) {
            auto& plugin = track.plugins[index].live;
            plugin->reset();
            for (int start = 0; start < 24576; start += 512)
            {
                for (int i = 0; i < 512; ++i)
                    left[i] = right[i] = fill(start + i);
                plugin->process(left.data(), right.data(), 512, start, rate, {120, {}, {}});
                for (int i = 0; i < 512; ++i)
                    measure(start + i, left[i]);
            }
        };
        const auto peak = [&](size_t effect, double frequency) {
            float value = 0;
            render(effect, [&](int i) { return 0.3f * static_cast<float>(std::sin(tau * frequency * i / rate)); },
                   [&](int i, float sample) { if (i >= 8192) value = std::max(value, std::abs(sample)); });
            return value;
        };
        if (peak(0, 1300) > 0.23f || std::abs(peak(0, 130) - 0.3f) > 0.02f) return 1112;
        for (const auto effect : {1u, 3u})
        {
            float highest = 0, lowest = 1;
            render(effect, [](int) { return 0.3f; }, [&](int i, float output) {
                if (i > 512) { highest = std::max(highest, output); lowest = std::min(lowest, output); }
            });
            if (highest < 0.26f || lowest > 0.22f) return 1113;
        }
        for (const auto effect : {2u, 5u})
        {
            float level = 0;
            render(effect, [](int i) { return i == 0 ? 1.0f : 0.0f; }, [&](int i, float output) {
                if (i > 0) level += output * output;
            });
            if (level < 0.001f || track.plugins[effect].live->tailSeconds() < 0.5) return 1114;
        }
        int first = -1;
        float loudest = 0;
        render(4, [](int) { return 1.5f; }, [&](int i, float output) {
            if (first < 0 && output != 0) first = i;
            loudest = std::max(loudest, std::abs(output));
        });
        if (first != 144 || track.plugins[4].live->latencySamples() != 144 || loudest > 0.893f) return 1115;
        if (track.plugins[6].live->latencySamples() != 1024 || peak(6, 2600) >= 0.23f ||
            std::abs(peak(6, 180) - 0.3f) > 0.025f) return 1116;
        if (std::abs(peak(7, 1900) - 0.3f) < 0.005f) return 1117;
        auto& reverb = *track.plugins.back().live;
        auto* level = dynamic_cast<juce::AudioParameterFloat*>(reverb.instance->getParameters()[0]);
        auto* mode = dynamic_cast<juce::AudioParameterChoice*>(reverb.instance->getParameters()[3]);
        if (!level || !mode || mode->choices.size() != 8 || reverb.latencySamples() != 0) return 1170;
        std::array<double, 8> energy {};
        for (int algorithm = 0; algorithm < 8; ++algorithm)
        {
            mode->setValueNotifyingHost(mode->convertTo0to1(static_cast<float>(algorithm)));
            const auto tail = reverb.tailSeconds();
            float stereo = 0;
            auto finite = true;
            render(8, [](int i) { return i == 0 ? 0.8f : 0.0f; }, [&](int i, float output) {
                if (i == 0 && output != 0.8f) finite = false;
                if (!std::isfinite(output)) finite = false;
                if (i > 0) energy[static_cast<size_t>(algorithm)] += output * output;
                stereo += std::abs(right[static_cast<size_t>(i % 512)] - output);
            });
            if (!finite || stereo < 0.001f || tail <= 0.5 || energy[static_cast<size_t>(algorithm)] < 1e-6) return 1171;
        }
        for (size_t i = 1; i < energy.size(); ++i)
            if (std::abs(energy[i] - energy[i - 1]) < 1e-7) return 1172;
        level->setValueNotifyingHost(0);
        auto residual = 0.0f;
        render(8, [](int i) { return i == 0 ? 0.8f : 0.0f; }, [&](int i, float output) {
            if (i > 0) residual += std::abs(output);
        });
        if (residual != 0 || reverb.tailSeconds() != 0) return 1173;
        level->setValueNotifyingHost(0.55f);
        const auto reverbState = reverb.captureState();
        if (!session.setTrackSettings(0, track) ||
            std::none_of(instruments.begin(), instruments.end(), [](const auto& instrument) {
                return instrument.fileOrIdentifier == "udaw.electric-piano";
            })) return 1118;
        for (const auto& description : instruments)
        {
            const auto row = session.addTrack({}, true);
            const auto id = session.arrangement().tracks[static_cast<size_t>(row)].id;
            auto slot = load(description, true);
            if (!slot.live || !slot.live->createEditor() || !PluginRuntime::isStockPlugin(slot) ||
                !session.setMidiInstrument(id, slot)) return 1119;
            auto& plugin = *slot.live;
            const auto note = description.fileOrIdentifier == studio::PulseGrid::identifier ? 36 : 62;
            float sounding = 0;
            for (int start = 0; start <= 4096; start += 512)
            {
                juce::MidiBuffer events;
                if (start == 0) events.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(110)), 64);
                left.fill(0);
                right.fill(0);
                plugin.process(left.data(), right.data(), 512, start, rate, {120, {}, {}}, &events);
                if (start == 0 && std::any_of(left.begin(), left.begin() + 64, [](float x) { return x != 0; })) return 1120;
                for (auto sample : left) sounding = std::max(sounding, std::abs(sample));
            }
            if (sounding < 0.03f) return 1121;
        }
        Files files;
        const auto restoredStorage = std::make_unique<Session>();
        auto& restored = *restoredStorage;
        if (session.saveProject(files.project).isNotEmpty() || restored.openProject(files.project).isNotEmpty()) return 1122;
        const auto project = restored.arrangement();
        if (project.tracks.size() != static_cast<size_t>(instruments.size()) + 1 || project.tracks[0].plugins.size() != ids.size() + 1) return 1123;
        for (const auto& slot : project.tracks[0].plugins)
            if (!slot.live) return 1124;
        if (!containsComponentState(project.tracks[0].plugins.back().live->captureState(), reverbState)) return 1174;
        for (size_t i = 1; i < project.tracks.size(); ++i)
            if (!project.tracks[i].instrument || !project.tracks[i].instrument->live) return 1125;
    }
    return 0;
}
}
