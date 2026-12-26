#pragma once

#include "PitchKeyboard.h"
#include "../../Shared/Ui/PluginValueButton.h"
#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/FactoryPresetMenu.h"

#include "../../Shared/Dsp/PitchEditing.h"
#include "../../Shared/Ui/SettingsPanel.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <signalsmith-stretch/signalsmith-stretch.h>

namespace studio
{
class PitchCorrection : public juce::AudioPluginInstance
{
public:
    static constexpr auto identifier = "udaw.pitch-correction";
    static constexpr auto harmonyIdentifier = "udaw.pitch-harmonizer";
    static constexpr std::array harmonyOffsets {0, 0, 7, -7, 12, -12};

    explicit PitchCorrection(bool harmonyMode = false)
        : AudioPluginInstance(BusesProperties{}.withInput("Input", juce::AudioChannelSet::stereo(), true)
                                               .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          harmony(harmonyMode)
    {
        juce::StringArray keys {tr("Follow project key"), tr("Chromatic")};
        keys.addArray(juce::StringArray {"C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"});
        juce::StringArray scales;
        for (const auto* name : MusicalKey::names) scales.add(tr(name));
        root = add<juce::AudioParameterChoice>("key", "Musical key", keys, wrapperType == wrapperType_VST3 ? 1 : 0);
        scale = add<juce::AudioParameterChoice>("scale", "Scale", scales, 0);
        strength = add<juce::AudioParameterFloat>("strength", harmony ? "Mix" : "Correction amount",
            juce::NormalisableRange<float>{0, 100, 1}, harmony ? 35.0f : 80.0f, juce::AudioParameterFloatAttributes{}.withLabel("%"));
        speed = add<juce::AudioParameterFloat>("speed", harmony ? "Transition time" : "Retune time",
            juce::NormalisableRange<float>{0, 200, 1, 0.55f}, 25.0f, juce::AudioParameterFloatAttributes{}.withLabel("ms"));
        preserve = add<juce::AudioParameterBool>("formants", "Preserve formants", true);
        if (harmony)
            interval = add<juce::AudioParameterChoice>("interval", "Harmony interval",
                juce::StringArray{tr("Third above"), tr("Third below"), tr("Fifth above"), tr("Fifth below"),
                                  tr("Octave above"), tr("Octave below")}, 0);
    }

    static juce::PluginDescription description(bool harmony = false)
    {
        juce::PluginDescription result;
        result.name = harmony ? "Pitch Harmonizer" : "Pitch correction";
        result.descriptiveName = harmony ? tr("Pitch Harmonizer") : tr("Automatic pitch correction") + "  Autotune  Auto Tune";
        result.fileOrIdentifier = harmony ? harmonyIdentifier : identifier;
        result.uniqueId = harmony ? 206 : 101;
        result.manufacturerName = result.pluginFormatName = "uDAW";
        result.category = tr("Built-in");
        result.numInputChannels = result.numOutputChannels = 2;
        return result;
    }

    void fillInPluginDescription(juce::PluginDescription& target) const override { target = description(harmony); }
    const juce::String getName() const override { return tr(harmony ? "Pitch Harmonizer" : "Automatic pitch correction"); }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        const auto window = juce::roundToInt(rate * 0.024);
        analysisHop = window / 4;
        stretch.configure(2, window, analysisHop, true);
        const auto latency = stretch.inputLatency() + stretch.outputLatency();
        setLatencySamples(latency);
        latencyMs.store(1000.0 * latency / rate, std::memory_order_relaxed);
        for (auto& channel : dry) channel.resize(static_cast<size_t>(latency));
        stride = std::max(1, juce::roundToInt(rate / 8000));
        detectorRate = rate / stride;
        maxLag = static_cast<int>(detectorRate / 60);
        minLag = std::max(2, static_cast<int>(detectorRate / 1250));
        for (auto& channel : history) channel.resize(static_cast<size_t>(2 * maxLag + maxLag / 2));
        ordered.resize(history.front().size());
        differences.resize(static_cast<size_t>(maxLag + 1));
        fadeStep = 1.0f / static_cast<float>(rate * 0.008);
        reset();
    }

    void releaseResources() override {}
    void reset() override
    {
        stretch.reset();
        for (auto& channel : dry) std::fill(channel.begin(), channel.end(), 0.0f);
        historyCount = historyPosition = dryPosition = 0;
        untilAnalysis = analysisHop;
        decimation = 0;
        sum = {};
        energy = {};
        previousInput = {};
        resamplePhase = 1;
        currentShift = harmony ? static_cast<float>(harmonyOffsets[interval->getIndex()]) : 0;
        ratio = std::exp2(currentShift / 12.0);
        wetMix = 0;
        correctionActive = currentShift != 0;
        previousTarget = -1;
        detected.store(-1, std::memory_order_relaxed);
    }

    void setProjectKey(MusicalKey key) { projectKey = key; }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        if (dry.front().empty()) return;
        const auto controls = audition.playback(*this);
        const auto amount = controls.get(strength) * 0.01f;
        const auto retuneTime = controls.get(speed);
        const auto setting = controls.get(root);
        const auto key = setting == 0 ? projectKey : MusicalKey {setting - 2, controls.get(scale)};
        const auto preserveFormants = controls.get(preserve);
        const auto harmonyChoice = harmony ? controls.get(interval) : -1;
        std::array<std::array<float, 512>, 2> wet;
        std::array<std::array<float, 1026>, 2> resampled;
        for (int start = 0; start < audio.getNumSamples();)
        {
            const auto count = std::min({audio.getNumSamples() - start, untilAnalysis, static_cast<int>(wet.front().size())});
            std::array channels {audio.getWritePointer(0, start), audio.getWritePointer(1, start)};
            std::array processed {wet[0].data(), wet[1].data()};
            pushPitchInput(channels[0], channels[1], count);
            const auto adjusted = resample(channels, count, resampled);
            stretch.setFormantFactor(preserveFormants ? static_cast<float>(1 / ratio) : 1.0f);
            // Resampling sets the exact pitch ratio. Stretch back to the original block length.
            stretch.process(resampled, adjusted, processed, count);
            const auto desiredMix = correctionActive && amount > 0 ? (harmony ? amount : 1.0f) : 0.0f;
            for (int i = 0; i < count; ++i)
            {
                wetMix += std::clamp(desiredMix - wetMix, -fadeStep, fadeStep);
                for (size_t channel = 0; channel < channels.size(); ++channel)
                {
                    const auto delayed = std::exchange(dry[channel][dryPosition], channels[channel][i]);
                    channels[channel][i] = std::lerp(delayed, processed[channel][i], wetMix);
                }
                if (++dryPosition == dry.front().size()) dryPosition = 0;
            }
            start += count;
            untilAnalysis -= count;
            if (untilAnalysis == 0)
            {
                analyse(key, amount, retuneTime, harmonyChoice);
                untilAnalysis = analysisHop;
            }
        }
    }

    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& result) override
    {
        juce::MemoryOutputStream stream(result, false);
        stream.writeInt(1);
        for (const auto* parameter : getParameters()) stream.writeFloat(parameter->getValue());
    }

    void setStateInformation(const void* data, int size) override
    {
        const auto& parameters = getParameters();
        if (size != static_cast<int>((parameters.size() + 1) * sizeof(float))) return;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() != 1) return;
        for (auto* parameter : parameters)
        {
            const auto value = stream.readFloat();
            if (std::isfinite(value)) parameter->setValueNotifyingHost(std::clamp(value, 0.0f, 1.0f));
        }
    }

private:
    template<size_t> friend class PitchCorrectionEditor;

    template <typename T, typename... Args>
    T* add(const char* id, const char* name, Args&&... args)
    {
        auto parameter = std::make_unique<T>(juce::ParameterID{id, 1}, tr(name), std::forward<Args>(args)...);
        auto* result = parameter.get();
        addHostedParameter(std::move(parameter));
        return result;
    }

    void pushPitchInput(const float* left, const float* right, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            sum[0] += left[i];
            sum[1] += right[i];
            if (++decimation == stride)
            {
                for (size_t channel = 0; channel < history.size(); ++channel)
                {
                    const auto sample = sum[channel] / stride;
                    auto& previous = history[channel][historyPosition];
                    energy[channel] += sample * sample - (historyCount == ordered.size() ? previous * previous : 0);
                    previous = sample;
                }
                if (++historyPosition == ordered.size()) historyPosition = 0;
                historyCount = std::min(historyCount + 1, ordered.size());
                decimation = 0;
                sum = {};
            }
        }
    }

    int resample(const std::array<float*, 2>& channels, int count, std::array<std::array<float, 1026>, 2>& output)
    {
        int written = 0;
        for (int i = 0; i < count; ++i)
        {
            const std::array current {channels[0][i], channels[1][i]};
            while (resamplePhase <= 1)
            {
                const auto fraction = static_cast<float>(resamplePhase);
                for (size_t channel = 0; channel < current.size(); ++channel)
                    output[channel][written] = std::lerp(previousInput[channel], current[channel], fraction);
                ++written;
                resamplePhase += ratio;
            }
            resamplePhase -= 1;
            previousInput = current;
        }
        return written;
    }

    void setShift(float shift, float retuneTime)
    {
        const auto retention = retuneTime > 0 ? static_cast<float>(std::exp(-1000.0 * analysisHop / (rate * retuneTime))) : 0.0f;
        currentShift = shift + retention * (currentShift - shift);
        ratio = std::clamp(std::exp2(currentShift / 12.0), harmony ? 0.5 : 0.85, harmony ? 2.0 : 1.17);
    }

    static int harmonyNote(int note, MusicalKey key, int choice)
    {
        if (choice >= 2) return note + harmonyOffsets[choice];
        const auto step = choice == 0 ? 1 : -1;
        if (key.root < 0) return note + 4 * step;
        auto target = closestNote(note, key);
        for (int stepCount = 0; stepCount < 2; ++stepCount)
            do { target += step; } while (!key.contains(target));
        return target;
    }

    void analyse(MusicalKey key, float amount, float retuneTime, int choice)
    {
        std::optional<double> frequency;
        if (historyCount == ordered.size())
        {
            const auto& channel = history[energy[1] > energy[0] ? 1 : 0];
            const auto beforeWrap = channel.size() - historyPosition;
            std::copy_n(channel.begin() + historyPosition, beforeWrap, ordered.begin());
            std::copy_n(channel.begin(), historyPosition, ordered.begin() + beforeWrap);
            frequency = detectMonophonicFrequency(ordered, detectorRate, minLag, maxLag, differences);
        }
        if (!frequency)
        {
            correctionActive = choice >= 2;
            previousTarget = -1;
            detected.store(-1, std::memory_order_relaxed);
            if (correctionActive)
                setShift(static_cast<float>(harmonyOffsets[choice]), retuneTime);
            else if (wetMix == 0)
            {
                currentShift = 0;
                ratio = 1;
            }
            return;
        }
        const auto pitch = 69 + 12 * std::log2(*frequency / 440);
        const auto note = juce::roundToInt(pitch);
        auto target = closestNote(pitch, key);
        if (previousTarget >= 0 && key.contains(previousTarget) &&
            std::abs(previousTarget - pitch) <= std::abs(target - pitch) + 0.10)
            target = previousTarget;
        previousTarget = target;
        if (harmony) target = harmonyNote(choice < 2 && key.root >= 0 ? previousTarget : note, key, choice);
        const auto shift = harmony ? (choice >= 2 ? static_cast<float>(harmonyOffsets[choice]) : static_cast<float>(target - pitch))
                                   : static_cast<float>((target - pitch) * amount);
        setShift(shift, retuneTime);
        correctionActive = true;
        detected.store((std::clamp(juce::roundToInt(pitch), 0, 127) << 8) | std::clamp(target, 0, 127),
                       std::memory_order_relaxed);
        stretch.setFormantBase(static_cast<float>(*frequency * ratio / rate));
    }

    const bool harmony;
    EffectPresetAudition<6> audition;
    juce::AudioParameterChoice *root = nullptr, *scale = nullptr, *interval = nullptr;
    juce::AudioParameterFloat *strength = nullptr, *speed = nullptr;
    juce::AudioParameterBool* preserve = nullptr;
    signalsmith::stretch::SignalsmithStretch<float> stretch {0};
    MusicalKey projectKey;
    std::atomic<int> detected {-1};
    std::atomic<double> latencyMs {0};
    std::array<std::vector<float>, 2> dry, history;
    std::vector<float> ordered;
    std::vector<double> differences;
    size_t historyPosition = 0, historyCount = 0, dryPosition = 0;
    int analysisHop = 1, untilAnalysis = 1, stride = 1, minLag = 2, maxLag = 4;
    int decimation = 0, previousTarget = -1;
    std::array<float, 2> sum {}, previousInput {};
    std::array<double, 2> energy {};
    float currentShift = 0, wetMix = 0, fadeStep = 0.01f;
    double rate = 48000, detectorRate = 8000, resamplePhase = 1, ratio = 1;
    bool correctionActive = false;
};

template<size_t Count>
class PitchCorrectionEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
    using Controls = instrumentPanel::SpaceControls;
    using Draft = PluginParameterDraft<std::array<float, Count>>;
    static constexpr bool isHarmony = Count == 6;

public:
    explicit PitchCorrectionEditor(PitchCorrection& owner)
        : AudioProcessorEditor(owner), effect(owner), draft(owner)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(noteGraph);
        page.addAndMakeVisible(presetName);
        noteGraph.useInstrumentScreen(true);
        noteGraph.setShowsPresetName(true);

        bindChoice(key, keyLabel, *effect.root, "Choose the project key, chromatic tuning, or a fixed key.");
        bindChoice(scale, scaleLabel, *effect.scale, "Choose which notes are allowed in the fixed key.");
        for (size_t i = 0; i < dials.size(); ++i)
        {
            auto& source = *(i == 0 ? effect.strength : effect.speed);
            instrumentPanel::styleHardwareDial(dials[i], dialLabels[i], look, source);
            page.addAndMakeVisible(dials[i]);
            page.addAndMakeVisible(dialLabels[i]);
            dialAttachments[i] = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(source), dials[i], nullptr);
        }

        setUiTitle(formants, "Preserve formants");
        setUiTooltip(formants, "Keep the natural character of the voice while shifting pitch.");
        formants.setClickingTogglesState(true);
        formants.icon = [](juce::Graphics& g, int) {
            g.drawLine(-7.f, 5.f, -7.f, 1.f, 1.5f);
            g.drawLine(-2.f, 5.f, -2.f, -6.f, 1.5f);
            g.drawLine(3.f, 5.f, 3.f, -2.f, 1.5f);
            g.drawLine(8.f, 5.f, 8.f, 2.f, 1.5f);
        };
        page.addAndMakeVisible(formants);
        styleCaption(formantLabel, "Formants");
        formantAttachment = std::make_unique<juce::ButtonParameterAttachment>(draft.parameter(*effect.preserve), formants, nullptr);

        if constexpr (isHarmony)
        {
            intervals = std::make_unique<instrumentPanel::Selector>(*effect.interval, drawInterval, true);
            intervals->bind(draft.parameter(*effect.interval));
            page.addAndMakeVisible(*intervals);
        }
        else
        {
            retuneStyle.setValueTitle(tr("Retune style"));
            retuneStyle.setComponentID("pitch-retune");
            retuneStyle.setValueHint(tr("Choose natural, tight, or hard vocal tuning."));
            retuneStyle.addItem(tr("Custom"), 1);
            retuneStyle.addItem(tr("Natural tuning"), 2);
            retuneStyle.addItem(tr("Tight tuning"), 3);
            retuneStyle.addItem(tr("Hard tune"), 4);
            page.addAndMakeVisible(retuneStyle);
            styleCaption(retuneLabel, "Retune style");
            retuneStyle.onChange = [this] {
                const auto selected = retuneStyle.getSelectedId() - 2;
                if (!juce::isPositiveAndBelow(selected, static_cast<int>(retunePresets.size()))) return;
                const auto [strength, speed] = retunePresets[static_cast<size_t>(selected)];
                applyFactoryValue(draft.parameter(*effect.strength), strength);
                applyFactoryValue(draft.parameter(*effect.speed), speed);
            };
        }

        draft.onPreview = [this](const auto&) {
            effect.audition.preview(draft.template denormalizedEdits<std::array<float, 6>>());
        };
        auto [browser, names] = makeEffectPresetBrowser(effect.audition.browserState,
            isHarmony ? "Pitch Harmonizer presets" : "Pitch Correction presets",
            isHarmony ? harmonyPresets : correctionPresets, isHarmony ? harmonyGroups : correctionGroups);
        const auto current = [this] { return currentPreset(); };
        presetName.names = std::move(names);
        presetName.current = current;
        presetName.refresh();
        browser->onPreview = [this](const SoundPresetBrowser::Patch& patch) {
            loadPreset(patch.preset);
            presetName.refresh();
            return juce::String{};
        };
        page.layout = [this](juce::Rectangle<int> area) {
            const auto rack = Controls::reserve(area);
            const auto plot = noteGraph.paintedFrame(area);
            noteGraph.setBounds(area);
            presetName.placeOnScreen(plot);
            const auto strip = Controls::selectorRow(rack);
            constexpr auto choiceWidth = 130;
            const auto centreWidth = isHarmony ? intervals->preferredWidth() : choiceWidth;
            const auto rowWidth = 2 * choiceWidth + Controls::padding + centreWidth
                                + 2 * Controls::groupGap + reverbLab::selectorSize;
            auto row = strip.withSizeKeepingCentre(rowWidth, strip.getHeight());
            placeChoice(row.removeFromLeft(choiceWidth), key, keyLabel);
            row.removeFromLeft(Controls::padding);
            placeChoice(row.removeFromLeft(choiceWidth), scale, scaleLabel);
            row.removeFromLeft(Controls::groupGap);
            if constexpr (isHarmony) intervals->setBounds(row.removeFromLeft(intervals->preferredWidth()));
            else placeChoice(row.removeFromLeft(choiceWidth), retuneStyle, retuneLabel);
            row.removeFromLeft(Controls::groupGap);
            auto formant = row.removeFromLeft(reverbLab::selectorSize);
            formants.setBounds(formant.removeFromTop(reverbLab::selectorSize));
            formantLabel.setBounds(formant.withSizeKeepingCentre(80, formant.getHeight()));
            Controls::placeDials(rack, dials, dialLabels);
        };
        const int editorWidth = Controls::width + (isHarmony ? 2 * Controls::groupGap : 0);
        setSize(editorWidth, Controls::height - instrumentPanel::footerHeight - 2 * reverbLab::faceplateInset);
        presets = std::make_unique<PluginPresetPanel>(*this, page, effect.audition.panelOpen, std::move(browser),
            "pitch-preset-toggle", "pitch-preset-browser");
        presets->current = current;
        presets->usePresetFooter("pitch-preset", [this] { finish(false); }, [this] { finish(true); });
        timerCallback();
        startTimerHz(15);
    }

    ~PitchCorrectionEditor() override
    {
        stopTimer();
        finish(false);
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }

    void resized() override { if (presets) presets->layoutFooter(); }
    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

private:
    static constexpr std::array<std::pair<float, float>, 3> retunePresets {{{80, 55}, {95, 12}, {100, 0}}};
    static constexpr std::array correctionGroups {"Natural", "Tight", "Stylized"};
    static constexpr std::array harmonyGroups {"Thirds", "Fifths", "Octaves"};

    struct Preset { const char* name; size_t group; float strength, time; bool formants; int interval = 0; };
    static constexpr std::array correctionPresets {
        Preset{"Natural Tuning", 0, 80, 55, true}, Preset{"Tight Tuning", 1, 95, 12, true},
        Preset{"Hard Tune", 2, 100, 0, true}, Preset{"Slow Vocal Support", 0, 63, 105, true},
        Preset{"Gentle Instrument", 0, 48, 130, false}, Preset{"Stacked Backing Vocals", 1, 90, 28, true},
        Preset{"Soft Pitch Catch", 0, 44, 45, true}, Preset{"Broad Pitch Glide", 2, 72, 170, true},
        Preset{"Bright Formant Shift", 2, 100, 4, false}, Preset{"Quick Instrument Lock", 1, 88, 19, false}
    };
    static constexpr std::array harmonyPresets {
        Preset{"Airy Third Above", 0, 24, 46, true, 0}, Preset{"Warm Third Below", 0, 34, 58, true, 1},
        Preset{"Close Third Double", 0, 42, 22, true, 0}, Preset{"Open Fifth Above", 1, 31, 52, true, 2},
        Preset{"Dark Fifth Below", 1, 33, 73, true, 3}, Preset{"Soft Octave Above", 2, 22, 62, true, 4},
        Preset{"Low Octave Double", 2, 36, 44, true, 5}, Preset{"Glass Octave", 2, 48, 12, false, 4},
        Preset{"Slow Fifth Bloom", 1, 55, 145, true, 2}, Preset{"Deep Octave Texture", 2, 50, 79, false, 5}
    };

    static void drawInterval(juce::Graphics& g, int i)
    {
        const auto direction = i % 2 == 0 ? -1.f : 1.f;
        const auto distance = 5.f + 3.f * (i / 2);
        g.drawArrow(juce::Line<float>(-5.f, 0.f, -5.f, direction * distance), 1.4f, 5.f, 4.f);
        g.fillEllipse(-.5f, -1.75f, 5.f, 3.5f);
        g.fillEllipse(4.f, direction * distance - 1.75f, 5.f, 3.5f);
    }

    void finish(bool keep)
    {
        draft.finish(keep);
        effect.audition.stop();
    }

    void loadPreset(size_t index)
    {
        const auto& preset = (isHarmony ? harmonyPresets : correctionPresets)[index];
        applyFactoryValue(draft.parameter(*effect.strength), preset.strength);
        applyFactoryValue(draft.parameter(*effect.speed), preset.time);
        applyFactoryValue(draft.parameter(*effect.preserve), preset.formants ? 1.f : 0.f);
        if constexpr (isHarmony)
            applyFactoryValue(draft.parameter(*effect.interval), static_cast<float>(preset.interval));
    }

    float value(const juce::RangedAudioParameter& parameter)
    {
        auto& local = draft.parameter(parameter);
        return local.convertFrom0to1(local.getValue());
    }

    std::optional<size_t> currentPreset()
    {
        const auto& library = isHarmony ? harmonyPresets : correctionPresets;
        for (size_t i = 0; i < library.size(); ++i)
        {
            const auto& preset = library[i];
            if (value(*effect.strength) == preset.strength && value(*effect.speed) == preset.time &&
                (value(*effect.preserve) >= 0.5f) == preset.formants &&
                (!isHarmony || value(*effect.interval) == preset.interval)) return i;
        }
        return {};
    }

    void bindChoice(PluginValueButton& control, juce::Label& caption, juce::AudioParameterChoice& parameter,
                    const char* tooltip)
    {
        const auto title = parameter.getName(128);
        control.setComponentID("pitch-" + parameter.paramID);
        control.bind(draft.parameter(parameter), parameter.choices, title);
        control.setValueHint(tr(tooltip));
        page.addAndMakeVisible(control);
        styleCaption(caption, title);
    }

    void styleCaption(juce::Label& label, const juce::String& caption)
    {
        label.setText(caption, juce::dontSendNotification);
        label.setJustificationType(juce::Justification::centred);
        label.setColour(juce::Label::textColourId, reverbLab::ink);
        label.setFont(juce::FontOptions(13.f, juce::Font::bold));
        label.setBorderSize({});
        page.addAndMakeVisible(label);
    }

    static void placeChoice(juce::Rectangle<int> bounds, PluginValueButton& choice, juce::Label& label)
    {
        choice.setBounds(bounds.removeFromTop(reverbLab::selectorSize));
        label.setBounds(bounds);
    }

    void timerCallback() override
    {
        if constexpr (!isHarmony)
        {
            const auto match = std::find(retunePresets.begin(), retunePresets.end(),
                std::pair{value(*effect.strength), value(*effect.speed)});
            retuneStyle.setSelectedId(match == retunePresets.end() ? 1 : 2 + static_cast<int>(match - retunePresets.begin()),
                                      juce::dontSendNotification);
        }
        const auto useKey = !isHarmony || value(*effect.interval) < 2;
        key.setEnabled(useKey);
        keyLabel.setEnabled(useKey);
        const auto fixedKey = useKey && value(*effect.root) >= 2;
        scale.setEnabled(fixedKey);
        scaleLabel.setEnabled(fixedKey);
        const auto result = effect.detected.load(std::memory_order_relaxed);
        noteGraph.setDescription(detectedNotes(result));
    }

    static juce::String detectedNotes(int result)
    {
        const auto note = [](int midi) { return juce::MidiMessage::getMidiNoteName(midi, true, true, 4); };
        return result < 0 ? tr("Play one note") : note(result >> 8) + "   →   " + note(result & 0xff);
    }

    PitchCorrection& effect;
    Draft draft;
    PluginGraph noteGraph {"Detected and target notes", [this](const PluginGraph::Plot& plot) {
        const auto result = effect.detected.load(std::memory_order_relaxed);
        const auto input = result < 0 ? -1 : (result >> 8);
        const auto output = result < 0 ? -1 : (result & 0xff);
        auto content = plot.area.toNearestInt();
        auto status = content.removeFromBottom(46);
        plot.graphics.setColour(reverbLab::mint);
        plot.graphics.setFont(juce::FontOptions(18.f, juce::Font::bold));
        plot.graphics.drawFittedText(detectedNotes(result), status.removeFromTop(24), juce::Justification::centred, 1);
        plot.graphics.setFont(juce::FontOptions(13.f, juce::Font::bold));
        plot.graphics.drawFittedText(trf("{0} ms processing latency",
            {juce::String(effect.latencyMs.load(std::memory_order_relaxed), 1)}), status, juce::Justification::centred, 1);
        const auto keyboard = content.toFloat().withTrimmedTop(18.f).withTrimmedBottom(12.f).reduced(10.f, 0.f);
        pitchKeyboard::paint(plot.graphics, keyboard, input, output);
    }};
    SettingsPage page {isHarmony ? "Pitch Harmonizer" : "Pitch correction",
        isHarmony ? "Blend a pitch-shifted harmony with the original voice."
                  : "Tune vocals and single-note instruments in real time.", TrackBadge::microphone, 0};
    instrumentPanel::PresetName presetName {"pitch-current-preset"};
    reverbLab::HardwareLook look;
    std::array<ValueHintSlider, 2> dials;
    std::array<juce::Label, 2> dialLabels;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 2> dialAttachments;
    juce::Label keyLabel, scaleLabel, formantLabel, retuneLabel;
    PluginValueButton key, scale, retuneStyle;
    instrumentPanel::SwitchButton formants;
    std::unique_ptr<instrumentPanel::Selector> intervals;
    std::unique_ptr<juce::ButtonParameterAttachment> formantAttachment;
    juce::TooltipWindow tips {this, 550};
    std::unique_ptr<PluginPresetPanel> presets;
};

inline juce::AudioProcessorEditor* PitchCorrection::createEditor()
{
    if (harmony) return new PitchCorrectionEditor<6>(*this);
    return new PitchCorrectionEditor<5>(*this);
}
}
