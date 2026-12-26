#pragma once

#include "../Shared/Ui/InstrumentPanel.h"
#include "../Shared/Ui/PluginAbout.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <numbers>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace creativeTest
{
constexpr int blockSize = 384;

struct Measurement
{
    float peak = 0, error = 0, beforeNote = 0;
    double energy = 0;
    bool finite = true;
};

template<class Process>
Measurement renderBlocks(Process&& process, double rate, int blocks, bool supplyAudio, bool playNote, bool singleNote = false)
{
    Measurement result;
    juce::AudioBuffer<float> audio(2, blockSize);
    juce::MidiBuffer midi;
    for (int block = 0; block < blocks; ++block)
    {
        midi.clear();
        if (playNote && block == 0)
            for (const auto note : {45, 52, 55})
                if (!singleNote || note == 55)
                    midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.76f), 32);
        for (int frame = 0; frame < blockSize; ++frame)
        {
            const auto time = static_cast<double>(block * blockSize + frame) / rate;
            const auto source = supplyAudio
                ? .16f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 177.0 * time) +
                                       .42 * std::sin(2.0 * std::numbers::pi * 421.0 * time))
                : 0.f;
            audio.setSample(0, frame, source);
            audio.setSample(1, frame, .82f * source);
        }
        std::array<float, blockSize> dry;
        std::copy_n(audio.getReadPointer(0), blockSize, dry.begin());
        process(audio, midi, block * blockSize);
        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            for (int frame = 0; frame < audio.getNumSamples(); ++frame)
            {
                const auto sample = audio.getSample(channel, frame);
                result.finite &= std::isfinite(sample);
                result.peak = std::max(result.peak, std::abs(sample));
                result.energy += sample * sample;
                if (block == 0 && frame < 32) result.beforeNote = std::max(result.beforeNote, std::abs(sample));
                if (channel == 0) result.error = std::max(result.error, std::abs(sample - dry[static_cast<size_t>(frame)]));
            }
    }
    return result;
}

inline Measurement render(juce::AudioProcessor& processor, double rate, int blocks, bool supplyAudio, bool playNote, bool singleNote = false)
{
    return renderBlocks([&](auto& audio, auto& midi, int) { processor.processBlock(audio, midi); },
                        rate, blocks, supplyAudio, playNote, singleNote);
}

inline void set(juce::AudioProcessor& processor, const char* id, float value)
{
    for (auto* item : processor.getParameters())
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(item); parameter && parameter->paramID == id)
        {
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
            return;
        }
}

inline juce::Component* find(juce::Component& root, const juce::String& id)
{
    for (auto* child : root.getChildren())
    {
        if (child->getComponentID() == id) return child;
        if (auto* candidate = find(*child, id)) return candidate;
    }
    return nullptr;
}

inline bool snapshot(juce::Component& editor, const juce::String& name)
{
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_CREATIVE_SCREENSHOTS", {});
    if (!juce::File::isAbsolutePath(path)) return true;
    const auto directory = juce::File(path);
    if (directory.createDirectory().failed()) return false;
    auto stream = directory.getChildFile(name + ".png").createOutputStream();
    return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
        juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), *stream);
}

inline bool verifyEditor(juce::AudioPluginInstance& effect, int choices)
{
    juce::MemoryBlock opening;
    effect.getStateInformation(opening);
    const auto unchanged = [&] {
        juce::MemoryBlock current;
        effect.getStateInformation(current);
        return current == opening;
    };
    const std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
    if (!editor) return false;
    const auto name = effect.getName();
    studio::addPluginAbout(*editor, {name, "1.0.0", "uDAW", "VST3", effect.acceptsMidi()});
    auto* field = dynamic_cast<studio::instrumentPanel::SwitchButton*>(find(*editor, "field-scene-menu"));
    if (name == "Day in Tokyo" || name == "Spirit of Kyoto" || name == "Reinisfjara")
    {
        const auto size = studio::reverbLab::selectorSize;
        if (!field || field->choice != 0 || field->getWidth() != size || field->getHeight() != size ||
            !field->getTooltip().endsWith("Classic")) return false;
        if (name != "Day in Tokyo")
        {
            auto* preceding = find(*editor, name == "Reinisfjara" ? "weather-2" : "playback-1");
            if (!preceding) return false;
            const auto left = editor->getLocalArea(field, field->getLocalBounds()).getX();
            const auto right = editor->getLocalArea(preceding, preceding->getLocalBounds()).getRight();
            if (left - right != studio::instrumentPanel::SpaceControls::groupGap) return false;
        }
       #if JUCE_WINDOWS
        field->onClick();
        auto* menu = juce::Component::getCurrentlyModalComponent();
        if (!menu) return false;
        bool picked = false;
        const auto firstScene = studio::tr(name == "Day in Tokyo" ? "Under the Tracks"
                                          : name == "Spirit of Kyoto" ? "Water Harp Court" : "Far Breakers");
        for (auto* child : menu->getChildren())
            if (auto* handler = child->getAccessibilityHandler(); handler && handler->getTitle() == firstScene)
            {
                picked = handler->getActions().invoke(juce::AccessibilityActionType::press);
                break;
            }
        if (!picked)
        {
            juce::PopupMenu::dismissAllActiveMenus();
            return false;
        }
        const auto start = juce::Time::getMillisecondCounter();
        while (field->choice == 0 && juce::Time::getMillisecondCounter() - start < 2000)
        {
            MSG message {};
            if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            else juce::Thread::sleep(1);
        }
        if (field->choice != 1 || !field->getToggleState() || !field->getTooltip().endsWith(firstScene) ||
            !unchanged() || !snapshot(*editor, name + " - Field Scene Selected")) return false;
       #endif
    }
    auto* toggle = dynamic_cast<juce::TextButton*>(find(*editor, "effect-factory-presets"));
    if (!toggle || toggle->getToggleState() || !snapshot(*editor, name)) return false;
    toggle->onClick();
    auto* list = dynamic_cast<juce::ListBox*>(find(*editor, "effect-presets-results"));
    auto* cancel = dynamic_cast<juce::TextButton*>(find(*editor, "effect-presets-cancel"));
    auto* okay = dynamic_cast<juce::TextButton*>(find(*editor, "effect-presets-use"));
    if (!list || !list->getListBoxModel() || list->getListBoxModel()->getNumRows() != choices || !cancel || !okay)
        return false;
    list->selectRow(0);
    if (!unchanged() || (field && field->choice != 0) || !snapshot(*editor, name + " - Presets")) return false;
    if (auto* step = dynamic_cast<juce::TextButton*>(find(*editor, "switchyard-step-0")))
    {
        const auto label = step->getButtonText();
        step->onClick();
        if (step->getButtonText() == label || !unchanged()) return false;
    }
    cancel->onClick();
    if (!unchanged()) return false;
    list->selectRow(2);
    if (!unchanged()) return false;
    okay->onClick();
    return !unchanged();
}

inline bool writeSoundscapePreview(const juce::File& destination, const juce::AudioBuffer<float>& audio, double rate)
{
    auto file = destination.createOutputStream();
    if (!file || !file->setPosition(0) || file->truncate().failed()) return false;
    std::unique_ptr<juce::OutputStream> stream = std::move(file);
    auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}
        .withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
    return writer && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()) && writer->flush();
}

}
