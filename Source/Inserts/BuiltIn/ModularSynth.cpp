#include "ModularSynth.h"
#include "../../Shared/Ui/PluginGraph.h"
#include "../../Shared/Ui/PluginValueButton.h"

namespace studio
{
namespace
{
constexpr std::array stepsPerQuarter {1.0, 2.0, 4.0, 8.0};
constexpr float twoPi = juce::MathConstants<float>::twoPi;
constexpr float pi = juce::MathConstants<float>::pi;
}

ModularSynth::ModularSynth() : ParameterEffect(true)
{
    wave = options("wave", "Waveform", {"Saw", "Pulse"});
    tune = amount("tune", "Tuning", -24, 24, 1, 0, "st");
    pulseWidth = amount("pulse", "Pulse width", 10, 90, 1, 50, "%");
    noise = amount("noise", "Noise", 0, 100, 1, 0, "%");
    filterMode = options("filter-mode", "Filter mode", {"Low pass", "High pass"});
    cutoff = amount("cutoff", "Cutoff", 40, 16000, 1, 1350, "Hz", 0.38f);
    resonance = amount("resonance", "Resonance", 0, 100, 1, 35, "%");
    envelopeAmount = amount("env-depth", "Envelope amount", -100, 100, 1, 44, "%");
    attack = amount("attack", "Attack", 1, 2000, 1, 8, "ms", 0.38f);
    decay = amount("decay", "Decay", 18, 2500, 1, 190, "ms", 0.44f);
    sustain = parameter<juce::AudioParameterBool>("sustain", "Sustain", false);
    glide = amount("glide", "Glide time", 0, 600, 1, 60, "ms", 0.55f);
    lfoRate = amount("lfo-rate", "LFO rate", 0.04f, 30, 0.01f, 2.1f, "Hz", 0.42f);
    volume = amount("level", "Output trim", -48, 6, 0.1f, -9, "dB");
    modulationDepth = amount("cv-depth", "Patch depth", 0, 100, 1, 55, "%");
    clock = options("clock", "Clock", {"Internal", "Project"}, 1);
    division = options("division", "Step division", {"1/4", "1/8", "1/16", "1/32"}, 2);
    tempo = amount("tempo", "Internal tempo", 30, 300, 1, 112, "BPM");
    patternLength = parameter<juce::AudioParameterInt>("length", "Pattern length", 1, stepCount, 16);
    gateLength = amount("gate", "Gate length", 8, 100, 1, 62, "%");

    for (auto& output : patch) output.store(-1, std::memory_order_relaxed);
    constexpr std::array starter {36, 36, 43, 36, 46, 36, 43, 48, 36, 36, 43, 41, 46, 36, 43, 34};
    for (int i = 0; i < stepCount; ++i)
    {
        const auto demo = i < static_cast<int>(starter.size());
        steps[i].store(pack({demo ? starter[i] : 36, demo && i != 5 && i != 13, demo && i % 4 == 0,
                             demo && (i == 7 || i == 11)}), std::memory_order_relaxed);
    }
}

juce::PluginDescription ModularSynth::description()
{
    auto result = describe(identifier, name, 322);
    result.isInstrument = true;
    result.numInputChannels = 0;
    return result;
}

void ModularSynth::fillInPluginDescription(juce::PluginDescription& value) const { value = description(); }
const juce::String ModularSynth::getName() const { return tr(name); }
double ModularSynth::getTailLengthSeconds() const { return decay->get() * 0.001334; }

uint32_t ModularSynth::pack(Step value)
{
    return static_cast<uint32_t>(std::clamp(value.note, 0, 127)) | (value.enabled ? 128u : 0u) |
           (value.accent ? 256u : 0u) | (value.glide ? 512u : 0u);
}

ModularSynth::Step ModularSynth::unpack(uint32_t value)
{
    return {static_cast<int>(value & 127u), (value & 128u) != 0, (value & 256u) != 0, (value & 512u) != 0};
}

ModularSynth::Step ModularSynth::step(int index) const { return unpack(steps[static_cast<size_t>(index)].load(std::memory_order_relaxed)); }

void ModularSynth::setStep(int index, Step value)
{
    const auto next = pack(value);
    if (steps[static_cast<size_t>(index)].exchange(next, std::memory_order_relaxed) != next)
        updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

int ModularSynth::connection(int destination) const { return patch[static_cast<size_t>(destination)].load(std::memory_order_relaxed); }

void ModularSynth::connect(int destination, int source)
{
    const auto next = std::clamp(source, -1, static_cast<int>(sources.size()) - 1);
    if (patch[static_cast<size_t>(destination)].exchange(next, std::memory_order_relaxed) != next)
        updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

void ModularSynth::getStateInformation(juce::MemoryBlock& result)
{
    juce::MemoryOutputStream stream(result, false);
    stream.writeInt(1);
    writeParameters(stream);
    for (const auto& entry : steps) stream.writeInt(static_cast<int>(entry.load(std::memory_order_relaxed)));
    for (const auto& entry : patch) stream.writeInt(entry.load(std::memory_order_relaxed));
}

void ModularSynth::setStateInformation(const void* data, int size)
{
    if (size != (stepCount + 1 + static_cast<int>(patch.size())) * sizeof(int) + parameterBytes()) return;
    juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
    if (stream.readInt() != 1) return;
    if (!stream.setPosition(sizeof(int) + parameterBytes())) return;
    std::array<uint32_t, stepCount> savedSteps;
    std::array<int, destinations.size()> savedPatch;
    for (auto& entry : savedSteps)
    {
        entry = static_cast<uint32_t>(stream.readInt());
        if (entry > 1023) return;
    }
    for (auto& entry : savedPatch)
    {
        entry = stream.readInt();
        if (entry < -1 || entry >= static_cast<int>(sources.size())) return;
    }
    stream.setPosition(sizeof(int));
    readParameters(stream);
    for (size_t i = 0; i < steps.size(); ++i) steps[i].store(savedSteps[i], std::memory_order_relaxed);
    for (size_t i = 0; i < patch.size(); ++i) patch[i].store(savedPatch[i], std::memory_order_relaxed);
    run.store(false, std::memory_order_relaxed);
    audition(-1);
    restart();
}

void ModularSynth::prepareToPlay(double sampleRate, int)
{
    rate = sampleRate;
    reset();
}

void ModularSynth::reset()
{
    midiGates = {};
    heldCount = controlTick = 0;
    lastNote = -1;
    oscillatorPhase = lfoPhase = sequencePosition = 0;
    pitch = 36;
    random = 0x571d2c7bu;
    envelope = heldRandom = coefficient = 0;
    smoothedCutoff = cutoff->get();
    smoothedFeedback = resonance->get() * 0.0375f;
    smoothedLevel = juce::Decibels::decibelsToGain(volume->get());
    filterState = {};
    previousGate = wasTransportPlaying = false;
    synced.store(false, std::memory_order_relaxed);
    envelopeStage = EnvelopeStage::idle;
    currentStep.store(-1, std::memory_order_relaxed);
    signalLevel.store(0.0f, std::memory_order_relaxed);
}

void ModularSynth::receive(const juce::MidiMessage& message)
{
    const auto channel = message.getChannel() - 1;
    if (!juce::isPositiveAndBelow(channel, 16)) return;
    auto& gates = midiGates[channel];
    if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        heldCount -= static_cast<int>(gates.count());
        gates.reset();
    }
    else if (message.isNoteOnOrOff())
    {
        const auto note = message.getNoteNumber();
        const auto down = message.isNoteOn();
        if (down != gates[note]) heldCount += down ? 1 : -1;
        gates.set(note, down);
    }
}

float ModularSynth::noiseSample()
{
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    return static_cast<float>(random >> 8) / 8388608.0f - 1.0f;
}

float ModularSynth::edge(double phase, double increment)
{
    if (phase < increment)
    {
        const auto position = phase / increment - 1.0;
        return static_cast<float>(-position * position);
    }
    if (phase > 1.0 - increment)
    {
        const auto position = (phase - 1.0) / increment + 1.0;
        return static_cast<float>(position * position);
    }
    return 0;
}

float ModularSynth::filter(float signal, float weight, float feedback, bool highPass)
{
    // Four integrating stages share a saturated feedback path.
    auto sample = std::tanh(signal - feedback * filterState.back());
    const auto dry = sample;
    std::array<float, 4> response;
    for (size_t stage = 0; stage < filterState.size(); ++stage)
    {
        auto& history = filterState[stage];
        const auto delta = weight * (sample - history);
        sample = history + delta;
        history = sample + delta;
        response[stage] = sample;
    }
    return highPass ? dry - 4 * response[0] + 6 * response[1] - 4 * response[2] + response[3] : response[3];
}

float ModularSynth::tickEnvelope(bool gate, float attackIncrement, float decayCoefficient, bool hold)
{
    if (gate && !previousGate) envelopeStage = EnvelopeStage::attack;
    if (!gate && previousGate) envelopeStage = EnvelopeStage::decay;
    if (!hold && envelopeStage == EnvelopeStage::sustain) envelopeStage = EnvelopeStage::decay;
    previousGate = gate;
    if (envelopeStage == EnvelopeStage::attack)
    {
        envelope = std::min(1.0f, envelope + attackIncrement);
        if (envelope >= 1) envelopeStage = gate && hold ? EnvelopeStage::sustain : EnvelopeStage::decay;
    }
    else if (envelopeStage == EnvelopeStage::decay)
    {
        envelope *= decayCoefficient;
        if (envelope < 0.0001f)
        {
            envelope = 0;
            envelopeStage = EnvelopeStage::idle;
        }
    }
    return envelope;
}

void ModularSynth::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& events)
{
    const juce::ScopedNoDenormals noDenormals;
    if (restartRequested.exchange(false, std::memory_order_relaxed))
    {
        sequencePosition = 0;
        previousGate = false;
        lastNote = -1;
    }

    std::array<Step, stepCount> pattern;
    for (int i = 0; i < stepCount; ++i) pattern[i] = step(i);
    std::array<int, destinations.size()> routes;
    for (size_t i = 0; i < routes.size(); ++i) routes[i] = connection(static_cast<int>(i));
    const auto preview = isRunning();
    const auto playhead = getPlayHead() ? getPlayHead()->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
    const auto projectClock = clock->getIndex() == 1 && playhead.hasValue();
    const auto transportPlaying = playhead.hasValue() && playhead->getIsPlaying();
    const auto follow = projectClock && transportPlaying && playhead->getPpqPosition().hasValue();
    synced.store(follow, std::memory_order_relaxed);
    if (!transportPlaying && wasTransportPlaying)
    {
        midiGates = {};
        heldCount = 0;
        if (projectClock) sequencePosition = 0;
    }
    wasTransportPlaying = transportPlaying;
    const auto auditioned = auditionNote.load(std::memory_order_relaxed);
    if (!preview && (!transportPlaying || heldCount == 0) && auditioned < 0 && envelope == 0 && events.isEmpty())
    {
        audio.clear();
        currentStep.store(-1, std::memory_order_relaxed);
        signalLevel.store(0, std::memory_order_relaxed);
        return;
    }
    const auto bpm = projectClock ? playhead->getBpm().orFallback(static_cast<double>(tempo->get())) : tempo->get();
    const auto subdivision = stepsPerQuarter[static_cast<size_t>(division->getIndex())];
    const auto stepIncrement = std::clamp(bpm, 20.0, 400.0) * subdivision / (60 * rate);
    const auto patternSize = length();
    if (follow)
        sequencePosition = std::fmod(*playhead->getPpqPosition() * subdivision, static_cast<double>(patternSize));
    if (sequencePosition < 0) sequencePosition += patternSize;

    const auto gateFraction = gateLength->get() * 0.01f;
    const auto attackIncrement = static_cast<float>(1000.0 / (attack->get() * rate));
    const auto decayCoefficient = static_cast<float>(std::exp(-6907.76 / (decay->get() * rate)));
    const auto advanceLfo = lfoRate->get() / rate;
    const auto cvDepth = modulationDepth->get() * 0.01f;
    const auto pitchSlew = glide->get() > 0 ? static_cast<float>(-std::expm1(-1000.0 / (glide->get() * rate))) : 1.0f;
    const auto knobSlew = static_cast<float>(-std::expm1(-1.0 / (0.012 * rate)));
    const auto noiseMix = noise->get() * 0.01f;
    const auto pulse = wave->getIndex() == 1;
    const auto highPass = filterMode->getIndex() == 1;
    const auto hold = sustain->get();
    const auto offset = tune->get();
    const auto width = pulseWidth->get() * 0.01f;
    const auto cutoffTarget = cutoff->get();
    const auto feedbackTarget = resonance->get() * 0.0375f;
    const auto volumeTarget = juce::Decibels::decibelsToGain(volume->get());
    const auto filterEnvelope = envelopeAmount->get() * 0.035f;
    const std::array outputs {audio.getWritePointer(0), audio.getWritePointer(1)};
    auto event = events.begin();
    int visibleStep = -1;
    float peak = 0;

    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        while (event != events.end() && (*event).samplePosition <= i)
        {
            const auto startsRegion = transportPlaying && !follow && !preview && heldCount == 0;
            receive((*event).getMessage());
            if (startsRegion && heldCount > 0) sequencePosition = 0;
            ++event;
        }
        if (sequencePosition >= patternSize) sequencePosition = std::fmod(sequencePosition, static_cast<double>(patternSize));
        const auto running = preview || (transportPlaying && heldCount > 0);
        const auto index = static_cast<int>(sequencePosition);
        visibleStep = running ? index : -1;
        const auto& current = pattern[index];
        const auto& next = pattern[(index + 1) % patternSize];
        const auto linked = next.enabled && next.glide;
        const auto gate = auditioned >= 0 || (running && current.enabled && (linked || sequencePosition - index < gateFraction));
        if (running || follow) sequencePosition += stepIncrement;

        const auto note = auditioned >= 0 ? auditioned : current.note;
        if (gate || (running && current.enabled))
        {
            if (lastNote < 0 || auditioned >= 0 || !current.glide) pitch = note;
            else pitch += pitchSlew * (note - pitch);
            lastNote = note;
        }
        const auto amplitude = tickEnvelope(gate, attackIncrement, decayCoefficient, hold);
        const auto accented = running && current.enabled && current.accent ? 1.0f : 0.0f;
        const auto phase = static_cast<float>(lfoPhase);
        const std::array controlSignals {1.0f - 4.0f * std::abs(phase - 0.5f), phase < 0.5f ? 1.0f : -1.0f,
                                         amplitude, accented, heldRandom};
        lfoPhase += advanceLfo;
        if (lfoPhase >= 1)
        {
            lfoPhase -= 1;
            heldRandom = noiseSample();
        }
        const auto cv = [&](size_t destination) { return routes[destination] >= 0 ? cvDepth * controlSignals[routes[destination]] : 0.0f; };
        const auto interval = (pitch + offset + 12 * cv(0) - 69.0) / 12.0;
        const auto increment = std::clamp(440.0 * std::exp2(interval) / rate, 0.00001, 0.43);
        auto sample = static_cast<float>(2 * oscillatorPhase - 1) - edge(oscillatorPhase, increment);
        if (pulse)
        {
            const auto duty = std::clamp(width + 0.38f * cv(1), 0.08f, 0.92f);
            auto delayed = oscillatorPhase - duty;
            if (delayed < 0) delayed += 1;
            sample = (oscillatorPhase < duty ? 1.0f : -1.0f) + edge(oscillatorPhase, increment) - edge(delayed, increment);
        }
        oscillatorPhase += increment;
        if (oscillatorPhase >= 1) oscillatorPhase -= 1;

        smoothedCutoff += knobSlew * (cutoffTarget - smoothedCutoff);
        smoothedFeedback += knobSlew * (feedbackTarget - smoothedFeedback);
        smoothedLevel += knobSlew * (volumeTarget - smoothedLevel);
        if (controlTick-- <= 0)
        {
            const auto modulated = smoothedCutoff * std::exp2(amplitude * (filterEnvelope + 0.7f * accented) + 4.0f * cv(2));
            const auto normalized = std::tan(pi * std::clamp(static_cast<double>(modulated) / rate, 0.0002, 0.18));
            coefficient = static_cast<float>(normalized / (1 + normalized));
            controlTick = 7;
        }
        if (noiseMix > 0) sample = std::lerp(sample, 0.75f * noiseSample(), noiseMix);
        const auto level = amplitude * smoothedLevel * (0.52f + accented * 0.14f) * std::clamp(1 + cv(3), 0.0f, 1.5f);
        const auto value = std::clamp(filter(sample, coefficient, smoothedFeedback, highPass) * level, -1.0f, 1.0f);
        outputs[0][i] = outputs[1][i] = value;
        peak = std::max(peak, std::abs(value));
    }
    currentStep.store(visibleStep, std::memory_order_relaxed);
    signalLevel.store(peak, std::memory_order_relaxed);
}

namespace
{
class ModularSynthView final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ModularSynthView(ModularSynth& instrument) : AudioProcessorEditor(instrument), synth(instrument)
    {
        for (auto* component : std::array<juce::Component*, 6>{&header, &oscillator, &filterPanel, &contour, &bay, &sequencer})
            addAndMakeVisible(component);

        addDials(oscillator, {"tune", "pulse", "noise"});
        addDials(filterPanel, {"cutoff", "resonance", "env-depth"});
        addDials(contour, {"attack", "decay", "glide", "lfo-rate", "level"});
        addDials(bay, {"cv-depth"});
        bindChoice(oscillator, wave, "wave");
        bindChoice(filterPanel, filterMode, "filter-mode");
        bindChoice(sequencer, clock, "clock");
        bindChoice(sequencer, division, "division");
        setUiCaption(sustain, "Sustain");
        contour.addAndMakeVisible(sustain);
        sustainLink = std::make_unique<juce::ButtonParameterAttachment>(parameterFor("sustain"), sustain, nullptr);
        oscillator.addAndMakeVisible(waveform);
        filterPanel.addAndMakeVisible(filterShape);

        addField(sequencer, tempo, "tempo");
        addField(sequencer, length, "length");
        addField(sequencer, gate, "gate");
        constexpr std::array captions {"Clock", "Step division", "Internal tempo", "Pattern length", "Gate length"};
        for (size_t i = 0; i < captions.size(); ++i)
        {
            auto& label = clockCaptions[i];
            label.setBorderSize({});
            label.setColour(juce::Label::textColourId, secondary);
            label.setFont(juce::FontOptions(10.5f));
            setUiCaption(label, captions[i]);
            sequencer.addAndMakeVisible(label);
        }
        for (size_t i = 0; i < outputs.size(); ++i)
        {
            configureButton(bay, outputs[i], ModularSynth::sources[i]);
            outputs[i].onClick = [this, i] {
                selectedOutput = selectedOutput == static_cast<int>(i) ? -1 : static_cast<int>(i);
                refreshCables();
            };
        }
        for (size_t i = 0; i < inputs.size(); ++i)
        {
            configureButton(bay, inputs[i], ModularSynth::destinations[i]);
            inputs[i].onClick = [this, i] {
                synth.connect(static_cast<int>(i), selectedOutput);
                selectedOutput = -1;
                refreshCables();
            };
        }
        cableHint.setColour(juce::Label::textColourId, secondary);
        cableHint.setBorderSize({});
        cableHint.setFont(juce::FontOptions(11.0f));
        setUiCaption(cableHint, "Select an output, then an input. Click an input to unplug it.");
        bay.addAndMakeVisible(cableHint);

        configureButton(sequencer, play, "Run");
        configureButton(sequencer, restart, "Restart pattern");
        configureButton(sequencer, audition, "Audition note");
        setUiTooltip(play, "Run or stop the synth audition independently of the transport.");
        setUiTooltip(restart, "Restart the audition at step 1.");
        setUiTooltip(audition, "Hold to hear the selected note.");
        play.onClick = [this] { synth.setRunning(!synth.isRunning()); refreshPlayback(); };
        restart.onClick = [this] { synth.restart(); };
        audition.onStateChange = [this] { synth.audition(audition.isDown() ? synth.step(selectedStep).note : -1); };
        sequencer.addAndMakeVisible(meter);
        for (size_t i = 0; i < cells.size(); ++i)
        {
            auto& cell = cells[i];
            cell.number = static_cast<int>(i);
            sequencer.addAndMakeVisible(cell);
            cell.onClick = [this, i] { selectStep(static_cast<int>(i)); };
        }

        note.setSliderStyle(juce::Slider::IncDecButtons);
        note.setTextBoxStyle(juce::Slider::TextBoxLeft, true, 76, 24);
        note.setIncDecButtonsMode(juce::Slider::incDecButtonsDraggable_AutoDirection);
        note.setRange(0, 127, 1);
        note.setScrollWheelEnabled(false);
        note.textFromValueFunction = [](double value) { return noteName(juce::roundToInt(value)); };
        styleField(note, "Step note");
        sequencer.addAndMakeVisible(note);
        setUiCaption(stepOn, "Step on");
        setUiCaption(accent, "Accent");
        setUiCaption(slide, "Glide");
        for (auto* button : {&stepOn, &accent, &slide})
        {
            sequencer.addAndMakeVisible(*button);
            button->onClick = [this] { updateStep(); };
        }
        note.onValueChange = [this] { updateStep(); };
        selectStep(0);
        refreshCables();
        setSize(1060, 634);
        startTimerHz(30);
    }

    ~ModularSynthView() override
    {
        synth.setRunning(false);
        synth.audition(-1);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void paintOverChildren(juce::Graphics& g) override
    {
        for (size_t i = 0; i < inputs.size(); ++i)
        {
            const auto source = synth.connection(static_cast<int>(i));
            if (source < 0) continue;
            const auto from = outputs[source].getBounds();
            const auto to = inputs[i].getBounds();
            const auto start = getLocalPoint(&bay, juce::Point<float>(static_cast<float>(from.getRight() - 1), static_cast<float>(from.getCentreY())));
            const auto end = getLocalPoint(&bay, juce::Point<float>(static_cast<float>(to.getX() + 1), static_cast<float>(to.getCentreY())));
            juce::Path cable;
            cable.startNewSubPath(start);
            cable.cubicTo(start.x + 15, start.y, end.x - 15, end.y, end.x, end.y);
            g.setColour(cableColour(source));
            g.strokePath(cable, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.fillEllipse(start.x - 2.2f, start.y - 2.2f, 4.4f, 4.4f);
            g.fillEllipse(end.x - 2.2f, end.y - 2.2f, 4.4f, 4.4f);
        }
    }

    void resized() override
    {
        constexpr int pad = SettingsPanel::padding;
        auto area = getLocalBounds();
        header.setBounds(area.removeFromTop(SettingsPage::headerHeight + pad));
        area = area.reduced(pad, 0).withTrimmedBottom(pad);
        auto rack = area.removeFromTop(250);
        bay.setBounds(rack.removeFromRight(340));
        rack.removeFromRight(pad);
        const auto columnWidth = (rack.getWidth() - 2 * pad) / 3;
        oscillator.setBounds(rack.removeFromLeft(columnWidth));
        rack.removeFromLeft(pad);
        filterPanel.setBounds(rack.removeFromLeft(columnWidth));
        rack.removeFromLeft(pad);
        contour.setBounds(rack);
        area.removeFromTop(pad);
        sequencer.setBounds(area);

        auto voice = oscillator.contentBounds();
        auto filter = filterPanel.contentBounds();
        wave.setBounds(voice.removeFromTop(24));
        filterMode.setBounds(filter.removeFromTop(24));
        voice.removeFromTop(pad);
        filter.removeFromTop(pad);
        layoutDials(voice.removeFromTop(76), 0, 3);
        layoutDials(filter.removeFromTop(76), 3, 3);
        waveform.setBounds(voice.withTrimmedTop(pad));
        filterShape.setBounds(filter.withTrimmedTop(pad));
        auto envelope = contour.contentBounds();
        layoutDials(envelope.removeFromTop(76), 6, 3);
        envelope.removeFromTop(pad);
        layoutDials(envelope.removeFromTop(68), 9, 2);
        sustain.setBounds(envelope.removeFromTop(24));

        auto connectors = bay.contentBounds();
        for (size_t i = 0; i < outputs.size(); ++i)
        {
            auto row = connectors.removeFromTop(24);
            connectors.removeFromTop(3);
            outputs[i].setBounds(row.removeFromLeft(146));
            if (i < inputs.size()) inputs[i].setBounds(row.removeFromRight(124));
        }
        cableHint.setBounds(connectors.removeFromBottom(20));
        dials[11]->setBounds(connectors.withSizeKeepingCentre(94, 54));

        auto controls = sequencer.contentBounds();
        auto legends = controls.removeFromTop(16);
        auto top = controls.removeFromTop(32);
        play.setBounds(top.removeFromLeft(76));
        top.removeFromLeft(pad);
        restart.setBounds(top.removeFromLeft(120));
        top.removeFromLeft(pad);
        audition.setBounds(top.removeFromLeft(114));
        top.removeFromLeft(pad);
        clock.setBounds(top.removeFromLeft(102).withSizeKeepingCentre(102, 24));
        top.removeFromLeft(pad);
        division.setBounds(top.removeFromLeft(70).withSizeKeepingCentre(70, 24));
        top.removeFromLeft(pad);
        tempo.setBounds(top.removeFromLeft(96));
        top.removeFromLeft(pad);
        length.setBounds(top.removeFromLeft(100));
        top.removeFromLeft(pad);
        gate.setBounds(top.removeFromLeft(100));
        top.removeFromLeft(pad);
        meter.setBounds(top.reduced(0, 10));
        const std::array fields {clock.getBounds(), division.getBounds(), tempo.getBounds(), length.getBounds(), gate.getBounds()};
        for (size_t i = 0; i < fields.size(); ++i)
            clockCaptions[i].setBounds(fields[i].withY(legends.getY()).withHeight(legends.getHeight()));
        controls.removeFromTop(pad);
        for (int row = 0; row < 4; ++row)
        {
            auto bank = controls.removeFromTop(35);
            controls.removeFromTop(4);
            for (int cell = 0; cell < 8; ++cell)
            {
                auto bounds = bank.removeFromLeft(bank.getWidth() / (8 - cell));
                cells[row * 8 + cell].setBounds(bounds.withTrimmedRight(cell == 7 ? 0 : channelButtonGap + 3));
            }
        }
        controls.removeFromTop(8);
        auto edit = controls.removeFromTop(24);
        note.setBounds(edit.removeFromLeft(146));
        edit.removeFromLeft(pad);
        stepOn.setBounds(edit.removeFromLeft(108));
        accent.setBounds(edit.removeFromLeft(108));
        slide.setBounds(edit.removeFromLeft(108));
    }

private:
    static juce::String noteName(int number) { return juce::MidiMessage::getMidiNoteName(number, true, true, 4); }

    struct StepCell final : juce::Button
    {
        StepCell() : juce::Button(juce::String{}) {}
        int number = 0;
        bool selected = false, playing = false, inRange = true;
        ModularSynth::Step state;

        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            const auto rect = getLocalBounds().toFloat().reduced(0.5f);
            auto fill = juce::Colour(playing ? 0xff735027 : state.enabled && inRange ? 0xff24383e : 0xff141c23);
            if (over) fill = fill.brighter(0.22f);
            g.setColour(fill);
            g.fillRoundedRectangle(rect, 4);
            g.setColour(selected || hasKeyboardFocus(true) ? studio::accent : grid);
            g.drawRoundedRectangle(rect, 4, 1);
            auto inner = getLocalBounds().reduced(8, 0);
            g.setColour(inRange ? secondary : secondary.withAlpha(0.5f));
            g.setFont(juce::FontOptions(10.0f));
            g.drawText(juce::String(number + 1), inner.removeFromLeft(24), juce::Justification::centredLeft);
            g.setColour(state.enabled && inRange ? studio::text : secondary);
            g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawText(state.enabled ? noteName(state.note) : tr("Rest"), inner, juce::Justification::centred);
            if (inRange && state.enabled)
            {
                if (state.accent) { g.setColour(juce::Colour(0xfff5b963)); g.fillEllipse(rect.getRight() - 15, rect.getCentreY() - 2, 4, 4); }
                if (state.glide) { g.setColour(juce::Colour(0xff7ccbc7)); g.fillEllipse(rect.getRight() - 8, rect.getCentreY() - 2, 4, 4); }
            }
        }
    };

    struct Dial final : juce::Component
    {
        Dial(juce::RangedAudioParameter& parameter, FaderLook& look)
        {
            knob.setLookAndFeel(&look);
            knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);

            knob.setTitle(parameter.getName(48));
            knob.setTooltip(parameter.getName(48));
            knob.setPopupDisplayEnabled(true, true, nullptr);
            caption.setText(parameter.getName(48), juce::dontSendNotification);
            caption.setFont(juce::FontOptions(11.0f));
            caption.setJustificationType(juce::Justification::centred);
            caption.setColour(juce::Label::textColourId, secondary);
            caption.setBorderSize({});
            addAndMakeVisible(knob);
            addAndMakeVisible(caption);
            attach = std::make_unique<juce::SliderParameterAttachment>(parameter, knob, nullptr);
        }

        void resized() override
        {
            SettingsPanel::layoutKnob(getLocalBounds(), knob, caption, 14);
        }

        ~Dial() override { knob.setLookAndFeel(nullptr); }

        ValueHintSlider knob;
        juce::Label caption;
        std::unique_ptr<juce::SliderParameterAttachment> attach;
    };

    struct Meter final : juce::Component
    {
        float value = 0;
        void paint(juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            g.setColour(background);
            g.fillRoundedRectangle(area, 3);
            g.setColour(studio::accent);
            g.fillRoundedRectangle(area.reduced(2).withWidth(std::max(0.0f, (area.getWidth() - 4) * value)), 2);
        }
    };

    juce::RangedAudioParameter& parameterFor(const char* id)
    {
        for (auto* parameter : synth.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter); ranged && ranged->getParameterID() == id)
                return *ranged;
        std::terminate();
    }

    static void configureButton(juce::Component& group, juce::TextButton& button, const char* title)
    {
        setUiCaption(button, title);
        setUiTitle(button, title);
        styleButton(button);
        group.addAndMakeVisible(button);
    }

    static void styleField(juce::Slider& field, const juce::String& title)
    {
        field.setTitle(title);
        field.setTooltip(title);
        field.setColour(juce::Slider::textBoxBackgroundColourId, background);
        field.setColour(juce::Slider::textBoxOutlineColourId, grid);
        field.setColour(juce::Slider::textBoxTextColourId, text);
    }

    void addField(juce::Component& group, juce::Slider& field, const char* id)
    {
        auto& parameter = parameterFor(id);
        field.setSliderStyle(juce::Slider::IncDecButtons);
        field.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 52, 24);
        field.setScrollWheelEnabled(false);
        styleField(field, parameter.getName(64));
        group.addAndMakeVisible(field);
        fieldLinks.push_back(std::make_unique<juce::SliderParameterAttachment>(parameter, field, nullptr));
    }

    void bindChoice(juce::Component& group, PluginValueButton& choice, const char* id)
    {
        auto& parameter = static_cast<juce::AudioParameterChoice&>(parameterFor(id));
        choice.bind(parameter, parameter.choices, tr(parameter.getName(64)));
        group.addAndMakeVisible(choice);
    }

    void addDials(juce::Component& group, std::initializer_list<const char*> parameters)
    {
        for (const auto* id : parameters)
        {
            auto dial = std::make_unique<Dial>(parameterFor(id), knobLook);
            group.addAndMakeVisible(*dial);
            dials.push_back(std::move(dial));
        }
    }

    void layoutDials(juce::Rectangle<int> row, size_t first, size_t count)
    {
        for (size_t i = 0; i < count; ++i)
            dials[first + i]->setBounds(row.removeFromLeft(row.getWidth() / static_cast<int>(count - i)));
    }

    static juce::Colour cableColour(int source)
    {
        constexpr std::array colour {0xff74d9c9u, 0xff7cb6f1u, 0xfff2ba76u, 0xffec8a97u, 0xffbfa1efu};
        return juce::Colour(colour[static_cast<size_t>(source)]);
    }

    void refreshCables()
    {
        for (size_t i = 0; i < outputs.size(); ++i)
            outputs[i].setToggleState(selectedOutput == static_cast<int>(i), juce::dontSendNotification);
        for (size_t i = 0; i < inputs.size(); ++i)
        {
            const auto source = synth.connection(static_cast<int>(i));
            inputs[i].setToggleState(source >= 0, juce::dontSendNotification);
            if (source >= 0) inputs[i].setColour(juce::TextButton::buttonOnColourId, cableColour(source).darker(1.2f));
        }
        repaint(bay.getBounds());
    }

    void selectStep(int index)
    {
        selectedStep = index;
        const auto item = synth.step(index);
        note.setValue(item.note, juce::dontSendNotification);
        stepOn.setToggleState(item.enabled, juce::dontSendNotification);
        accent.setToggleState(item.accent, juce::dontSendNotification);
        slide.setToggleState(item.glide, juce::dontSendNotification);
        refreshSteps();
    }

    void updateStep()
    {
        synth.setStep(selectedStep, {juce::roundToInt(note.getValue()), stepOn.getToggleState(), accent.getToggleState(), slide.getToggleState()});
        refreshSteps();
    }

    void refreshSteps()
    {
        const auto sounding = synth.playingStep();
        const auto size = synth.length();
        for (auto& cell : cells)
        {
            const auto item = synth.step(cell.number);
            const auto selected = cell.number == selectedStep;
            const auto playing = cell.number == sounding;
            const auto inRange = cell.number < size;
            if (cell.state == item && cell.selected == selected && cell.playing == playing && cell.inRange == inRange && cell.getTitle().isNotEmpty()) continue;
            cell.state = item;
            cell.selected = selected;
            cell.playing = playing;
            cell.inRange = inRange;
            const auto title = trf("Step {0}", {juce::String(cell.number + 1)}) + "  ·  " + (item.enabled ? noteName(item.note) : tr("Rest"));
            cell.setTitle(title);
            cell.setTooltip(title);
            cell.repaint();
        }
    }

    void refreshPlayback()
    {
        const auto active = synth.isRunning();
        play.setToggleState(active, juce::dontSendNotification);
        setUiCaption(play, active ? "Stop" : "Run");
        restart.setEnabled(!synth.followsTransport());
        tempo.setEnabled(clock.getSelectedId() == 1);
    }

    void timerCallback() override
    {
        refreshSteps();
        refreshPlayback();
        meter.value = std::max(synth.level(), meter.value * 0.82f);
        meter.repaint();
    }

    ModularSynth& synth;
    SettingsPage header {ModularSynth::name, "Play a monophonic synth. Sequence notes and patch the modulation while it runs.", TrackBadge::synth, 0};
    SettingsPanel oscillator {"Oscillator"}, filterPanel {"Filter"}, contour {"Envelope and LFO"}, bay {"Patch bay"}, sequencer {"32-step sequencer"};
    std::array<StepCell, ModularSynth::stepCount> cells;
    std::array<juce::TextButton, ModularSynth::sources.size()> outputs;
    std::array<juce::TextButton, ModularSynth::destinations.size()> inputs;
    std::array<juce::Label, 5> clockCaptions;
    PluginValueButton wave, filterMode, clock, division;
    juce::TextButton play, restart, audition;
    juce::ToggleButton sustain, stepOn, accent, slide;
    juce::Slider note, tempo, length, gate;
    juce::Label cableHint;
    Meter meter;
    FaderLook knobLook {FaderLook::RotaryScale::valueArc};
    std::vector<std::unique_ptr<Dial>> dials;
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>> fieldLinks;
    std::unique_ptr<juce::ButtonParameterAttachment> sustainLink;
    PluginGraph waveform {"Oscillator waveform", [this](const PluginGraph::Plot& plot) {
        const auto duty = parameterFor("pulse").convertFrom0to1(parameterFor("pulse").getValue()) * 0.01f;
        plot.curve([&](float phase) { return wave.getSelectedId() == 2 ? (phase < duty ? 0.86f : 0.14f) : 0.14f + 0.72f * phase; });
    }};
    PluginGraph filterShape {"Filter shape", [this](const PluginGraph::Plot& plot) {
        const auto corner = parameterFor("cutoff").convertFrom0to1(parameterFor("cutoff").getValue());
        const auto emphasis = parameterFor("resonance").getValue();
        plot.curve([&](float position) {
            const auto ratio = PluginGraph::Plot::frequency(position) / corner;
            const auto response = 1 / (1 + std::pow(filterMode.getSelectedId() == 2 ? 1 / ratio : ratio, 4.0f));
            const auto bump = emphasis * std::exp(-6 * std::pow(std::log2(ratio), 2.0f));
            return 0.06f + 0.65f * response + 0.24f * bump;
        });
    }};
    int selectedStep = 0, selectedOutput = -1;
    juce::TooltipWindow tips {this, 550};
};
}

juce::AudioProcessorEditor* ModularSynth::createEditor() { return new ModularSynthView(*this); }
}
