#include "CreativeEffectTestHelpers.h"
#include "../Inserts/CitySoundscapes/CitySoundscape.h"
#include "../Inserts/Reinisfjara/Reinisfjara.h"
#include <cstdio>
#include <set>

namespace
{
using namespace creativeTest;

bool verifySoundscapePlayback(juce::AudioPluginInstance& instrument, const auto& layers)
{
    struct Transport final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override { return position; }
        PositionInfo position;
    } transport;
    instrument.setPlayHead(&transport);
    const juce::ScopeGuard detach{[&] { instrument.setPlayHead(nullptr); }};
    set(instrument, "playback", 1.f);
    instrument.prepareToPlay(48000, blockSize);
    if (render(instrument, 48000, 12, false, false).peak != 0.f) return false;
    transport.position.setIsPlaying(true);
    if (render(instrument, 48000, 110, false, false).peak < .035f) return false;
    transport.position.setIsPlaying(false);
    render(instrument, 48000, 700, false, false);
    if (render(instrument, 48000, 48, false, false).peak > .0002f) return false;

    transport.position.setIsPlaying(true);
    set(instrument, "space", 0.f);
    for (const auto* layer : layers)
    {
        for (const auto* field : layers) set(instrument, field, field == layer ? 100.f : 0.f);
        instrument.reset();
        const auto sound = render(instrument, 48000, 180, false, false);
        if (!sound.finite || sound.peak < .008f) return false;
    }
    return true;
}

bool verifySoundscapePresets(juce::AudioPluginInstance& instrument, const auto& presets, size_t categoryCount, int blocks = 150)
{
    instrument.prepareToPlay(48000, blockSize);
    juce::StringArray names;
    for (const auto& preset : presets)
    {
        if (names.contains(preset.name) || preset.group >= categoryCount) return false;
        names.add(preset.name);
        for (size_t i = 0; i < preset.values.size(); ++i)
        {
            auto& parameter = static_cast<juce::RangedAudioParameter&>(*instrument.getParameters()[static_cast<int>(i)]);
            parameter.setValueNotifyingHost(parameter.convertTo0to1(preset.values[i]));
        }
        instrument.reset();
        const auto output = render(instrument, 48000, blocks, false, preset.values.front() == 0.f);
        if (!output.finite || output.peak < .006f || output.peak > 1.f)
        {
            std::fprintf(stderr, "%s: preset %s has unexpected peak %.4f.\n",
                         instrument.getName().toRawUTF8(), preset.name, output.peak);
            return false;
        }
    }
    return true;
}

enum class Soundscape { tokyo, kyoto, iceland };

bool captureCityPreset(juce::AudioPluginInstance& instrument, const auto& presets,
                       const juce::String& name, int seconds)
{
    const auto preview = juce::SystemStats::getEnvironmentVariable("UDAW_SOUNDSCAPE_PREVIEWS", {});
    if (!juce::File::isAbsolutePath(preview)) return true;
    const juce::File folder(preview);
    if (folder.createDirectory().failed()) return false;
    const auto preset = std::find_if(presets.begin(), presets.end(),
                                     [&](const auto& candidate) { return name == candidate.name; });
    if (preset == presets.end()) return false;
    for (size_t index = 0; index < preset->values.size(); ++index)
    {
        auto& parameter = static_cast<juce::RangedAudioParameter&>(*instrument.getParameters()[static_cast<int>(index)]);
        parameter.setValueNotifyingHost(parameter.convertTo0to1(preset->values[index]));
    }
    constexpr int rate = 48000;
    instrument.prepareToPlay(rate, blockSize);
    instrument.reset();
    juce::AudioBuffer<float> audio(2, rate * seconds);
    juce::MidiBuffer midi;
    for (int offset = 0; offset < audio.getNumSamples(); offset += blockSize)
    {
        const auto count = std::min(blockSize, audio.getNumSamples() - offset);
        juce::AudioBuffer<float> block(audio.getArrayOfWritePointers(), 2, offset, count);
        instrument.processBlock(block, midi);
    }
    audio.applyGainRamp(audio.getNumSamples() - 2400, 2400, 1.f, 0.f);
    return writeSoundscapePreview(folder.getChildFile(instrument.getName() + " - " + name + ".wav"), audio, rate);
}

bool verifyCrosswalkCycle()
{
    using namespace studio::citySoundscapes;
    constexpr int rate = 8000;
    CityScene scene(City::tokyo);
    scene.prepare(1.f / rate);
    scene.setCrosswalk(true);
    for (const auto voice : {SignalVoice::piyo, SignalVoice::cuckoo})
    {
        const auto recording = tokyoRecording::crossingSignal(voice == SignalVoice::cuckoo);
        if (recording.channels != 2 || recording.frames != 12 * tokyoRecording::rate) return false;
        scene.reset();
        scene.setTokyoChoices(voice, TrainType::mixed, EventRate::normal, EventRate::normal, false);
        float duringWalk = 0.f, stereoDifference = 0.f;
        for (int frame = 0; frame < 40 * rate; ++frame)
        {
            const auto output = scene.render({0.f, 0.f, 1.f}, .5f, 1.f);
            const auto peak = std::max(std::abs(output[0]), std::abs(output[1]));
            if (!std::isfinite(peak)) return false;
            const auto time = frame / rate;
            if (time >= 9 && time < 19)
            {
                duringWalk = std::max(duringWalk, peak);
                stereoDifference = std::max(stereoDifference, std::abs(output[0] - output[1]));
            }
            if ((time < 7 || time >= 21) && peak > .00001f) return false;
        }
        if (duringWalk <= .01f || stereoDifference <= .01f) return false;
    }
    return true;
}

bool verifyCrosswalkRates()
{
    using namespace studio::citySoundscapes;
    constexpr int sampleRate = 8000;
    constexpr std::array rates {EventRate::sparse, EventRate::normal, EventRate::frequent};
    constexpr std::array secondWalkStarts {64., 40., 29.};
    for (const auto voice : {SignalVoice::chimes, SignalVoice::piyo, SignalVoice::cuckoo})
    {
        for (size_t index = 0; index < rates.size(); ++index)
        {
            CityScene scene(City::tokyo);
            scene.prepare(1.f / sampleRate);
            scene.setCrosswalk(true);
            scene.setTokyoChoices(voice, TrainType::mixed, EventRate::normal, rates[index]);
            float firstPeak = 0.f, secondPeak = 0.f;
            for (int frame = 0; frame < (secondWalkStarts[index] + 4.) * sampleRate; ++frame)
            {
                const auto output = scene.render({0.f, 0.f, 1.f}, .5f, 1.f);
                const auto peak = std::max(std::abs(output[0]), std::abs(output[1]));
                const auto time = static_cast<double>(frame) / sampleRate;
                if (!std::isfinite(peak)) return false;
                if (time >= 8. && time < 12.) firstPeak = std::max(firstPeak, peak);
                if (time >= secondWalkStarts[index]) secondPeak = std::max(secondPeak, peak);
                if (time > 20.1 && time < secondWalkStarts[index] - .15 && peak > .00001f) return false;
            }
            if (firstPeak <= .01f || secondPeak <= .01f) return false;
        }
    }
    return true;
}

bool verifyCrosswalkTransitions()
{
    using namespace studio::citySoundscapes;
    constexpr int sampleRate = 24000;
    constexpr int warmup = 9 * sampleRate + 5338;
    constexpr int settle = sampleRate / 20;
    const auto difference = [](const auto& left, const auto& right) {
        return std::max(std::abs(left[0] - right[0]), std::abs(left[1] - right[1]));
    };
    const auto choose = [](CityScene& scene, SignalVoice voice) {
        scene.setTokyoChoices(voice, TrainType::mixed, EventRate::normal, EventRate::normal);
    };
    for (bool switchSignal : {true, false})
    {
        CityScene changed(City::tokyo), original(City::tokyo), destination(City::tokyo);
        for (auto* scene : {&changed, &original, &destination})
        {
            scene->prepare(1.f / sampleRate);
            scene->setCrosswalk(scene != &destination || switchSignal);
            choose(*scene, (scene == &destination && switchSignal) ? SignalVoice::cuckoo : SignalVoice::piyo);
        }
        const auto mix = switchSignal ? std::array{0.f, 0.f, 1.f} : std::array{0.f, 1.f, 0.f};
        const auto render = [&](CityScene& scene) { return scene.render(mix, .5f, 1.f, switchSignal ? 0.f : 1.f); };
        for (int i = 0; i < warmup; ++i)
            for (auto* scene : {&changed, &original, &destination}) render(*scene);
        if (switchSignal) choose(changed, SignalVoice::cuckoo);
        else changed.setCrosswalk(false);

        const auto outgoing = render(original);
        const auto incoming = render(destination);
        const auto first = render(changed);
        if (difference(first, outgoing) > .002f || difference(outgoing, incoming) < .02f) return false;

        for (int i = 1; i <= settle; ++i)
        {
            const auto output = render(changed);
            const auto before = render(original);
            const auto after = render(destination);
            if (!std::isfinite(output[0]) || !std::isfinite(output[1])) return false;
            if (i == settle)
            {
                if (switchSignal && difference(output, after) > .00001f) return false;
                if (!switchSignal && difference(output, before) < .001f) return false;
            }
        }
    }
    return true;
}

bool verifyRecordedSceneTimeline()
{
    using namespace studio;
    using namespace citySoundscapes;
    constexpr fieldRecording::Arrangement::Mix gains {.77f, .64f, .51f, .45f};
    const auto verify = [&](const fieldRecording::Scene& scene) {
        fieldRecording::Arrangement straight, jumped;
        constexpr double first = 823.412375;
        constexpr double step = 1.0 / 48000.0;
        float peak = 0.f;
        for (int i = -768; i < 8192; ++i)
        {
            const auto time = first + i * step;
            const auto expected = straight.tick(&scene, gains, time, 1.f);
            if (i < 0) continue;
            if (expected != jumped.tick(&scene, gains, time, 1.f)) return false;
            if (!std::isfinite(expected[0]) || !std::isfinite(expected[1])) return false;
            peak = std::max({peak, std::abs(expected[0]), std::abs(expected[1])});
        }
        return peak > .01f && peak <= 1.f;
    };
    if (!verify(cityRecordingScene(City::tokyo, 7)) || !verify(cityRecordingScene(City::kyoto, 8)) ||
        !verify(iceland::coastalRecordingScene(12))) return false;

    iceland::Reinisfjara coast;
    set(coast, "surf", 49.f);
    juce::MemoryBlock state, migrated;
    coast.getStateInformation(state);
    set(coast, "field-scene", 4.f);
    coast.setStateInformation(state.getData(), sizeof(juce::int32) + iceland::fieldScene * sizeof(float));
    coast.getStateInformation(migrated);
    return migrated == state;
}

bool verifyTokyoCredits()
{
    studio::citySoundscapes::DayInTokyo instrument;
    const std::unique_ptr<juce::AudioProcessorEditor> editor(instrument.createEditor());
    if (!editor) return false;
    studio::addPluginAbout(*editor, {"uDAW Day in Tokyo", "1.1.1", "uDAW", "VST3", true,
                                    studio::citySoundscapes::tokyoRecording::credits()});
    auto* about = dynamic_cast<juce::Button*>(find(*editor, "plugin-about"));
    if (!about || !about->onClick) return false;
    about->onClick();
    juce::StringArray urls;
    juce::Viewport* viewport = nullptr;
    const auto collect = [&](auto&& self, juce::Component& item) -> void {
        if (auto* link = dynamic_cast<juce::HyperlinkButton*>(&item)) urls.add(link->getURL().toString(false));
        if (auto* candidate = dynamic_cast<juce::Viewport*>(&item); candidate && candidate->getViewedComponent() &&
            candidate->getViewedComponent()->getHeight() > candidate->getHeight()) viewport = candidate;
        for (auto* child : item.getChildren()) self(self, *child);
    };
    collect(collect, *editor);
    if (!viewport || urls.size() < 59 ||
        !urls.contains("https://creativecommons.org/licenses/by/3.0/") ||
        !urls.contains("https://creativecommons.org/publicdomain/zero/1.0/") ||
        !urls.contains("https://bigsoundbank.com/crossroads-in-japan-s0910.html") ||
        !urls.contains("https://freesound.org/people/manuke/sounds/315898/") ||
        !urls.contains("https://freesound.org/people/RutgerMuller/sounds/364894/") ||
        !urls.contains("https://commons.wikimedia.org/wiki/File:Rain.ogg")) return false;
    if (!snapshot(*editor, "Day in Tokyo - About")) return false;
    viewport->setViewPosition(0, viewport->getViewedComponent()->getHeight());
    return viewport->getViewPositionY() > 0 && snapshot(*editor, "Day in Tokyo - About scrolled");
}

bool verifyTokyoStateMigration()
{
    using namespace studio::citySoundscapes;
    DayInTokyo instrument;
    set(instrument, "signal-type", 2.f);
    set(instrument, "layer-one", 38.f);
    juce::MemoryBlock state;
    instrument.getStateInformation(state);
    const auto& parameters = instrument.getParameters();
    if (parameters.size() != tokyoControlCount) return false;
    for (int legacyCount : {static_cast<int>(controlCount), controlCount + 1, tokyoRailControlCount - 1, tokyoRailControlCount, tokyoTrafficControlCount, tokyoCrosswalkControlCount})
    {
        set(instrument, "layer-one", 82.f);
        set(instrument, "signal-type", 1.f);
        set(instrument, "train-type", 2.f);
        set(instrument, "train-rate", 0.f);
        set(instrument, "signal-rate", 2.f);
        set(instrument, "rail-scene", 1.f);
        set(instrument, "street-traffic", 73.f);
        set(instrument, "street-scene", 1.f);
        set(instrument, "field-scene", 9.f);
        const int legacyBytes = sizeof(juce::int32) + legacyCount * sizeof(float);
        instrument.setStateInformation(state.getData(), legacyBytes);
        juce::MemoryBlock restored;
        instrument.getStateInformation(restored);
        if (restored.getSize() != state.getSize() ||
            std::memcmp(restored.getData(), state.getData(), legacyBytes) != 0) return false;
        for (int i = legacyCount; i < parameters.size(); ++i)
            if (parameters[i]->getValue() != parameters[i]->getDefaultValue()) return false;
    }
    return true;
}

bool verifyKyotoRecordings()
{
    using namespace studio::citySoundscapes;
    SpiritOfKyoto instrument;
    juce::MemoryBlock state;
    instrument.getStateInformation(state);
    set(instrument, "field-mix", 100.f);
    set(instrument, "garden-wind", 100.f);
    set(instrument, "garden-voices", 100.f);
    instrument.setStateInformation(state.getData(), sizeof(juce::int32) + controlCount * sizeof(float));
    juce::MemoryBlock migrated;
    instrument.getStateInformation(migrated);
    if (migrated != state) return false;
    set(instrument, "garden-wind", 52.f);
    instrument.getStateInformation(state);
    set(instrument, "field-scene", 3.f);
    instrument.setStateInformation(state.getData(), sizeof(juce::int32) + kyotoRecordingControlCount * sizeof(float));
    instrument.getStateInformation(migrated);
    if (migrated != state) return false;

    CityScene scene(City::kyoto);
    scene.prepare(1.f / 48000.f);
    std::array<float, 5> peaks {};
    const std::array beds {std::array{1.f, 0.f, 0.f}, std::array{0.f, 1.f, 0.f}, std::array{0.f, 0.f, 1.f}};
    for (size_t index = 0; index < peaks.size(); ++index)
    {
        scene.reset();
        const auto mix = index < beds.size() ? beds[index] : std::array<float, 3>{};
        for (int frame = 0; frame < 3 * 48000; ++frame)
        {
            const auto sample = scene.render(mix, .5f, 1.f, 0.f, 1.f, index == 3 ? 1.f : 0.f, index == 4 ? 1.f : 0.f);
            for (const auto value : sample)
            {
                if (!std::isfinite(value)) return false;
                peaks[index] = std::max(peaks[index], std::abs(value));
            }
        }
    }
    return std::all_of(peaks.begin(), peaks.end(), [](float peak) { return peak > .008f && peak < 1.f; });
}

bool verifyStreetTraffic()
{
    using namespace studio::citySoundscapes;
    const auto recording = tokyoRecording::streetTraffic();
    CityScene scene(City::tokyo);
    scene.prepare(1.f / static_cast<float>(tokyoRecording::rate));
    if (scene.render({}, 0.f, 1.f) != CityScene::Stereo{}) return false;

    float peak = 0.f, stereoDifference = 0.f;
    for (int frame = 0; frame <= recording.frames; ++frame)
    {
        const auto output = scene.render({}, 0.f, 1.f, 1.f);
        const auto index = frame % recording.frames;
        for (int channel = 0; channel < 2; ++channel)
        {
            if (!std::isfinite(output[channel]) || std::abs(output[channel] - .48f * recording.at(index, channel)) > .003f)
                return false;
            peak = std::max(peak, std::abs(output[channel]));
        }
        stereoDifference += std::abs(output[0] - output[1]);
    }
    if (peak <= .15f || peak >= .5f || stereoDifference <= recording.frames * .005f) return false;

    const auto preview = juce::SystemStats::getEnvironmentVariable("UDAW_SOUNDSCAPE_PREVIEWS", {});
    if (!juce::File::isAbsolutePath(preview)) return true;
    const juce::File folder(preview);
    if (folder.createDirectory().failed()) return false;
    DayInTokyo instrument;
    set(instrument, "playback", 1.f);
    set(instrument, "keys", 0.f);
    set(instrument, "layer-one", 0.f);
    set(instrument, "layer-two", 0.f);
    set(instrument, "layer-three", 0.f);
    set(instrument, "space", 0.f);
    set(instrument, "street-traffic", 90.f);
    constexpr int previewRate = 48000;
    instrument.prepareToPlay(previewRate, blockSize);
    juce::AudioBuffer<float> rendered(2, previewRate * 24);
    juce::MidiBuffer midi;
    for (int start = 0; start < rendered.getNumSamples(); start += blockSize)
    {
        const auto count = std::min(blockSize, rendered.getNumSamples() - start);
        juce::AudioBuffer<float> block(rendered.getArrayOfWritePointers(), 2, start, count);
        instrument.processBlock(block, midi);
    }
    rendered.applyGainRamp(rendered.getNumSamples() - 2400, 2400, 1.f, 0.f);
    return writeSoundscapePreview(folder.getChildFile("Day in Tokyo - Street Traffic.wav"), rendered, previewRate);
}

bool verifyBusyStation()
{
    using namespace studio::citySoundscapes;
    constexpr float rate = 8000.f, step = 1.f / rate;
    CityScene scene(City::tokyo);
    scene.prepare(step);
    scene.setTokyoChoices(SignalVoice::chimes, TrainType::mixed, EventRate::normal, EventRate::sparse, true);
    std::array<float, 3> previous {-1.f, -1.f, -1.f};
    std::array<int, 3> passes {};
    bool simultaneous = false, togetherMoving = false, arrival = false, departure = false;
    float lastIdle = -1.f;
    int steady = 0;
    double energy = 0;
    for (int frame = 0; frame < static_cast<int>(rate * 125.f); ++frame)
    {
        const auto sample = scene.render({1.f, 0.f, 0.f}, .56f, 1.f);
        if (!std::isfinite(sample[0]) || !std::isfinite(sample[1])) return false;
        energy += std::abs(sample[0]) + std::abs(sample[1]);
        if (frame % 160 != 0) continue;
        const auto trains = scene.trainView();
        int active = 0, moving = 0;
        for (size_t i = 0; i < trains.size(); ++i)
        {
            const auto position = trains[i].visible ? trains[i].position : -1.f;
            if (position >= 0.f)
            {
                ++active;
                if (previous[i] < 0.f) ++passes[i];
                if (previous[i] >= 0.f && std::abs(position - previous[i]) > 0.00001f) ++moving;
            }
            previous[i] = position;
        }
        simultaneous |= active == 3;
        togetherMoving |= moving >= 2;
        if (trains[0].visible && std::abs(trains[0].position - .5f) < .000001f)
        {
            ++steady;
            arrival |= steady > 50;
            lastIdle = trains[0].position;
        }
        else if (arrival && trains[0].visible && trains[0].position > lastIdle + .1f)
            departure = true;
    }
    if (!simultaneous || !togetherMoving || !arrival || !departure || energy < 100.0 ||
        std::any_of(passes.begin(), passes.end(), [](int count) { return count < 3; })) return false;

    const auto preview = juce::SystemStats::getEnvironmentVariable("UDAW_SOUNDSCAPE_PREVIEWS", {});
    if (preview.isEmpty()) return true;
    const juce::File folder(preview);
    if (folder.createDirectory().failed()) return false;
    DayInTokyo instrument;
    constexpr int previewRate = 48000, size = 512;
    instrument.prepareToPlay(previewRate, size);
    for (size_t i = 0; i < tokyoPresets.back().values.size(); ++i)
    {
        auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(instrument.getParameters()[static_cast<int>(i)]);
        if (!parameter) return false;
        parameter->setValueNotifyingHost(parameter->convertTo0to1(tokyoPresets.back().values[i]));
    }
    juce::AudioBuffer<float> rendered(2, previewRate * 18), block(2, size);
    juce::MidiBuffer midi;
    for (int at = 0; at < rendered.getNumSamples(); at += size)
    {
        instrument.processBlock(block, midi);
        const auto count = std::min(size, rendered.getNumSamples() - at);
        for (int channel = 0; channel < 2; ++channel)
            rendered.copyFrom(channel, at, block, channel, 0, count);
    }
    return writeSoundscapePreview(folder.getChildFile("Day in Tokyo - Busy Station.wav"), rendered, previewRate);
}

bool verifyTokyoCrossing()
{
    studio::citySoundscapes::DayInTokyo instrument;
    constexpr int rate = 48000, length = rate * 3, gap = rate / 3;
    juce::AudioBuffer<float> preview(2, 2 * length + gap);
    preview.clear();
    set(instrument, "playback", 1.f);
    set(instrument, "keys", 0.f);
    set(instrument, "layer-one", 0.f);
    set(instrument, "layer-two", 0.f);
    set(instrument, "layer-three", 100.f);
    set(instrument, "motion", 50.f);
    set(instrument, "space", 0.f);
    for (int call = 0; call < 2; ++call)
    {
        set(instrument, "signal-type", static_cast<float>(call + 1));
        instrument.prepareToPlay(rate, blockSize);
        const auto offset = call * (length + gap);
        for (int frame = 0; frame < length; frame += blockSize)
        {
            juce::AudioBuffer<float> block(preview.getArrayOfWritePointers(), 2, offset + frame,
                                           std::min(blockSize, length - frame));
            juce::MidiBuffer midi;
            instrument.processBlock(block, midi);
        }
        constexpr int answerStart = rate * 4 / 5;
        constexpr int window = rate * 2 / 5;
        const auto first = preview.getMagnitude(0, offset, window);
        const auto second = preview.getMagnitude(1, offset + answerStart, window);
        if (first < .03f || second < .03f ||
            first < 1.7f * preview.getMagnitude(1, offset, window) ||
            second < 1.7f * preview.getMagnitude(0, offset + answerStart, window))
            return false;
    }
    if (std::equal(preview.getReadPointer(0), preview.getReadPointer(0) + length,
                   preview.getReadPointer(0, length + gap))) return false;

    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_CROSSING_PREVIEW", {});
    if (!juce::File::isAbsolutePath(path)) return true;
    const juce::File folder(path);
    if (folder.createDirectory().failed()) return false;
    preview.applyGain(.65f / preview.getMagnitude(0, preview.getNumSamples()));
    return writeSoundscapePreview(folder.getChildFile("Day in Tokyo - Crossing Calls.wav"), preview, rate);
}

bool verifyTokyoRailPropagation()
{
    using studio::citySoundscapes::TokyoRailPropagation;
    constexpr int rate = 48000;
    constexpr double emittedPitch = 830.0, initialDistance = 130.0;
    TokyoRailPropagation path;
    path.prepare(rate, 240.0);

    const auto nearDelay = path.delayFrames(8.0);
    const auto farDelay = path.delayFrames(114.0);
    if (nearDelay != 1120 || farDelay != 15953) return false;
    path.sendJoint(farDelay, 1.f, -.8f);
    path.sendJoint(nearDelay, 1.f, .8f);
    for (size_t frame = 0; frame <= farDelay; ++frame)
    {
        const auto joint = path.listen().joints;
        if (frame == nearDelay)
        {
            if (joint[1] <= joint[0]) return false;
        }
        else if (frame == farDelay)
        {
            if (joint[0] <= joint[1]) return false;
        }
        else if (joint[0] != 0.f || joint[1] != 0.f) return false;
    }

    for (const auto radialSpeed : {-80.0, 0.0, 80.0})
    {
        path.reset();
        float previous = 0.f;
        double firstCrossing = 0.0, lastCrossing = 0.0;
        int peaks = 0;
        for (int frame = 0; frame < rate * 2 / 3; ++frame)
        {
            const auto time = static_cast<double>(frame) / rate;
            const auto signal = std::sin(juce::MathConstants<double>::twoPi * emittedPitch * time);
            path.sendMoving(0, initialDistance + radialSpeed * time, static_cast<float>(signal), 0.f);
            const auto heard = path.listen().rolling[0];
            if (time < initialDistance / 343.0 && heard != 0.f) return false;
            if (time > .4 && previous < 0.f && heard >= 0.f)
            {
                const auto crossing = frame - heard / static_cast<double>(heard - previous);
                if (peaks++ == 0) firstCrossing = crossing;
                lastCrossing = crossing;
            }
            previous = heard;
        }
        if (peaks < 120) return false;
        const auto receivedPitch = (peaks - 1) * rate / (lastCrossing - firstCrossing);
        if (std::abs(receivedPitch - emittedPitch * 343.0 / (343.0 + radialSpeed)) > .1)
            return false;
    }
    return true;
}

bool verifyTokyoTrainJoints()
{
    using namespace studio::citySoundscapes;
    constexpr int rate = 48000, duration = 28;
    constexpr double speed = 40.0 / 3.6;
    constexpr size_t jointCount = 20, axleCount = 12;
    constexpr std::array axleOffsets {0.0, 2.2, 13.8, 16.0, 20.0, 22.2, 33.8, 36.0, 40.0, 42.2, 53.8, 56.0};
    for (const bool westbound : {false, true})
    {
        TokyoRailCrossings crossings;
        crossings.reset(0.0);
        std::array<std::vector<int>, jointCount> hits;
        bool axleOrder = true;
        for (int frame = 0; frame < duration * rate; ++frame)
            crossings.advance(speed * frame / rate, westbound, [&](size_t joint, size_t axle) {
                axleOrder &= joint < hits.size() && axle == hits[joint].size();
                if (joint < hits.size()) hits[joint].push_back(frame);
            });
        if (!axleOrder) return false;
        for (size_t joint = 0; joint < hits.size(); ++joint)
        {
            if (hits[joint].size() != axleCount) return false;
            const auto alongTrack = westbound ? jointCount - joint : joint + 1;
            for (size_t axle = 0; axle < axleCount; ++axle)
            {
                const auto expected = (alongTrack * 12.0 + axleOffsets[axle]) / speed;
                if (std::abs(hits[joint][axle] / static_cast<double>(rate) - expected) > 1.01 / rate)
                    return false;
            }
        }
    }

    TokyoRail rail;
    rail.prepare(1.f / rate);
    rail.choose(TrainType::local);
    std::array<double, 2> approach {}, departure {};
    float nearPeak = 0.f, farPeak = 0.f;
    int firstArrival = -1;
    for (int frame = 0; frame < duration * rate; ++frame)
    {
        const auto clicks = rail.tick(.5f, 0.f, 0.f, 1.f).joints;
        if (firstArrival < 0 && std::abs(clicks[0]) > .000001f) firstArrival = frame;
        for (size_t channel = 0; channel < clicks.size(); ++channel)
        {
            const auto magnitude = std::abs(clicks[channel]);
            if (frame < 3 * rate)
            {
                approach[channel] += magnitude;
                farPeak = std::max(farPeak, magnitude);
            }
            if (frame > 25 * rate) departure[channel] += magnitude;
            if (frame > 12 * rate && frame < 16 * rate) nearPeak = std::max(nearPeak, magnitude);
        }
    }
    const auto expectedArrival = 12.0 / speed + std::hypot(114.0, 8.0) / 343.0;
    return std::abs(static_cast<double>(firstArrival) / rate - expectedArrival) < .004 &&
        approach[1] > .5 && approach[0] > 1.5 * approach[1] &&
        departure[0] > .5 && departure[1] > 1.5 * departure[0] && nearPeak > 3.f * farPeak;
}

bool verifyTokyoTraffic()
{
    using namespace studio::citySoundscapes;
    constexpr int rate = 12000, seconds = 5 * 60;
    constexpr float step = 1.f / rate;
    struct Timing
    {
        std::vector<int> trains, calls;
        int local = 0, express = 0;
    };
    const auto measureTiming = [](EventRate trainRate, EventRate signalRate)
    {
        TokyoRail rail;
        rail.prepare(step);
        TokyoSignals signals;
        signals.reset();
        const auto trains = eventCadence(trainRate), calls = eventCadence(signalRate);
        Timing timing;
        bool passing = false;
        int lastCall = -4 * rate;
        juce::Random noise(1934);
        for (int frame = 0; frame < seconds * rate; ++frame)
        {
            rail.tick(.5f, noise.nextFloat() * 2.f - 1.f, noise.nextFloat() * 2.f - 1.f, trains);
            const auto view = rail.view();
            const bool visible = view.position > .001f && view.position < .999f;
            if (visible && !passing)
            {
                timing.trains.push_back(frame);
                if (view.express) ++timing.express;
                else ++timing.local;
            }
            passing = visible;
            if (std::abs(signals.tick(step, .5f, calls).sample) > .025f)
            {
                if (frame - lastCall >= 3 * rate) timing.calls.push_back(frame);
                lastCall = frame;
            }
        }
        return timing;
    };
    const auto normal = measureTiming(EventRate::normal, EventRate::normal);
    const auto busyRail = measureTiming(EventRate::frequent, EventRate::sparse);
    const auto busyStreet = measureTiming(EventRate::sparse, EventRate::frequent);
    const auto irregular = [](const std::vector<int>& events)
    {
        std::set<int> gaps;
        for (size_t i = 1; i < events.size(); ++i) gaps.insert((events[i] - events[i - 1]) / rate);
        return events.size() >= 5 && events.back() > 4 * 60 * rate && gaps.size() >= 4;
    };
    std::printf("Tokyo 5-minute traffic: trains %zu/%zu/%zu (sparse/normal/frequent), calls %zu/%zu/%zu.\n",
        busyStreet.trains.size(), normal.trains.size(), busyRail.trains.size(),
        busyRail.calls.size(), normal.calls.size(), busyStreet.calls.size());
    if (!irregular(normal.trains) || !irregular(normal.calls) || normal.local < 2 || normal.express < 2 ||
        !(busyStreet.trains.size() < normal.trains.size() && normal.trains.size() < busyRail.trains.size()) ||
        !(busyRail.calls.size() < normal.calls.size() && normal.calls.size() < busyStreet.calls.size()))
        return false;

    DayInTokyo instrument;
    set(instrument, "playback", 1.f);
    set(instrument, "keys", 0.f);
    set(instrument, "layer-one", 100.f);
    set(instrument, "layer-two", 0.f);
    set(instrument, "layer-three", 0.f);
    set(instrument, "motion", 46.f);
    set(instrument, "space", 0.f);
    constexpr int previewRate = 48000;
    const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_TOKYO_RAIL_PREVIEW", {});
    const bool capture = juce::File::isAbsolutePath(directory);
    if (capture && juce::File(directory).createDirectory().failed()) return false;
    const std::array fileNames {"Day in Tokyo - Track Joints.wav", "Day in Tokyo - Shinkansen Pass.wav"};
    for (size_t i = 0; i < fileNames.size(); ++i)
    {
        const int length = (i == 0 ? 33 : 10) * previewRate;
        juce::AudioBuffer<float> audio(2, length);
        set(instrument, "train-type", static_cast<float>(i + 1));
        instrument.prepareToPlay(previewRate, blockSize);
        juce::MidiBuffer midi;
        int lastAudibleFrame = 0;
        for (int frame = 0; frame < length; frame += blockSize)
        {
            juce::AudioBuffer<float> block(audio.getArrayOfWritePointers(), 2, frame, std::min(blockSize, length - frame));
            instrument.processBlock(block, midi);
            if (block.getMagnitude(0, block.getNumSamples()) > .0015f) lastAudibleFrame = frame + block.getNumSamples();
        }
        const auto peak = audio.getMagnitude(0, length);
        if (peak < .025f || !std::isfinite(peak) || audio.getMagnitude(0, length - previewRate, previewRate) > .0002f)
            return false;
        if (capture)
        {
            audio.applyGain(.76f / peak);
            const juce::AudioBuffer<float> excerpt(audio.getArrayOfWritePointers(), 2,
                                                   std::min(length, lastAudibleFrame + previewRate / 3));
            if (!writeSoundscapePreview(juce::File(directory).getChildFile(fileNames[i]), excerpt, previewRate)) return false;
        }
    }
    return true;
}

bool captureTokyoCrowdPreview()
{
    const auto destination = juce::SystemStats::getEnvironmentVariable("UDAW_TOKYO_CROWD_PREVIEW", {});
    if (!juce::File::isAbsolutePath(destination)) return true;
    const juce::File folder(destination);
    if (folder.createDirectory().failed()) return false;
    studio::citySoundscapes::DayInTokyo instrument;
    set(instrument, "playback", 1.f);
    set(instrument, "keys", 0.f);
    set(instrument, "layer-one", 0.f);
    set(instrument, "layer-two", 100.f);
    set(instrument, "layer-three", 0.f);
    set(instrument, "motion", 50.f);
    set(instrument, "space", 0.f);
    constexpr int rate = 48000, duration = 14 * rate;
    instrument.prepareToPlay(rate, blockSize);
    juce::AudioBuffer<float> output(2, duration);
    juce::MidiBuffer midi;
    for (int start = 0; start < duration; start += blockSize)
    {
        juce::AudioBuffer<float> block(output.getArrayOfWritePointers(), 2, start, std::min(blockSize, duration - start));
        instrument.processBlock(block, midi);
    }
    const auto peak = output.getMagnitude(0, duration);
    if (!std::isfinite(peak) || peak < .008f) return false;
    output.applyGainRamp(duration - rate, rate, 1.f, 0.f);
    return writeSoundscapePreview(folder.getChildFile("Day in Tokyo - Crowd.wav"), output, rate);
}

bool captureSoundscapePreview(juce::AudioPluginInstance& instrument, Soundscape location)
{
    const auto path = juce::SystemStats::getEnvironmentVariable(
        location == Soundscape::iceland ? "UDAW_ICELAND_PREVIEW" : "UDAW_CITY_PREVIEWS", {});
    if (!juce::File::isAbsolutePath(path)) return true;
    const juce::File directory(path);
    if (directory.createDirectory().failed()) return false;

    struct Note { float at, until; int pitch; float velocity; };
    constexpr std::array street {
        Note{3.2f, 6.7f, 48, .62f}, Note{3.2f, 6.3f, 55, .56f}, Note{3.6f, 5.5f, 62, .47f},
        Note{4.4f, 5.1f, 67, .63f}, Note{5.9f, 7.1f, 64, .53f}, Note{7.5f, 10.f, 45, .58f},
        Note{7.8f, 10.f, 52, .61f}, Note{8.2f, 9.5f, 59, .56f}, Note{9.5f, 11.5f, 62, .57f}
    };
    constexpr std::array garden {
        Note{4.4f, 7.5f, 50, .51f}, Note{4.8f, 5.7f, 62, .58f}, Note{5.4f, 6.5f, 65, .56f},
        Note{6.2f, 7.9f, 69, .66f}, Note{7.9f, 10.8f, 57, .46f}, Note{8.f, 9.f, 67, .51f},
        Note{8.9f, 9.8f, 65, .44f}, Note{9.6f, 11.9f, 62, .55f}, Note{11.5f, 13.1f, 60, .40f}
    };
    constexpr std::array coast {
        Note{2.7f, 4.8f, 50, .62f}, Note{3.8f, 5.3f, 57, .48f}, Note{5.2f, 6.4f, 62, .59f},
        Note{6.8f, 8.f, 64, .55f}, Note{8.1f, 9.7f, 69, .63f}, Note{9.4f, 10.7f, 74, .49f},
        Note{10.6f, 11.9f, 57, .45f}, Note{12.f, 13.1f, 67, .44f}, Note{13.f, 14.9f, 62, .38f}
    };
    constexpr int rate = 48000, duration = 16 * rate;
    juce::MidiBuffer performance, midi;
    const auto& parts = location == Soundscape::tokyo ? street : location == Soundscape::kyoto ? garden : coast;
    for (const auto& note : parts)
    {
        performance.addEvent(juce::MidiMessage::noteOn(1, note.pitch, note.velocity), juce::roundToInt(note.at * rate));
        performance.addEvent(juce::MidiMessage::noteOff(1, note.pitch), juce::roundToInt(note.until * rate));
    }
    set(instrument, "playback", 1.f);
    if (location == Soundscape::iceland)
    {
        set(instrument, "falls", 57.f);
        set(instrument, "ice", 75.f);
        set(instrument, "geyser", 72.f);
    }
    instrument.prepareToPlay(rate, blockSize);
    juce::AudioBuffer<float> output(2, duration);
    for (int start = 0; start < duration; start += blockSize)
    {
        const auto frames = std::min(blockSize, duration - start);
        juce::AudioBuffer<float> block(output.getArrayOfWritePointers(), 2, start, frames);
        midi.clear();
        midi.addEvents(performance, start, frames, -start);
        instrument.processBlock(block, midi);
    }
    const auto peak = output.getMagnitude(0, duration);
    if (!std::isfinite(peak) || peak < .01f) return false;
    output.applyGain(std::min(4.f, .72f / peak));
    output.applyGainRamp(duration - rate, rate, 1.f, 0.f);
    return writeSoundscapePreview(directory.getChildFile(instrument.getName() + ".wav"), output, rate);
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI initializeJuce;
    using namespace creativeTest;
    const auto fail = [](const juce::String& name, const char* operation) {
        std::fprintf(stderr, "%s: %s failed.\n", name.toRawUTF8(), operation);
        return 1;
    };
    studio::citySoundscapes::DayInTokyo tokyo;
    studio::citySoundscapes::SpiritOfKyoto kyoto;
    studio::iceland::Reinisfjara coast;
    using studio::citySoundscapes::tokyoPresets;
    using studio::citySoundscapes::kyotoPresets;
    const std::array instruments {
        std::pair<juce::AudioPluginInstance*, size_t>{&tokyo, tokyoPresets.size()},
        std::pair<juce::AudioPluginInstance*, size_t>{&kyoto, kyotoPresets.size()},
        std::pair<juce::AudioPluginInstance*, size_t>{&coast, studio::iceland::presets.size()}
    };
    for (const auto& [instrument, presetCount] : instruments)
    {
        for (const double rate : {44100.0, 48000.0, 96000.0})
        {
            instrument->prepareToPlay(rate, blockSize);
            const auto output = render(*instrument, rate, 160, false, true);
            if (!output.finite || output.peak > 1.0f || output.peak < .025f || output.beforeNote != 0.f)
                return fail(instrument->getName(), "stereo render");
        }
        if (instrument == &coast) render(*instrument, 96000, 130, false, false);
        if (!verifyEditor(*instrument, static_cast<int>(presetCount)))
            return fail(instrument->getName(), "ivory editor and presets");
        // Run the following playback checks from the factory state.
        for (auto* parameter : instrument->getParameters())
            parameter->setValueNotifyingHost(parameter->getDefaultValue());
    }

    constexpr std::array cityLayers {"layer-one", "layer-two", "layer-three"};
    constexpr std::array coastLayers {"surf", "falls", "wind", "ice", "geyser"};
    if (!captureSoundscapePreview(tokyo, Soundscape::tokyo) || !verifySoundscapePlayback(tokyo, cityLayers))
        return fail(tokyo.getName(), "scene playback or preview");
    if (!captureSoundscapePreview(kyoto, Soundscape::kyoto) || !verifySoundscapePlayback(kyoto, cityLayers))
        return fail(kyoto.getName(), "scene playback or preview");
    if (!captureSoundscapePreview(coast, Soundscape::iceland) || !verifySoundscapePlayback(coast, coastLayers))
        return fail(coast.getName(), "scene playback or preview");
    // A train-only preset starts down the track, with the first wheel impacts still in flight.
    if (!verifySoundscapePresets(tokyo, studio::citySoundscapes::tokyoPresets, studio::citySoundscapes::tokyo.groups.size(), 600))
        return fail(tokyo.getName(), "factory preset audio");
    if (!verifySoundscapePresets(kyoto, studio::citySoundscapes::kyotoPresets, studio::citySoundscapes::kyoto.groups.size()))
        return fail(kyoto.getName(), "factory preset audio");
    if (!verifySoundscapePresets(coast, studio::iceland::presets, studio::iceland::categories.size()))
        return fail(coast.getName(), "factory preset audio");
    if (!captureCityPreset(tokyo, tokyoPresets, "Crosswalk", 32) || !verifyCrosswalkCycle())
        return fail(tokyo.getName(), "crosswalk timing or preview");
    if (!verifyCrosswalkRates())
        return fail(tokyo.getName(), "recorded signal rate");
    if (!verifyCrosswalkTransitions())
        return fail(tokyo.getName(), "live crosswalk transitions");
    if (!captureCityPreset(tokyo, tokyoPresets, "Rain at the Crossing", 70) ||
        !captureCityPreset(kyoto, kyotoPresets, "Water Harp Court", 70) ||
        !captureCityPreset(coast, studio::iceland::presets, "Under the Falls", 70))
        return fail("Recorded soundscapes", "field-scene audio preview");
    if (!captureCityPreset(kyoto, kyotoPresets, "Temple Courtyard", 24))
        return fail(kyoto.getName(), "temple courtyard preview");
    if (!verifyRecordedSceneTimeline())
        return fail("Recorded soundscapes", "timeline repeatability or Reinisfjara state migration");
    if (!verifyTokyoCredits())
        return fail(tokyo.getName(), "recording credits and source links");
    if (!verifyKyotoRecordings())
        return fail(kyoto.getName(), "recorded garden layers or older state migration");
    if (!verifyStreetTraffic())
        return fail(tokyo.getName(), "recorded stereo street traffic and loop wrap");
    if (!verifyTokyoStateMigration())
        return fail(tokyo.getName(), "older state migration");
    if (!verifyTokyoCrossing())
        return fail(tokyo.getName(), "crossing calls");
    if (!verifyTokyoRailPropagation())
        return fail(tokyo.getName(), "sound travel time or moving-source Doppler shift");
    if (!verifyTokyoTrainJoints())
        return fail(tokyo.getName(), "three-car track-joint timing");
    if (!captureTokyoCrowdPreview())
        return fail(tokyo.getName(), "isolated crowd preview");
    if (!verifyBusyStation())
        return fail(tokyo.getName(), "overlapping station trains or preview");
    if (!verifyTokyoTraffic())
        return fail(tokyo.getName(), "long scene timing or train audio");

    return 0;
}
