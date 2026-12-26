#include "../DeviceEditorChecks.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>

namespace
{
using Processor = juce::AudioProcessor;
constexpr int period = 1024;
constexpr int frames = period * 24;

float tone(int index, int bin)
{
    return static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * (index % period) * bin / period));
}

float program(int index)
{
    return .25f * (tone(index, 4) + tone(index, 128));
}

bool prepare(Processor& plugin, int channels, int keyChannels, double rate = 48000)
{
    plugin.releaseResources();
    auto layout = plugin.getBusesLayout();
    if (layout.inputBuses.size() != 2 || layout.outputBuses.size() != 1) return false;
    layout.inputBuses.getReference(0) = layout.outputBuses.getReference(0) =
        juce::AudioChannelSet::canonicalChannelSet(channels);
    layout.inputBuses.getReference(1) = juce::AudioChannelSet::canonicalChannelSet(keyChannels);
    if (!plugin.setBusesLayout(layout)) return false;
    plugin.prepareToPlay(rate, 512);
    return plugin.getLatencySamples() == 0;
}

struct Clock : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo result;
        result.setIsPlaying(true);
        result.setBpm(bpm);
        result.setPpqPosition(ppq);
        return result;
    }

    double bpm = 120, ppq = 0;
};

void set(Processor& plugin, const char* id, float value)
{
    for (auto* parameter : plugin.getParameters())
        if (auto* target = dynamic_cast<juce::RangedAudioParameter*>(parameter); target && target->paramID == id)
        {
            target->setValueNotifyingHost(target->convertTo0to1(value));
            return;
        }
    throw std::runtime_error(id);
}

std::vector<float> render(Processor& plugin, float keyLevel, bool variable = false, bool bypass = false,
                          int count = frames, Clock* clock = nullptr, bool silence = false)
{
    const auto channels = plugin.getMainBusNumInputChannels();
    const auto keys = plugin.getChannelCountOfBus(true, 1);
    constexpr int sizes[] {7, 127, 349, 1, 512, 291};
    juce::AudioBuffer<float> audio(channels + keys, 512);
    juce::MidiBuffer midi;
    std::vector<float> result;
    int block = 0;
    for (int offset = 0; offset < count;)
    {
        const int length = std::min(count - offset, variable ? sizes[block++ % std::size(sizes)] : 512);
        audio.setSize(channels + keys, length, false, false, true);
        for (int i = 0; i < length; ++i)
        {
            const auto input = silence ? 0.f : program(offset + i);
            audio.setSample(0, i, input);
            if (channels == 2) audio.setSample(1, i, -input);
            const auto key = keyLevel * tone(offset + i, 20);
            if (keys > 0) audio.setSample(channels, i, key);
            if (keys > 1) audio.setSample(channels + 1, i, -key);
        }
        if (bypass) plugin.processBlockBypassed(audio, midi);
        else plugin.processBlock(audio, midi);
        for (int i = 0; i < length; ++i)
        {
            const auto sample = audio.getSample(0, i);
            if (!std::isfinite(sample) || (channels == 2 && std::abs(sample + audio.getSample(1, i)) > .00001f))
                throw std::runtime_error("non-finite or unlinked stereo output");
            result.push_back(sample);
        }
        if (clock) clock->ppq += length * clock->bpm / (48000 * 60);
        offset += length;
    }
    return result;
}

float gain(const std::vector<float>& samples, int bin, int end = 0)
{
    if (!end) end = static_cast<int>(samples.size());
    double real = 0, imaginary = 0;
    for (int i = 0; i < period; ++i)
    {
        const auto angle = juce::MathConstants<double>::twoPi * i * bin / period;
        const auto sample = samples[end - period + i];
        real += std::cos(angle) * sample;
        imaginary += std::sin(angle) * sample;
    }
    return static_cast<float>(8 * std::hypot(real, imaginary) / period);
}

bool dry(const std::vector<float>& samples)
{
    for (int i = 0; i < static_cast<int>(samples.size()); ++i)
        if (samples[i] != program(i)) return false;
    return true;
}

juce::MemoryBlock state(Processor& plugin)
{
    juce::MemoryBlock data;
    plugin.getStateInformation(data);
    return data;
}

juce::Component* findControl(juce::Component& parent, const juce::String& id)
{
    for (auto* control : parent.getChildren())
    {
        if (control->getComponentID() == id) return control;
        if (auto* result = findControl(*control, id)) return result;
    }
    return nullptr;
}

int testEditor(Processor& plugin, const char* file)
{
    std::unique_ptr<juce::AudioProcessorEditor> editor(plugin.createEditor());
    if (!editor) return 20;
    if (file)
    {
        auto output = juce::File::getCurrentWorkingDirectory().getChildFile(file).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *output))
            return 21;
    }
    const auto initial = state(plugin);
    auto* toggle = dynamic_cast<juce::TextButton*>(findControl(*editor, "effect-factory-presets"));
    if (!toggle || !toggle->onClick) return 22;
    const auto width = editor->getWidth();
    toggle->onClick();
    auto* list = dynamic_cast<juce::ListBox*>(findControl(*editor, "effect-presets-results"));
    auto* cancel = dynamic_cast<juce::TextButton*>(findControl(*editor, "effect-presets-cancel"));
    auto* apply = dynamic_cast<juce::TextButton*>(findControl(*editor, "effect-presets-use"));
    if (editor->getWidth() <= width || !list || !list->getListBoxModel() || !cancel || !apply) return 23;
    const auto count = list->getListBoxModel()->getNumRows();
    if (count != 10) return 24;
    for (int row = 0; row < count; ++row)
    {
        list->selectRow(row);
        render(plugin, .5f, false, false, 2048);
        if (state(plugin) != initial) return 25;
    }
    cancel->onClick();
    if (state(plugin) != initial) return 26;
    list->selectRow(0);
    list->selectRow(1);
    apply->onClick();
    const auto saved = state(plugin);
    if (saved == initial) return 27;
    std::unique_ptr<Processor> reopened(createPluginFilter());
    reopened->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    if (state(*reopened) != saved) return 28;
    return 0;
}

std::vector<float> sweepAutomation(Processor& plugin, bool offline)
{
    plugin.setNonRealtime(offline);
    plugin.reset();
    std::vector<float> samples;
    for (int step = -75; step <= 75; ++step)
    {
        set(plugin, "sweep", static_cast<float>(step));
        const auto segment = render(plugin, 0, !offline, false, period);
        samples.insert(samples.end(), segment.begin(), segment.end());
    }
    return samples;
}

bool smoothChanges(Processor& plugin)
{
    plugin.reset();
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> audio(4, 256);
    float previous = 0;
    for (int source : {0, 1, 2, 3, 0})
    {
        set(plugin, "source", static_cast<float>(source));
        for (int block = 0; block < 32; ++block)
        {
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                std::fill_n(audio.getWritePointer(ch), 256, ch < 2 ? .25f : .06f);
            plugin.processBlock(audio, midi);
            if (block == 0 && source != 0 && std::abs(audio.getSample(0, 0) - previous) > .01f) return false;
            previous = audio.getSample(0, 255);
        }
    }
    return true;
}

std::vector<float> tempoCycle(Processor& plugin, double bpm, bool offline)
{
    Clock clock;
    clock.bpm = bpm;
    plugin.setPlayHead(&clock);
    plugin.setNonRealtime(offline);
    plugin.reset();
    auto rendered = render(plugin, 0, !offline, false, static_cast<int>(48000 * 60 / bpm), &clock);
    plugin.setPlayHead(nullptr);
    return rendered;
}

int verify(const char* file)
{
    std::unique_ptr<Processor> plugin(createPluginFilter());
    auto& effect = *plugin;
    if (!prepare(effect, 2, 0) || !dry(render(effect, 0, true))) return 1;
    set(effect, "sweep", -55);
    const auto left = render(effect, 0);
    set(effect, "sweep", 55);
    const auto right = render(effect, 0);
    std::printf("PL-046 sweep L/R gains at 187.5 Hz %.5f/%.5f, 6 kHz %.5f/%.5f\n",
                gain(left, 4), gain(right, 4), gain(left, 128), gain(right, 128));
    if (gain(left, 4) < .95f || gain(left, 128) > .05f || gain(right, 4) > .08f || gain(right, 128) < .95f)
        return 2;
    if (!dry(render(effect, 0, true, true))) return 3;
    const auto live = sweepAutomation(effect, false);
    if (live != sweepAutomation(effect, true)) return 4;
    if (gain(live, 128, period) > .05f || gain(live, 4) > .05f) return 5;
    effect.setNonRealtime(false);
    set(effect, "sweep", 0);
    render(effect, 0);
    if (!dry(render(effect, 0)) || !prepare(effect, 2, 2) || !smoothChanges(effect)) return 6;

    set(effect, "source", 3);
    effect.reset();
    const auto silent = render(effect, .75f, true, false, frames, nullptr, true);
    if (!std::all_of(silent.begin(), silent.end(), [](float x) { return x == 0; })) return 7;
    if (gain(render(effect, .75f), 4) > .12f) return 8;
    render(effect, 0, true, false, 100 * period);
    if (!dry(render(effect, 0))) return 9;
    if (!prepare(effect, 1, 0, 44100) || !dry(render(effect, 0))) return 10;
    if (!prepare(effect, 2, 1)) return 11;
    set(effect, "source", 2);
    if (gain(render(effect, 0), 4) > .35f) return 12;

    set(effect, "source", 1);
    const auto saved = state(effect);
    for (double bpm : {80., 160.})
    {
        const auto cycle = tempoCycle(effect, bpm, false);
        const auto quarter = static_cast<int>(cycle.size() / 4);
        if (gain(cycle, 4, quarter) > .15f || gain(cycle, 128, quarter) < .85f ||
            gain(cycle, 4, 3 * quarter) < .65f || gain(cycle, 128, 3 * quarter) > .1f) return 13;
        std::unique_ptr<Processor> reopened(createPluginFilter());
        reopened->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        if (!prepare(*reopened, 2, 1)) return 14;
        const auto offline = tempoCycle(*reopened, bpm, true);
        if (!std::equal(cycle.begin(), cycle.end(), offline.begin(),
                        [](float a, float b) { return std::abs(a - b) < .00002f; })) return 15;
    }
    set(effect, "source", 0);
    set(effect, "sweep", -44);
    render(effect, 0);
    return testEditor(effect, file);
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (!studio::deviceChecks::verifyEditor(argc > 1 ? argv[1] : nullptr)) return 98;
    try
    {
        const auto status = verify(argc > 1 ? argv[1] : nullptr);
        std::printf("PL-045/046 regression result %d\n", status);
        return status;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "PL-045/046 %s\n", e.what());
        return 99;
    }
}
