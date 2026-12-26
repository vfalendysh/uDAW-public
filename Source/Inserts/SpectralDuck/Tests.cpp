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
    return .25f * (tone(index, 20) + tone(index, 96));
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
    return plugin.getLatencySamples() == period;
}

std::vector<float> render(Processor& plugin, float keyLevel, bool variable = false, bool bypass = false,
                          int count = frames, int keyBin = 20, bool silence = false)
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
            const auto key = keyLevel * tone(offset + i, keyBin);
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
        offset += length;
    }
    return result;
}

float gain(const std::vector<float>& samples, int bin)
{
    double sum = 0;
    for (int i = 0; i < period; ++i) sum += tone(i, bin) * samples[samples.size() - period + i];
    return static_cast<float>(8 * sum / period);
}

bool delayedDry(const std::vector<float>& samples)
{
    for (int i = 0; i < static_cast<int>(samples.size()); ++i)
        if (samples[i] != (i < period ? 0.f : program(i - period))) return false;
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
    if (count < 8) return 24;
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

int verify(const char* file)
{
    std::unique_ptr<Processor> plugin(createPluginFilter());
    auto& effect = *plugin;
    if (!prepare(effect, 2, 0) || !delayedDry(render(effect, 0, true))) return 1;
    if (!prepare(effect, 2, 2) || !delayedDry(render(effect, .5f, true, true))) return 2;
    effect.reset();
    const auto silent = render(effect, .5f, true, false, frames, 20, true);
    if (!std::all_of(silent.begin(), silent.end(), [](float x) { return x == 0; })) return 3;
    effect.reset();
    const auto live = render(effect, .5f, true);
    std::printf("PL-024 937.5 Hz keyed gain %.5f, 4500 Hz reference gain %.5f\n", gain(live, 20), gain(live, 96));
    if (std::abs(gain(live, 20) - .25119f) > .005f || std::abs(gain(live, 96) - 1.f) > .001f) return 4;
    const auto released = render(effect, 0, true, false, 100 * period);
    for (int i = 0; i < period; ++i)
        if (released[released.size() - period + i] != program(i)) return 5;
    effect.reset();
    effect.setNonRealtime(true);
    if (render(effect, .5f) != live) return 6;
    effect.setNonRealtime(false);
    effect.reset();
    if (!delayedDry(render(effect, .005f))) return 7;
    if (!prepare(effect, 1, 1, 44100)) return 8;
    const auto moved = render(effect, .5f, true, false, frames, 96);
    if (gain(moved, 96) >= .3f || std::abs(gain(moved, 20) - 1.f) > .001f) return 9;
    if (!prepare(effect, 2, 1, 96000) || gain(render(effect, .5f), 20) >= .3f) return 10;
    if (!prepare(effect, 2, 2)) return 11;
    render(effect, .5f);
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
        std::printf("PL-024 regression result %d\n", status);
        return status;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "PL-024 %s\n", e.what());
        return 99;
    }
}
