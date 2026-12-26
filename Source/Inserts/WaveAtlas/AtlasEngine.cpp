#include "AtlasEngine.h"

namespace studio::atlas
{
void Engine::prepare(double sampleRate)
{
    rate = sampleRate;
    smooth = static_cast<float>(-std::expm1(-8.0 / (.004 * rate)));
    (void) wave(0, 0, 0, 0); // Construct the shared tables before playback.
    for (auto& voice : voices) voice.envelope.setSampleRate(rate);
    for (auto* control : {&outputLevel, &saturation, &wet, &delayFrames, &echoFeedback})
        control->reset(rate, .025);
    delay.resize(static_cast<size_t>(std::ceil(2 * rate)) + 2);
    reset();
}

void Engine::clearDelay()
{
    // A seek or MIDI panic can occur on the audio thread. Invalidate old
    // samples in constant time instead of clearing two seconds of audio.
    cursor = history = 0;
}

void Engine::reset()
{
    for (auto& voice : voices) voice.envelope.reset();
    channels = {};
    serial = 0;
    lfoPhase = beat = nextBeat = gateEnd = 0;
    keyCount = step = 0;
    stepKey = stepChannel = -1;
    playingNote.store(-1, std::memory_order_relaxed);
    expected.reset();
    playing = false;
    firstBlock = true;
    clearDelay();
}

void Engine::begin(const Patch& values, const juce::AudioPlayHead::PositionInfo& position, int frames)
{
    const bool running = position.getIsPlaying();
    const auto sampleTime = position.getTimeInSamples();
    const auto ppq = position.getPpqPosition();
    const double bpm = position.getBpm().orFallback(120.);
    const double tempo = std::isfinite(bpm) ? std::clamp(bpm, 30., 300.) : 120.;
    const bool jump = playing && running &&
        ((expected && sampleTime && *sampleTime != *expected) ||
         (ppq && std::abs(*ppq - beat) > .05));
    if (jump || (playing && !running)) reset();
    if (running && ppq && std::isfinite(*ppq)) beat = *ppq;
    if (running && sampleTime) expected = *sampleTime + frames;
    else expected.reset();
    beatsPerSample = tempo / (60.0 * rate);

    const bool restart = values[arpOrder] != sound[arpOrder] || values[division] != sound[division] ||
                         (running && !playing && values[arpOrder] != 0);
    playing = running;
    sound = values;
    if (restart) rebuildGates();

    const auto set = [this](auto& smoother, float value) {
        if (firstBlock) smoother.setCurrentAndTargetValue(value);
        else smoother.setTargetValue(value);
    };
    set(outputLevel, juce::Decibels::decibelsToGain(sound[output]));
    set(saturation, sound[drive] * .01f);
    set(wet, sound[echo] * .01f);
    set(echoFeedback, sound[feedback] * .01f);
    constexpr std::array lengths {.5, .75, 1.};
    set(delayFrames, static_cast<float>(lengths[static_cast<size_t>(sound[delayTime])] / beatsPerSample));
    firstBlock = false;
}

void Engine::start(int channel, int note, float velocity)
{
    auto* selected = &voices.front();
    for (auto& voice : voices)
    {
        if (!voice.envelope.isActive()) { selected = &voice; break; }
        if ((voice.releasing && !selected->releasing) ||
            (voice.releasing == selected->releasing && voice.age < selected->age)) selected = &voice;
    }
    auto& voice = *selected;
    voice.note = note;
    voice.channel = channel;
    voice.velocity = velocity;
    voice.waves = {};
    voice.paths = {};
    voice.age = ++serial;
    voice.releasing = false;
    voice.tick = -1;
    voice.envelope.reset();
    voice.envelope.setParameters({sound[ampAttack] * .001f, sound[ampDecay] * .001f,
                                  sound[ampSustain] * .01f, sound[ampRelease] * .001f});
    voice.envelope.noteOn();
}

void Engine::stop(int channel, int note)
{
    for (auto& voice : voices)
        if (voice.channel == channel && (note < 0 || voice.note == note) &&
            voice.envelope.isActive() && !voice.releasing)
        {
            voice.envelope.noteOff();
            voice.releasing = true;
        }
}

void Engine::stopStep()
{
    if (stepChannel >= 0) stop(stepChannel, playingNote.load(std::memory_order_relaxed));
    stepChannel = stepKey = -1;
    playingNote.store(-1, std::memory_order_relaxed);
}

void Engine::rebuildGates()
{
    stopStep();
    for (int ch = 0; ch < 16; ++ch)
    {
        stop(ch, -1);
        if (sound[arpOrder] == 0)
            for (int note = 0; note < 128; ++note)
                if (const float velocity = channels[ch].keys[note].velocity; velocity > 0)
                    start(ch, note, velocity);
    }
    step = 0;
    nextBeat = beat;
}

void Engine::receive(const juce::MidiMessage& message)
{
    const int ch = message.getChannel() - 1;
    if (!juce::isPositiveAndBelow(ch, 16)) return;
    auto& channel = channels[ch];
    const bool sequence = sound[arpOrder] != 0;
    const auto lift = [&](int note) {
        auto& key = channel.keys[note];
        key.pressed = false;
        if (key.velocity == 0 || channel.pedal) return;
        key.velocity = 0;
        --keyCount;
        if (!sequence) stop(ch, note);
        else if (stepChannel == ch && stepKey == note) stopStep();
    };
    if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        channel.pedal = false;
        for (int note = 0; note < 128; ++note) lift(note);
        if (message.isAllSoundOff())
        {
            for (auto& voice : voices)
                if (voice.channel == ch) voice.envelope.reset();
            clearDelay();
        }
    }
    else if (message.isNoteOn())
    {
        const int note = message.getNoteNumber();
        auto& key = channel.keys[note];
        if (keyCount == 0) { step = 0; nextBeat = beat; }
        if (key.velocity == 0) ++keyCount;
        else if (!sequence) stop(ch, note);
        key = {message.getFloatVelocity(), true};
        if (!sequence) start(ch, note, key.velocity);
    }
    else if (message.isNoteOff()) lift(message.getNoteNumber());
    else if (message.isControllerOfType(64))
    {
        channel.pedal = message.getControllerValue() >= 64;
        if (!channel.pedal)
            for (int note = 0; note < 128; ++note)
                if (!channel.keys[note].pressed) lift(note);
    }
    else if (message.isControllerOfType(1)) channel.wheel = message.getControllerValue() / 127.f;
    else if (message.isChannelPressure()) channel.pressure = message.getChannelPressureValue() / 127.f;
    else if (message.isPitchWheel()) channel.bend = (message.getPitchWheelValue() - 8192) / 4096.f;
}

void Engine::advanceStep()
{
    if (stepChannel >= 0 && beat + 1.e-8 >= gateEnd) stopStep();
    if (keyCount == 0 || beat + 1.e-8 < nextBeat) return;
    stopStep();
    constexpr std::array lengths {1., .5, 1. / 3., .25};
    const double duration = lengths[static_cast<size_t>(sound[division])];
    gateEnd = nextBeat + duration * sound[gate] * .01;
    nextBeat += duration;

    const int count = keyCount * static_cast<int>(sound[octaves]);
    const int span = sound[arpOrder] == 3 && count > 1 ? 2 * count - 2 : count;
    int index = step % span;
    step = (index + 1) % span;
    if (sound[arpOrder] == 2) index = count - 1 - index;
    else if (index >= count) index = span - index;
    const int octave = index / keyCount;
    int rank = index % keyCount;
    for (int note = 0; note < 128; ++note)
        for (int ch = 0; ch < 16; ++ch)
        {
            const auto velocity = channels[ch].keys[note].velocity;
            if (velocity == 0 || rank-- != 0) continue;
            stepKey = note;
            stepChannel = ch;
            const int pitch = std::min(127, note + 12 * octave);
            playingNote.store(pitch, std::memory_order_relaxed);
            start(ch, pitch, velocity);
            return;
        }
}

void Engine::effects(float& left, float& right)
{
    const float amount = saturation.getNextValue();
    if (amount > 0)
    {
        const float boost = 1.f + amount * 5.f;
        left = std::lerp(left, std::tanh(left * boost), amount);
        right = std::lerp(right, std::tanh(right * boost), amount);
    }
    const float samples = delayFrames.getNextValue();
    const int whole = static_cast<int>(samples);
    const auto size = static_cast<int>(delay.size());
    int read = cursor - whole;
    if (read < 0) read += size;
    const auto tap = [&](int side) {
        if (history < whole) return 0.f;
        const float previous = history == whole ? 0.f : delay[read == 0 ? size - 1 : read - 1][side];
        return std::lerp(delay[read][side], previous, samples - whole);
    };
    const float a = tap(0), b = tap(1);
    const float send = wet.getNextValue(), regeneration = echoFeedback.getNextValue();
    delay[cursor] = {left * send + b * regeneration, right * send + a * regeneration};
    if (++cursor == size) cursor = 0;
    history = std::min(history + 1, size);
    const float master = outputLevel.getNextValue();
    left = (left + b) * master;
    right = (right + a) * master;
}

void Engine::render(float* left, float* right, int startFrame, int end)
{
    for (int i = startFrame; i < end; ++i)
    {
        if (sound[arpOrder] != 0) advanceStep();
        const float lfo = static_cast<float>(std::sin(lfoPhase * juce::MathConstants<double>::twoPi));
        for (auto& voice : voices)
            if (voice.envelope.isActive()) sample(voice, left[i], right[i], lfo);
        effects(left[i], right[i]);
        beat += beatsPerSample;
        lfoPhase += sound[lfoRate] / rate;
        if (lfoPhase >= 1) lfoPhase -= 1;
    }
}
}
