#include "../DeviceEditorChecks.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>

namespace
{
using Processor = juce::AudioProcessor;
constexpr int phrase = 16000, frames = phrase * 3;

// Original three-vowel phrase. Adjacent voiced segments have different formants
// and pitch, with 83 ms of rest in each segment to expose carrier bleed.
const std::vector<float>& passage()
{
    static const auto vowels = [] {
        std::vector<float> samples(frames);
        constexpr std::array pitch {127., 146., 116.};
        constexpr std::array first {730., 270., 330.};
        constexpr std::array second {1100., 2290., 860.};
        for (int syllable = 0; syllable < 3; ++syllable)
            for (int h = 1; h <= 32; ++h)
            {
                const auto hz = pitch[syllable] * h;
                const auto resonance = [hz](double centre, double width) {
                    const auto delta = (hz - centre) / width;
                    return 1. / (1. + delta * delta);
                };
                const auto amplitude = .085 * (resonance(first[syllable], 82.) +
                                               .68 * resonance(second[syllable], 118.) + .24 / h);
                for (int i = 0; i < 12000; ++i)
                {
                    const auto contour = std::min({1., i / 600., (12000 - i) / 900.});
                    const auto angle = juce::MathConstants<double>::twoPi * hz * i / 48000;
                    samples[phrase * syllable + i] += static_cast<float>(amplitude * contour * std::sin(angle));
                }
            }
        return samples;
    }();
    return vowels;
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
                          int count = frames, bool silence = false)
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
            const auto input = silence ? 0.f : passage()[offset + i];
            audio.setSample(0, i, input);
            if (channels == 2) audio.setSample(1, i, input);
            const auto time = juce::MathConstants<double>::twoPi * (offset + i) / 48000;
            const auto key = keyLevel * static_cast<float>(std::sin(223 * time) + .6 * std::sin(669 * time)
                                                           + .4 * std::sin(2007 * time));
            if (keys > 0) audio.setSample(channels, i, key);
            if (keys > 1) audio.setSample(channels + 1, i, -key);
        }
        if (bypass) plugin.processBlockBypassed(audio, midi);
        else plugin.processBlock(audio, midi);
        for (int i = 0; i < length; ++i)
        {
            const auto sample = audio.getSample(0, i);
            if (!std::isfinite(sample) || std::abs(sample) > 2 || (channels == 2 && !std::isfinite(audio.getSample(1, i))))
                throw std::runtime_error("invalid output");
            result.push_back(sample);
        }
        offset += length;
    }
    return result;
}

float rms(const std::vector<float>& samples)
{
    double energy = 0;
    for (auto sample : samples) energy += sample * sample;
    return static_cast<float>(std::sqrt(energy / samples.size()));
}

bool silentFrom(const std::vector<float>& samples, int start)
{
    return std::all_of(samples.begin() + start, samples.end(), [](float x) { return x == 0; });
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
    if (count != 12) return 24;
    for (int row = 0; row < count; ++row)
    {
        list->selectRow(row);
        render(plugin, .5f, false, false, 2048);
        if (state(plugin) != initial) return 25;
    }
    cancel->onClick();
    if (state(plugin) != initial) return 26;
    // Select a distinct preset by name. The sorted second row may be the
    // opening sound, and user favorites can also change the order.
    auto* search = dynamic_cast<juce::TextEditor*>(findControl(*editor, "effect-presets-search"));
    if (!search || !search->onTextChange) return 29;
    search->setText("Lifted speech", false);
    search->onTextChange();
    if (list->getListBoxModel()->getNumRows() != 1) return 30;
    list->deselectAllRows();
    list->selectRow(0);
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
    if (!prepare(effect, 2, 2) || render(effect, .35f, true, true) != passage()) return 1;
    std::array<std::vector<float>, 4> modes;
    for (int mode = 0; mode < 4; ++mode)
    {
        set(effect, "source", static_cast<float>(mode));
        effect.reset();
        if (!silentFrom(render(effect, .35f, true, false, frames, true), 0)) return 2;
        effect.reset();
        const auto& live = modes[mode] = render(effect, .35f, true);
        std::printf("PL-054 carrier %d phrase RMS %.6f\n", mode, rms(live));
        if (rms(live) < .001f) return 3;
        for (int syllable = 0; syllable < 3; ++syllable)
        {
            const auto stop = live.begin() + phrase * (syllable + 1);
            if (!std::all_of(stop - 2000, stop, [](float x) { return x == 0; })) return 4;
        }
        for (int prior = 0; prior < mode; ++prior)
        {
            float peak = 0;
            for (int i = 0; i < frames; ++i) peak = std::max(peak, std::abs(live[i] - modes[prior][i]));
            if (peak < .015f) return 5;
        }
        const auto bytes = state(effect);
        std::unique_ptr<Processor> reopened(createPluginFilter());
        reopened->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        if (!prepare(*reopened, 2, 2) || state(*reopened) != bytes) return 6;
        reopened->setNonRealtime(true);
        if (render(*reopened, .35f) != live) return 7;
        effect.reset();
        const auto otherKey = render(effect, -.35f);
        for (int i = 0; i < frames; ++i)
        {
            if (mode == 3 && std::abs(live[i] + otherKey[i]) > .00001f) return 8;
            if (mode != 3 && live[i] != otherKey[i]) return 9;
        }
    }

    // Remove the carrier mid-syllable. The active voice must not replace it.
    render(effect, .35f, true, false, 4096);
    if (!silentFrom(render(effect, 0), 512)) return 10;
    if (!prepare(effect, 2, 0) || !silentFrom(render(effect, 0), 0)) return 11;
    if (!prepare(effect, 1, 1, 44100) || rms(render(effect, .35f)) < .001f) return 12;
    if (!prepare(effect, 2, 1, 96000) || rms(render(effect, .35f)) < .001f) return 13;
    if (!prepare(effect, 2, 2)) return 14;
    set(effect, "source", 1);
    render(effect, .35f, false, false, 9400);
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
        std::printf("PL-054 regression result %d\n", status);
        return status;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "PL-054 %s\n", e.what());
        return 99;
    }
}
