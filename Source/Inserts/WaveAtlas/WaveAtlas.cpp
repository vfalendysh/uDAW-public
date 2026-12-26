#include "WaveAtlas.h"

namespace studio
{
WaveAtlas::WaveAtlas() : ParameterEffect(true)
{
    const auto& initial = atlas::presets().front().sound;
    size_t index = 0;
    const auto knob = [&](const juce::String& id, const juce::String& name, float lo, float hi, float step,
                          const char* unit, float skew = 1) {
        amount(id, name, lo, hi, step, initial[index++], unit, skew);
    };
    const auto menu = [&](const juce::String& id, const juce::String& name, std::initializer_list<const char*> items) {
        juce::StringArray names;
        for (const auto* item : items) names.add(tr(item));
        parameter<juce::AudioParameterChoice>(id, name, names, static_cast<int>(initial[index++]));
    };

    knob("attack", "Attack", 1, 2500, 1, "ms", .36f);
    knob("decay", "Decay", 5, 3500, 1, "ms", .42f);
    knob("sustain", "Sustain", 0, 100, 1, "%");
    knob("release", "Release", 5, 4500, 1, "ms", .42f);
    knob("lfo", "LFO rate", .05f, 18, .01f, "Hz", .4f);
    knob("drive", "Drive", 0, 100, 1, "%");
    knob("echo", "Echo", 0, 70, 1, "%");
    knob("output", "Output", -36, 3, .1f, "dB");
    for (int i = 1; i <= 4; ++i)
    {
        const auto n = juce::String(i);
        menu("bank-" + n, "Wavetable " + n, {"Classic", "Reed", "Chime", "Vowel"});
        knob("scan-" + n, "Position " + n, 0, 100, .1f, "%");
        knob("tune-" + n, "Pitch " + n, -24, 24, 1, "st");
        knob("fine-" + n, "Fine " + n, -50, 50, 1, "ct");
        knob("level-" + n, "Level " + n, 0, 100, 1, "%");
        menu("route-" + n, "Route " + n, {"Filter A", "Filter B", "A + B", "Direct"});
    }
    for (const auto* path : {"A", "B"})
    {
        const auto id = juce::String("-") + path;
        menu("mode" + id, juce::String("Filter ") + path, {"Low pass", "Band pass", "High pass"});
        knob("cutoff" + id, juce::String("Cutoff ") + path, 35, 18000, 1, "Hz", .35f);
        knob("resonance" + id, juce::String("Resonance ") + path, 0, 100, 1, "%");
        knob("pan" + id, juce::String("Pan ") + path, -100, 100, 1, "%");
        knob("gain" + id, juce::String("Filter level ") + path, 0, 100, 1, "%");
    }
    for (int i = 1; i <= 4; ++i)
    {
        const auto n = juce::String(i);
        menu("source-" + n, "Source " + n, {"Off", "LFO sine", "LFO triangle", "Envelope", "Velocity",
                                               "Key track", "Mod wheel", "Pressure"});
        menu("target-" + n, "Destination " + n, {"All positions", "Position 1", "Position 2", "Position 3", "Position 4",
                                                   "Pitch", "Cutoff A", "Cutoff B", "Level", "Pan"});
        knob("depth-" + n, "Amount " + n, -100, 100, 1, "%");
    }
    menu("arp", "Arpeggiator", {"Off", "Up", "Down", "Up / down"});
    menu("division", "Step length", {"1/4", "1/8", "1/8 triplet", "1/16"});
    knob("octaves", "Octaves", 1, 3, 1, "");
    knob("gate", "Gate length", 10, 100, 1, "%");
    menu("delay-time", "Echo time", {"1/8", "Dotted 1/8", "1/4"});
    knob("feedback", "Feedback", 0, 55, 1, "%");
    jassert(index == atlas::total);
}

void WaveAtlas::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.wave-atlas", "Wave Atlas", 0x57764174);
    info.numInputChannels = 0;
    info.isInstrument = true;
    info.category = "Synth";
}

bool WaveAtlas::isBusesLayoutSupported(const BusesLayout& layout) const
{
    return layout.inputBuses.isEmpty() && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

juce::RangedAudioParameter& WaveAtlas::control(size_t i) const
{
    return *static_cast<juce::RangedAudioParameter*>(getParameters()[static_cast<int>(i)]);
}

double WaveAtlas::getTailLengthSeconds() const
{
    const auto value = [this](size_t i) { return control(i).convertFrom0to1(control(i).getValue()); };
    const auto release = value(atlas::ampRelease) * .001;
    if (value(atlas::echo) <= 0) return release;
    const double amount = std::max(.001, value(atlas::feedback) * .01);
    constexpr std::array times {1., 1.5, 2.}; // Upper bounds at 30 BPM.
    return release + times[static_cast<size_t>(value(atlas::delayTime))] * std::ceil(std::log(.00001) / std::log(amount));
}

void WaveAtlas::prepareToPlay(double sampleRate, int)
{
    engine.prepare(sampleRate);
    reset();
}

void WaveAtlas::reset()
{
    engine.reset();
    previous.fill(false);
    bypassed = false;
}

void WaveAtlas::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    if (!bypassed) reset();
    bypassed = true;
    audio.clear();
    midi.clear();
}

void WaveAtlas::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    audio.clear();
    if (audio.getNumChannels() < 2 || audio.getNumSamples() == 0) return;
    bypassed = false;
    const juce::ScopedNoDenormals noDenormals;
    const auto draft = audition.playback(*this);
    Patch settings;
    for (size_t i = 0; i < settings.size(); ++i)
        settings[i] = draft.values && std::isfinite(draft.values[i]) ? draft.values[i]
                    : control(i).convertFrom0to1(control(i).getValue());
    juce::AudioPlayHead::PositionInfo position;
    if (const auto* host = getPlayHead())
        if (const auto current = host->getPosition()) position = *current;
    engine.begin(settings, position, audio.getNumSamples());

    for (size_t i = 36; i <= 83; ++i)
    {
        const bool down = !isNonRealtime() && keyboard[i].load(std::memory_order_relaxed);
        if (down == previous[i]) continue;
        previous[i] = down;
        const int note = static_cast<int>(i);
        engine.receive(down ? juce::MidiMessage::noteOn(16, note, .8f) : juce::MidiMessage::noteOff(16, note));
    }

    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    int cursor = 0;
    for (const auto event : midi)
    {
        if (event.numBytes > 3) continue;
        const int at = std::clamp(event.samplePosition, cursor, audio.getNumSamples());
        engine.render(left, right, cursor, at);
        engine.receive(event.getMessage());
        cursor = at;
    }
    engine.render(left, right, cursor, audio.getNumSamples());
    midi.clear();
}
}
