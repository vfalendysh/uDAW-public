#include "../DeviceEditorChecks.h"
#include "RadioWavePresets.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace
{
using Radio = studio::RadioWave;
using Audio = juce::AudioBuffer<float>;

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

struct Host
{
    std::unique_ptr<Radio> radio {static_cast<Radio*>(createPluginFilter())};
    juce::MidiBuffer midi;
    const int rate, channels;

    explicit Host(int sampleRate = 48000, int channelCount = 2) : rate(sampleRate), channels(channelCount)
    {
        const auto bus = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        require(radio->setBusesLayout({{bus}, {bus}}), "Receiver rejected the input or output layout");
        radio->setRateAndBufferSizeDetails(rate, 257);
        radio->prepareToPlay(rate, 257);
    }

    void set(Radio::Control index, float value) const
    {
        auto& parameter = radio->control(index);
        parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
    }

    float get(Radio::Control index) const
    {
        const auto& parameter = radio->control(index);
        return parameter.convertFrom0to1(parameter.getValue());
    }

    void dialIn(Radio::Band band) const
    {
        const Radio::Sound values {static_cast<float>(band), 50, 74, 9, 0, 0, 0, 0, 0.18f, 100, 0};
        for (size_t i = 0; i < values.size(); ++i) set(static_cast<Radio::Control>(i), values[i]);
    }

    Audio tones(int count) const
    {
        Audio signal(channels, count);
        for (int i = 0; i < count; ++i)
        {
            const auto angle = juce::MathConstants<double>::twoPi * i / rate;
            const auto low = static_cast<float>(std::sin(332 * angle));
            const auto high = static_cast<float>(std::sin(5278 * angle));
            signal.setSample(0, i, 0.09f * low + 0.05f * high);
            if (channels == 2)
                signal.setSample(1, i, 0.04f * low - 0.03f * high);
        }
        return signal;
    }

    void process(Audio& signal, int blockSize = 257, bool bypass = false)
    {
        for (int i = 0; i < signal.getNumSamples(); i += blockSize)
        {
            Audio part(signal.getArrayOfWritePointers(), channels, i, std::min(blockSize, signal.getNumSamples() - i));
            if (bypass) radio->processBlockBypassed(part, midi);
            else radio->processBlock(part, midi);
        }
        for (int channel = 0; channel < channels; ++channel)
            for (int i = 0; i < signal.getNumSamples(); ++i)
            {
                const auto sample = signal.getSample(channel, i);
                require(std::isfinite(sample) && std::abs(sample) < 8.f, "Receiver output was non-finite or out of range");
            }
    }

    Audio broadcast(int frames, int blockSize = 257)
    {
        radio->reset();
        auto signal = tones(frames);
        process(signal, blockSize);
        return signal;
    }

    juce::MemoryBlock state() const
    {
        juce::MemoryBlock patch;
        radio->getStateInformation(patch);
        return patch;
    }
};

float peakDifference(const Audio& left, const Audio& right)
{
    float peak = 0;
    for (int channel = 0; channel < left.getNumChannels(); ++channel)
        for (int i = 0; i < left.getNumSamples(); ++i)
            peak = std::max(peak, std::abs(left.getSample(channel, i) - right.getSample(channel, i)));
    return peak;
}

void checkReceiver()
{
    constexpr std::array bands {Radio::am, Radio::fm, Radio::shortwave};
    for (const int rate : {32000, 44100, 48000, 96000})
    {
        Host host(rate, rate == 32000 ? 1 : 2);
        const int count = rate / 4;
        const auto dry = host.tones(count);
        std::array<Audio, bands.size()> modes;
        for (size_t i = 0; i < bands.size(); ++i)
        {
            host.dialIn(bands[i]);
            auto& tuned = modes[i];
            tuned = host.broadcast(count);
            const auto on = host.radio->receiver();
            require(on.band == bands[i] && std::abs(on.tuning - 50.f) < 0.1f && on.strength > 0.8f,
                    "Receiver did not lock onto the center station");
            for (int channel = 0; channel < host.channels; ++channel)
                require(tuned.getRMSLevel(channel, count / 2, count / 2) > 0.001f, "Tuned broadcast was silent");
            require(peakDifference(tuned, dry) > 0.005f, "Receiver left the signal dry at full mix");

            host.set(Radio::tuning, 39);
            const auto detuned = host.broadcast(count);
            require(host.radio->receiver().strength < on.strength * 0.35f && peakDifference(tuned, detuned) > 0.005f,
                    "Tuning away from the station did not change reception");

            Audio staticNoise(host.channels, count);
            staticNoise.clear();
            host.radio->reset();
            host.process(staticNoise);
            require(staticNoise.getMagnitude(0, count) < 1e-6f, "Clear radio generated noise with the noise controls off");
            host.set(Radio::noise, 100);
            host.set(Radio::interference, 100);
            staticNoise.clear();
            host.radio->reset();
            host.process(staticNoise, 113);
            require(staticNoise.getRMSLevel(0, count / 2, count / 2) > 0.001f, "Detuned receiver did not produce audible static");
            Audio repeated(host.channels, count);
            repeated.clear();
            host.radio->reset();
            host.process(repeated);
            require(peakDifference(staticNoise, repeated) < 1e-6f, "Seeded static changed after reset or block repartitioning");

            auto bypassed = dry;
            host.process(bypassed, 197, true);
            require(peakDifference(bypassed, dry) == 0, "Host bypass changed the signal");
            host.set(Radio::mix, 0);
            host.set(Radio::output, 12);
            require(peakDifference(host.broadcast(count), dry) == 0, "Zero mix was not dry");
        }
        require(peakDifference(modes[0], modes[1]) > 0.005f && peakDifference(modes[1], modes[2]) > 0.005f &&
                peakDifference(modes[0], modes[2]) > 0.005f, "AM, FM and shortwave did not have distinct reception");
    }
    std::puts("AM, FM and shortwave, tuning, static, bypass and mix passed at 32, 44.1, 48 and 96 kHz.");
}

void checkMotionAndState()
{
    Host host;
    host.dialIn(Radio::shortwave);
    host.set(Radio::drift, 70);
    host.set(Radio::sweep, 85);
    host.set(Radio::sweepRate, 1);
    host.set(Radio::noise, 62);
    host.set(Radio::interference, 81);
    auto first = host.tones(6000);
    auto later = first;
    host.radio->reset();
    host.process(first);
    const auto before = host.radio->receiver().tuning;
    host.process(later);
    require(std::abs(host.radio->receiver().tuning - before) > 1.f, "Drift and sweep left the effective tuning fixed");
    require(host.get(Radio::tuning) == 50.f, "Modulated reception moved the base tuning parameter");

    const auto patch = host.state();
    Host recalled;
    recalled.radio->setNonRealtime(true);
    recalled.radio->setStateInformation(patch.getData(), static_cast<int>(patch.getSize()));
    require(recalled.state() == patch, "Receiver state failed to round trip");
    require(peakDifference(host.broadcast(24000, 197), recalled.broadcast(24000, 251)) < 1e-6f,
            "Saved settings and seeded effects differed in the offline renderer");
    std::puts("Scan motion, base tuning and deterministic state recall passed.");
}

void checkFactoryBank()
{
    Host host;
    std::vector<juce::MemoryBlock> states;
    for (const auto& patch : studio::radioWave::factory)
    {
        for (size_t i = 0; i < patch.values.size(); ++i)
            host.set(static_cast<Radio::Control>(i), patch.values[i]);
        auto state = host.state();
        require(!state.isEmpty() && std::find(states.begin(), states.end(), state) == states.end(),
                "Factory bank contains a duplicate or empty patch");
        states.push_back(std::move(state));
        const auto audio = host.broadcast(host.rate / 8);
        require(audio.getMagnitude(0, audio.getNumSamples()) > 0.001f, "Factory patch made the receiver inaudible");
    }
}

template<class Component>
Component& find(juce::Component& parent, const juce::String& id)
{
    const auto walk = [&](const auto& self, juce::Component& owner) -> juce::Component* {
        if (owner.getComponentID() == id) return &owner;
        for (auto* child : owner.getChildren())
            if (auto* result = self(self, *child)) return result;
        return nullptr;
    };
    if (auto* result = dynamic_cast<Component*>(walk(walk, parent))) return *result;
    throw std::runtime_error("Missing editor component " + id.toStdString());
}

void checkScale(juce::AudioProcessorEditor& editor, Host& host)
{
    auto& scale = find<juce::Component>(editor, "radio-wave-scale");
    auto& dial = find<juce::Slider>(editor, "tuning-dial");
    const auto position = [&](float tuning) {
        return juce::Point<float>{24.f + (scale.getWidth() - 48.f) * tuning / 100.f, scale.getHeight() * 0.75f};
    };
    const auto start = position(27), finish = position(73);
    require(editor.getComponentAt(editor.getLocalPoint(&scale, start.roundToInt())) == &scale,
            "Frequency scale lost its click target");
    const auto time = juce::Time::getCurrentTime();
    const auto mouse = [&](juce::Point<float> at, bool pressed, bool dragged) {
        return juce::MouseEvent{juce::Desktop::getInstance().getMainMouseSource(), at,
            juce::ModifierKeys(pressed ? juce::ModifierKeys::leftButtonModifier : 0),
            0.f, 0.f, 0.f, 0.f, 0.f, &scale, &scale, time, start, time, 1, dragged};
    };
    scale.mouseDown(mouse(start, true, false));
    require(std::abs(dial.getValue() - 27.) < 0.5, "Clicking the scale did not move tuning to the pointer");
    scale.mouseDrag(mouse(finish, true, true));
    scale.mouseUp(mouse(finish, false, true));
    require(std::abs(dial.getValue() - 73.) < 0.5 && host.get(Radio::tuning) == 50.f,
            "Dragging the scale did not adjust the draft while retaining base tuning");
    find<juce::TextButton>(editor, "effect-presets-cancel").onClick();
    require(std::abs(dial.getValue() - 50.) < 0.1, "Cancel did not restore the previous scale position");
}

void checkEditor(const char* screenshot)
{
    Host host;
    host.dialIn(Radio::am);
    host.set(Radio::mix, 0);
    const auto baseline = host.state();
    std::unique_ptr<juce::AudioProcessorEditor> editor(host.radio->createEditor());
    require(editor != nullptr, "Receiver editor did not open");
    editor->setVisible(true);
    for (size_t i = 1; i < Radio::controlCount; ++i)
    {
        auto& dial = find<juce::Slider>(*editor, host.radio->control(i).paramID + "-dial");
        require(dial.isVisible() && dial.getWantsKeyboardFocus() && !dial.getTooltip().isEmpty(),
                "Dial was hidden or inaccessible");
    }
    checkScale(*editor, host);
    auto& toggle = find<juce::TextButton>(*editor, "effect-factory-presets");
    toggle.onClick();
    auto& search = find<juce::TextEditor>(*editor, "effect-presets-search");
    auto& results = find<juce::ListBox>(*editor, "effect-presets-results");
    require(results.getModel()->getNumRows() == static_cast<int>(studio::radioWave::factory.size()),
            "Factory bank does not match the preset drawer");

    const auto select = [&] {
        search.setText("Clear FM Carrier", false);
        search.onTextChange();
        require(results.getModel()->getNumRows() == 1, "Clear FM Carrier search did not find one match");
        results.deselectAllRows();
        results.selectRow(0);
    };
    const auto dry = host.tones(8192);
    select();
    const auto audition = host.broadcast(dry.getNumSamples());
    require(peakDifference(audition, dry) > 0.005f && host.state() == baseline,
            "Selecting a preset failed to change audition independently of saved state");
    host.radio->setNonRealtime(true);
    require(peakDifference(host.broadcast(dry.getNumSamples()), dry) == 0, "Unapplied preset leaked into export");
    host.radio->setNonRealtime(false);
    find<juce::TextButton>(*editor, "effect-presets-cancel").onClick();
    require(peakDifference(host.broadcast(dry.getNumSamples()), dry) == 0 && host.state() == baseline,
            "Cancel failed to restore the baseline");
    select();
    find<juce::TextButton>(*editor, "effect-presets-use").onClick();
    require(host.get(Radio::band) == static_cast<float>(Radio::fm) && host.get(Radio::mix) == 100.f &&
            peakDifference(host.broadcast(dry.getNumSamples()), audition) < 1e-6f,
            "Apply did not commit the auditioned receiver settings");

    const auto fixture = juce::SystemStats::getEnvironmentVariable("UDAW_RADIO_WAVE_TEST_STATE", {});
    if (fixture.isNotEmpty())
    {
        const auto applied = host.state();
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(fixture);
        require(file.replaceWithData(applied.getData(), applied.getSize()), "Could not write Clear FM Carrier host fixture");
    }
    search.setText({}, false);
    search.onTextChange();
    toggle.onClick();
    if (screenshot)
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(screenshot);
        juce::MemoryOutputStream png;
        require(juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), png) &&
                file.replaceWithData(png.getData(), png.getDataSize()), "Could not write receiver editor preview");
    }
    std::printf("%zu factory presets, scale hit testing, audition, Apply and Cancel passed.\n", studio::radioWave::factory.size());
}
}

int main(int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto* screenshot = argc > 1 ? argv[1] : nullptr;
    try
    {
        require(studio::deviceChecks::verifyEditor(screenshot), "Shared editor verification failed");
        checkReceiver();
        checkMotionAndState();
        checkFactoryBank();
        checkEditor(screenshot);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "Radio Wave test: %s\n", error.what());
        return 1;
    }
}
