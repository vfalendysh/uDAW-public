#include "Helix13.h"

namespace studio
{
namespace
{
using namespace helix13;

// Append only. Identity.h is also used by released hosts to import native projects.
constexpr std::array advancedIds {"lfoRate", "lfoShape", "delayDivision", "delayFeedback", "roomDecay", "stereoSpread"};
constexpr std::array advancedNames {"LFO rate", "LFO waveform", "Delay division", "Delay feedback", "Room decay", "Stereo spread"};
constexpr int advancedTag = 1302;
static_assert(parameterIds.size() == LegacyCount);
static_assert(advancedIds.size() == Count - LegacyCount && advancedNames.size() == advancedIds.size());

bool validControl(int index)
{
    return juce::isPositiveAndBelow(index, static_cast<int>(Count));
}
}

juce::PluginDescription Helix13::description()
{
    auto info = describe(identifier, name, 0x48313353);
    info.isInstrument = true;
    info.numInputChannels = 0;
    return info;
}

Helix13::Helix13() : ParameterEffect(true)
{
    const auto initial = defaults();
    for (int index = 0; index < Count; ++index)
    {
        const auto steps = quant(index);
        const auto range = juce::NormalisableRange<float>{0.0f, 1.0f, steps > 0 ? 1.0f / steps : 0.0f};
        const auto formatting = juce::AudioParameterFloatAttributes{}.withStringFromValueFunction(
            [index](float normalized, int length) {
                auto text = parameterText(index, normalized);
                return length > 0 ? text.substring(0, length) : text;
            });
        controls[static_cast<size_t>(index)] = parameter<juce::AudioParameterFloat>(
            index < LegacyCount ? parameterIds[index] : advancedIds[index - LegacyCount], parameterName(index), range,
            static_cast<float>(initial[static_cast<size_t>(index)]), formatting);
    }
}

bool Helix13::isBusesLayoutSupported(const BusesLayout& layout) const
{
    return layout.getMainInputChannelSet().isDisabled() &&
           layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

juce::String Helix13::parameterName(int index)
{
    if (!validControl(index)) return {};
    if (index >= LegacyCount) return tr(advancedNames[index - LegacyCount]);
    if (index < Steps) return tr(labels[index]);
    return trf("Step {0} pitch", {juce::String(index - Steps + 1).paddedLeft('0', 2)});
}

juce::String Helix13::parameterText(int index, float normalized)
{
    if (!validControl(index)) return {};
    const auto amount = norm(index, normalized);
    if (index == Timing) return amount > 0.5 ? "1/16" : "MIDI";
    if (index >= Lock && index < Steps)
    {
        const auto lock = rounded(6 * amount);
        return tr(lock == 0 ? "Auto" : lock == 6 ? "Off" : names[index - Lock][lock - 1]);
    }
    if (index == Hold) return amount > .5 ? "3" : "1";
    if (index == Phase) return juce::String(1 + rounded(amount * 19)).paddedLeft('0', 2);
    if (index == Cutoff) return juce::String(rounded(hz(amount))) + " Hz";
    if (index == Attack || index == Decay || index == Release)
        return juce::String(rounded(1000 * seconds(index, amount))) + " ms";
    if (index == LfoRate) return juce::String(lfoHz(amount), 2) + " Hz";
    if (index == LfoShape)
    {
        constexpr std::array shapes {"Sine", "Triangle", "Square", "Sawtooth"};
        return tr(shapes[rounded(3 * amount)]);
    }
    if (index == DelayDivision)
    {
        constexpr std::array divisions {"1/16", "1/8", "3/16", "1/4"};
        return divisions[rounded(3 * amount)];
    }
    if (index == Feedback) return juce::String(rounded(100 * feedbackGain(amount))) + "%";
    if (index == RoomDecay) return juce::String(rounded(100 * roomGain(amount))) + "%";
    if (index >= Steps && index < LegacyCount)
    {
        const auto pitch = rounded(amount * 24) - 12;
        return (pitch >= 0 ? "+" : "") + juce::String(pitch);
    }
    return juce::String(rounded(100 * amount)) + "%";
}

helix13::Params Helix13::displayParameters() const
{
    auto values = helix13::Params{};
    const auto preview = audition.displayValues();
    for (size_t index = 0; index < values.size(); ++index)
    {
        const auto amount = preview && std::isfinite((*preview)[index]) ? (*preview)[index] : controls[index]->get();
        values[index] = norm(static_cast<int>(index), amount);
    }
    return values;
}

float Helix13::value(int index) const
{
    return validControl(index) ? static_cast<float>(displayParameters()[static_cast<size_t>(index)]) : 0.0f;
}

void Helix13::setValue(int index, float normalized)
{
    if (!validControl(index)) return;
    auto& control = *controls[static_cast<size_t>(index)];
    const auto next = static_cast<float>(norm(index, normalized));
    if (control.get() == next) return;
    control.beginChangeGesture();
    control.setValueNotifyingHost(next);
    control.endChangeGesture();
}

void Helix13::resetToDefaults()
{
    audition.stop();
    const auto initial = defaults();
    for (int index = 0; index < Count; ++index)
        setValue(index, static_cast<float>(initial[static_cast<size_t>(index)]));
}

void Helix13::prepareToPlay(double sampleRate, int)
{
    const auto rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0;
    engine.init(rate);
    engine.bpm = 120;
    display.store(0, std::memory_order_relaxed);
    playing = false;
    prepared = true;
}

void Helix13::releaseResources()
{
    prepared = false;
    reset();
}

void Helix13::reset()
{
    engine.reset();
    engine.bpm = 120;
    display.store(0, std::memory_order_relaxed);
    playing = false;
}

void Helix13::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& events)
{
    juce::ScopedNoDenormals noDenormals;
    audio.clear();
    if (!prepared || audio.getNumChannels() != 2 || audio.getNumSamples() == 0)
    {
        events.clear();
        return;
    }

    const auto values = audition.playback(*this);
    for (size_t index = 0; index < controls.size(); ++index)
        engine.p[index] = norm(static_cast<int>(index), values.get(controls[index]));

    bool running = false;
    juce::Optional<double> ppq;
    if (auto* playHead = getPlayHead())
    {
        if (const auto position = playHead->getPosition())
        {
            running = position->getIsPlaying();
            ppq = position->getPpqPosition();
            if (const auto tempo = position->getBpm(); tempo && std::isfinite(*tempo) && *tempo > 0.0)
                engine.bpm = *tempo;
        }
    }
    if (running && !playing) engine.next = 0;
    if (!running && playing) engine.releaseAll();
    playing = running;

    const Modulation settings(engine.p, engine.sr, engine.bpm);
    const bool gridClock = running && engine.p[Timing] > 0.5 && ppq && std::isfinite(*ppq);
    const int cycle = 260 * duration(engine.p);
    const auto samplesPerQuarter = 60.0 * engine.sr / engine.bpm;
    auto event = events.begin();
    const auto end = events.end();
    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    for (int sample = 0; sample < audio.getNumSamples(); ++sample)
    {
        int step = -1;
        while (event != end && (*event).samplePosition <= sample)
        {
            const auto metadata = *event++;
            if (metadata.numBytes > 3) continue;
            const auto message = metadata.getMessage();
            const auto channel = message.getChannel();
            if (message.isNoteOn())
            {
                if (step < 0)
                {
                    step = engine.next % cycle;
                    if (gridClock)
                    {
                        // A grid tick rounded to this sample may lie half a sample ahead.
                        const auto tick = (*ppq + (sample + 0.5) / samplesPerQuarter) * 4.0;
                        if (std::isfinite(tick))
                        {
                            const auto grid = static_cast<int>(std::fmod(std::floor(tick), cycle));
                            step = (grid + cycle) % cycle;
                        }
                    }
                    engine.next = (step + 1) % cycle;
                }
                // All notes at one sample share a single helix step.
                engine.trigger(step, message.getNoteNumber(), message.getFloatVelocity(), -1, channel);
            }
            else if (message.isNoteOff())
                engine.off(message.getNoteNumber(), -1, channel);
            else if (message.isAllNotesOff())
                engine.releaseChannel(channel);
            else if (message.isAllSoundOff())
                engine.silenceChannel(channel);
        }
        const auto out = engine.tick(settings);
        left[sample] = out[0];
        right[sample] = out[1];
    }
    display.store(engine.last, std::memory_order_relaxed);
    events.clear();
}

void Helix13::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& events)
{
    audio.clear();
    events.clear();
    reset();
}

void Helix13::getStateInformation(juce::MemoryBlock& state)
{
    // Preserve the prototype's little-endian tag and normalized doubles.
    juce::MemoryOutputStream stream(state, false);
    stream.writeInt(stateTag);
    for (int i = 0; i < LegacyCount; ++i) stream.writeDouble(controls[i]->get());
    // Leave unmodified factory patches readable by the first VST3 release.
    std::array<float, Count - LegacyCount> extra {};
    bool changed = false;
    for (int i = LegacyCount; i < Count; ++i)
    {
        extra[i - LegacyCount] = controls[i]->get();
        changed |= extra[i - LegacyCount] != getParameters()[i]->getDefaultValue();
    }
    if (changed)
    {
        stream.writeInt(advancedTag);
        for (auto value : extra) stream.writeDouble(value);
    }
}

void Helix13::setStateInformation(const void* bytes, int size)
{
    constexpr int legacyBytes = sizeof(juce::int32) + LegacyCount * sizeof(double);
    constexpr int extendedBytes = 2 * sizeof(juce::int32) + Count * sizeof(double);
    if (!bytes || (size != legacyBytes && size != extendedBytes)) return;
    juce::MemoryInputStream stream(bytes, static_cast<size_t>(size), false);
    if (stream.readInt() != stateTag) return;

    std::array<float, Count> values {};
    for (size_t index = 0; index < values.size(); ++index)
    {
        if (index == LegacyCount && size == extendedBytes && stream.readInt() != advancedTag) return;
        const auto value = index >= LegacyCount && size == legacyBytes
            ? getParameters()[index]->getDefaultValue() : stream.readDouble();
        if (!std::isfinite(value)) return;
        values[index] = static_cast<float>(norm(static_cast<int>(index), value));
    }
    audition.stop();
    for (size_t index = 0; index < values.size(); ++index)
        controls[index]->setValueNotifyingHost(values[index]);
}
}
