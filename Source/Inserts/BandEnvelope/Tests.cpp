#include "../DeviceEditorChecks.h"
#include "BandEnvelope.h"
#include <cstdio>
#include <stdexcept>

namespace
{
using Effect = studio::BandEnvelope;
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

juce::RangedAudioParameter& parameter(Effect& fx, const juce::String& id)
{
    for (auto* p : fx.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged && ranged->paramID == id)
            return *ranged;
    throw std::runtime_error(id.toStdString());
}

void set(Effect& fx, const juce::String& id, float value)
{
    auto& p = parameter(fx, id);
    p.setValueNotifyingHost(p.convertTo0to1(value));
}

juce::MemoryBlock state(Effect& fx)
{
    juce::MemoryBlock result;
    fx.getStateInformation(result);
    return result;
}

Audio signal(int frames)
{
    Audio audio(2, frames);
    for (int i = 0; i < frames; ++i)
    {
        const double t = juce::MathConstants<double>::twoPi * i / 1024;
        const float pulse = i % 3300 < 1700 ? 1.f : .1f;
        audio.setSample(0, i, pulse * static_cast<float>(.2 * std::sin(2 * t) + .15 * std::sin(13 * t) +
                                                        .1 * std::cos(52 * t) + .1 * std::cos(185 * t)));
        audio.setSample(1, i, pulse * static_cast<float>(.1 * std::sin(2 * t) + .2 * std::cos(13 * t) -
                                                        .15 * std::cos(52 * t) + .2 * std::sin(185 * t)));
    }
    return audio;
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

Audio render(Effect& fx, const Audio& source, int block = 512, bool bypass = false)
{
    fx.reset();
    auto copy = source;
    process(fx, copy, block, bypass);
    return copy;
}

double energy(const Audio& audio)
{
    double sum = 0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const double value = audio.getSample(ch, i);
            sum += value * value;
        }
    return sum;
}

void solo(Effect& fx, int mask)
{
    for (int i = 0; i < 4; ++i)
        set(fx, "solo-" + juce::String(i + 1), (mask & (1 << i)) ? 1.f : 0.f);
}

void checkNeutral(double rate)
{
    auto fx = makePlugin();
    fx->prepareToPlay(rate, 512);
    constexpr int latency = studio::bandTools::Crossover::latency;
    check(fx->getLatencySamples() == latency && fx->getParameters().size() == 35, "latency or parameter count");
    auto input = signal(7211);
    const auto neutral = render(*fx, input, 31);
    set(*fx, "attack-2", 15.f);
    set(*fx, "output-4", -8.f);
    solo(*fx, 4);
    const auto bypass = render(*fx, input, 257, true);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < input.getNumSamples(); ++i)
        {
            const float expected = i < latency ? 0.f : input.getSample(ch, i - latency);
            check(neutral.getSample(ch, i) == expected && bypass.getSample(ch, i) == expected,
                  "neutral or bypass reconstruction");
        }
    Audio silence(2, latency * 4);
    silence.clear();
    process(*fx, silence);
    check(silence.getMagnitude(2 * latency, 2 * latency) == 0.f, "non-silent tail");
}

void checkAttack()
{
    auto fx = makePlugin();
    fx->prepareToPlay(48000, 512);
    Audio impulse(2, 4096);
    impulse.clear();
    impulse.setSample(0, 1500, .8f);
    impulse.setSample(1, 1500, -.4f);
    std::array<Audio, 4> reference;
    for (int i = 0; i < 4; ++i)
    {
        solo(*fx, 1 << i);
        reference[i] = render(*fx, impulse);
    }
    for (int i = 0; i < 4; ++i)
    {
        const auto n = juce::String(i + 1);
        const double idle = energy(reference[i]);
        check(idle > 0, "missing band");
        solo(*fx, 1 << i);
        set(*fx, "attack-" + n, 12);
        set(*fx, "threshold-" + n, -84);
        set(*fx, "sensitivity-" + n, 0);
        checkEqual(reference[i], render(*fx, impulse), "zero sensitivity changed attack");
        set(*fx, "sensitivity-" + n, 20);
        const double gentle = energy(render(*fx, impulse));
        set(*fx, "sensitivity-" + n, 90);
        const double strong = energy(render(*fx, impulse));
        std::printf("Band %d impulse energy: %.2f / %.2f dB at 20 / 90 %% sensitivity\n",
                    i + 1, 10 * std::log10(gentle / idle), 10 * std::log10(strong / idle));
        check(gentle > idle * 1.01 && strong > gentle * 1.01, "attack or sensitivity ineffective");
        set(*fx, "threshold-" + n, 0);
        checkEqual(reference[i], render(*fx, impulse), "threshold failed to suppress shaping");
        set(*fx, "threshold-" + n, -84);
        for (int j = 0; j < 4; ++j)
            if (i != j)
            {
                solo(*fx, 1 << j);
                checkEqual(reference[j], render(*fx, impulse), "inactive band energy changed");
            }
        set(*fx, "attack-" + n, 0);
    }
}

void checkEnvelopes()
{
    auto fx = makePlugin();
    fx->prepareToPlay(48000, 512);
    const auto input = signal(15017);
    solo(*fx, 2);
    const double base = energy(render(*fx, input));
    set(*fx, "output-2", -6.f);
    const double trimmed = energy(render(*fx, input));
    check(std::abs(10 * std::log10(trimmed / base) + 6) < .001, "band output");
    set(*fx, "sustain-2", 12);
    set(*fx, "time-2", 3);
    const double early = energy(render(*fx, input));
    set(*fx, "time-2", 100);
    const double late = energy(render(*fx, input));
    check(early > late * 1.05 && late > trimmed, "sustain or attack time");
    set(*fx, "recovery-2", 20);
    const double release = energy(render(*fx, input));
    check(std::abs(release - late) > late * .01, "recovery control");

    solo(*fx, 0);
    set(*fx, "attack-1", 6);
    set(*fx, "sustain-3", -5);
    set(*fx, "attack-4", -9);
    set(*fx, "split-2", 875);
    const auto full = render(*fx, input);
    Audio sum(2, input.getNumSamples());
    sum.clear();
    for (int i = 0; i < 4; ++i)
    {
        solo(*fx, 1 << i);
        const auto isolated = render(*fx, input, 173);
        for (int ch = 0; ch < 2; ++ch) sum.addFrom(ch, 0, isolated, ch, 0, input.getNumSamples());
    }
    float error = 0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < full.getNumSamples(); ++i)
            error = std::max(error, std::abs(sum.getSample(ch, i) - full.getSample(ch, i)));
    std::printf("Processed solo sum peak error %.9g\n", error);
    check(error < 1.e-6f, "solo reconstruction");
    solo(*fx, 5);
    const auto saved = state(*fx);
    auto clone = makePlugin();
    clone->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    clone->setNonRealtime(true);
    clone->prepareToPlay(48000, 512);
    check(saved == state(*clone), "state round trip");
    checkEqual(render(*fx, input), render(*clone, input, 103), "offline recall and block stability");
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
    const auto audio = signal(17192);
    const auto baseline = render(*fx, audio);
    std::unique_ptr<juce::AudioProcessorEditor> editor(fx->createEditor());
    check(editor && find<juce::Button>(*editor, "plugin-about"), "stock editor");
    auto* meter = find<juce::Component>(*editor, "band-envelope-panel");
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
    const auto original = state(*fx);
    for (int i = 1; i <= 4; ++i)
    {
        const auto n = juce::String(i);
        auto* button = find<juce::Button>(*editor, "solo-" + n);
        auto* output = find<juce::Slider>(*editor, "output-" + n);
        check(button && button->isVisible() && output && output->getHeight() >= 20, "band controls");
    }
    auto* listen = find<juce::Button>(*editor, "solo-3");
    listen->setToggleState(true, juce::sendNotificationSync);
    check(state(*fx) == original && energy(render(*fx, audio)) < energy(baseline) * .6, "solo audition");
    click("effect-presets-cancel");
    checkEqual(baseline, render(*fx, audio), "cancel solo audition");
    click("effect-factory-presets");
    auto* search = find<juce::TextEditor>(*editor, "effect-presets-search");
    auto* list = find<juce::ListBox>(*editor, "effect-presets-results");
    check(search && list && list->getListBoxModel() && list->getListBoxModel()->getNumRows() == 10, "factory library");
    search->setText("Kick Front", false);
    search->onTextChange();
    check(list->getListBoxModel()->getNumRows() == 1, "factory preset search");
    list->selectRow(0);
    const auto preview = render(*fx, audio);
    check(state(*fx) == original && energy(preview) > energy(baseline) * 1.01, "preset audition");
    fx->setNonRealtime(true);
    checkEqual(baseline, render(*fx, audio), "export audition leak");
    fx->setNonRealtime(false);
    click("effect-presets-cancel");
    checkEqual(baseline, render(*fx, audio), "preset cancel");
    list->deselectAllRows();
    list->selectRow(0);
    click("effect-presets-use");
    check(parameter(*fx, "attack-1").getValue() > .5f, "preset commit");
    checkEqual(preview, render(*fx, audio), "committed preset changed the sound");
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (!studio::deviceChecks::verifyEditor(argc > 1 ? argv[1] : nullptr)) return 98;
    try
    {
        for (const double rate : {44100., 48000., 96000., 192000.}) checkNeutral(rate);
        checkAttack();
        checkEnvelopes();
        checkEditor(argc > 1 ? argv[1] : nullptr);
        std::puts("PL-029/031 Band Envelope impulse, timing, isolation, solo sum, state, presets and editor passed.");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "PL-029/031: %s\n", e.what());
        return 1;
    }
}
