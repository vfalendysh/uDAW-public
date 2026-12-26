#include "../DeviceEditorChecks.h"
#include "../BandTools/Crossover.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>

namespace
{
using Processor = juce::AudioProcessor;
using Split = studio::bandTools::Crossover;
constexpr int delay = Split::latency;

float tone(int i, int bin)
{
    return static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * (i % 1024) * bin / 1024));
}

float sample(int i, float midpoint)
{
    if (i < 0 || midpoint < 0) return 0;
    return .12f * tone(i, 2) + midpoint * tone(i, 20) + .09f * tone(i, 128);
}

void set(Processor& plugin, const juce::String& id, float value)
{
    for (auto* parameter : plugin.getParameters())
        if (auto* target = dynamic_cast<juce::RangedAudioParameter*>(parameter); target && target->paramID == id)
        {
            target->setValueNotifyingHost(target->convertTo0to1(value));
            return;
        }
    throw std::runtime_error(id.toStdString());
}

std::vector<float> render(Processor& effect, float mid, bool variable = false, bool bypass = false,
                          int frames = 32768, bool automate = false)
{
    constexpr int sizes[] {31, 511, 235, 126, 1};
    juce::AudioBuffer<float> audio(2, 512);
    juce::MidiBuffer midi;
    std::vector<float> result;
    int block = 0;
    for (int start = 0; start < frames;)
    {
        const int length = std::min(frames - start, variable ? sizes[block++ % std::size(sizes)] : 512);
        audio.setSize(2, length, false, false, true);
        if (automate) set(effect, "mid-threshold", start < frames / 2 ? -6.f : -30.f);
        for (int i = 0; i < length; ++i)
        {
            const auto x = sample(start + i, mid);
            audio.setSample(0, i, x);
            audio.setSample(1, i, -.5f * x);
        }
        if (bypass) effect.processBlockBypassed(audio, midi);
        else effect.processBlock(audio, midi);
        for (int i = 0; i < length; ++i)
        {
            const auto y = audio.getSample(0, i);
            if (!std::isfinite(y) || std::abs(.5f * y + audio.getSample(1, i)) > .00001f)
                throw std::runtime_error("Stereo image changed");
            result.push_back(y);
        }
        start += length;
    }
    return result;
}

bool dry(const std::vector<float>& samples, float mid)
{
    for (int i = 0; i < static_cast<int>(samples.size()); ++i)
        if (samples[i] != sample(i - delay, mid)) return false;
    return true;
}

float amplitude(const std::vector<float>& samples, int bin, int end = 0)
{
    if (!end) end = static_cast<int>(samples.size());
    double sum = 0;
    for (int i = end - 4096; i < end; ++i) sum += samples[i] * tone(i, bin);
    return static_cast<float>(sum / 2048);
}

bool idleBands(const std::vector<float>& samples)
{
    return std::abs(amplitude(samples, 2) - .12f) < .00002f &&
           std::abs(amplitude(samples, 128) - .09f) < .00002f;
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
    for (auto* id : {"low-up", "mid-down", "high-threshold", "low-attack", "high-release"})
    {
        auto* slider = dynamic_cast<juce::Slider*>(findControl(*editor, id));
        if (!slider || slider->getWidth() < 140 || slider->getHeight() != 24) return 29;
    }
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

int verify(const char* file)
{
    std::unique_ptr<Processor> instance(createPluginFilter());
    auto& effect = *instance;
    effect.prepareToPlay(48000, 512);
    const auto opening = state(effect);
    if (effect.getLatencySamples() != delay || !dry(render(effect, .42f, true, true), .42f)) return 1;
    effect.reset();
    if (!dry(render(effect, -1.f), -1.f)) return 2;
    set(effect, "mix", 100);
    for (auto* suffix : {"-up", "-down"})
        for (auto* band : {"low", "mid", "high"})
            set(effect, juce::String(band) + suffix, 1);
    effect.reset();
    if (!dry(render(effect, .33f, true), .33f)) return 3;

    set(effect, "mid-up", 2);
    set(effect, "mid-down", 4);
    set(effect, "mid-attack", 5);
    set(effect, "mid-release", 45);
    effect.reset();
    const auto quiet = render(effect, .025f, true);
    effect.reset();
    const auto loud = render(effect, .5f);
    const auto lift = amplitude(quiet, 20) / .025f;
    const auto cut = amplitude(loud, 20) / .5f;
    std::printf("PL-020 mid gain below threshold %.5f, above %.5f, idle levels %.5f and %.5f\n",
                lift, cut, amplitude(loud, 2), amplitude(loud, 128));
    if (!idleBands(quiet) || !idleBands(loud)) return 4;
    if (lift < 1.95f || lift > 2.f || cut < .36f || cut > .44f) return 5;

    set(effect, "floor", -55);
    effect.reset();
    const auto nearSilent = render(effect, .00002f);
    if (std::abs(amplitude(nearSilent, 20) - .00002f) > .0000005f) return 6;
    set(effect, "mid-attack", 220);
    effect.reset();
    const auto slow = render(effect, .5f, true);
    if (amplitude(slow, 20, 6144) < amplitude(loud, 20, 6144) + .1f || !idleBands(slow)) return 7;
    set(effect, "mid-attack", 5);
    effect.reset();
    render(effect, .5f);
    const auto quickRelease = render(effect, .025f);
    set(effect, "mid-release", 1000);
    effect.reset();
    render(effect, .5f);
    const auto slowRelease = render(effect, .025f);
    if (amplitude(quickRelease, 20) < amplitude(slowRelease, 20) + .015f) return 8;

    effect.reset();
    const auto automated = render(effect, .5f, false, false, 32768, true);
    if (amplitude(automated, 20, 16384) < .4f || amplitude(automated, 20) > .18f) return 9;
    set(effect, "mix", 0);
    effect.reset();
    if (!dry(render(effect, .38f), .38f)) return 10;
    effect.setStateInformation(opening.getData(), static_cast<int>(opening.getSize()));
    effect.reset();
    const auto live = render(effect, .48f, true);
    effect.reset();
    effect.setNonRealtime(true);
    if (render(effect, .48f) != live) return 11;
    effect.setNonRealtime(false);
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
        std::printf("PL-020 regression result %d\n", status);
        return status;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "PL-020 %s\n", e.what());
        return 99;
    }
}
