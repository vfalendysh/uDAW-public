#include "PulseGrid.h"
#include "../../Shared/Ui/FaderControls.h"
#include "../../Shared/Ui/FactoryPresetMenu.h"
#include "../../Shared/Ui/InstrumentPanel.h"
#include "../../Shared/Ui/PluginValueButton.h"

namespace studio
{
namespace
{
constexpr std::array voiceIds {"kick", "snare", "clap", "rim", "low-tom", "mid-tom", "high-tom", "cowbell", "closed-hat", "open-hat", "cymbal"};
constexpr std::array pitches {52.0f, 176.0f, 0.0f, 830.0f, 87.0f, 123.0f, 170.0f, 558.0f, 0.0f, 0.0f, 0.0f};
constexpr std::array lengths {0.52f, 0.24f, 0.24f, 0.057f, 0.41f, 0.34f, 0.29f, 0.23f, 0.065f, 0.48f, 1.18f};
constexpr std::array levels {91.0f, 72.0f, 58.0f, 66.0f, 72.0f, 70.0f, 69.0f, 56.0f, 43.0f, 44.0f, 45.0f};
constexpr auto tau = juce::MathConstants<float>::twoPi;

struct FactoryGroove
{
    const char* name;
    int tempo, swing;
    // Kick, snare, clap, rim, three toms, cowbell, closed hat, open hat, cymbal, accent.
    std::array<uint16_t, PulseGrid::lanes> main, variation;
};

constexpr std::array grooves {
    FactoryGroove{"Four on the Floor", 124, 0,
        {0x1111,0x1010,0x1010,0,0,0,0,0,0x4444,0x4040,0x0001,0x1111},
        {0x3111,0x1010,0x9010,0,0x8000,0x4000,0,0,0x4444,0x4040,0x0001,0x1111}},
    FactoryGroove{"Half-Time Thump", 76, 10,
        {0x20a1,0x0100,0,0x4000,0,0,0,0,0x5555,0,0,0x0101},
        {0x22a1,0x4100,0,0x0040,0x8000,0,0x2000,0,0x7555,0,0,0x0101}},
    FactoryGroove{"Loose Break", 102, 18,
        {0x0849,0x9010,0x1010,0x2040,0,0,0,0,0x5555,0x0080,0,0x1011},
        {0x8849,0x9210,0x1010,0x0040,0,0x4000,0x8000,0,0x1555,0x2080,0,0x1011}},
    FactoryGroove{"Substep Bounce", 146, 2,
        {0x2841,0,0x0100,0x2080,0,0,0,0,0x75d5,0x0400,0,0x0101},
        {0x3841,0,0x0100,0x0080,0x4000,0,0,0,0xf5d5,0x0400,0,0x4101}},
    FactoryGroove{"Late Night Shuffle", 93, 43,
        {0x0481,0x1010,0,0x2008,0,0,0,0,0xa5a5,0x0020,0,0x1011},
        {0x2481,0x1810,0,0x2008,0x8000,0,0,0,0xa5a5,0x4020,0,0x1011}},
    FactoryGroove{"Syncopated Rim", 112, 12,
        {0x1141,0,0x0010,0x4488,0,0,0,0x2002,0x5151,0x0800,0,0x1101},
        {0x1541,0,0x1010,0x4488,0x8000,0,0,0x2002,0x1151,0x4800,0,0x1101}},
    FactoryGroove{"Disco Lift", 118, 7,
        {0x1111,0x1010,0x1010,0,0,0,0,0x2002,0x1111,0x4444,0,0x1011},
        {0x5111,0x1010,0x1010,0,0,0x4000,0x2000,0x2002,0x1111,0x4444,0x8000,0x1011}},
    FactoryGroove{"Tom Relay", 130, 0,
        {0x0501,0x1010,0,0,0x0804,0x0080,0x2040,0,0x1111,0,0,0x1111},
        {0x0101,0x1010,0,0,0x8804,0x4080,0x2040,0,0x0111,0,0x0001,0x9111}},
    FactoryGroove{"Minimal Drift", 85, 24,
        {0x0801,0,0x1000,0x0120,0,0,0,0,0x0141,0,0,0x1001},
        {0x0881,0,0x1000,0x4120,0,0,0,0,0x0141,0x8000,0,0x1001}},
    FactoryGroove{"Fast Broken Beat", 171, 5,
        {0x0481,0x1010,0x1000,0x8020,0,0,0,0,0x5575,0x2000,0x0001,0x1011},
        {0x0a81,0x3010,0x1000,0x0020,0x8000,0x4000,0,0,0x1575,0x2000,0,0x1011}}
};
}

PulseGrid::PulseGrid() : ParameterEffect(true)
{
    tempo = amount("tempo", "Audition tempo", 40, 280, 1, 114, "BPM");
    swing = amount("swing", "Swing", 0, 75, 1, 0, "%");
    trim = amount("output", "Output trim", -36, 3, 0.1f, -7, "dB");
    patternOrder = options("pattern-order", "Pattern playback", {"A", "B", "A / B"});
    for (size_t i = 0; i < voices.size(); ++i)
    {
        const juce::String id(voiceIds[i]);
        const auto voice = tr(voices[i]);
        controlsByVoice[i] = {amount(id + "-level", voice + " " + tr("Level"), 0, 100, 1, levels[i], "%"),
                              amount(id + "-tone", voice + " " + tr("Tone"), 0, 100, 1, 50, "%"),
                              amount(id + "-decay", voice + " " + tr("Decay"), 10, 150, 1, 65, "%")};
    }
    constexpr std::array<uint16_t, lanes> first {0x0441, 0x1010, 0x1000, 0x0080, 0, 0, 0, 0, 0x4545, 0x2020, 0, 0x1011};
    constexpr std::array<uint16_t, lanes> second {0x1241, 0x1010, 0x1010, 0x0080, 0x8000, 0x4000, 0, 0x0800, 0x4545, 0x2020, 0x0001, 0x1011};
    for (size_t i = 0; i < lanes; ++i)
    {
        pattern[0][i].store(first[i], std::memory_order_relaxed);
        pattern[1][i].store(second[i], std::memory_order_relaxed);
    }
    reset();
}

juce::PluginDescription PulseGrid::description()
{
    auto result = describe(identifier, name, 335);
    result.isInstrument = true;
    result.category = "Drums";
    result.numInputChannels = 0;
    return result;
}

void PulseGrid::fillInPluginDescription(juce::PluginDescription& result) const { result = description(); }
const juce::String PulseGrid::getName() const { return tr(name); }

bool PulseGrid::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto output = layout.getMainOutputChannelSet();
    return layout.inputBuses.isEmpty() &&
           (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo());
}

bool PulseGrid::step(int bank, size_t lane, int index) const
{
    return (pattern[bank][lane].load(std::memory_order_relaxed) & (1u << index)) != 0;
}

void PulseGrid::setStep(int bank, size_t lane, int index, bool enabled)
{
    auto& row = pattern[bank][lane];
    const auto mask = static_cast<uint16_t>(1u << index);
    const auto previous = enabled ? row.fetch_or(mask, std::memory_order_relaxed)
                                  : row.fetch_and(static_cast<uint16_t>(~mask), std::memory_order_relaxed);
    if (((previous & mask) != 0) != enabled) patternChanged();
}

void PulseGrid::clearPattern(int bank)
{
    for (auto& row : pattern[bank]) row.store(0, std::memory_order_relaxed);
    patternChanged();
}

void PulseGrid::loadFactoryPattern(size_t index)
{
    if (index >= grooves.size()) return;
    const auto& groove = grooves[index];
    for (size_t lane = 0; lane < lanes; ++lane)
    {
        pattern[0][lane].store(groove.main[lane], std::memory_order_relaxed);
        pattern[1][lane].store(groove.variation[lane], std::memory_order_relaxed);
    }
    applyFactoryValue(*tempo, static_cast<float>(groove.tempo));
    applyFactoryValue(*swing, static_cast<float>(groove.swing));
    applyFactoryValue(*patternOrder, 2.f);
    patternChanged();
}

void PulseGrid::getStateInformation(juce::MemoryBlock& result)
{
    juce::MemoryOutputStream stream(result, false);
    stream.writeInt(1);
    writeParameters(stream);
    for (const auto& bank : pattern)
        for (const auto& lane : bank) stream.writeShort(static_cast<short>(lane.load(std::memory_order_relaxed)));
}

void PulseGrid::setStateInformation(const void* data, int size)
{
    if (size != 4 + parameterBytes() + 2 * lanes * sizeof(uint16_t)) return;
    juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
    if (stream.readInt() != 1) return;
    readParameters(stream);
    for (auto& bank : pattern)
        for (auto& lane : bank) lane.store(static_cast<uint16_t>(stream.readShort()), std::memory_order_relaxed);
    setRunning(false);
}

void PulseGrid::prepareToPlay(double frequency, int) { rate = frequency; reset(); }

void PulseGrid::reset()
{
    active = {};
    gatesByChannel = {};
    heldGates = 0;
    random = 0x1ab834f3;
    lastStep.reset();
    previewQuarter = 0;
    wasTransportPlaying = wasAuditioning = false;
    outputLevel = juce::Decibels::decibelsToGain(trim->get());
    auditioned.store(0, std::memory_order_relaxed);
    position.store(-1, std::memory_order_relaxed);
}

float PulseGrid::noise()
{
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    return static_cast<float>(random >> 8) / 8388608.0f - 1.0f;
}

void PulseGrid::noteOn(int note, float velocity, int channel)
{
    switch (note)
    {
        case 35: note = 36; break;
        case 40: note = 38; break;
        case 41: case 43: note = 45; break;
        case 44: note = 42; break;
        case 48: note = 47; break;
        case 51: case 57: note = 49; break;
        default: break;
    }
    const auto match = std::find(notes.begin(), notes.end(), note);
    if (match != notes.end()) trigger(static_cast<size_t>(match - notes.begin()), velocity, Channels{}.set(static_cast<size_t>(channel - 1)));
}

void PulseGrid::trigger(size_t index, float velocity, Channels owners)
{
    if (index == 8 || index == 9) active[index == 8 ? 9 : 8].choking = true;
    const auto& knobs = controlsByVoice[index];
    auto& voice = active[index];
    voice = {};
    voice.owners = owners;
    voice.tone = knobs.tone->get() * 0.01f;
    voice.frequency = pitches[index] * std::exp2((voice.tone - 0.5f) * (index == 0 ? 1.15f : 1.0f));
    voice.length = std::min(static_cast<float>(getTailLengthSeconds()), lengths[index] * (knobs.decay->get() / 65.0f));
    voice.velocity = velocity;
    voice.envelope = 1;
    voice.damping = static_cast<float>(std::exp(-5.5 / (voice.length * rate)));
    voice.fade = 1;
}

float PulseGrid::renderVoice(size_t index, float samplePeriod)
{
    auto& voice = active[index];
    if (voice.envelope == 0) return 0;
    if (voice.elapsed >= voice.length || voice.fade <= 0) { voice.envelope = 0; return 0; }
    const auto t = voice.elapsed;
    const auto sine = [](float phase) { return std::sin(tau * phase); };
    const auto advance = [samplePeriod](float& phase, float hz) {
        phase += hz * samplePeriod;
        phase -= std::floor(phase);
    };
    const auto body = voice.envelope;
    const auto attack = std::min(1.0f, t * (index == 0 ? 1500 : 2900));
    const auto frequency = voice.frequency;
    const auto colour = voice.tone;
    float value = 0;
    if (index == 0 || (index >= 4 && index <= 6))
    {
        advance(voice.phase, frequency * (1.0f + (index == 0 ? 2.15f : 0.48f) * std::exp(-t * 130.0f)));
        const auto click = (0.022f + 0.075f * colour) * sine(voice.phase * 5.0f) * std::exp(-t * 530.0f);
        value = (0.84f * sine(voice.phase) * body + click) * attack;
    }
    else if (index == 3 || index == 7)
    {
        advance(voice.phase, frequency);
        advance(voice.second, frequency * (index == 3 ? 1.68f : 1.49f));
        const auto metallic = 0.51f * sine(voice.phase) + 0.30f * sine(voice.second) +
                             0.14f * colour * sine(voice.second * 3.0f);
        value = metallic * body * attack;
    }
    else
    {
        const auto white = noise();
        const auto hf = index >= 8;
        voice.low += (hf ? 0.35f + colour * 0.35f : 0.07f + colour * 0.19f) * (white - voice.low);
        const auto texture = hf ? white - voice.low : 0.53f * white + voice.low;
        if (index == 1)
        {
            advance(voice.phase, frequency);
            advance(voice.second, frequency * 1.67f);
            const auto shell = (0.41f * sine(voice.phase) + 0.18f * sine(voice.second)) * std::exp(-t * 34.0f);
            value = (shell + texture * body * (0.35f + 0.45f * colour)) * attack;
        }
        else if (index == 2)
        {
            const auto burst = [](float time) { return time >= 0 ? std::exp(-time * 290.0f) : 0.0f; };
            value = texture * (0.45f * (burst(t) + burst(t - 0.011f) + burst(t - 0.023f)) + 0.28f * body) * attack;
        }
        else
        {
            advance(voice.phase, 421.0f + colour * 810.0f);
            advance(voice.second, 687.0f + colour * 1040.0f);
            const auto ring = sine(voice.phase * 3.0f) * sine(voice.second * 4.0f);
            value = (texture * 0.78f + ring * (0.10f + 0.29f * colour)) * body * attack;
        }
    }
    voice.elapsed += samplePeriod;
    voice.envelope *= voice.damping;
    if (voice.choking) voice.fade = std::max(0.0f, voice.fade - samplePeriod * 250.0f);
    return value * voice.velocity * voice.fade;
}

void PulseGrid::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    if (audio.getNumChannels() == 0 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals noDenormals;
    const auto clock = getPlayHead() ? getPlayHead()->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
    const auto playing = clock && clock->getIsPlaying();
    const auto audition = !playing && isRunning();
    if (playing != wasTransportPlaying || audition != wasAuditioning)
    {
        lastStep.reset();
        if (playing != wasTransportPlaying)
        {
            gatesByChannel = {};
            heldGates = 0;
        }
        if (audition) previewQuarter = 0;
    }
    wasTransportPlaying = playing;
    wasAuditioning = audition;
    const auto bpm = playing ? clock->getBpm().orFallback(static_cast<double>(tempo->get())) : tempo->get();
    auto quarter = playing ? clock->getPpqPosition().orFallback(previewQuarter) : previewQuarter;
    const auto increment = std::clamp(bpm, 20.0, 400.0) / (60 * rate);
    const auto shift = swing->get() * 0.01 * 2.0 / 3.0;
    const auto stepAt = [shift](double beat) {
        const auto pairs = beat * 2;
        const auto whole = std::floor(pairs + 1e-10);
        return static_cast<int64_t>(whole) * 2 + (pairs - whole + 1e-10 >= (1 + shift) * 0.5 ? 1 : 0);
    };
    const auto order = patternOrder->getIndex();
    const auto period = static_cast<float>(1 / rate);
    const auto smoothing = static_cast<float>(-std::expm1(-1 / (0.007 * rate)));
    const auto gain = juce::Decibels::decibelsToGain(trim->get());
    std::array<float, voices.size()> gains;
    for (size_t i = 0; i < gains.size(); ++i) gains[i] = controlsByVoice[i].level->get() * 0.01f;
    const auto hits = auditioned.exchange(0, std::memory_order_relaxed);
    if (hits == 0 && !audition && (!playing || heldGates == 0) && midi.isEmpty() &&
        std::none_of(active.begin(), active.end(), [](const Voice& item) { return item.envelope > 0; }))
    {
        audio.clear();
        lastStep.reset();
        if (playing) previewQuarter = quarter + increment * audio.getNumSamples();
        outputLevel = gain;
        position.store(-1, std::memory_order_relaxed);
        return;
    }

    auto event = midi.begin();
    auto* left = audio.getWritePointer(0);
    auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
    int visible = -1;
    for (int frame = 0; frame < audio.getNumSamples(); ++frame)
    {
        while (event != midi.end() && (*event).samplePosition <= frame)
        {
            const auto message = (*event).getMessage();
            ++event;
            if (const auto channel = message.getChannel(); channel > 0)
            {
                auto& channelGates = gatesByChannel[static_cast<size_t>(channel - 1)];
                if (message.isAllNotesOff() || message.isAllSoundOff())
                {
                    heldGates -= std::exchange(channelGates, 0u);
                    if (message.isAllSoundOff())
                        for (auto& voice : active)
                            if (voice.owners.test(static_cast<size_t>(channel - 1)))
                            {
                                voice.owners.reset(static_cast<size_t>(channel - 1));
                                if (voice.owners.none()) voice = {};
                            }
                }
                else if (message.isNoteOnOrOff() && message.getNoteNumber() == gateNote)
                {
                    if (message.isNoteOn())
                    {
                        ++channelGates;
                        ++heldGates;
                    }
                    else if (channelGates > 0)
                    {
                        --channelGates;
                        --heldGates;
                    }
                }
                else if (message.isNoteOn()) noteOn(message.getNoteNumber(), message.getFloatVelocity(), channel);
            }
        }
        if (frame == 0 && hits != 0)
            for (size_t i = 0; i < voices.size(); ++i)
                if ((hits & (1u << i)) != 0) trigger(i, 0.9f, {});
        if (audition || (playing && heldGates != 0))
        {
            const auto tick = stepAt(quarter);
            // A newly opened gate must cross a step boundary before it can fire a hit.
            const auto previous = lastStep ? *lastStep : stepAt(quarter - increment);
            lastStep = tick;
            const auto cycle = static_cast<int>((tick % (2 * steps) + 2 * steps) % (2 * steps));
            const auto bank = order == 2 ? cycle / steps : order;
            const auto index = cycle % steps;
            visible = bank * steps + index;
            if (tick != previous)
            {
                const auto velocity = step(bank, accentLane, index) ? 1.0f : 0.77f;
                Channels owners;
                if (!audition)
                    for (size_t ch = 0; ch < gatesByChannel.size(); ++ch)
                        owners.set(ch, gatesByChannel[ch] > 0);
                for (size_t i = 0; i < voices.size(); ++i)
                    if (step(bank, i, index)) trigger(i, velocity, owners);
            }
        }
        else { lastStep.reset(); visible = -1; }
        float first = 0, second = 0;
        constexpr std::array panning {0.0f, 0.0f, 0.13f, -0.17f, -0.27f, 0.0f, 0.27f, 0.18f, -0.21f, -0.18f, 0.24f};
        for (size_t i = 0; i < voices.size(); ++i)
        {
            const auto signal = renderVoice(i, period) * gains[i];
            first += signal * (1 - std::max(0.0f, panning[i]));
            second += signal * (1 + std::min(0.0f, panning[i]));
        }
        outputLevel += smoothing * (gain - outputLevel);
        left[frame] = std::clamp(first * outputLevel, -1.0f, 1.0f);
        const auto other = std::clamp(second * outputLevel, -1.0f, 1.0f);
        if (right) right[frame] = other;
        else left[frame] = .5f * (left[frame] + other);
        if (audition || playing) quarter += increment;
    }
    // Keep the fallback beat and lastStep on the same unwrapped clock.
    previewQuarter = quarter;
    position.store(visible, std::memory_order_relaxed);
}

namespace
{
constexpr int cellWidth = 50, cellGroupGap = 8, laneHeight = 27, voiceWidth = 130, stepHeaderHeight = 16;
constexpr std::array stepColours {0xffed8280u, 0xffeeaa6cu, 0xffeac76eu, 0xff76c2cdu};

class StepKey final : public juce::TextButton
{
public:
    void setCursor(bool value)
    {
        if (value != cursor) { cursor = value; repaint(); }
    }
    juce::Colour marker;

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        const auto frame = getLocalBounds().toFloat().reduced(0.65f);
        const auto lit = getToggleState();
        const auto colour = lit ? marker : juce::Colour(0xff303b4a);
        const auto top = colour.brighter(down ? 0.03f : hover ? 0.33f : 0.18f);
        g.setGradientFill(juce::ColourGradient(top, frame.getX(), frame.getY(),
            colour.darker(lit ? 0.42f : 0.34f), frame.getX(), frame.getBottom(), false));
        g.fillRoundedRectangle(frame, 4);
        g.setColour(cursor || hasKeyboardFocus(false) ? juce::Colour(0xffd5eff8) : juce::Colour(0xff586578));
        g.drawRoundedRectangle(frame, 4, cursor ? 1.45f : 0.75f);
        const auto indicator = juce::Rectangle<float>(11, 3).withCentre(frame.getCentre());
        g.setColour(lit ? marker.brighter(0.45f) : juce::Colour(0xff1d2633));
        g.fillRoundedRectangle(indicator, 1.5f);
    }

private:
    bool cursor = false;
};

class PulseGridView final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PulseGridView(PulseGrid& processor) : AudioProcessorEditor(processor), instrument(processor)
    {
        addAndMakeVisible(page);
        page.usePluginHeader();
        page.addHeaderAction(std::make_unique<FactoryPresetMenu>(grooves, [this](size_t index) {
            instrument.loadFactoryPattern(index);
            selectBank(0);
        }));
        for (auto* block : {&transport, &voice, &sequence}) page.addAndMakeVisible(*block);
        configureAction(run, transport, "Run", "Audition the pattern with the project stopped.", "pulse-grid-run");
        run.setToggleable(true);
        run.icon = [](juce::Graphics& g, int running) {
            if (running)
            {
                g.fillRoundedRectangle(-7.f, -7.f, 14.f, 14.f, 1.f);
                return;
            }
            juce::Path triangle;
            triangle.addTriangle(-6.f, -9.f, 9.f, 0.f, -6.f, 9.f);
            g.fillPath(triangle);
        };
        configureAction(editA, sequence, "Edit pattern A.", "Edit pattern A.", "pulse-grid-edit-a");
        configureAction(editB, sequence, "Edit pattern B.", "Edit pattern B.", "pulse-grid-edit-b");
        editB.choice = 1;
        for (auto* bank : {&editA, &editB})
        {
            bank->setToggleable(true);
            bank->icon = [](juce::Graphics& g, int current) {
                for (int index = 0; index < 2; ++index)
                {
                    const juce::Rectangle<float> pattern(-10.f + 11.f * index, -6.f, 9.f, 12.f);
                    g.drawRoundedRectangle(pattern, 1.5f, 1.3f);
                    if (index == current)
                        for (float y : {-3.f, 0.f, 3.f}) g.drawLine(pattern.getX() + 2.f, y, pattern.getRight() - 2.f, y, 1.f);
                }
            };
        }
        for (size_t i = 0; i < bankCaptions.size(); ++i)
        {
            auto& caption = bankCaptions[i];
            caption.setText(i == 0 ? "A" : "B", juce::dontSendNotification);
            caption.setBorderSize({});
            caption.setFont(juce::FontOptions(12.f, juce::Font::bold));
            caption.setColour(juce::Label::textColourId, secondary);
            caption.setJustificationType(juce::Justification::centred);
            caption.setInterceptsMouseClicks(false, false);
            sequence.addAndMakeVisible(caption);
        }
        configureAction(clear, sequence, "Clear pattern", "Clear the pattern currently shown.", "pulse-grid-clear-pattern");
        instrumentPanel::useFooterIcon(clear, instrumentPanel::FooterAction::clear);
        run.onClick = [this] { instrument.setRunning(!instrument.isRunning()); refresh(); };
        editA.onClick = [this] { selectBank(0); };
        editB.onClick = [this] { selectBank(1); };
        clear.onClick = [this] {
            const auto bank = editBank;
            juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, tr("Clear pattern"),
                tr("Remove all steps from this pattern?"), tr("Clear"), tr("Cancel"), this,
                juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<PulseGridView>(this), bank](int answer) {
                    if (safe && answer == 1) { safe->instrument.clearPattern(bank); safe->refresh(); }
                }));
        };
        order.bind(*instrument.patternOrder, instrument.patternOrder->choices, tr("Pattern playback"));
        order.setValueHint(tr("Play A, B, or alternate the two patterns."));
        transport.addAndMakeVisible(order);
        SettingsPanel::styleLabel(orderLabel, "Pattern playback");
        transport.addAndMakeVisible(orderLabel);

        constexpr std::array captions {"Tempo", "Swing", "Output trim", "Level", "Tone", "Decay"};
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            auto& owner = i < 3 ? transport : voice;
            auto& dial = knobs[i];
            dial.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            dial.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            dial.setPopupDisplayEnabled(true, true, nullptr);
            dial.setScrollWheelEnabled(false);
            dial.setLookAndFeel(&knobLook);
            owner.addAndMakeVisible(dial);
            SettingsPanel::styleLabel(labels[i], captions[i]);
            labels[i].setJustificationType(juce::Justification::centred);
            owner.addAndMakeVisible(labels[i]);
            setUiTooltip(dial, i == 0 ? "Audition tempo" : captions[i]);
        }
        link(0, *instrument.tempo);
        link(1, *instrument.swing);
        link(2, *instrument.trim);
        voice.addAndMakeVisible(voiceName);
        voiceName.setColour(juce::Label::textColourId, text);
        voiceName.setFont(juce::FontOptions(16.0f, juce::Font::bold));
        voice.addAndMakeVisible(noteName);
        noteName.setColour(juce::Label::textColourId, secondary);

        for (size_t lane = 0; lane < PulseGrid::lanes; ++lane)
        {
            const auto caption = lane == PulseGrid::accentLane ? "Accent" : PulseGrid::voices[lane];
            if (lane < PulseGrid::voices.size())
            {
                configure(pads[lane], sequence, caption, "Select and audition this drum voice.");
                pads[lane].onClick = [this, lane] { selectVoice(lane); instrument.audition(lane); };
            }
            for (int step = 0; step < PulseGrid::steps; ++step)
            {
                auto& key = keys[lane][step];
                key.marker = juce::Colour(stepColours[step / 4]);
                const auto description = trf("{0} step {1}", {tr(caption), juce::String(step + 1)});
                key.setTitle(description);
                key.setTooltip(description);
                key.setClickingTogglesState(true);
                key.onClick = [this, lane, step, &key] { instrument.setStep(editBank, lane, step, key.getToggleState()); };
                sequence.addAndMakeVisible(key);
            }
        }
        SettingsPanel::styleLabel(accent, "Accent");
        sequence.addAndMakeVisible(accent);
        for (int step = 0; step < PulseGrid::steps; ++step)
        {
            auto& label = stepNumbers[step];
            label.setText(juce::String(step + 1), juce::dontSendNotification);
            label.setJustificationType(juce::Justification::centred);
            label.setColour(juce::Label::textColourId, juce::Colour(stepColours[step / 4]));
            sequence.addAndMakeVisible(label);
        }
        page.layout = [this](auto bounds) {
            auto rack = bounds.removeFromTop(124);
            transport.setBounds(rack.removeFromLeft(565));
            rack.removeFromLeft(SettingsPanel::padding);
            voice.setBounds(rack);
            bounds.removeFromTop(SettingsPanel::padding);
            sequence.setBounds(bounds);
            layoutRack();
            layoutGrid();
        };
        selectVoice(0);
        selectBank(0);
        setSize(1006, 630);
        startTimerHz(30);
    }

    ~PulseGridView() override
    {
        instrument.setRunning(false);
        for (auto& knob : knobs) knob.setLookAndFeel(nullptr);
    }

    void resized() override { page.setBounds(getLocalBounds()); }
    void paint(juce::Graphics& g) override { g.fillAll(panel); }

private:
    static void configure(juce::TextButton& button, juce::Component& parent, const char* label, const char* tooltip)
    {
        setUiCaption(button, label);
        setUiTooltip(button, tooltip);
        styleButton(button);
        parent.addAndMakeVisible(button);
    }

    static void configureAction(instrumentPanel::SwitchButton& button, juce::Component& parent,
                                const char* title, const char* tooltip, const char* id)
    {
        setUiTitle(button, title);
        setUiTooltip(button, tooltip);
        button.setComponentID(id);
        button.setWantsKeyboardFocus(true);
        parent.addAndMakeVisible(button);
    }

    void link(size_t index, juce::RangedAudioParameter& parameter)
    {
        links[index].reset();
        links[index] = std::make_unique<juce::SliderParameterAttachment>(parameter, knobs[index], nullptr);
    }

    void selectVoice(size_t index)
    {
        const auto& settings = instrument.controls(index);
        link(3, *settings.level);
        link(4, *settings.tone);
        link(5, *settings.decay);
        voiceName.setText(tr(PulseGrid::voices[index]), juce::dontSendNotification);
        noteName.setText("MIDI  " + juce::String(PulseGrid::notes[index]), juce::dontSendNotification);
        for (size_t i = 0; i < pads.size(); ++i) pads[i].setToggleState(i == index, juce::dontSendNotification);
    }

    void selectBank(int index)
    {
        editBank = index;
        editA.setToggleState(index == 0, juce::dontSendNotification);
        editB.setToggleState(index == 1, juce::dontSendNotification);
        refresh();
    }

    void refresh()
    {
        const auto current = instrument.playingStep();
        const auto running = instrument.isRunning();
        run.choice = running ? 1 : 0;
        run.setToggleState(running, juce::dontSendNotification);
        for (size_t lane = 0; lane < keys.size(); ++lane)
            for (int step = 0; step < PulseGrid::steps; ++step)
            {
                auto& key = keys[lane][step];
                key.setCursor(current == editBank * PulseGrid::steps + step);
                key.setToggleState(instrument.step(editBank, lane, step), juce::dontSendNotification);
            }
    }

    void timerCallback() override { if (isShowing()) refresh(); }

    void layoutRack()
    {
        auto setup = transport.contentBounds();
        auto commands = setup.removeFromLeft(234);
        constexpr auto actionSize = reverbLab::selectorSize;
        run.setBounds(commands.removeFromLeft(actionSize).removeFromTop(actionSize));
        commands.removeFromLeft(SettingsPanel::padding);
        auto playback = commands.removeFromLeft(142);
        order.setBounds(playback.removeFromTop(actionSize));
        orderLabel.setBounds(playback.removeFromTop(18));
        auto selection = voice.contentBounds();
        auto names = selection.removeFromLeft(128);
        voiceName.setBounds(names.removeFromTop(34));
        noteName.setBounds(names.removeFromTop(22));
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            auto& space = i < 3 ? setup : selection;
            auto column = space.removeFromLeft(72);
            SettingsPanel::layoutKnob(column, knobs[i], labels[i], 18);
        }
    }

    void layoutGrid()
    {
        auto space = sequence.contentBounds();
        constexpr auto actionSize = reverbLab::selectorSize;
        auto tools = space.removeFromTop(actionSize);
        editA.setBounds(tools.removeFromLeft(actionSize));
        tools.removeFromLeft(SettingsPanel::padding);
        editB.setBounds(tools.removeFromLeft(actionSize));
        clear.setBounds(tools.removeFromRight(actionSize));
        const auto cellX = [&](int step) { return space.getX() + voiceWidth + step * cellWidth + (step / 4) * cellGroupGap; };
        auto header = space.removeFromTop(stepHeaderHeight);
        bankCaptions[0].setBounds(editA.getX(), header.getY(), actionSize, header.getHeight());
        bankCaptions[1].setBounds(editB.getX(), header.getY(), actionSize, header.getHeight());
        for (int step = 0; step < PulseGrid::steps; ++step)
            stepNumbers[step].setBounds(cellX(step), header.getY(), cellWidth - 4, header.getHeight());
        for (size_t lane = 0; lane < keys.size(); ++lane)
        {
            const auto row = space.removeFromTop(laneHeight);
            auto& label = lane == PulseGrid::accentLane ? static_cast<juce::Component&>(accent) : pads[lane];
            label.setBounds(row.getX(), row.getY(), voiceWidth - SettingsPanel::padding, laneHeight - 3);
            for (int step = 0; step < PulseGrid::steps; ++step)
                keys[lane][step].setBounds(cellX(step), row.getY(), cellWidth - 4, laneHeight - 3);
        }
    }

    PulseGrid& instrument;
    SettingsPage page {PulseGrid::name, "Program and play eleven synthesized drum voices.", TrackBadge::drumMachine, 5};
    SettingsPanel transport {"Transport"}, voice {"Voice controls"}, sequence {"Step sequencer"};
    FaderLook knobLook {FaderLook::RotaryScale::valueArc};
    instrumentPanel::SwitchButton run, editA, editB, clear;
    std::array<juce::Label, 2> bankCaptions;
    PluginValueButton order;
    juce::Label orderLabel, voiceName, noteName, accent;
    std::array<juce::Slider, 6> knobs;
    std::array<juce::Label, 6> labels;
    std::array<juce::TextButton, PulseGrid::voices.size()> pads;
    std::array<juce::Label, PulseGrid::steps> stepNumbers;
    std::array<std::array<StepKey, PulseGrid::steps>, PulseGrid::lanes> keys;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 6> links;
    juce::TooltipWindow tooltips {this, 550};
    int editBank = 0;
};
}

juce::AudioProcessorEditor* PulseGrid::createEditor() { return new PulseGridView(*this); }
}
