#include "AdvancedPanel.h"
#include "../../Shared/Ui/AdvancedSettingsButton.h"
#include "../../Shared/Ui/EffectEditor.h"
#include "../../Shared/Ui/PluginAbout.h"
#include "../../Shared/Ui/PluginPresetPanel.h"
#include "../../Shared/UserWorkspace.h"
#include <optional>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

namespace studio
{
namespace
{
constexpr auto name = "Glass Current";
constexpr auto tau = juce::MathConstants<float>::twoPi;
constexpr auto voiceCount = 8;
constexpr auto maximumRelease = 4.0f;

using namespace glassCurrent;

struct Controls
{
    Values values = sounds.front().values;
    AdvancedValues advanced {automatic, automatic, automatic, automatic, 100, 100, 100, 100, 100, 100};
    int wave = 0;
};

class CurrentSound final : public juce::SynthesiserSound
{
    bool appliesToNote(int) override { return true; }
    bool appliesToChannel(int) override { return true; }
};

class CurrentVoice final : public juce::SynthesiserVoice
{
public:
    CurrentVoice(const Controls& parameters, const std::array<float, 16>& wheels,
                 const std::array<float, 16>& channelPressure)
        : controls(parameters), modulationWheels(wheels), channelPressures(channelPressure) {}

    void prepare(double sampleRate, int blockSize)
    {
        amp.setSampleRate(sampleRate);
        tone.setSampleRate(sampleRate);
        filter.prepare({sampleRate, static_cast<juce::uint32>(blockSize), 1});
        filter.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
        cutoffSmooth.reset(sampleRate, 0.005);
        cutoffAmount.reset(sampleRate, 0.018);
        phaseAmount.reset(sampleRate, 0.018);
    }

    bool canPlaySound(juce::SynthesiserSound* sound) override { return dynamic_cast<CurrentSound*>(sound) != nullptr; }

    void startNote(int note, float velocity, juce::SynthesiserSound*, int pitchWheel) override
    {
        channel = 0;
        while (channel < 15 && !isPlayingChannel(static_cast<int>(channel + 1))) ++channel;
        const auto& v = controls.values;
        basePitch = static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(note));
        pitchWheelMoved(pitchWheel);
        strength = 0.25f + 0.75f * velocity;
        pan = static_cast<float>((note * 7) % 13 - 6) / 6.0f;
        pressure = 0;
        phaseA = phaseB = phaseMotion = 0;
        cutoffTick = 0;
        filter.reset();
        cutoffSmooth.setCurrentAndTargetValue(v[cutoff]);
        cutoffAmount.setCurrentAndTargetValue(currentExpression(cutoffWheel, cutoffPressure));
        phaseAmount.setCurrentAndTargetValue(currentExpression(phaseWheel, phasePressure));
        amp.reset();
        tone.reset();
        amp.setParameters({v[attack], v[decay], v[sustain] * 0.01f, v[release]});
        const auto& a = controls.advanced;
        tone.setParameters({
            a[toneAttack] < 0 ? 0.006f : a[toneAttack] * 0.001f,
            a[toneDecay] < 0 ? v[decay] * 0.72f : a[toneDecay] * 0.001f,
            a[toneSustain] < 0 ? 0.f : a[toneSustain] * 0.01f,
            a[toneRelease] < 0 ? v[release] : a[toneRelease] * 0.001f
        });
        amp.noteOn();
        tone.noteOn();
    }

    void stopNote(float, bool tail) override
    {
        if (tail)
        {
            amp.noteOff();
            tone.noteOff();
        }
        else
        {
            amp.reset();
            tone.reset();
            clearCurrentNote();
        }
    }

    void pitchWheelMoved(int value) override
    {
        pitch = basePitch * std::exp2(static_cast<float>(value - 8192) / (8192.0f * 6.0f));
    }
    void controllerMoved(int, int) override {}
    void aftertouchChanged(int value) override { pressure = static_cast<float>(value) / 127; }

    void renderNextBlock(juce::AudioBuffer<float>& audio, int start, int count) override
    {
        if (!isVoiceActive()) return;
        const auto& v = controls.values;
        const auto rate = static_cast<float>(getSampleRate());
        const auto cutoffLimit = std::min(18000.0f, rate * 0.42f);
        const auto incA = std::min(0.44f, pitch / rate);
        const auto incB = std::min(0.44f, incA * std::exp2(v[octave] + v[detune] / 1200.0f));
        const auto pmLimit = std::clamp(0.12f / (incB * v[ratio]), 0.0f, 1.0f);
        const auto panAmount = pan * v[spread] * 0.01f;
        const auto level = strength * juce::Decibels::decibelsToGain(v[output]) * 0.16f;
        const auto leftGain = std::sqrt(0.5f - panAmount * 0.45f) * level;
        const auto rightGain = std::sqrt(0.5f + panAmount * 0.45f) * level;
        const auto colour = v[shape] * 0.01f;
        const auto balance = v[blend] * 0.01f;
        const auto cutoffDepth = controls.advanced[cutoffExpression] / 100.f;
        const auto phaseDepth = controls.advanced[phaseExpression] / 100.f;
        const auto driveGain = 1.0f + 3.0f * v[drive] * 0.01f;
        const auto resonanceQ = 0.65f + 4.1f * v[resonance] * 0.01f;
        filter.setResonance(resonanceQ);
        cutoffSmooth.setTargetValue(v[cutoff]);
        cutoffAmount.setTargetValue(currentExpression(cutoffWheel, cutoffPressure));
        phaseAmount.setTargetValue(currentExpression(phaseWheel, phasePressure));
        auto* left = audio.getWritePointer(0, start);
        auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1, start) : nullptr;
        for (int i = 0; i < count; ++i)
        {
            const auto e = amp.getNextSample();
            if (!amp.isActive())
            {
                clearCurrentNote();
                return;
            }
            const auto filterEnvelope = tone.getNextSample();
            const auto filterExpression = cutoffAmount.getNextValue() * cutoffDepth;
            const auto movement = std::sin(tau * phaseMotion) * (v[motion] * 0.01f + filterExpression * 0.33f);
            const auto center = cutoffSmooth.getNextValue();
            if (--cutoffTick <= 0)
            {
                const auto shift = filterEnvelope * v[sweep] * 0.037f + movement + filterExpression * 0.85f;
                filter.setCutoffFrequency(std::clamp(center * std::exp2(shift), 28.0f, cutoffLimit));
                cutoffTick = 8;
            }

            const auto digital = std::sin(tau * phaseB + (colour + (phaseAmount.getNextValue() * phaseDepth) * 0.25f) * 3.7f * pmLimit *
                std::sin(tau * phaseB * v[ratio]));
            const auto mixed = std::lerp(analog(controls.wave, phaseA, incA), digital, balance);
            const auto driven = mixed * driveGain;
            const auto filtered = filter.processSample(0, driven / std::sqrt(1.0f + driven * driven));
            const auto sample = filtered * e;
            if (right)
            {
                left[i] += sample * leftGain;
                right[i] += sample * rightGain;
            }
            else left[i] += sample * 0.70710678f * level;
            advance(phaseA, incA);
            advance(phaseB, incB);
            advance(phaseMotion, v[motionRate] / rate);
        }
    }

private:
    float currentExpression(AdvancedDial wheelDepth, AdvancedDial pressureDepth) const
    {
        const auto wheel = modulationWheels[channel] * (controls.advanced[wheelDepth] / 100.f);
        const auto aftertouch = std::max(pressure, channelPressures[channel]) * (controls.advanced[pressureDepth] / 100.f);
        return std::max(wheel, aftertouch);
    }

    static void advance(float& phase, float delta)
    {
        phase += delta;
        if (phase >= 1) phase -= 1;
    }

    static float edge(float phase, float delta)
    {
        if (phase < delta)
        {
            const auto time = phase / delta - 1;
            return -time * time;
        }
        if (phase > 1 - delta)
        {
            const auto time = (phase - 1) / delta + 1;
            return time * time;
        }
        return 0;
    }

    static float analog(int wave, float phase, float inc)
    {
        if (wave == 0) return 2 * phase - 1 - edge(phase, inc);
        if (wave == 1) return (phase < 0.5f ? 1.0f : -1.0f) + edge(phase, inc) -
            edge(phase < 0.5f ? phase + 0.5f : phase - 0.5f, inc);
        // Limit the triangle's partials at high pitches.
        auto signal = std::sin(tau * phase);
        if (inc * 3 < 0.45f) signal -= std::sin(tau * phase * 3) / 9;
        if (inc * 5 < 0.45f) signal += std::sin(tau * phase * 5) / 25;
        return signal * 0.87f;
    }

    const Controls& controls;
    const std::array<float, 16>& modulationWheels;
    const std::array<float, 16>& channelPressures;
    juce::ADSR amp, tone;
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::SmoothedValue<float> cutoffSmooth, cutoffAmount, phaseAmount;
    size_t channel = 0;
    int cutoffTick = 0;
    float basePitch = 0, pitch = 0, strength = 0, pan = 0, pressure = 0;
    float phaseA = 0, phaseB = 0, phaseMotion = 0;
};

class CurrentVoices final : public juce::Synthesiser
{
public:
    void handleController(int channel, int controller, int value) override
    {
        if (controller == 1) wheels[static_cast<size_t>(channel - 1)] = static_cast<float>(value) / 127;
        if (controller == 121)
        {
            wheels[static_cast<size_t>(channel - 1)] = 0;
            pressures[static_cast<size_t>(channel - 1)] = 0;
            handleSustainPedal(channel, false);
        }
        juce::Synthesiser::handleController(channel, controller, value);
    }

    void handleChannelPressure(int channel, int value) override
    {
        pressures[static_cast<size_t>(channel - 1)] = static_cast<float>(value) / 127;
    }

    void resetPerformance()
    {
        allNotesOff(0, false);
        wheels.fill(0);
        pressures.fill(0);
        for (int i = 1; i <= 16; ++i)
        {
            handleSustainPedal(i, false);
            lastPitchWheelValues[i - 1] = 8192;
        }
    }

    std::array<float, 16> wheels {}, pressures {};

private:
    void handleMidiEvent(const juce::MidiMessage& message) override
    {
        if (message.isAllSoundOff()) allNotesOff(message.getChannel(), false);
        else juce::Synthesiser::handleMidiEvent(message);
    }
};

class GlassCurrent : public ParameterEffect
{
public:
    GlassCurrent() : ParameterEffect(true)
    {
        wave = options("wave", "Wave A", {"Saw", "Pulse", "Triangle"});
        const auto add = [this](Dial dial, const char* id, const char* label, float min, float max,
                                float step, const char* unit, float skew = 1) {
            knobs[dial] = amount(id, label, min, max, step, sounds.front().values[dial], unit, skew);
        };
        add(blend, "blend", "Digital mix", 0, 100, 1, "%");
        add(detune, "detune", "Detune B", -35, 35, 1, "cents");
        add(ratio, "ratio", "Ratio B", 1, 6, 1, "");
        add(shape, "shape", "Shape B", 0, 100, 1, "%");
        add(octave, "octave", "Octave B", -2, 2, 1, "");
        add(cutoff, "cutoff", "Cutoff", 50, 16000, 1, "Hz", 0.35f);
        add(resonance, "resonance", "Resonance", 0, 100, 1, "%");
        add(sweep, "sweep", "Envelope", -65, 85, 1, "%");
        add(drive, "drive", "Drive", 0, 100, 1, "%");
        add(attack, "attack", "Attack", 0.003f, 2.0f, 0.001f, "s", 0.35f);
        add(decay, "decay", "Decay", 0.05f, 3.0f, 0.01f, "s", 0.45f);
        add(sustain, "sustain", "Sustain", 0, 100, 1, "%");
        add(release, "release", "Release", 0.03f, maximumRelease, 0.01f, "s", 0.45f);
        add(motionRate, "motion-rate", "LFO rate", 0.08f, 12, 0.01f, "Hz", 0.43f);
        add(motion, "motion", "Filter LFO", 0, 100, 1, "%");
        add(spread, "spread", "Stereo spread", 0, 100, 1, "%");
        add(output, "output", "Output", -24, 4, 0.1f, "dB");

        const auto envelope = [this](const char* id, const char* label, float maximum, const char* unit, float skew = 1.f) {
            return parameter<juce::AudioParameterFloat>(id, label,
                juce::NormalisableRange<float>{automatic, maximum, 1.f, skew}, automatic,
                juce::AudioParameterFloatAttributes{}.withLabel(unit)
                    .withStringFromValueFunction([](float value, int) {
                        return value < 0 ? tr("Auto") : juce::String(juce::roundToInt(value));
                    })
                    .withValueFromStringFunction([](const juce::String& value) {
                        return value.trim().equalsIgnoreCase(tr("Auto")) ? automatic : value.getFloatValue();
                    }));
        };
        advanced = {
            envelope("tone-attack", "Tone attack", 2000, "ms", 0.45f),
            envelope("tone-decay", "Tone decay", 3000, "ms", 0.45f),
            envelope("tone-sustain", "Tone sustain", 100, "%"),
            envelope("tone-release", "Tone release", 4000, "ms", 0.45f),
            amount("cutoff-expression", "Cutoff expression", 0, 100, 1, 100, "%"),
            amount("phase-expression", "Phase modulation expression", 0, 100, 1, 100, "%"),
            amount("cutoff-wheel", "Cutoff mod wheel", 0, 100, 1, 100, "%"),
            amount("cutoff-pressure", "Cutoff pressure", 0, 100, 1, 100, "%"),
            amount("phase-wheel", "Phase modulation mod wheel", 0, 100, 1, 100, "%"),
            amount("phase-pressure", "Phase modulation pressure", 0, 100, 1, 100, "%")
        };
        voices.addSound(new CurrentSound);
        for (int i = 0; i < voiceCount; ++i) voices.addVoice(new CurrentVoice(block, voices.wheels, voices.pressures));
        voices.setMinimumRenderingSubdivisionSize(1, true);
    }

    void getStateInformation(juce::MemoryBlock& state) override
    {
        juce::MemoryOutputStream stream(state, false);
        stream.writeInt(stateVersion);
        writeParameters(stream);
    }

    void setStateInformation(const void* data, int size) override
    {
        if (!data || size < static_cast<int>(sizeof(int32_t))) return;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        const auto version = stream.readInt();
        if (const auto patch = readValues(stream, version))
            for (size_t i = 0; i < patch->size(); ++i)
                getParameters()[static_cast<int>(i)]->setValueNotifyingHost((*patch)[i]);
    }

    const juce::String getName() const override { return tr(name); }
    void fillInPluginDescription(juce::PluginDescription& description) const override
    {
        description = describe("udaw.glass-current", name, 341);
        description.isInstrument = true;
        description.numInputChannels = 0;
    }
    bool acceptsMidi() const override { return true; }
    double getTailLengthSeconds() const override { return maximumRelease; }
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        const auto out = layout.getMainOutputChannelSet();
        return layout.getMainInputChannelSet().isDisabled() &&
            (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    void prepareToPlay(double sampleRate, int blockSize) override
    {
        voices.setCurrentPlaybackSampleRate(sampleRate);
        for (int i = 0; i < voices.getNumVoices(); ++i)
            static_cast<CurrentVoice*>(voices.getVoice(i))->prepare(sampleRate, std::max(1, blockSize));
        reset();
    }

    void reset() override
    {
        keys.reset();
        voices.resetPerformance();
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        const juce::ScopedNoDenormals noDenormals;
        audio.clear();
        if (audio.getNumChannels() == 0 || audio.getNumSamples() == 0) return;
        {
            const juce::SpinLock::ScopedTryLockType lock(previewLock);
            if (lock.isLocked()) renderPreview = preview;
        }
        const auto* sound = !isNonRealtime() && renderPreview ? &*renderPreview : nullptr;
        block.wave = sound ? juce::roundToInt(wave->convertFrom0to1((*sound)[0])) : wave->getIndex();
        for (size_t i = 0; i < knobs.size(); ++i)
            block.values[i] = sound ? knobs[i]->convertFrom0to1((*sound)[i + 1]) : knobs[i]->get();
        for (size_t i = 0; i < advanced.size(); ++i)
            block.advanced[i] = sound ? advanced[i]->convertFrom0to1((*sound)[legacyParameterCount + i]) : advanced[i]->get();
        keys.processNextMidiBuffer(midi, 0, audio.getNumSamples(), true);
        voices.renderNextBlock(audio, midi, 0, audio.getNumSamples());
    }

    juce::AudioProcessorEditor* createEditor() override;

private:
    class Editor;
    Patch factoryPatch(size_t index) const
    {
        const auto& source = sounds[index];
        auto patch = legacyDefaults();
        patch[0] = wave->convertTo0to1(static_cast<float>(source.wave));
        for (size_t i = 0; i < knobs.size(); ++i) patch[i + 1] = knobs[i]->convertTo0to1(source.values[i]);
        return patch;
    }

    void setPreview(std::optional<Patch> patch)
    {
        const juce::SpinLock::ScopedLockType lock(previewLock);
        preview = std::move(patch);
    }

    Controls block;
    juce::SpinLock previewLock;
    std::optional<Patch> preview, renderPreview;
    bool presetPanelOpen = false;
    PresetLibraryScanner scanner;
    SoundPresetBrowser::ViewState browserState;
    juce::File lastPatch;
    CurrentVoices voices;
    juce::MidiKeyboardState keys;
    juce::AudioParameterChoice* wave;
    std::array<juce::AudioParameterFloat*, dialCount> knobs {};
    std::array<juce::AudioParameterFloat*, advancedCount> advanced {};
};

class GlassCurrent::Editor final : public juce::AudioProcessorEditor
{
public:
    explicit Editor(GlassCurrent& synth)
        : AudioProcessorEditor(synth), effect(synth), keyboard(synth.keys, juce::MidiKeyboardComponent::horizontalKeyboard)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(display);
        page.addChildComponent(advanced);
        page.addAndMakeVisible(presetName);
        presetName.customName = [this] {
            return namedPatch && namedPatch->first == draft.values() ? namedPatch->second : tr("Custom");
        };
        instrumentPanel::configureSynthPresetName(presetName, sounds, [this](size_t i) { return effect.factoryPatch(i); },
                                                 [this] { return draft.values(); });
        oscillators.setComponentID("glass-oscillators");
        for (auto* group : {&oscillators, &filter, &envelope, &performance}) { group->useFaceplateFrame(); page.addAndMakeVisible(*group); }
        SettingsPanel::styleLabel(waveLabel, "Wave A");
        waveLabel.setColour(juce::Label::textColourId, reverbLab::ink);
        waveLabel.setJustificationType(juce::Justification::centred);
        waveLabel.setBorderSize({});
        waveLabel.setFont(juce::FontOptions(13.f, juce::Font::bold));
        page.addAndMakeVisible(waveLabel);
        for (size_t i = 0; i < waves.size(); ++i)
        {
            auto& button = waves[i];
            button.icon = drawWave;
            button.choice = static_cast<int>(i);
            const auto caption = synth.wave->choices[static_cast<int>(i)];
            button.setTitle(caption);
            button.setTooltip(caption);
            button.setComponentID("glass-wave-" + juce::String(static_cast<int>(i)));
            button.setWantsKeyboardFocus(true);
            button.setToggleable(true);
            button.onClick = [this, i] { waveLink->setValueAsCompleteGesture(static_cast<float>(i)); };
            page.addAndMakeVisible(button);
        }
        waveLink = std::make_unique<juce::ParameterAttachment>(draft.parameter(*synth.wave), [this](float value) {
            for (size_t i = 0; i < waves.size(); ++i)
                waves[i].setToggleState(juce::roundToInt(value) == static_cast<int>(i), juce::dontSendNotification);
        });
        waveLink->sendInitialUpdate();
        configureButton(open, "Open...", "Open a saved Glass Current patch.", "glass-open-patch",
                        [this] { choosePatch(false); });
        configureButton(save, "Save...", "Save the current Glass Current sound.", "glass-save-patch",
                        [this] { choosePatch(true); });
        instrumentPanel::useFooterIcon(open, instrumentPanel::FooterAction::open);
        instrumentPanel::useFooterIcon(save, instrumentPanel::FooterAction::save);
        status.setColour(juce::Label::textColourId, reverbLab::mint);
        status.setBorderSize({});
        status.setInterceptsMouseClicks(false, false);
        page.addAndMakeVisible(status);
        for (size_t i = 0; i < dials.size(); ++i)
        {
            auto& dial = dials[i];
            auto& control = *synth.knobs[i];
            auto& group = i <= octave ? oscillators : i <= drive ? filter : i <= release ? envelope : performance;
            const auto title = control.getName(60);
            SettingsPanel::styleParameterSlider(dial.slider, look, title, true);
            dial.slider.setTextValueSuffix(control.getLabel().isEmpty() ? juce::String{} : " " + control.getLabel());
            SettingsPanel::styleLabel(dial.label, title);
            dial.label.setColour(juce::Label::textColourId, reverbLab::ink);
            dial.label.setBorderSize({});
            dial.label.setJustificationType(juce::Justification::centred);
            group.addAndMakeVisible(dial.label);
            group.addAndMakeVisible(dial.slider);
            dial.link = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(control), dial.slider, nullptr);
        }
        keyboard.setName(tr("Synth keyboard"));
        keyboard.setTitle(tr("Synth keyboard"));
        keyboard.setAvailableRange(36, 83);
        keyboard.setScrollButtonsVisible(false);
        keyboard.setOctaveForMiddleC(4);
        keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, accent.withAlpha(0.55f));
        page.addAndMakeVisible(keyboard);
        page.layout = [this](juce::Rectangle<int> area) {
            using Layout = instrumentPanel::SynthControls;
            constexpr auto padding = SettingsPanel::padding;
            const auto screen = area.removeFromTop(Layout::displayHeight);
            display.setBounds(screen);
            presetName.placeOnScreen(screen.toFloat());
            status.setBounds(Layout::statusBounds(screen));
            area.removeFromTop(padding);
            keyboard.setBounds(area.removeFromBottom(84));
            keyboard.setKeyWidth(static_cast<float>(keyboard.getWidth()) / 28.f);
            area.removeFromBottom(padding);
            if (advanced.isVisible())
            {
                advanced.setBounds(area);
                return;
            }
            auto toolbar = area.removeFromTop(instrumentPanel::SpaceControls::selectorHeight);
            auto waveArea = toolbar.withSizeKeepingCentre(reverbLab::selectorRowWidth(static_cast<int>(waves.size())),
                                                          toolbar.getHeight());
            auto buttons = waveArea.removeFromTop(reverbLab::selectorSize);
            for (auto& button : waves)
            {
                button.setBounds(buttons.removeFromLeft(reverbLab::selectorSize));
                buttons.removeFromLeft(padding);
            }
            waveLabel.setBounds(waveArea);
            area.removeFromTop(padding);
            constexpr std::array columns {3, 2, 2, 2};
            const auto panels = Layout::panelBounds(area, columns);
            oscillators.setBounds(panels[0]);
            filter.setBounds(panels[1]);
            envelope.setBounds(panels[2]);
            performance.setBounds(panels[3]);
            placeDials(oscillators.contentBounds(), blend, octave, columns[0]);
            placeDials(filter.contentBounds(), cutoff, drive, columns[1]);
            placeDials(envelope.contentBounds(), attack, release, columns[2]);
            placeDials(performance.contentBounds(), motionRate, output, columns[3]);
        };
        setSize(instrumentPanel::SynthControls::width, instrumentPanel::SpaceControls::height
                - instrumentPanel::footerHeight - 2 * reverbLab::faceplateInset);
        configurePresets();
        auto settings = std::make_unique<AdvancedSettingsButton>();
        settings->onPageChange = [this](bool show) {
            for (auto* panel : {&oscillators, &filter, &envelope, &performance}) panel->setVisible(!show);
            for (auto& wave : waves) wave.setVisible(!show);
            waveLabel.setVisible(!show);
            advanced.setVisible(show);
            page.resized();
        };
        page.addHeaderAction(std::move(settings));
    }

    ~Editor() override
    {
        effect.setPreview({});
    }

    void resized() override
    {
        if (presets) presets->layoutFooter();
        else page.setBounds(getLocalBounds());
        instrumentPanel::layoutFileButtons(getLocalBounds(), open, save);
    }
    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

private:
    struct PatchScreen final : juce::Component
    {
        void paint(juce::Graphics& g) override { reverbLab::screen(g, getLocalBounds().toFloat()); }
    };

    static void drawWave(juce::Graphics& g, int wave)
    {
        const juce::Rectangle<float> glyph(-8.f, -11.f, 16.f, 22.f);
        juce::Path path;
        const auto point = [&](float x, float y) { return juce::Point<float>{ glyph.getX() + x * glyph.getWidth(),
                                                                          glyph.getY() + y * glyph.getHeight() }; };
        if (wave == 0)
        {
            path.startNewSubPath(point(0, 0.9f));
            path.lineTo(point(0.48f, 0.1f));
            path.lineTo(point(0.48f, 0.9f));
            path.lineTo(point(1, 0.1f));
        }
        else if (wave == 1)
        {
            path.startNewSubPath(point(0, 0.8f));
            path.lineTo(point(0.18f, 0.8f));
            path.lineTo(point(0.18f, 0.2f));
            path.lineTo(point(0.58f, 0.2f));
            path.lineTo(point(0.58f, 0.8f));
            path.lineTo(point(1, 0.8f));
        }
        else
        {
            path.startNewSubPath(point(0, 0.52f));
            path.lineTo(point(0.25f, 0.06f));
            path.lineTo(point(0.75f, 0.94f));
            path.lineTo(point(1, 0.52f));
        }
        g.strokePath(path, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void configureButton(juce::TextButton& button, const char* title, const char* help, const char* id,
                         std::function<void()> action)
    {
        styleButton(button);
        setUiTitle(button, title);
        setUiCaption(button, title);
        setUiTooltip(button, help);
        button.setComponentID(id);
        button.onClick = std::move(action);
        addAndMakeVisible(button);
    }

    void configurePresets()
    {
        SoundPresetBrowser::Options options {"Glass Current patches", "Play to audition a factory or saved patch.",
                                             TrackBadge::synth, "glass-patch", {}, {}};
        for (const auto* group : groups) options.groups.push_back(tr(group));
        for (size_t i = 0; i < sounds.size(); ++i)
        {
            const auto& sound = sounds[i];
            const auto group = static_cast<size_t>(sound.group);
            options.factory.push_back({tr(sound.name), options.groups[group], {}, group, i, tr(sound.description)});
        }
        options.sidePanel = true;
        options.instrument = true;
        auto content = std::make_unique<SoundPresetBrowser>(effect.scanner, effect.browserState, std::move(options));
        auto* view = content.get();
        view->onPreview = [this](const SoundPresetBrowser::Patch& patch) -> juce::String {
            const auto sound = patch.isFactory() ? std::optional{effect.factoryPatch(patch.preset)} : readPatch(patch.file);
            if (!sound) return "Could not read the patch.";
            draft.select(*sound);
            if (!patch.isFactory()) namedPatch = std::pair{draft.values(), patch.name};
            presetName.refresh();
            return {};
        };
        view->onUse = [this](const SoundPresetBrowser::Patch& patch) {
            if (!patch.isFactory()) effect.lastPatch = patch.file;
            showStatus(trf("Loaded patch {0}.", {patch.name}));
        };
        presets = std::make_unique<PluginPresetPanel>(*this, page, effect.presetPanelOpen, std::move(content),
                                                      "glass-current-factory", "glass-patch-browser");
        presets->refreshLibrary = [this, view] {
            view->refreshSaved({userWorkspace::root().getChildFile(userWorkspace::glassCurrentPresets), {},
                                effect.lastPatch == juce::File{} ? juce::File{} : effect.lastPatch.getParentDirectory(),
                                patchExtension});
        };
        draft.onPreview = [this](const Patch& values) {
            effect.setPreview(values);
        };
        const auto finish = [this](bool keep) {
            draft.finish(keep);
            effect.setPreview({});
        };
        presets->usePresetFooter("glass-patch", [finish] { finish(false); }, [finish] { finish(true); });
    }

    void choosePatch(bool saving)
    {
        if (chooser) return;
        const auto recent = effect.lastPatch != juce::File{} && effect.lastPatch.getParentDirectory().isDirectory();
        const auto directory = recent ? effect.lastPatch.getParentDirectory() : userWorkspace::folder(userWorkspace::glassCurrentPresets);
        const juce::String extension(patchExtension);
        const auto initial = saving ? directory.getChildFile(recent ? effect.lastPatch.getFileName() : "Glass Current" + extension)
                                    : directory;
        chooser = std::make_unique<juce::FileChooser>(tr(saving ? "Save Glass Current patch" : "Open Glass Current patch"),
                                                     initial, "*" + extension, true, false, this);
        page.setEnabled(false);
        open.setEnabled(false);
        save.setEnabled(false);
        using Mode = juce::FileBrowserComponent;
        chooser->launchAsync(Mode::canSelectFiles | (saving ? Mode::saveMode | Mode::warnAboutOverwriting : Mode::openMode),
            [safe = juce::Component::SafePointer<Editor>(this), saving](const juce::FileChooser& picker) {
                const auto file = picker.getResult();
                juce::MessageManager::callAsync([safe, file, saving] {
                    if (auto* editor = safe.getComponent()) editor->finishPatchChoice(file, saving);
                });
            });
    }

    void finishPatchChoice(juce::File file, bool saving)
    {
        chooser.reset();
        page.setEnabled(true);
        open.setEnabled(true);
        save.setEnabled(true);
        if (file == juce::File{}) return;
        juce::String error;
        if (saving)
        {
            if (file.getFileExtension().isEmpty()) file = file.withFileExtension(patchExtension);
            error = savePatch(file, draft.values());
        }
        else if (const auto patch = readPatch(file))
        {
            presets->clearPresetSelection();
            draft.select(*patch);
            namedPatch = std::pair{draft.values(), file.getFileNameWithoutExtension()};
            presetName.refresh();
        }
        else error = "Could not read the patch.";
        if (error.isEmpty()) effect.lastPatch = file;
        showStatus(error.isEmpty() ? trf(saving ? "Saved patch {0}." : "Opened patch {0}.", {file.getFileNameWithoutExtension()})
                                    : tr(error));
    }

    void showStatus(const juce::String& message)
    {
        status.setText(message, juce::dontSendNotification);
        status.setTooltip(message);
    }

    void placeDials(juce::Rectangle<int> area, Dial first, Dial last, int columns)
    {
        for (int row = first; row <= last; row += columns)
        {
            auto strip = SettingsPanel::nextRow(area, instrumentPanel::compactKnobHeight);
            for (int column = 0; column < columns && row + column <= last; ++column)
            {
                auto& control = dials[static_cast<size_t>(row + column)];
                const auto cell = SettingsPanel::nextColumn(strip, columns - column);
                instrumentPanel::placeCompactKnob(cell, control.slider, control.label);
            }
        }
    }

    struct Field
    {
        juce::Label label;
        ValueHintSlider slider;
        std::unique_ptr<juce::SliderParameterAttachment> link;
        ~Field() { slider.setLookAndFeel(nullptr); }
    };
    GlassCurrent& effect;
    PluginParameterDraft<Patch> draft {effect};
    AdvancedPanel advanced {effect.advanced, draft};
    SettingsPage page {name, "Eight-voice hybrid synth with phase modulation and a resonant filter.", TrackBadge::synth, 4};
    SettingsPanel oscillators {"Oscillators"}, filter {"Filter"}, envelope {"Amplitude envelope"}, performance {"Performance"};
    PatchScreen display;
    instrumentPanel::PresetName presetName {"glass-current-preset"};
    std::optional<std::pair<Patch, juce::String>> namedPatch;
    reverbLab::HardwareLook look;
    std::array<Field, dialCount> dials;
    instrumentPanel::SwitchButton open, save;
    std::array<instrumentPanel::SwitchButton, 3> waves;
    juce::Label waveLabel, status;
    std::unique_ptr<PluginPresetPanel> presets;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::ParameterAttachment> waveLink;
    juce::MidiKeyboardComponent keyboard;
    juce::TooltipWindow tips {this, 550};
};

juce::AudioProcessorEditor* GlassCurrent::createEditor() { return new Editor(*this); }

} // namespace
} // namespace studio

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::GlassCurrent>();
}
