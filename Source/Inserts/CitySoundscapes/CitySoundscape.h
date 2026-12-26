#pragma once

#include "CityScene.h"
#include "CitySceneView.h"
#include "RecordedCityScenes.h"

namespace studio::citySoundscapes
{
class CitySoundscape : public ParameterEffect
{
public:
    explicit CitySoundscape(City selected)
        : ParameterEffect(true), city(selected), info(city == City::tokyo ? tokyo : kyoto), scene(city)
    {
        playback = options("playback", "Playback", {"Play keys", "Continuous scene"});
        const std::array ids {"keys", "layer-one", "layer-two", "layer-three", "motion", "space"};
        const std::array names {"Keys", info.layers[0], info.layers[1], info.layers[2], "Motion", "Space"};
        for (size_t i = 0; i < controls.size(); ++i)
        {
            const auto initial = city == City::tokyo ? tokyoPresets.front().values[keys + i]
                                                   : kyotoPresets.front().values[keys + i];
            controls[i] = amount(ids[i], names[i], 0.f, 100.f, 1.f, initial, "%");
        }
        if (city == City::tokyo)
        {
            signalType = options("signal-type", "Signal type", {"Street chimes", "Piyo Piyo", "Cuckoo"});
            trainType = options("train-type", "Train type", {"Mixed", "Local", "Shinkansen"});
            trainRate = options("train-rate", "Train rate", {"Sparse", "Normal", "Frequent"}, defaultEventRate);
            signalRate = options("signal-rate", "Signal rate", {"Sparse", "Normal", "Frequent"}, defaultEventRate);
            stationMode = options("rail-scene", "Rail scene", {"Passing Train", "Busy Station"});
            streetTraffic = amount("street-traffic", "Traffic", 0.f, 100.f, 1.f, 0.f, "%");
            streetScene = options("street-scene", "Street scene", {"Free running", "Crosswalk"});
        }
        else
        {
            fieldMix = amount("field-mix", "Recordings", 0.f, 100.f, 1.f, 0.f, "%");
            windLevel = amount("garden-wind", "Wind", 0.f, 100.f, 1.f, 0.f, "%");
            chatterLevel = amount("garden-voices", "Voices", 0.f, 100.f, 1.f, 0.f, "%");
        }
        juce::StringArray arrangements;
        const auto addNames = [&](const auto& names) { for (const auto* name : names) arrangements.add(tr(name)); };
        if (city == City::tokyo) addNames(tokyoArrangements);
        else addNames(kyotoArrangements);
        recordingChoice = parameter<juce::AudioParameterChoice>("field-scene", "Field scene", arrangements, 0);
    }

    const juce::String getName() const override { return info.name; }
    bool acceptsMidi() const override { return true; }

    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        return layout.inputBuses.isEmpty() && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void fillInPluginDescription(juce::PluginDescription& description) const override
    {
        description = describe(info.id, info.name, info.pluginId);
        description.category = "Synth";
        description.isInstrument = true;
        description.numInputChannels = 0;
    }

    double getTailLengthSeconds() const override { return 8.0; }

    void setStateInformation(const void* data, int size) override
    {
        constexpr auto header = static_cast<int>(sizeof(juce::int32));
        constexpr auto originalSize = header + controlCount * static_cast<int>(sizeof(float));
        constexpr auto crossingSize = originalSize + static_cast<int>(sizeof(float));
        constexpr auto eventRatesSize = header + (tokyoRailControlCount - 1) * static_cast<int>(sizeof(float));
        constexpr auto railSceneSize = header + tokyoRailControlCount * static_cast<int>(sizeof(float));
        constexpr auto streetTrafficSize = header + tokyoTrafficControlCount * static_cast<int>(sizeof(float));
        const bool legacy = city == City::tokyo ? (size == originalSize || size == crossingSize || size == eventRatesSize ||
                                                   size == railSceneSize || size == streetTrafficSize ||
                                                   size == header + tokyoCrosswalkControlCount * static_cast<int>(sizeof(float)))
                                               : size == originalSize ||
                                                 size == header + kyotoRecordingControlCount * static_cast<int>(sizeof(float));
        if (!legacy)
        {
            ParameterEffect::setStateInformation(data, size);
            return;
        }
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() != 1) return;
        const auto savedCount = (size - header) / static_cast<int>(sizeof(float));
        const auto& parameters = getParameters();
        for (int i = 0; i < parameters.size(); ++i)
        {
            auto* parameter = parameters[i];
            const auto value = i < savedCount ? stream.readFloat() : parameter->getDefaultValue();
            if (std::isfinite(value)) parameter->setValueNotifyingHost(std::clamp(value, 0.f, 1.f));
        }
    }

    void prepareToPlay(double sampleRate, int) override
    {
        if (!std::isfinite(sampleRate) || sampleRate < 1000.0)
        {
            inverseRate = 0.f;
            return;
        }
        fieldRate = 1.0 / sampleRate;
        inverseRate = static_cast<float>(fieldRate);
        attack = approach(city == City::tokyo ? .016f : .032f);
        release = approach(city == City::tokyo ? .123f : .235f);
        sceneIn = approach(.055f);
        sceneOut = approach(.22f);
        pluckFall = 1.f - approach(city == City::tokyo ? .12f : .071f);
        scene.prepare(inverseRate);
        room.setSampleRate(sampleRate);
        for (auto& gain : gains) gain.reset(sampleRate, .045);
        trafficGain.reset(sampleRate, .045);
        for (auto& gain : gardenGains) gain.reset(sampleRate, .045);
        reset();
    }

    void reset() override
    {
        voices = {};
        sustain.fill(false);
        bend.fill(1.f);
        scene.reset();
        room.reset();
        sceneGain = 0.f;
        fieldTime = 0.0;
        selectedField = recordingChoice->getIndex();
        previousField = 0;
        fieldBlend.reset(fieldRate > 0.0 ? 1.0 / fieldRate : 48000.0, .24);
        fieldBlend.setCurrentAndTargetValue(1.f);
        for (size_t i = 0; i < gains.size(); ++i)
            gains[i].setCurrentAndTargetValue(controls[i]->get() * .01f);
        trafficGain.setCurrentAndTargetValue(streetTraffic ? streetTraffic->get() * .01f : 0.f);
        if (fieldMix)
        {
            gardenGains[0].setCurrentAndTargetValue(fieldMix->get() * .01f);
            gardenGains[1].setCurrentAndTargetValue(windLevel->get() * .01f);
            gardenGains[2].setCurrentAndTargetValue(chatterLevel->get() * .01f);
        }
        for (auto& value : trace) value.store(0.f, std::memory_order_relaxed);
        for (auto& value : layerActivity) value.store(0.f, std::memory_order_relaxed);
        displayPhase.store(0.f, std::memory_order_relaxed);
        for (auto& train : trainDisplay) train.store({}, std::memory_order_relaxed);
        stationDisplay.store(false, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        audio.clear();
        if (inverseRate == 0.f || audio.getNumChannels() < 2 || audio.getNumSamples() == 0) return;
        const juce::ScopedNoDenormals noDenormals;
        const auto values = signalType ? tokyoAudition.playback(*this) : kyotoAudition.playback(*this);
        if (signalType)
            scene.setTokyoChoices(static_cast<SignalVoice>(values.get(signalType)),
                                  static_cast<TrainType>(values.get(trainType)),
                                  static_cast<EventRate>(values.get(trainRate)),
                                  static_cast<EventRate>(values.get(signalRate)), values.get(stationMode) == 1);
        for (size_t i = 0; i < gains.size(); ++i)
            gains[i].setTargetValue(values.get(controls[i]) * .01f);

        if (streetTraffic)
        {
            trafficGain.setTargetValue(values.get(streetTraffic) * .01f);
            scene.setCrosswalk(values.get(streetScene) == 1);
        }
        else
        {
            gardenGains[0].setTargetValue(values.get(fieldMix) * .01f);
            gardenGains[1].setTargetValue(values.get(windLevel) * .01f);
            gardenGains[2].setTargetValue(values.get(chatterLevel) * .01f);
        }

        const auto* head = getPlayHead();
        const auto position = head ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
        const bool transportActive = isNonRealtime() || !position || position->getIsPlaying() || position->getIsRecording();
        const bool continuous = values.get(playback) == 1 && transportActive;
        if (continuous) fieldTime = fieldRecording::sceneTime(position ? &*position : nullptr, fieldTime);
        const auto choice = values.get(recordingChoice);
        if (choice != selectedField)
        {
            previousField = selectedField;
            selectedField = choice;
            fieldBlend.setCurrentAndTargetValue(0.f);
            fieldBlend.setTargetValue(1.f);
        }
        const auto railCadence = trainRate ? eventCadence(static_cast<EventRate>(values.get(trainRate))) : 1.f;
        if (selectedField > 0) fieldScenes[1] = cityRecordingScene(city, selectedField, railCadence);
        if (previousField > 0) fieldScenes[0] = cityRecordingScene(city, previousField, railCadence);

        const auto ambience = values.get(controls[space - keys]) * .01f;
        juce::Reverb::Parameters settings;
        settings.damping = city == City::tokyo ? .56f : .72f;
        settings.roomSize = .37f + .52f * ambience;
        settings.width = .91f;
        settings.dryLevel = .50f;
        settings.wetLevel = .21f * ambience;
        room.setParameters(settings);

        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        int start = 0;
        for (const auto event : midi)
        {
            if (event.numBytes > 3) continue;
            const auto frame = std::clamp(event.samplePosition, start, audio.getNumSamples());
            render(left, right, start, frame, continuous);
            dispatch(event.getMessage());
            start = frame;
        }
        render(left, right, start, audio.getNumSamples(), continuous);
        midi.clear();

        for (size_t i = 0; i < trace.size(); ++i)
        {
            const auto frame = i * static_cast<size_t>(audio.getNumSamples()) / trace.size();
            trace[i].store(.5f * (left[frame] + right[frame]), std::memory_order_relaxed);
        }
        const auto peaks = scene.takeLevels();
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const auto previous = layerActivity[i].load(std::memory_order_relaxed);
            layerActivity[i].store(std::max(previous * .91f, std::min(1.f, std::sqrt(peaks[i]) * 2.2f)),
                                   std::memory_order_relaxed);
        }
        if (city == City::tokyo)
        {
            const auto trains = scene.trainView();
            for (size_t i = 0; i < trains.size(); ++i) trainDisplay[i].store(trains[i], std::memory_order_relaxed);
            stationDisplay.store(scene.atBusyStation(), std::memory_order_relaxed);
        }
        else displayPhase.store(scene.phase(), std::memory_order_relaxed);
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto display = std::make_unique<PluginGraph>(city == City::tokyo ? "Rail, crowd, and crossings" : "Bamboo, water, and bells",
            [this](const PluginGraph::Plot& plot) { paintScene(plot); });
        display->setGridVisible(false);
        auto* editor = new EffectEditor(*this, info.name, info.description, nullptr, {}, std::move(display));
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible,
            city == City::tokyo ? SettingsPanel::padding : instrumentPanel::SpaceControls::groupGap, 6);
        editor->setChoiceIcon(*playback, playbackIcon);
        editor->setIconChoiceMenu(*recordingChoice, instrumentPanel::IconChoiceMenu::drawFieldScene);
        if (signalType)
        {
            editor->setChoiceIcon(*signalType, signalIcon);
            editor->setChoiceSlider(*trainType, {tr("Mix"), tr("Local"), tr("Fast")});
            const juce::StringArray rates {tr("Low"), tr("Med"), tr("High")};
            editor->setChoiceSlider(*trainRate, rates);
            editor->setChoiceSlider(*signalRate, rates);
            editor->setChoiceSlider(*stationMode, {tr("Pass"), tr("Station")});
            editor->setChoiceSlider(*streetScene, {tr("Free"), tr("Crosswalk")});
            return addEffectPresets(editor, *this, info.presetTitle, tokyoPresets, info.groups, tokyoAudition);
        }
        return addEffectPresets(editor, *this, info.presetTitle, kyotoPresets, info.groups, kyotoAudition);
    }

private:
    struct Voice
    {
        int note = -1, channel = 0;
        bool held = false;
        float cycles = 0.f, velocity = 0.f, envelope = 0.f, pluck = 0.f, pan = 0.f;
        Oscillator fundamental, partial, vibrato;
    };

    float approach(float seconds) const { return -std::expm1(-inverseRate / seconds); }

    bool held(const Voice& voice) const { return voice.note >= 0 && (voice.held || sustain[voice.channel]); }

    void render(float* left, float* right, int start, int end, bool continuous)
    {
        if (end <= start) return;
        const auto sceneTarget = continuous || std::any_of(voices.begin(), voices.end(), [this](const auto& voice) { return held(voice); })
            ? 1.f : 0.f;
        const auto fade = sceneTarget > sceneGain ? sceneIn : sceneOut;
        const bool urban = city == City::tokyo;
        for (int frame = start; frame < end; ++frame)
        {
            const auto keyGain = gains[0].getNextValue();
            const std::array mix {gains[1].getNextValue(), gains[2].getNextValue(), gains[3].getNextValue()};
            const auto speed = gains[4].getNextValue();
            sceneGain += fade * (sceneTarget - sceneGain);
            const auto traffic = urban ? trafficGain.getNextValue() : 0.f;
            const auto field = urban ? 0.f : gardenGains[0].getNextValue();
            const auto wind = urban ? 0.f : gardenGains[1].getNextValue();
            const auto voicesLevel = urban ? 0.f : gardenGains[2].getNextValue();
            const auto blend = fieldBlend.getNextValue();
            const auto recorded = (selectedField > 0 ? blend : 0.f) + (previousField > 0 ? 1.f - blend : 0.f);
            auto modelMix = mix;
            modelMix[0] *= 1.f - recorded * (urban ? .92f : .15f);
            modelMix[1] *= 1.f - recorded * (urban ? .72f : .88f);
            modelMix[2] *= 1.f - (urban ? .35f * recorded : .85f * recorded);
            auto ambience = urban
                ? scene.render(modelMix, speed, sceneGain, traffic * (1.f - .87f * recorded))
                : scene.render(modelMix, speed, sceneGain, 0.f, field, wind * (1.f - .8f * recorded),
                               voicesLevel * (1.f - .43f * recorded));
            if (recorded > 0.f)
            {
                const fieldRecording::Arrangement::Mix balance = urban
                    ? fieldRecording::Arrangement::Mix{.84f * traffic, .91f * mix[0], .68f * mix[1], .70f * traffic}
                    : fieldRecording::Arrangement::Mix{.73f * field * mix[1], .63f * wind,
                          .82f * field * mix[2], .50f * voicesLevel};
                const auto outgoing = outgoingRecording.tick(previousField > 0 ? &fieldScenes[0] : nullptr, balance,
                                                              fieldTime, sceneGain * (1.f - blend));
                const auto incoming = fieldMixer.tick(selectedField > 0 ? &fieldScenes[1] : nullptr, balance,
                                                       fieldTime, sceneGain * blend);
                for (size_t channel = 0; channel < ambience.size(); ++channel)
                    ambience[channel] += outgoing[channel] + incoming[channel];
            }
            if (sceneTarget > 0.f || sceneGain > .00001f) fieldTime += fieldRate;
            float l = 0.f, r = 0.f, weight = 0.f;
            for (auto& voice : voices)
            {
                if (voice.note < 0) continue;
                const auto target = held(voice) ? voice.velocity : 0.f;
                voice.envelope += (target - voice.envelope) * (target > voice.envelope ? attack : release);
                if (target == 0.f && voice.envelope < .00002f)
                {
                    voice = {};
                    continue;
                }
                const auto vibrato = voice.vibrato.tick(inverseRate * (3.1f + speed * 2.3f));
                const auto cycles = voice.cycles * bend[voice.channel] * (1.f + vibrato * .007f * speed);
                const auto fundamental = voice.fundamental.tick(cycles);
                const auto rateRatio = urban ? 2.016f : 2.63f;
                const auto upperCycles = cycles * rateRatio;
                const auto upper = upperCycles < .44f ? voice.partial.tick(upperCycles) : 0.f;
                const auto overtone = cycles < .20f ? Oscillator::sine(voice.fundamental.phase * 2.f) : 0.f;
                const auto texture = urban
                    ? fundamental * .58f + .13f * overtone + upper * (.21f + .22f * voice.pluck)
                    : fundamental * .61f + (.12f + .32f * voice.pluck) * upper +
                        .12f * overtone + .07f * scene.random() * (.24f + .76f * voice.pluck);
                const auto note = texture * voice.envelope;
                l += note * (.71f - .26f * voice.pan);
                r += note * (.71f + .26f * voice.pan);
                weight += voice.envelope;
                voice.pluck *= pluckFall;
            }
            const auto trim = .36f * keyGain / std::sqrt(std::max(1.f, weight));
            left[frame] = trim * l + ambience[0];
            right[frame] = trim * r + ambience[1];
        }
        room.processStereo(left + start, right + start, end - start);
    }

    void dispatch(const juce::MidiMessage& event)
    {
        const auto channel = event.getChannel() - 1;
        if (channel < 0 || channel >= static_cast<int>(bend.size())) return;
        if (event.isPitchWheel())
        {
            bend[channel] = std::exp2(static_cast<float>(event.getPitchWheelValue() - 8192) / 49152.f);
            return;
        }
        if (event.isSustainPedalOn() || event.isSustainPedalOff())
        {
            sustain[channel] = event.isSustainPedalOn();
            return;
        }
        if (event.isAllSoundOff() || event.isAllNotesOff())
        {
            sustain[channel] = false;
            for (auto& voice : voices)
            {
                if (voice.channel != channel) continue;
                if (event.isAllSoundOff()) voice = {};
                else voice.held = false;
            }
            if (event.isAllSoundOff() && std::none_of(voices.begin(), voices.end(), [](const Voice& voice) { return voice.note >= 0; }))
            {
                room.reset();
                scene.reset();
                sceneGain = 0.f;
            }
            return;
        }
        if (!event.isNoteOnOrOff()) return;
        const auto note = event.getNoteNumber();
        auto voice = std::find_if(voices.begin(), voices.end(), [&](const Voice& item) {
            return item.note == note && item.channel == channel;
        });
        if (event.isNoteOff())
        {
            if (voice != voices.end()) voice->held = false;
            return;
        }
        if (voice == voices.end())
        {
            voice = std::min_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) {
                return (a.note < 0 ? -1.f : a.envelope) < (b.note < 0 ? -1.f : b.envelope);
            });
            *voice = {};
            voice->note = note;
            voice->channel = channel;
            voice->cycles = static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(note)) * inverseRate;
            voice->pan = static_cast<float>((note * 5) % 17 - 8) / 9.f;
            voice->vibrato.phase = static_cast<float>(note % 13) / 13.f;
        }
        voice->held = true;
        voice->velocity = event.getFloatVelocity();
        voice->pluck = 1.f;
    }

    void paintScene(const PluginGraph::Plot& plot) const
    {
        auto& g = plot.graphics;
        auto picture = plot.area;
        const auto wavePanel = picture.removeFromBottom(38.f);
        picture.removeFromBottom(SettingsPanel::padding);
        if (picture.isEmpty()) return;
        std::array<float, 3> activity {};
        for (size_t i = 0; i < activity.size(); ++i)
            activity[i] = layerActivity[i].load(std::memory_order_relaxed);
        const auto phase = displayPhase.load(std::memory_order_relaxed);
        {
            const juce::Graphics::ScopedSaveState clip(g);
            juce::Path border;
            border.addRoundedRectangle(picture, 6.f);
            g.reduceClipRegion(border);
            if (city == City::tokyo)
            {
                std::array<TokyoRail::Display, 3> trains;
                for (size_t i = 0; i < trains.size(); ++i) trains[i] = trainDisplay[i].load(std::memory_order_relaxed);
                paintTokyo(g, picture, trains, stationDisplay.load(std::memory_order_relaxed), activity);
            }
            else paintKyoto(g, picture, phase, activity);
        }
        const auto tint = city == City::tokyo ? juce::Colour(0xff77ded8) : juce::Colour(0xffe8bc79);
        g.setColour(tint.withAlpha(.51f));
        g.drawRoundedRectangle(picture.reduced(.5f), 5.5f, 1.f);
        g.setColour(juce::Colour(0xff0c171b));
        g.fillRoundedRectangle(wavePanel, 5.f);
        g.setColour(tint.withAlpha(.24f));
        g.drawRoundedRectangle(wavePanel.reduced(.5f), 4.5f, 1.f);
        const PluginGraph::Plot waveform {g, wavePanel.reduced(7.f, 4.f)};
        waveform.curve([this](float x) {
            const auto i = static_cast<size_t>(x * (trace.size() - 1));
            return .5f + trace[i].load(std::memory_order_relaxed) * 1.92f;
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
            juce::Path wave;
            for (int i = 0; i <= 24; ++i)
            {
                const auto angle = i / 24.f;
                const auto x = angle * 21.f - 10.5f;
                const auto y = 4.f * Oscillator::sine(angle * 2.f);
                if (i == 0) wave.startNewSubPath(x, y);
                else wave.lineTo(x, y);
            }
            g.strokePath(wave, juce::PathStrokeType(1.55f));
        }
    }

    static void signalIcon(juce::Graphics& g, int choice)
    {
        if (choice == 0)
        {
            juce::Path bell;
            bell.startNewSubPath(-8.f, 5.f);
            bell.quadraticTo(-5.f, 1.f, -5.f, -3.f);
            bell.cubicTo(-5.f, -10.f, 5.f, -10.f, 5.f, -3.f);
            bell.quadraticTo(5.f, 1.f, 8.f, 5.f);
            bell.closeSubPath();
            g.strokePath(bell, juce::PathStrokeType(1.4f));
            g.fillEllipse(-1.7f, 6.5f, 3.4f, 2.5f);
        }
        else
        {
            juce::Path call;
            if (choice == 1)
            {
                call.startNewSubPath(-10.f, 5.f);
                call.quadraticTo(-7.f, -8.f, -5.f, -5.f);
                call.lineTo(0.f, 3.f);
                call.quadraticTo(4.f, -7.f, 6.f, -5.f);
                call.lineTo(10.f, 4.f);
            }
            else
            {
                call.startNewSubPath(-9.f, -4.f);
                call.lineTo(-2.f, -4.f);
                call.startNewSubPath(1.f, 4.f);
                call.lineTo(10.f, 4.f);
            }
            g.strokePath(call, juce::PathStrokeType(1.55f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    const City city;
    const Identity& info;
    CityScene scene;
    fieldRecording::Arrangement fieldMixer, outgoingRecording;
    std::array<fieldRecording::Scene, 2> fieldScenes;
    juce::SmoothedValue<float> fieldBlend {1.f};
    juce::AudioParameterChoice* recordingChoice = nullptr;
    double fieldTime = 0.0, fieldRate = 0.0;
    int selectedField = 0, previousField = 0;
    juce::AudioParameterChoice *playback = nullptr, *signalType = nullptr, *trainType = nullptr;
    juce::AudioParameterChoice *trainRate = nullptr, *signalRate = nullptr, *stationMode = nullptr;
    std::array<juce::AudioParameterFloat*, controlCount - 1> controls {};
    std::array<juce::SmoothedValue<float>, controlCount - 2> gains;
    juce::AudioParameterFloat* streetTraffic = nullptr;
    juce::SmoothedValue<float> trafficGain;
    juce::AudioParameterChoice* streetScene = nullptr;
    juce::AudioParameterFloat *fieldMix = nullptr, *windLevel = nullptr, *chatterLevel = nullptr;
    std::array<juce::SmoothedValue<float>, 3> gardenGains;
    EffectPresetAudition<kyotoControlCount> kyotoAudition;
    EffectPresetAudition<tokyoControlCount> tokyoAudition;
    std::array<Voice, 8> voices;
    std::array<float, 16> bend {};
    std::array<bool, 16> sustain {};
    juce::Reverb room;
    float inverseRate = 0.f, attack = 0.f, release = 0.f, pluckFall = 0.f;
    float sceneIn = 0.f, sceneOut = 0.f, sceneGain = 0.f;
    std::array<std::atomic<float>, 120> trace {};
    std::array<std::atomic<float>, 3> layerActivity {};
    std::atomic<float> displayPhase {0.f};
    std::array<std::atomic<TokyoRail::Display>, 3> trainDisplay {};
    std::atomic<bool> stationDisplay {false};
};

class DayInTokyo : public CitySoundscape
{
public:
    DayInTokyo() : CitySoundscape(City::tokyo) {}
};

class SpiritOfKyoto : public CitySoundscape
{
public:
    SpiritOfKyoto() : CitySoundscape(City::kyoto) {}
};
}
