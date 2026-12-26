#pragma once

#include "AtlanticSceneView.h"
#include "ReinisfjaraPresets.h"
#include "RecordedCoastalScenes.h"
#include <bitset>

namespace studio::iceland
{
class Reinisfjara : public ParameterEffect
{
public:
    Reinisfjara() : ParameterEffect(true)
    {
        playback = options("playback", "Playback", {"Play keys", "Continuous scene"});
        conditions = options("weather", "Weather", {"Calm", "Swell", "Storm"}, 1);
        constexpr std::array ids {"surf", "falls", "wind", "ice", "geyser", "space"};
        constexpr std::array labels {"Surf", "Falls", "Wind", "Ice", "Geyser", "Space"};
        for (size_t i = 0; i < controls.size(); ++i)
            controls[i] = amount(ids[i], labels[i], 0.f, 100.f, 1.f, presets.front().values[surf + i], "%");
        juce::StringArray scenes;
        for (const auto* name : arrangements) scenes.add(tr(name));
        recordingChoice = parameter<juce::AudioParameterChoice>("field-scene", "Field scene", scenes, 0);
    }

    const juce::String getName() const override { return instrumentName; }
    bool acceptsMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 8.0; }

    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        return layout.inputBuses.isEmpty() && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void fillInPluginDescription(juce::PluginDescription& description) const override
    {
        description = describe("udaw.reinisfjara", instrumentName, 613);
        description.category = "Synth";
        description.isInstrument = true;
        description.numInputChannels = 0;
    }

    void setStateInformation(const void* data, int size) override
    {
        if (size != static_cast<int>(sizeof(juce::int32) + fieldScene * sizeof(float)))
        {
            ParameterEffect::setStateInformation(data, size);
            return;
        }
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() != 1) return;
        for (int i = 0; i < fieldScene; ++i)
            if (const auto value = stream.readFloat(); std::isfinite(value))
                getParameters()[i]->setValueNotifyingHost(std::clamp(value, 0.f, 1.f));
        recordingChoice->setValueNotifyingHost(0.f);
    }

    void prepareToPlay(double sampleRate, int) override
    {
        if (!std::isfinite(sampleRate) || sampleRate < 1000.)
        {
            inverseRate = 0.f;
            return;
        }
        fieldRate = 1.0 / sampleRate;
        inverseRate = static_cast<float>(fieldRate);
        fadeIn = -std::expm1(-inverseRate / .035f);
        fadeOut = -std::expm1(-inverseRate / .31f);
        scene.prepare(inverseRate);
        room.setSampleRate(sampleRate);
        for (auto& gain : gains) gain.reset(sampleRate, .045);
        severity.reset(sampleRate, .6);
        reset();
    }

    void reset() override
    {
        notes = {};
        scene.reset();
        room.reset();
        sceneGain = 0.f;
        severity.setCurrentAndTargetValue(conditions->getIndex() * .5f);
        fieldTime = 0.0;
        selectedField = recordingChoice->getIndex();
        previousField = 0;
        fieldBlend.reset(fieldRate > 0.0 ? 1.0 / fieldRate : 48000.0, .24);
        fieldBlend.setCurrentAndTargetValue(1.f);
        for (size_t i = 0; i < gains.size(); ++i)
            gains[i].setCurrentAndTargetValue(controls[i]->get() * .01f);
        for (auto& level : layerActivity) level.store(0.f, std::memory_order_relaxed);
        for (auto& value : trace) value.store(0.f, std::memory_order_relaxed);
        displayPhase.store(0.f, std::memory_order_relaxed);
        ventActivity.store(0.f, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        audio.clear();
        if (inverseRate == 0.f || audio.getNumChannels() < 2 || audio.getNumSamples() == 0) return;
        const juce::ScopedNoDenormals noDenormals;
        const auto values = audition.playback(*this);
        for (size_t i = 0; i < gains.size(); ++i)
            gains[i].setTargetValue(values.get(controls[i]) * .01f);
        severity.setTargetValue(values.get(conditions) * .5f);

        const auto* head = getPlayHead();
        const auto position = head ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
        const auto transportActive = isNonRealtime() || !position || position->getIsPlaying() || position->getIsRecording();
        const auto continuous = values.get(playback) == 1 && transportActive;
        if (continuous) fieldTime = fieldRecording::sceneTime(position ? &*position : nullptr, fieldTime);
        const auto choice = values.get(recordingChoice);
        if (choice != selectedField)
        {
            previousField = selectedField;
            selectedField = choice;
            fieldBlend.setCurrentAndTargetValue(0.f);
            fieldBlend.setTargetValue(1.f);
        }
        if (selectedField > 0) fieldScenes[1] = coastalRecordingScene(selectedField);
        if (previousField > 0) fieldScenes[0] = coastalRecordingScene(previousField);
        const auto ambience = values.get(controls[space - surf]) * .01f;
        juce::Reverb::Parameters settings;
        settings.roomSize = .35f + .54f * ambience;
        settings.dryLevel = .50f;
        settings.wetLevel = .21f * ambience;
        settings.damping = .53f;
        settings.width = .94f;
        room.setParameters(settings);

        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        int frame = 0;
        for (const auto event : midi)
        {
            if (event.numBytes > 3) continue;
            const auto at = std::clamp(event.samplePosition, frame, audio.getNumSamples());
            render(left, right, frame, at, continuous);
            dispatch(event.getMessage());
            frame = at;
        }
        render(left, right, frame, audio.getNumSamples(), continuous);
        midi.clear();

        for (size_t i = 0; i < trace.size(); ++i)
        {
            const auto at = i * static_cast<size_t>(audio.getNumSamples()) / trace.size();
            trace[i].store(.5f * (left[at] + right[at]), std::memory_order_relaxed);
        }
        const auto peaks = scene.takeLevels();
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const auto previous = layerActivity[i].load(std::memory_order_relaxed);
            layerActivity[i].store(std::max(previous * .90f, std::min(1.f, std::sqrt(peaks[i]) * 2.2f)),
                                   std::memory_order_relaxed);
        }
        displayPhase.store(scene.surfacePhase(), std::memory_order_relaxed);
        ventActivity.store(scene.steamLevel(), std::memory_order_relaxed);
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto display = std::make_unique<PluginGraph>("North Atlantic soundscape",
            [this](const PluginGraph::Plot& plot) { drawScene(plot); });
        display->setGridVisible(false);
        auto* editor = new EffectEditor(*this, instrumentName,
            "Play surf, falls, winter wind, cracking ice, and geysers.", nullptr, {}, std::move(display));
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
        editor->setChoiceIcon(*playback, playbackIcon);
        editor->setIconChoiceMenu(*recordingChoice, instrumentPanel::IconChoiceMenu::drawFieldScene);
        editor->setChoiceIcon(*conditions, weatherIcon);
        return addEffectPresets(editor, *this, "Reinisfjara presets", presets, categories, audition);
    }

private:
    struct Channel
    {
        std::bitset<128> down, sustained;
        bool pedal = false;

        bool active() const { return down.any() || sustained.any(); }
    };

    bool performing() const
    {
        return std::any_of(notes.begin(), notes.end(), [](const Channel& channel) { return channel.active(); });
    }

    void dispatch(const juce::MidiMessage& event)
    {
        const auto channel = event.getChannel() - 1;
        if (channel < 0 || channel >= static_cast<int>(notes.size())) return;
        auto& input = notes[static_cast<size_t>(channel)];
        if (event.isNoteOn())
        {
            const auto note = event.getNoteNumber();
            input.down.set(static_cast<size_t>(note));
            input.sustained.reset(static_cast<size_t>(note));
            scene.strike(static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(note)),
                         event.getFloatVelocity(), static_cast<float>((note * 5) % 13 - 6) / 7.f);
        }
        else if (event.isNoteOff())
        {
            const auto note = static_cast<size_t>(event.getNoteNumber());
            if (input.pedal && input.down.test(note)) input.sustained.set(note);
            input.down.reset(note);
        }
        else if (event.isSustainPedalOn()) input.pedal = true;
        else if (event.isSustainPedalOff())
        {
            input.pedal = false;
            input.sustained.reset();
        }
        else if (event.isAllNotesOff() || event.isAllSoundOff())
        {
            input = {};
            if (event.isAllSoundOff() && !performing())
            {
                sceneGain = 0.f;
                scene.reset();
                room.reset();
            }
        }
    }

    static float limit(float sample)
    {
        const auto magnitude = std::abs(sample);
        if (magnitude < .75f) return sample;
        const auto excess = magnitude - .75f;
        return std::copysign(.75f + .24f * excess / (.24f + excess), sample);
    }

    void render(float* left, float* right, int first, int end, bool continuous)
    {
        if (end <= first) return;
        const auto target = performing() || continuous ? 1.f : 0.f;
        const auto fade = target > sceneGain ? fadeIn : fadeOut;
        for (int i = first; i < end; ++i)
        {
            AtlanticScene::Mix mix;
            for (size_t layer = 0; layer < mix.size(); ++layer)
                mix[layer] = gains[layer].getNextValue();
            sceneGain += fade * (target - sceneGain);
            const auto blend = fieldBlend.getNextValue();
            const auto recorded = (selectedField > 0 ? blend : 0.f) + (previousField > 0 ? 1.f - blend : 0.f);
            const auto weather = severity.getNextValue();
            auto modelMix = mix;
            modelMix[0] *= 1.f - .78f * recorded;
            modelMix[1] *= 1.f - .86f * recorded;
            modelMix[2] *= 1.f - .73f * recorded;
            auto sound = scene.tick(modelMix, weather, sceneGain);
            if (recorded > 0.f)
            {
                const auto force = .76f + .24f * weather;
                const fieldRecording::Arrangement::Mix balance {
                    .82f * force * mix[0], .86f * mix[1], .77f * force * mix[2], .59f * mix[3]
                };
                const auto outgoing = outgoingRecording.tick(previousField > 0 ? &fieldScenes[0] : nullptr, balance,
                                                              fieldTime, sceneGain * (1.f - blend));
                const auto incoming = fieldMixer.tick(selectedField > 0 ? &fieldScenes[1] : nullptr, balance,
                                                       fieldTime, sceneGain * blend);
                for (size_t channel = 0; channel < sound.size(); ++channel)
                    sound[channel] += outgoing[channel] + incoming[channel];
            }
            if (target > 0.f || sceneGain > .00001f) fieldTime += fieldRate;
            left[i] = sound[0];
            right[i] = sound[1];
        }
        room.processStereo(left + first, right + first, end - first);
        for (int i = first; i < end; ++i)
        {
            left[i] = limit(left[i]);
            right[i] = limit(right[i]);
        }
    }

    void drawScene(const PluginGraph::Plot& plot) const
    {
        auto& g = plot.graphics;
        auto picture = plot.area;
        const auto waveform = picture.removeFromBottom(38.f);
        picture.removeFromBottom(SettingsPanel::padding);
        if (picture.isEmpty()) return;
        AtlanticScene::Mix activity;
        for (size_t i = 0; i < activity.size(); ++i)
            activity[i] = layerActivity[i].load(std::memory_order_relaxed);
        const auto phase = displayPhase.load(std::memory_order_relaxed);
        const auto steam = ventActivity.load(std::memory_order_relaxed);
        {
            const juce::Graphics::ScopedSaveState clip(g);
            juce::Path border;
            border.addRoundedRectangle(picture, 6.f);
            g.reduceClipRegion(border);
            paintAtlantic(g, picture, phase, steam, activity);
        }
        const juce::Colour tint(0xff9bdceb);
        g.setColour(tint.withAlpha(.56f));
        g.drawRoundedRectangle(picture.reduced(.5f), 5.5f, 1.f);
        g.setColour(juce::Colour(0xff0c171b));
        g.fillRoundedRectangle(waveform, 5.f);
        g.setColour(tint.withAlpha(.28f));
        g.drawRoundedRectangle(waveform.reduced(.5f), 4.5f, 1.f);
        const PluginGraph::Plot tracePlot {g, waveform.reduced(7.f, 4.f)};
        tracePlot.curve([this](float x) {
            const auto i = static_cast<size_t>(x * (trace.size() - 1));
            return .5f + trace[i].load(std::memory_order_relaxed) * 1.75f;
        }, tint);
    }

    static void playbackIcon(juce::Graphics& g, int choice)
    {
        if (choice == 0)
        {
            g.drawRoundedRectangle(-10.f, -6.f, 20.f, 13.f, 1.8f, 1.4f);
            for (int i = -1; i <= 1; ++i)
                g.drawLine(5.f * i, -5.5f, 5.f * i, 6.5f, 1.f);
        }
        else
        {
            juce::Path loop;
            loop.addCentredArc(0.f, 0.f, 8.f, 8.f, 0.f, -2.55f, 2.45f, true);
            const auto tip = juce::Point<float>{}.getPointOnCircumference(8.f, 2.45f);
            loop.startNewSubPath(tip.translated(.5f, -4.4f));
            loop.lineTo(tip);
            loop.lineTo(tip.translated(4.4f, .4f));
            g.strokePath(loop, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    static void weatherIcon(juce::Graphics& g, int choice)
    {
        for (int i = 0; i <= choice; ++i)
        {
            const auto y = static_cast<float>(i * 5) - choice * 2.5f;
            juce::Path curl;
            curl.startNewSubPath(-10.f, y);
            curl.cubicTo(-5.f, y - 7.f, -2.f, y + 5.f, 2.f, y + 1.f);
            curl.quadraticTo(6.f, y - 3.f, 10.f, y);
            g.strokePath(curl, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    juce::AudioParameterChoice *playback = nullptr, *conditions = nullptr;
    std::array<juce::AudioParameterFloat*, 6> controls {};
    std::array<juce::SmoothedValue<float>, 5> gains;
    juce::SmoothedValue<float> severity;
    EffectPresetAudition<parameterCount> audition;
    AtlanticScene scene;
    fieldRecording::Arrangement fieldMixer, outgoingRecording;
    std::array<fieldRecording::Scene, 2> fieldScenes;
    juce::SmoothedValue<float> fieldBlend {1.f};
    juce::AudioParameterChoice* recordingChoice = nullptr;
    double fieldTime = 0.0, fieldRate = 0.0;
    int selectedField = 0, previousField = 0;
    juce::Reverb room;
    std::array<Channel, 16> notes {};
    float inverseRate = 0.f, sceneGain = 0.f, fadeIn = 0.f, fadeOut = 0.f;
    std::array<std::atomic<float>, 120> trace {};
    std::array<std::atomic<float>, 5> layerActivity {};
    std::atomic<float> displayPhase {0.f}, ventActivity {0.f};
};
}
