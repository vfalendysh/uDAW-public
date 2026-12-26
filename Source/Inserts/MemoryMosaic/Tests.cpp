#include "../CreativeEditorChecks.h"
#include "../DeviceEditorChecks.h"
#include "MemoryMosaicPresets.h"
#include <cstdio>
#include <stdexcept>

namespace
{
using Effect = studio::MemoryMosaic;
using Audio = juce::AudioBuffer<float>;

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

std::unique_ptr<Effect> plugin(double rate, int channels = 2)
{
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    auto* effect = dynamic_cast<Effect*>(processor.get());
    require(effect != nullptr, "Create Memory Mosaic through VST3 factory");
    const auto layout = channels == 2 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::mono();
    require(effect->setBusesLayout({{layout}, {layout}}), "Select audio bus layout");
    effect->setRateAndBufferSizeDetails(rate, 512);
    effect->prepareToPlay(rate, 512);
    processor.release();
    return std::unique_ptr<Effect>(effect);
}

void set(Effect& effect, Effect::Control id, float value)
{
    auto& param = effect.control(id);
    param.setValueNotifyingHost(param.convertTo0to1(value));
}

Audio phrase(double rate, double seconds, int channels = 2)
{
    Audio audio(channels, juce::roundToInt(rate * seconds));
    constexpr std::array roots {96.f, 174.f, 292.f, 523.f, 1290.f, 3320.f, 233.f, 138.f};
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        const auto time = i / rate;
        const auto step = static_cast<std::size_t>(time / .22);
        const auto progress = time - step * .22;
        const auto env = static_cast<float>(std::min(1.0, progress * 117.) * std::min(1.0, (.22 - progress) * 85.));
        const auto root = roots[step % roots.size()];
        const auto phase = juce::MathConstants<double>::twoPi * root * time;
        const auto lead = static_cast<float>(std::sin(phase));
        const auto chord = static_cast<float>(.25 * std::sin(phase * 1.4983) + .13 * std::cos(phase * 1.2599));
        audio.setSample(0, i, env * (.16f * lead + .095f * chord));
        if (channels == 2) audio.setSample(1, i, env * (.10f * lead - .12f * chord));
    }
    return audio;
}

void process(Effect& effect, Audio& audio, int blockSize = 169, bool bypass = false)
{
    juce::MidiBuffer midi;
    for (int i = 0; i < audio.getNumSamples(); i += blockSize)
    {
        Audio segment(audio.getArrayOfWritePointers(), audio.getNumChannels(), i, std::min(blockSize, audio.getNumSamples() - i));
        if (bypass) effect.processBlockBypassed(segment, midi);
        else effect.processBlock(segment, midi);
    }
}

float difference(const Audio& a, const Audio& b, int first = 0, int last = -1)
{
    last = last < 0 ? a.getNumSamples() : last;
    float peak = 0;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        for (int i = first; i < last; ++i)
        {
            const float value = a.getSample(ch, i);
            require(std::isfinite(value) && std::abs(value) < 8.f, "Finite and bounded output");
            peak = std::max(peak, std::abs(value - b.getSample(ch, i)));
        }
    return peak;
}

void checkDsp(double rate, int channels)
{
    auto memory = plugin(rate, channels);
    const auto dry = phrase(rate, 2.6, channels);
    auto wet = dry;
    process(*memory, wet);
    require(difference(wet, dry, 0, juce::roundToInt(rate * .14)) == 0.f, "Warmup must preserve input unshifted");
    require(difference(wet, dry, juce::roundToInt(rate * .43), juce::roundToInt(rate * .9)) > .025f,
            "Reconstruction did not become audible in the first second");
    const auto image = memory->visualState();
    require(image.captured >= 10 && image.matchedGeneration > 0 &&
            image.confidence > 0 && image.confidence <= 1.f, "Live capture and match metadata");
    float warm = 1, bright = 0;
    for (const auto& tile : image.tiles)
    {
        if (tile.generation == 0) continue;
        warm = std::min(warm, tile.descriptor.brightness);
        bright = std::max(bright, tile.descriptor.brightness);
    }
    require(bright - warm > .20f, "Descriptors did not reflect timbre differences");

    juce::MemoryBlock state;
    memory->getStateInformation(state);
    auto clone = plugin(rate, channels);
    clone->setNonRealtime(true);
    clone->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    auto offline = dry;
    process(*clone, offline, 511);
    require(difference(offline, wet) < .000002f, "Recall, playback and offline block partitioning disagree");

    Audio tail(channels, juce::roundToInt(rate * 2.2));
    tail.clear();
    process(*memory, tail);
    require(tail.getMagnitude(0, juce::roundToInt(rate * .33)) > .0005f, "Missing afterimage");
    require(tail.getMagnitude(juce::roundToInt(rate * 1.8), juce::roundToInt(rate * .25)) < .000002f,
            "Tail continued after the declared decay");
    memory->reset();
    tail.clear();
    process(*memory, tail, 511);
    require(tail.getMagnitude(0, tail.getNumSamples()) == 0.f && memory->visualState().captured == 0,
            "Reset with silence must not produce audio or tiles");

    set(*memory, Effect::similarity, 5);
    set(*memory, Effect::variety, 76);
    memory->reset();
    auto different = dry;
    process(*memory, different);
    require(difference(wet, different) > .035f, "Matching policy did not change the rendered sound");

    auto bypassed = dry;
    process(*memory, bypassed, 127, true);
    require(difference(dry, bypassed) == 0.f, "Host bypass changed samples");
    set(*memory, Effect::mix, 0);
    set(*memory, Effect::output, 12);
    memory->reset();
    auto clean = dry;
    process(*memory, clean);
    require(difference(clean, dry) == 0.f, "Zero mix or wet gain changed the dry path");
}

void writeImage(juce::AudioProcessorEditor& editor, const juce::File& path)
{
    auto stream = path.createOutputStream();
    require(stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), *stream),
            "Write mosaic preview");
}

void checkVisual(const char* filename)
{
    auto memory = plugin(48000);
    std::unique_ptr<juce::AudioProcessorEditor> editor(memory->createEditor());
    require(editor != nullptr, "Create native mosaic editor");
    editor->setVisible(true);
    const auto file = filename ? juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(filename))
                               : juce::File{};
    if (filename) writeImage(*editor, file);
    const auto resting = editor->createComponentSnapshot(editor->getLocalBounds());
    auto sound = phrase(48000, 12.8);
    process(*memory, sound, 512);
    if (filename) writeImage(*editor, file.getSiblingFile("MemoryMosaic-live.png"));
    const auto live = editor->createComponentSnapshot(editor->getLocalBounds());
    require(resting.isValid() && live.isValid() &&
            studio::deviceChecks::differentPixels(resting, live) > 9000, "Mosaic did not redraw captured tiles");
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto* image = argc > 1 ? argv[1] : nullptr;
    if (!studio::deviceChecks::verifyEditor(image)) return 98;
    try
    {
        checkDsp(32000, 1);
        checkDsp(44100, 2);
        checkDsp(96000, 2);
        checkVisual(image);
        studio::verifyCreativeEditor<Effect>(studio::memoryMosaic::factory);
        std::puts("Memory Mosaic capture, timbral matching, bounded tail, state, native editor and presets passed.");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "Memory Mosaic: %s\n", error.what());
        return 1;
    }
}
