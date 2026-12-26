#include "TransportControls.h"
#include "TimelineControls.h"
#include "../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include "PluginHost.h"
#include <complex>

namespace
{
using Board = studio::GuitarPedalboard;
using Pedal = studio::PedalType;
constexpr int block = 512, rate = 48000;
constexpr double note = 187.5;
constexpr auto cycle = juce::MathConstants<double>::twoPi;

template<typename Render>
std::array<double, 2> measure(Render&& render)
{
    juce::AudioBuffer<float> audio(2, block);
    std::array<std::complex<double>, 2> bands {};
    for (int start = 0; start < 24576; start += block)
    {
        for (int frame = 0; frame < block; ++frame)
            audio.setSample(0, frame, 0.24f * static_cast<float>(std::sin(cycle * note * (start + frame) / rate)));
        audio.copyFrom(1, 0, audio, 0, 0, block);
        render(audio, start);
        if (start < 8192) continue;
        for (int frame = 0; frame < block; ++frame)
        {
            const auto sample = audio.getSample(0, frame);
            if (!std::isfinite(sample)) return {-1, -1};
            const auto phase = cycle * note * (start + frame) / rate;
            for (size_t band = 0; band < bands.size(); ++band)
                bands[band] += static_cast<double>(sample) * std::polar(1.0, (band + 1) * phase);
        }
    }
    return {std::abs(bands[0]) / 8192, std::abs(bands[1]) / 8192};
}

bool verifyVersionThirteen(Board& board)
{
    board.setPedal(0, static_cast<int>(Pedal::chorus));
    board.setPedal(1, static_cast<int>(Pedal::chorus));
    board.setPedal(2, static_cast<int>(Pedal::bucketEcho));
    board.setPedal(3, static_cast<int>(Pedal::bucketEcho));
    const auto slots = board.layout();
    board.controls(slots[1]).knobs[2]->setValueNotifyingHost(0.68f);
    board.controls(slots[1]).knobs[3]->setValueNotifyingHost(1.0f); // This copy control was unused in v13.
    board.controls(slots[3]).knobs[5]->setValueNotifyingHost(1.0f);
    juce::MemoryBlock oldState;
    juce::MemoryOutputStream stream(oldState, false);
    stream.writeInt(13);
    const auto firstNewParameter = juce::String(static_cast<int>(Pedal::bucketEcho)) + "-input";
    for (int i = 0; i < board.getParameters().size(); ++i)
    {
        const auto* parameter = board.getHostedParameter(i);
        if (parameter->getParameterID() == firstNewParameter) break;
        stream.writeFloat(parameter->getValue());
    }
    for (const auto& slot : slots)
    {
        stream.writeInt(slot.type);
        stream.writeInt(slot.bank < static_cast<int>(Board::pedalCount) ? slot.bank :
            slot.bank - (static_cast<int>(Board::pedalCount) - static_cast<int>(Pedal::expressionPitch)));
    }
    stream.flush();
    board.setStateInformation(oldState.getData(), static_cast<int>(oldState.getSize()));
    const auto restored = board.layout();
    return restored[1].bank == slots[1].bank && restored[3].bank == slots[3].bank &&
        std::abs(board.value(restored[1], 2) - 68.0f) < 0.001f && board.value(restored[1], 3) == 0 &&
        board.value(restored[3], 5) == 0;
}

bool verifyAmbience(Board& board)
{
    juce::AudioBuffer<float> audio(2, block);
    juce::MidiBuffer midi;
    const auto renderTail = [&] {
        board.reset();
        double energy = 0;
        for (int start = 0; start < rate; start += block)
        {
            audio.clear();
            if (start == 0)
                for (int channel = 0; channel < audio.getNumChannels(); ++channel)
                    audio.setSample(channel, 0, 0.75f);
            board.processBlock(audio, midi);
            for (int frame = 0; frame < block; ++frame)
                if (start + frame > 0) energy += std::abs(audio.getSample(0, frame));
        }
        return energy;
    };
    board.setPedal(0, static_cast<int>(Pedal::compactReverb));
    const auto& verb = board.controls(board.layout()[0]);
    const auto spring = renderTail();
    verb.knobs[1]->setValueNotifyingHost(1);
    const auto flanged = renderTail();
    if (spring < 0.01 || flanged < 0.01 || std::abs(spring - flanged) < 0.01) return false;
    board.setPedal(0, static_cast<int>(Pedal::bucketEcho));
    const auto slot = board.layout()[0];
    const auto& echo = board.controls(slot);
    const auto quiet = renderTail();
    echo.knobs[5]->setValueNotifyingHost(1);
    return quiet > 0.01 && renderTail() > quiet * 1.2;
}
}

int runPhotoPedalsTest(const juce::PluginDescription* external)
{
    const auto board = std::make_unique<Board>();
    for (size_t slot = 0; slot < Board::slotCount; ++slot)
        board->setPedal(slot, Board::emptySlot);
    board->setPedal(0, static_cast<int>(Pedal::expressionPitch));
    if (external != nullptr)
    {
        juce::MemoryBlock raw;
        board->getStateInformation(raw);
        juce::XmlElement xml("VST3PluginState");
        xml.createNewChildElement("IComponent")->addTextElement(raw.toBase64Encoding());
        auto state = std::make_shared<juce::MemoryBlock>();
        juce::AudioProcessor::copyXmlToBinary(xml, *state);
        const PluginSlot slot {external->name, external->createXml()->toString(), std::move(state)};
        juce::String problem;
        const auto live = PluginRuntime::load(slot, rate, false, problem);
        if (!live || live->latencySamples() <= 0 || !live->queuePedalboardExpression(1.0f)) return 1709;
        const auto render = [&](juce::AudioBuffer<float>& audio, int start) {
            live->process(audio.getWritePointer(0), audio.getWritePointer(1), block, start, rate, {120, {}, {}});
        };
        const auto bent = measure(render);
        if (bent[1] < 0.04 || bent[1] < bent[0] * 3 || !live->queuePedalboardExpression(0.0f)) return 1710;
        const auto heel = measure(render);
        return heel[0] > 0.20 && heel[1] < 0.01 ? 0 : 1710;
    }

    board->prepareToPlay(rate, block);
    juce::MidiBuffer midi;
    const auto render = [&](juce::AudioBuffer<float>& audio, int) { board->processBlock(audio, midi); };
    board->setPedal(0, static_cast<int>(Pedal::octaveFuzz));
    const auto& fuzz = board->controls(board->layout()[0]);
    fuzz.on->setValueNotifyingHost(0);
    fuzz.knobs[4]->setValueNotifyingHost(1);
    const auto octave = measure(render);
    if (octave[1] < 0.015 || octave[1] < 3 * octave[0]) return 1711;
    fuzz.knobs[4]->setValueNotifyingHost(0);
    const auto dry = measure(render);
    if (std::abs(dry[0] - 0.24) > 0.001 || dry[1] > 0.001) return 1712;
    board->setPedal(0, static_cast<int>(Pedal::resonantDistortion));
    const auto distorted = measure(render);
    if (distorted[0] < 0 || std::abs(distorted[0] - dry[0]) < 0.03) return 1713;
    if (!verifyAmbience(*board)) return 1716;
    if (!verifyVersionThirteen(*board)) return 1714;

    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_PHOTO_PEDALS_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(screenshot))
    {
        const std::array pedals {Pedal::expressionPitch, Pedal::octaveFuzz, Pedal::resonantDistortion, Pedal::compactReverb,
            Pedal::chorus, Pedal::bucketEcho, Pedal::phaser, Pedal::booster};
        for (size_t i = 0; i < pedals.size(); ++i)
            if (!board->setPedal(i, static_cast<int>(pedals[i]))) return 1715;
        const std::unique_ptr<juce::AudioProcessorEditor> editor(board->createEditor());
        auto output = juce::File(screenshot).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *output))
            return 1715;
    }
    return 0;
}
