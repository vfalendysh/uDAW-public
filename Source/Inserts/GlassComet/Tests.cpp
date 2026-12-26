#include "GlassCometPresets.h"
#include "../CreativeEditorChecks.h"
#include "../DeviceEditorChecks.h"
#include <cstdio>

namespace
{
using Comet = studio::GlassComet;

void require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

void set(Comet& effect, Comet::Control id, float value)
{
    auto& p = effect.control(id);
    p.setValueNotifyingHost(p.convertTo0to1(value));
}

juce::AudioBuffer<float> impulse(Comet& effect, int length, int block)
{
    effect.reset();
    juce::AudioBuffer<float> result(2, length);
    result.clear();
    result.setSample(0, 0, .9f);
    juce::MidiBuffer midi;
    for (int start = 0; start < length; start += block)
    {
        juce::AudioBuffer<float> view(result.getArrayOfWritePointers(), 2, start, std::min(block, length - start));
        effect.processBlock(view, midi);
    }
    return result;
}

void verifyDelay()
{
    Comet effect;
    effect.setRateAndBufferSizeDetails(48000, 1024);
    effect.prepareToPlay(48000, 1024);
    set(effect, Comet::time, 200);
    set(effect, Comet::fracture, 100);
    set(effect, Comet::feedback, 65);
    set(effect, Comet::drift, 0);
    set(effect, Comet::mix, 100);
    const auto first = impulse(effect, 54000, 127);
    const auto second = impulse(effect, 54000, 1024);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < first.getNumSamples(); ++i)
            require(std::isfinite(first.getSample(c, i)) && first.getSample(c, i) == second.getSample(c, i),
                    "Block partition changed the impulse response");
    require(first.getMagnitude(0, 5000) == 0, "Full wet leaked the dry transient");
    for (size_t b = 0; b < 3; ++b)
    {
        const auto onset = static_cast<int>(9600.f * Comet::ratio(b, 1.f));
        require(first.getMagnitude(0, onset - 1, 16) > .02f, "A spectral echo did not arrive");
    }
    require(first.getMagnitude(1, 18000, 34000) > .01f, "Cross feedback did not reach the other channel");

    juce::MemoryBlock state;
    effect.getStateInformation(state);
    Comet recalled;
    recalled.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    juce::MemoryBlock after;
    recalled.getStateInformation(after);
    require(state == after, "Parameter state did not round-trip");

    set(effect, Comet::mix, 0);
    const auto dry = impulse(effect, 16000, 128);
    require(dry.getSample(0, 0) == .9f && dry.getMagnitude(0, 1, 15999) == 0.f
            && dry.getMagnitude(1, 0, 16000) == 0.f, "Zero mix did not pass the direct signal");

    effect.presetAudition().preview(studio::glassComet::factory.front().values);
    const auto audition = impulse(effect, 32000, 512);
    require(audition.getMagnitude(7000, 25000) > .02f, "Preset preview was not audible");
    effect.setNonRealtime(true);
    const auto offline = impulse(effect, 32000, 512);
    require(offline.getSample(0, 0) == .9f && offline.getMagnitude(0, 1, 31999) == 0.f,
            "Unapplied audition changed offline playback");
    effect.setNonRealtime(false);
    effect.presetAudition().stop();

    juce::AudioProcessor::BusesLayout mono;

    mono.inputBuses.add(juce::AudioChannelSet::mono());
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    require(effect.setBusesLayout(mono), "Mono insert layout rejected");
    effect.prepareToPlay(44100, 512);
    set(effect, Comet::mix, 100);
    juce::AudioBuffer<float> signal(1, 24000);
    signal.clear();
    signal.setSample(0, 0, .5f);
    juce::MidiBuffer midi;
    effect.processBlock(signal, midi);
    require(signal.getMagnitude(4500, 19500) > .1f, "Mono layout had no echo");
    effect.processBlockBypassed(signal, midi);
    signal.clear();
    effect.processBlock(signal, midi);
    require(signal.getMagnitude(0, 24000) == 0.f, "Re-enabling bypass replayed old history");
}

void verifyHistory()
{
    Comet effect;
    juce::MidiBuffer midi;
    effect.setRateAndBufferSizeDetails(44100, 512);
    effect.prepareToPlay(44100, 512);
    for (const auto id : {Comet::fracture, Comet::crossing, Comet::feedback, Comet::drift}) set(effect, id, 0);
    set(effect, Comet::time, 61);
    set(effect, Comet::mix, 100);
    juce::AudioBuffer<float> block(2, 512);
    for (int n = 0; n < 130; ++n)
    {
        for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill(block.getWritePointer(c), .25f, 512);
        effect.processBlock(block, midi);
    }
    effect.processBlockBypassed(block, midi);
    for (int n = 0; n < 130; ++n)
    {
        block.clear();
        if (n == 0) block.setSample(0, 0, 1.f);
        effect.processBlock(block, midi);
        for (int i = 0; i < 512; ++i)
        {
            const auto sample = n * 512 + i;
            const auto expected = sample == 2690 ? .9f : sample == 2691 ? .1f : 0.f;
            require(std::abs(block.getSample(0, i) - expected) < .001f && block.getSample(1, i) == 0,
                    "Stale history or fractional-delay discontinuity on re-entry");
        }
    }
    set(effect, Comet::time, 900);
    set(effect, Comet::feedback, 74);
    for (const auto id : {Comet::fracture, Comet::crossing, Comet::drift}) set(effect, id, 100);
    effect.setRateAndBufferSizeDetails(384000, 512);
    effect.prepareToPlay(384000, 512);
    float peak = 0;
    for (int i = 0; i < 2400; ++i)
    {
        block.clear();
        if (!i) block.setSample(0, 0, .8f);
        effect.processBlock(block, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < 512; ++n)
                require(std::isfinite(block.getSample(ch, n)), "Non-finite long echo");
        peak = std::max(peak, block.getMagnitude(0, 512));
    }
    require(peak > .01f && peak < 2.f, "Long echo outside expected level range");
}

void verifyScale()
{
    Comet effect;
    effect.prepareToPlay(48000, 256);
    std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
    editor->setVisible(true);
    const auto find = [&](const auto& self, juce::Component& parent) -> juce::Component* {
        if (parent.getComponentID() == "creative-visual") return &parent;
        for (auto* child : parent.getChildren())
            if (auto* result = self(self, *child)) return result;
        return nullptr;
    };
    auto* view = find(find, *editor);
    require(view, "Missing Glass Comet time scale");
    const auto field = view->getLocalBounds().toFloat().reduced(36.f, 42.f);
    const auto now = juce::Time::getCurrentTime();
    for (const int t : {0, 200, 480, 700, 900, 1200})
    {
        const juce::Point<float> point{field.getX() + field.getWidth() * t / 1400.f, field.getCentreY()};
        const auto mouse = [&](int flags) {
            return juce::MouseEvent{juce::Desktop::getInstance().getMainMouseSource(), point,
                juce::ModifierKeys(flags), 0.f, 0.f, 0.f, 0.f, 0.f, view, view, now, point, now, 1, false};
        };
        view->mouseDown(mouse(juce::ModifierKeys::leftButtonModifier));
        view->mouseUp(mouse(0));
        const auto draft = effect.presetAudition().displayValues();
        const float expected = static_cast<float>(std::clamp(t, 60, 900));
        require(draft && std::abs((*draft)[Comet::time] - expected) < .01f, "Drag disagrees with millisecond scale");
        const auto image = view->createComponentSnapshot(view->getLocalBounds());
        const int x = juce::roundToInt(field.getX() + field.getWidth() * expected / 1400.f);
        const int y = juce::roundToInt(field.getCentreY()) - 7;
        int marker = 0;
        for (int j = y - 2; j <= y + 2; ++j)
            for (int i = x - 2; i <= x + 2; ++i)
            {
                const auto pixel = image.getPixelAt(i, j);
                if (pixel.getRed() > 150 && pixel.getRed() > pixel.getBlue() + 45) ++marker;
            }
        require(marker >= 3, "Time pointer disagrees with scale");
    }
}

void capture(const char* path)
{
    if (!path) return;
    Comet effect;
    effect.prepareToPlay(48000, 1024);
    std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
    editor->setVisible(true);
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(path);
    const auto save = [&](const juce::File& destination) {
        juce::MemoryOutputStream png;
        require(juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), png)
                && destination.replaceWithData(png.getData(), png.getDataSize()), "Glass Comet preview capture failed");
    };
    save(file);
    const auto result = impulse(effect, 31900, 1024);
    const auto energy = effect.activity();
    require(*std::max_element(energy.begin(), energy.end()) > .02f
            && result.getMagnitude(5000, 26900) > .02f, "Echo did not drive the display");
    save(file.getSiblingFile(file.getFileNameWithoutExtension() + "-live.png"));
}
}

int main(int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto* screenshot = argc > 1 ? argv[1] : nullptr;
    try
    {
        require(studio::deviceChecks::verifyEditor(screenshot), "Shared Glass Comet editor rules failed");
        studio::verifyCreativeEditor<Comet>(studio::glassComet::factory);
        verifyDelay();
        verifyHistory();
        verifyScale();
        capture(screenshot);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "Glass Comet test: %s\n", error.what());
        return 1;
    }
}
