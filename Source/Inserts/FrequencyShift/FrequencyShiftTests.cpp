#include "../DeviceEditorChecks.h"
#include "FrequencyShift.h"
#include <cstdio>
#include <stdexcept>

namespace
{
using Effect = studio::FrequencyShift;
using Audio = juce::AudioBuffer<float>;

void check(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

std::unique_ptr<Effect> makePlugin()
{
    std::unique_ptr<juce::AudioProcessor> plugin(createPluginFilter());
    auto* effect = dynamic_cast<Effect*>(plugin.get());
    check(effect != nullptr, "VST3 entry point");
    plugin.release();
    return std::unique_ptr<Effect>(effect);
}

juce::AudioParameterFloat& control(Effect& fx, int index)
{
    return dynamic_cast<juce::AudioParameterFloat&>(*fx.getParameters()[index]);
}

Audio pair(int frames, float l, float r)
{
    Audio audio(2, frames);
    for (int i = 0; i < frames; ++i)
    {
        audio.setSample(0, i, l);
        audio.setSample(1, i, r);
    }
    return audio;
}

Audio signal(int frames, double rate)
{
    Audio audio(2, frames);
    for (int i = 0; i < frames; ++i)
    {
        const double t = juce::MathConstants<double>::twoPi * i / rate;
        const float input = static_cast<float>(.3 * std::sin(400 * t) + .2 * std::cos(800 * t));
        audio.setSample(0, i, input);
        audio.setSample(1, i, -input);
    }
    return audio;
}

// Coherent 100 ms measurement after the FIR has filled.
double amplitude(const Audio& audio, double rate, int start, double hz)
{
    double real = 0, imaginary = 0;
    const int frames = audio.getNumSamples() - start;
    for (int i = 0; i < frames; ++i)
    {
        const double angle = juce::MathConstants<double>::twoPi * hz * i / rate;
        real += audio.getSample(0, i + start) * std::cos(angle);
        imaginary += audio.getSample(0, i + start) * std::sin(angle);
    }
    return 2 * std::hypot(real, imaginary) / frames;
}

void process(Effect& fx, Audio& audio, int block = 512, bool bypass = false)
{
    juce::MidiBuffer midi;
    for (int offset = 0; offset < audio.getNumSamples(); offset += block)
    {
        Audio chunk(audio.getArrayOfWritePointers(), 2, offset, std::min(block, audio.getNumSamples() - offset));
        if (bypass) fx.processBlockBypassed(chunk, midi);
        else fx.processBlock(chunk, midi);
    }
}

void checkEqual(const Audio& a, const Audio& b, const char* message)
{
    for (int channel = 0; channel < 2; ++channel)
        check(std::equal(a.getReadPointer(channel), a.getReadPointer(channel) + a.getNumSamples(),
                         b.getReadPointer(channel)), message);
}

void checkSpectrum(Effect& fx, double rate, float hz)
{
    control(fx, 0) = hz;
    fx.reset();
    const int start = 2 * fx.getLatencySamples();
    auto live = signal(start + juce::roundToInt(rate * .1), rate);
    auto offline = live;
    process(fx, live);
    for (const double input : {400., 800.})
    {
        const double wanted = amplitude(live, rate, start, input + hz);
        const double image = amplitude(live, rate, start, input - hz);
        const double carrier = amplitude(live, rate, start, input);
        check(std::abs(wanted - (input == 400 ? .3 : .2)) < .0005, "wrong frequency or level");
        const auto dbc = [wanted](double x) { return 20 * std::log10(std::max(x / wanted, 1.e-12)); };
        std::printf("%.0f Hz rate, %.0f -> %.0f Hz, image %.1f dBc, unshifted %.1f dBc\n",
                    rate, input, input + hz, dbc(image), dbc(carrier));
        check(dbc(image) < -75 && dbc(carrier) < -90, "unwanted sideband or carrier");
    }
    for (int i = 0; i < live.getNumSamples(); ++i)
        check(live.getSample(0, i) == -live.getSample(1, i), "stereo phase coherence");

    juce::MemoryBlock state;
    fx.getStateInformation(state);
    auto clone = makePlugin();
    clone->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    clone->prepareToPlay(rate, 512);
    clone->setNonRealtime(true);
    process(*clone, offline, 37);
    checkEqual(live, offline, "offline, state or block size mismatch");
}

void checkDsp(double rate)
{
    auto fx = makePlugin();
    fx->prepareToPlay(rate, 512);
    check(fx->getParameters().size() == 3 && control(*fx, 0).paramID == "shift" &&
          control(*fx, 1).paramID == "fine" && control(*fx, 2).paramID == "mix", "parameter IDs");
    const int delay = fx->getLatencySamples();
    check(std::abs(delay - .01 * rate) <= 1 && fx->getTailLengthSeconds() >= delay / rate, "reported delay");
    juce::MemoryBlock initial;
    fx->getStateInformation(initial);
    checkSpectrum(*fx, rate, 50);
    checkSpectrum(*fx, rate, -50);

    const auto dry = signal(3 * delay, rate);
    for (int mode = 0; mode < 3; ++mode)
    {
        control(*fx, 0) = mode == 1 ? 0.f : 50.f;
        control(*fx, 2) = mode == 2 ? 0.f : 100.f;
        fx->reset();
        auto audio = dry;
        process(*fx, audio, 127, mode == 0);
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < audio.getNumSamples(); ++i)
                check(audio.getSample(side, i) == (i < delay ? 0.f : dry.getSample(side, i - delay)),
                      "bypass, zero offset or dry mix misaligned");
    }

    fx->setStateInformation(initial.getData(), static_cast<int>(initial.getSize()));
    check(control(*fx, 0).get() == 50 && control(*fx, 2).get() == 100, "restore initial state");
    fx->reset();
    auto settled = pair(3 * delay, .25f, 0.f);
    process(*fx, settled);
    float previous = settled.getSample(0, settled.getNumSamples() - 1);
    for (const float target : {-50.f, 0.f})
    {
        control(*fx, 0) = target;
        auto automated = pair(3 * delay, .25f, 0.f);
        process(*fx, automated, 67);
        for (int i = 0; i < automated.getNumSamples(); ++i)
        {
            const auto current = automated.getSample(0, i);
            check(std::abs(current - previous) < .005f && automated.getSample(1, i) == 0, "automation click or crosstalk");
            previous = current;
        }
    }
    check(previous == .25f, "zero must clear phase rotation");
    control(*fx, 1) = .35f;
    auto silent = pair(4 * delay, 0.f, 0.f);
    process(*fx, silent);
    check(silent.getMagnitude(2 * delay, 2 * delay) == 0, "residual output after tail");
}

template<class T>
T* find(juce::Component& parent, const juce::String& id)
{
    for (auto* child : parent.getChildren())
    {
        if (child->getComponentID() == id) return dynamic_cast<T*>(child);
        if (auto* match = find<T>(*child, id)) return match;
    }
    return nullptr;
}

void checkEditor(const char* png)
{
    auto fx = makePlugin();
    fx->prepareToPlay(48000, 512);
    auto audio = signal(8192, 48000);
    process(*fx, audio);
    std::unique_ptr<juce::AudioProcessorEditor> editor(fx->createEditor());
    check(editor && find<juce::Button>(*editor, "plugin-about"), "stock editor");
    auto* meter = find<studio::PluginGraph>(*editor, "frequency-shift-map");
    check(meter && meter->getWidth() >= 480 && meter->getHeight() >= 164, "meter bounds");
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds());
    check(image.isValid(), "editor snapshot");
    if (png)
    {
        auto stream = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(png)).createOutputStream();
        check(stream && stream->setPosition(0) && stream->truncate().wasOk() &&
              juce::PNGImageFormat().writeImageToStream(image, *stream), "writing editor preview");
    }
    const auto click = [&](const char* id) {
        auto* button = find<juce::Button>(*editor, id);
        check(button && button->isVisible() && button->onClick, id);
        button->onClick();
    };
    click("effect-factory-presets");
    auto* search = find<juce::TextEditor>(*editor, "effect-presets-search");
    auto* list = find<juce::ListBox>(*editor, "effect-presets-results");
    check(search && list && list->getListBoxModel() && list->getListBoxModel()->getNumRows() == 8, "factory library");
    search->setText("Drop Fifty", false);
    search->onTextChange();
    check(list->getListBoxModel()->getNumRows() == 1, "factory preset search");
    list->selectRow(0);
    const auto shifted = [&](double hz) {
        auto block = signal(5760, 48000);
        fx->reset();
        process(*fx, block);
        return amplitude(block, 48000, 960, hz) > .29;
    };
    check(shifted(350) && control(*fx, 0).get() == 50, "preview must not change host state");
    fx->setNonRealtime(true);
    check(shifted(450), "offline render must ignore preview");
    fx->setNonRealtime(false);
    click("effect-presets-cancel");
    check(shifted(450) && control(*fx, 0).get() == 50, "cancel preview");
    list->deselectAllRows();
    list->selectRow(0);
    click("effect-presets-use");
    check(shifted(350) && control(*fx, 0).get() == -50, "commit preview");
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (!studio::deviceChecks::verifyEditor(argc > 1 ? argv[1] : nullptr)) return 98;
    try
    {
        for (const double rate : {44100., 48000., 96000., 192000.}) checkDsp(rate);
        checkEditor(argc > 1 ? argv[1] : nullptr);
        std::puts("PL-058 Frequency Shift spectrum, latency, state, automation, presets and editor passed.");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "PL-058: %s\n", e.what());
        return 1;
    }
}
