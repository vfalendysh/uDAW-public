#include "../DeviceEditorChecks.h"
#include "../BandTools/Crossover.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>

namespace
{
using Processor = juce::AudioProcessor;
using Split = studio::bandTools::Crossover;
constexpr int delay = Split::latency + 1;
constexpr std::array<int, 6> tones {2, 10, 40, 102, 176, 304};

float sample(int frame, int bin)
{
    if (frame < 0 || bin < 0) return 0;
    const auto phase = juce::MathConstants<double>::twoPi * (frame % 1024) / 1024;
    if (bin > 0) return .25f * static_cast<float>(std::sin(phase * bin));
    double result = 0;
    for (int frequency : tones) result += .11 * std::sin(phase * frequency);
    return static_cast<float>(result);
}

bool crossoverTest()
{
    auto split = std::make_unique<Split>();
    split->prepare(48000);
    float error = 0;
    for (int count = 3; count <= 6; ++count)
    {
        split->reset();
        for (int i = 0; i < 24000; ++i)
        {
            if (i % 173 == 0)
                split->configure(count, {i % 346 ? 110.f : 300.f, 900, 3400, 6400, 10000});
            const auto x = i == 0 ? 1.f : i < 2048 ? 0.f : sample(i, 0);
            const auto expected = i == 1024 ? 1.f : i < 3072 ? 0.f : sample(i - 1024, 0);
            const auto bands = split->process(x, -x);
            if (split->dry()[0] != expected || split->dry()[1] != -expected) return false;
            for (int ch = 0; ch < 2; ++ch)
            {
                float sum = 0;
                for (int j = 0; j < count; ++j) sum += bands[j][ch];
                if (!std::isfinite(sum)) return false;
                error = std::max(error, std::abs(sum - split->dry()[ch]));
            }
        }
    }
    std::printf("PL-028/030 shared crossover delay %d samples, peak reconstruction error %.9g\n", Split::latency, error);
    return error < 1.e-6f;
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

std::vector<float> render(Processor& effect, int bin, bool variable = false, bool bypass = false,
                          int frames = 8192, bool sweep = false)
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
        if (sweep) set(effect, "split-1", start % 8192 < 4096 ? 70.f : 300.f);
        for (int i = 0; i < length; ++i)
        {
            const auto x = sample(start + i, bin);
            audio.setSample(0, i, x);
            audio.setSample(1, i, -x);
        }
        if (bypass) effect.processBlockBypassed(audio, midi);
        else effect.processBlock(audio, midi);
        for (int i = 0; i < length; ++i)
        {
            const auto y = audio.getSample(0, i);
            if (!std::isfinite(y) || std::abs(y + audio.getSample(1, i)) > .00001f)
                throw std::runtime_error("Unexpected stereo output");
            result.push_back(y);
        }
        start += length;
    }
    return result;
}

bool dry(const std::vector<float>& samples, int bin)
{
    for (int i = 0; i < static_cast<int>(samples.size()); ++i)
        if (samples[i] != sample(i - delay, bin)) return false;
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
    auto* menu = dynamic_cast<studio::instrumentPanel::SwitchButton*>(findControl(*editor, "type-6-menu"));
    auto* upper = dynamic_cast<juce::Slider*>(findControl(*editor, "split-5"));
    if (!menu || !upper || !menu->icon || !menu->getParentComponent()->isVisible() || !upper->isVisible()) return 29;
    set(plugin, "count", 0);
    if (menu->getParentComponent()->isVisible() || upper->isVisible()) return 30;
    set(plugin, "count", 2);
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
        render(plugin, 0, false, false, 2048);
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
    if (!crossoverTest()) return 1;
    std::unique_ptr<Processor> instance(createPluginFilter());
    auto& effect = *instance;
    effect.prepareToPlay(48000, 512);
    if (effect.getLatencySamples() != delay || !dry(render(effect, 0, true, true), 0)) return 2;
    effect.reset();
    if (!dry(render(effect, -1), -1)) return 3;
    const auto initial = state(effect);
    set(effect, "mix", 100);
    // Leave room for a pure fifth-band tone clear of both adjacent transition regions.
    set(effect, "split-5", 11000);
    set(effect, "output", 0);
    for (int band = 1; band <= 6; ++band)
    {
        set(effect, "type-" + juce::String(band), 0);
        set(effect, "drive-" + juce::String(band), 24);
    }
    for (int n : {4, 5, 6})
    {
        set(effect, "count", static_cast<float>(n - 4));
        effect.reset();
        if (!dry(render(effect, 0, true), 0)) return 4;
        for (int band = 0; band < n; ++band)
        {
            const auto id = "type-" + juce::String(band + 1);
            set(effect, id, static_cast<float>(1 + band % 4));
            for (int test = 0; test < n; ++test)
            {
                effect.reset();
                const auto signal = render(effect, tones[test]);
                float changed = 0;
                for (int i = 6144; i < 8192; ++i)
                    changed = std::max(changed, std::abs(signal[i] - sample(i - delay, tones[test])));
                if ((band == test && changed < .01f) || (band != test && changed > .0001f))
                {
                    std::fprintf(stderr, "%d bands, circuit %d, tone %d, error %.8f\n", n, band, test, changed);
                    return 5;
                }
            }
            set(effect, id, 0);
        }
    }
    set(effect, "type-1", 1);
    effect.reset();
    const auto swept = render(effect, 4, false, false, 49152, true);
    float largest = 0;
    for (size_t i = 2048; i < swept.size(); ++i)
        largest = std::max(largest, std::abs(swept[i] - swept[i - 1]));
    std::printf("PL-030 peak adjacent difference during edge moves %.6f\n", largest);
    if (largest > .06f) return 6;
    effect.setStateInformation(initial.getData(), static_cast<int>(initial.getSize()));
    effect.reset();
    const auto live = render(effect, 0, true);
    effect.reset();
    effect.setNonRealtime(true);
    if (render(effect, 0) != live) return 7;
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
        std::printf("PL-028/030 regression result %d\n", status);
        return status;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "PL-028/030 %s\n", e.what());
        return 99;
    }
}
