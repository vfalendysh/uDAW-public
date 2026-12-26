#include "../CreativeEditorChecks.h"
#include "../DeviceEditorChecks.h"
#include "PrismChoirPresets.h"
#include "PrismChoirVisual.h"
#include <cstdio>
#include <stdexcept>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
using Choir = studio::PrismChoir;
using Audio = juce::AudioBuffer<float>;
constexpr std::array chord {164.814, 195.998, 246.942};
constexpr std::array pitchClasses {4, 7, 11};

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

struct Host
{
    std::unique_ptr<juce::AudioProcessor> processor {createPluginFilter()};
    Choir& choir {dynamic_cast<Choir&>(*processor)};
    juce::MidiBuffer midi;
    int rate;

    explicit Host(int sampleRate = 48000, bool mono = false) : rate(sampleRate)
    {
        const auto set = mono ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        require(choir.setBusesLayout({{set}, {set}}), "Prism Choir bus setup failed");
        choir.setRateAndBufferSizeDetails(sampleRate, 293);
        choir.prepareToPlay(sampleRate, 293);
        require(choir.getLatencySamples() == 0, "Prism Choir delayed the dry signal");
    }

    void set(size_t field, float value)
    {
        auto& parameter = choir.control(field);
        parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
    }

    float get(size_t field)
    {
        auto& parameter = choir.control(field);
        return parameter.convertFrom0to1(parameter.getValue());
    }

    Audio input(int frames, int channels = 2, bool antiphase = false) const
    {
        Audio signal(channels, frames);
        for (int i = 0; i < frames; ++i)
        {
            double left = 0, right = 0;
            for (size_t j = 0; j < chord.size(); ++j)
            {
                const auto phase = juce::MathConstants<double>::twoPi * chord[j] * i / rate;
                const auto tone = .11 * std::sin(phase + .73 * static_cast<double>(j)) + .022 * std::sin(2 * phase);
                left += tone;
                right += antiphase ? -tone : tone * (1. - .13 * static_cast<double>(j));
            }
            signal.setSample(0, i, static_cast<float>(left));
            if (channels == 2) signal.setSample(1, i, static_cast<float>(right));
        }
        return signal;
    }

    void play(Audio& audio, int block = 293, bool bypass = false)
    {
        for (int i = 0; i < audio.getNumSamples(); i += block)
        {
            Audio slice(audio.getArrayOfWritePointers(), audio.getNumChannels(), i, std::min(block, audio.getNumSamples() - i));
            if (bypass) choir.processBlockBypassed(slice, midi);
            else choir.processBlock(slice, midi);
        }
    }
};

float difference(const Audio& first, const Audio& second)
{
    float peak = 0;
    for (int channel = 0; channel < first.getNumChannels(); ++channel)
        for (int i = 0; i < first.getNumSamples(); ++i)
            peak = std::max(peak, std::abs(first.getSample(channel, i) - second.getSample(channel, i)));
    return peak;
}

void checkTracking()
{
    for (const auto rate : {44100, 48000, 96000})
    {
        const auto mono = rate == 96000;
        Host host(rate, mono);
        auto signal = host.input(rate, mono ? 1 : 2, rate == 44100);
        auto output = signal;
        host.play(output);
        const auto scene = host.choir.scene();
        for (size_t i = 0; i < chord.size(); ++i)
        {
            bool tracked = false;
            for (const auto& voice : scene.voices)
                tracked |= std::abs(voice.frequency - chord[i]) < 4.f && voice.level > .012f;
            require(tracked, "A chord fundamental did not acquire a singing voice");
            require(scene.chroma[static_cast<size_t>(pitchClasses[i])] > .05f, "A chord tone did not populate chroma");
        }
        require(output.getRMSLevel(0, rate / 2, rate / 2) > .008f && difference(output, signal) > .03f,
                "The default patch did not resynthesize the chord");
        for (int channel = 0; channel < output.getNumChannels(); ++channel)
            for (int i = 0; i < output.getNumSamples(); ++i)
                require(std::isfinite(output.getSample(channel, i)), "Prism Choir output was not finite");
    }
    std::puts("Prism Choir acquired a three-note chord at 44.1, 48 and 96 kHz, including antiphase stereo and mono.");
}

void checkNonFiniteInput()
{
    Host reference, damaged;
    auto clean = reference.input(reference.rate);
    auto invalid = clean;
    constexpr std::array positions {14000, 14019, 15231};
    const std::array bad {std::numeric_limits<float>::quiet_NaN(),
                          std::numeric_limits<float>::infinity(),
                          -std::numeric_limits<float>::infinity()};
    for (size_t i = 0; i < positions.size(); ++i)
    {
        const int channel = static_cast<int>(i % 2);
        clean.setSample(channel, positions[i], 0.f);
        invalid.setSample(channel, positions[i], bad[i]);
    }
    reference.play(clean);
    damaged.play(invalid);
    for (int channel = 0; channel < invalid.getNumChannels(); ++channel)
        for (int i = 0; i < invalid.getNumSamples(); ++i)
            require(std::isfinite(invalid.getSample(channel, i))
                    && invalid.getSample(channel, i) == clean.getSample(channel, i),
                    "Non-finite input contaminated Prism Choir audio or detector history");
    require(damaged.choir.scene().presence > .01f, "Prism Choir failed to track after invalid input");
}


void checkRealtime()
{
    Host host, alternate;
    auto dry = host.input(20000);
    auto a = dry, b = dry;
    host.play(a, 127);
    alternate.play(b, 349);
    require(difference(a, b) < 1e-6f, "Prism Choir changed across audio block lengths");
    host.choir.reset();
    host.set(Choir::mix, 0.f);
    a = dry;
    host.play(a);
    require(difference(a, dry) == 0.f, "Zero Mix did not pass dry samples unchanged");
    a = dry;
    host.play(a, 139, true);
    require(difference(a, dry) == 0.f, "Host bypass did not pass dry samples unchanged");

    Host boosted;
    boosted.set(Choir::output, 6.f);
    host.set(Choir::mix, 100.f);
    host.set(Choir::sustain, 100.f);
    boosted.set(Choir::sustain, 100.f);
    host.choir.reset();
    a = dry;
    b = dry;
    host.play(a);
    boosted.play(b);
    Audio tail(2, 3 * host.rate), louder(2, host.rate / 2);
    tail.clear();
    louder.clear();
    host.play(tail);
    boosted.play(louder);
    const auto reference = tail.getRMSLevel(0, 4000, 12000);
    const auto extra = louder.getRMSLevel(0, 4000, 12000);
    require(reference > .0005f && std::abs(extra / reference - juce::Decibels::decibelsToGain(6.f)) < .002f,
            "Output gain did not scale the wet tail");
    require(tail.getMagnitude(135000, 9000) < 1e-5f, "Prism Choir exceeded its declared tail");
    host.choir.reset();
    tail.clear();
    host.play(tail);
    require(tail.getMagnitude(0, tail.getNumSamples()) == 0.f && host.choir.scene().presence == 0.f,
            "Silence or reset generated phantom voices");
    std::puts("Prism Choir passed block invariance, dry unity, bypass, wet gain, bounded tails and silence.");
}

void checkBank()
{
    const auto& bank = studio::prismChoir::factory;
    require(bank.size() >= 24 && bank.front().values == Choir::defaults, "Factory bank or default patch mismatch");
    for (size_t i = 0; i < bank.size(); ++i)
    {
        for (size_t j = 0; j < i; ++j)
            require(bank[i].values != bank[j].values, "Factory presets share an identical sound");
        Host host;
        for (size_t field = 0; field < Choir::controlCount; ++field) host.set(field, bank[i].values[field]);
        require(host.choir.normalized(bank[i].values) == [&] {
            Choir::Sound values {};
            for (size_t j = 0; j < values.size(); ++j) values[j] = host.choir.control(j).getValue();
            return values;
        }(), "Factory parameter could not be represented");
        auto output = host.input(18000);
        host.play(output);
        const auto peak = output.getMagnitude(9000, 9000);
        require(std::isfinite(peak) && peak > .003f && peak < 3.f, "Factory patch was silent or excessive");
    }
    std::printf("Prism Choir verified %zu musical factory patches.\n", bank.size());
}

juce::Component* find(juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id) return &root;
    for (auto* child : root.getChildren())
        if (auto* result = find(*child, id)) return result;
    return nullptr;
}

void save(juce::AudioProcessorEditor& editor, const juce::File& file)
{
    juce::MemoryOutputStream png;
    require(juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), png)
            && file.replaceWithData(png.getData(), png.getDataSize()), "Could not write Prism Choir image");
}

void checkVisual(const char* screenshot)
{
    Host host;
    std::unique_ptr<juce::AudioProcessorEditor> editor(host.choir.createEditor());
    require(editor != nullptr, "Prism Choir editor did not open");
    editor->setVisible(true);
    auto* visual = dynamic_cast<studio::PrismChoirVisual*>(find(*editor, "creative-visual"));
    auto* vowel = dynamic_cast<juce::Slider*>(find(*editor, "vowel-dial"));
    auto* bloom = dynamic_cast<juce::Slider*>(find(*editor, "bloom-dial"));
    require(visual && vowel && bloom && visual->getTitle().isNotEmpty(), "Pitch field or its mapped dials are missing");
    const auto file = screenshot ? juce::File::getCurrentWorkingDirectory().getChildFile(screenshot) : juce::File{};
    if (screenshot) save(*editor, file);
    const auto live = host.input(48000);
    auto signal = live;
    host.play(signal);
    juce::Thread::sleep(75);
    juce::Timer::callPendingTimersSynchronously();
    if (screenshot) save(*editor, file.getSiblingFile(file.getFileNameWithoutExtension() + "-live.png"));

    const auto point = juce::Point<float>{visual->getWidth() * .84f, visual->getHeight() * .25f};
    const auto time = juce::Time::getCurrentTime();
    visual->mouseDown({juce::Desktop::getInstance().getMainMouseSource(), point,
        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0, visual, visual,
        time, point, time, 1, false});
    require(vowel->getValue() > 80.f && bloom->getValue() > 65.f
            && std::abs(host.get(Choir::vowel) - Choir::defaults[Choir::vowel]) < .001f
            && std::abs(host.get(Choir::bloom) - Choir::defaults[Choir::bloom]) < .001f,
            "One XY interaction did not update both draft controls");
    std::puts("Prism Choir verified the live visual and draft-only XY control.");
}
}

int main(int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto* screenshot = argc > 1 ? argv[1] : nullptr;
    try
    {
        require(studio::deviceChecks::verifyEditor(screenshot), "Shared Prism Choir editor rules failed");
        studio::verifyCreativeEditor<Choir>(studio::prismChoir::factory);
        checkTracking();
        checkNonFiniteInput();
        checkRealtime();
        checkBank();
        checkVisual(screenshot);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "Prism Choir test: %s\n", error.what());
        return 1;
    }
}
