#pragma once

#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/TimingIcons.h"
#include "../../Shared/Ui/ReverbEditor.h"

namespace studio
{
class EchoChamber : public ParameterEffect
{
public:
    static constexpr auto id = "udaw.echo-chamber";
    static juce::PluginDescription description() { return describe(id, "Echo Chamber", 340); }
    void fillInPluginDescription(juce::PluginDescription& info) const override { info = description(); }
    const juce::String getName() const override { return tr("Echo Chamber"); }
    double getTailLengthSeconds() const override { return 12; }
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        const auto input = layout.getMainInputChannelSet();
        const auto output = layout.getMainOutputChannelSet();
        return (input == juce::AudioChannelSet::mono() &&
                (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo())) ||
               (input == juce::AudioChannelSet::stereo() && output == input);
    }

    EchoChamber()
    {
        timing = options("timing", "Reflection timing", {"Free", "Beat grid"}, 1);
        motion = options("motion", "Room motion", {"Still", "Orbit", "Frozen"});
        speed = options("speed", "Orbit period", {"1 beat", "2 beats", "4 beats", "8 beats"}, 2);
        feedback = amount("feedback", "Feedback", 0, 68, 1, 26, "%");
        mix = amount("mix", "Reflection mix", 0, 100, 1, 36, "%");
        constexpr std::array starts {-0.84f, 0.9f, -2.2f, 2.53f};
        constexpr std::array distances {0.27f, 0.43f, 0.60f, 0.77f};
        constexpr std::array heights {0.66f, 0.47f, 0.32f, 0.79f};
        for (size_t i = 0; i < taps.size(); ++i)
        {
            const auto number = juce::String(static_cast<int>(i + 1));
            const auto prefix = "Reflection " + number;
            auto& tap = taps[i];
            tap.azimuth = amount("azimuth" + number, prefix + " direction", -180, 180, 0.25f,
                                 juce::radiansToDegrees(starts[i]), "Â°");
            tap.radius = amount("radius" + number, prefix + " distance", 0.08f, 1, 0.001f, distances[i], "");
            tap.height = amount("height" + number, prefix + " height", 0, 1, 0.001f, heights[i], "");
        }
        dry = amount("dry", "Direct signal", 0, 100, 1, 100, "%");
        width = amount("width", "Stereo width", 0, 100, 1, 100, "%");
    }

    void toggleFreeze()
    {
        const auto frozen = motion->getIndex() == 2;
        motion->beginChangeGesture();
        motion->setValueNotifyingHost(motion->convertTo0to1(frozen ? 1.0f : 2.0f));
        motion->endChangeGesture();
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        for (auto& channel : history)
            channel.assign(static_cast<size_t>(std::ceil(rate * 3.2)) + 2, 0);
        coordinateSmoothing = static_cast<float>(1 - std::exp(-1.0 / (0.028 * rate)));
        reset();
    }

    void reset() override
    {
        head = written = 0;
        framesSincePulse = std::numeric_limits<int>::max();
        envelope = 0;
        directLevel.reset(rate, 0.02);
        spread.reset(rate, 0.02);
        directLevel.setCurrentAndTargetValue(dry->get() * 0.01f);
        spread.setCurrentAndTargetValue(width->get() * 0.01f);
        wasPreviewing = false;
        for (auto& tap : taps)
        {
            tap.delay = 0;
            tap.filtered = 0;
            tap.glow.store(0, std::memory_order_relaxed);
            tap.flight.store(-1, std::memory_order_relaxed);
        }
    }

    void getStateInformation(juce::MemoryBlock& result) override
    {
        juce::MemoryOutputStream stream(result, false);
        stream.writeInt(2);
        writeParameters(stream);
        stream.writeFloat(motion->getIndex() == 2 ? orbitPhase.load(std::memory_order_relaxed) : 0.0f);
    }

    void setStateInformation(const void* data, int size) override
    {
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        const auto version = stream.readInt();
        const auto count = getParameters().size() - (version == 1 ? 2 : 0);
        if ((version != 1 && version != 2) ||
            stream.getNumBytesRemaining() != static_cast<int64_t>(count + 1) * sizeof(float)) return;
        for (int i = 0; i < getParameters().size(); ++i)
        {
            auto* parameter = getParameters()[i];
            const auto value = i < count ? stream.readFloat() : parameter->getDefaultValue();
            if (std::isfinite(value)) parameter->setValueNotifyingHost(std::clamp(value, 0.0f, 1.0f));
        }
        const auto phase = stream.readFloat();
        orbitPhase.store(std::isfinite(phase) ? std::clamp(phase, 0.0f, tau) : 0.0f, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        if (history.front().empty() || audio.getNumChannels() == 0) return;
        const auto mask = isNonRealtime() ? 0u : editMask.load(std::memory_order_acquire);
        std::array<float, 19> snapshot {};
        EffectControlValues controls;
        if (mask != 0)
        {
            for (auto* base : getParameters())
            {
                auto& parameter = static_cast<juce::RangedAudioParameter&>(*base);
                snapshot[static_cast<size_t>(parameter.getParameterIndex())] = editValue(parameter, mask);
            }
            controls.values = snapshot.data();
        }
        directLevel.setTargetValue(controls.get(dry) * 0.01f);
        spread.setTargetValue(controls.get(width) * 0.01f);
        constexpr std::array weights {0.36f, 0.30f, 0.24f, 0.20f};
        constexpr std::array periods {1, 2, 4, 8};
        const auto tempo = bpm();
        const auto moving = controls.get(motion);
        const auto phaseStep = moving == 1 ? static_cast<float>(tau * tempo / (60 * rate * periods[static_cast<size_t>(controls.get(speed))])) : 0.0f;
        const auto wet = controls.get(mix) * 0.01f;
        const auto regeneration = controls.get(feedback) * 0.01f;
        const auto synced = controls.get(timing) != 0;
        const auto size = static_cast<int>(history.front().size());
        std::array<float, 4> delays {}, opening {}, directions {}, radii {}, peaks {};
        for (size_t i = 0; i < taps.size(); ++i)
        {
            auto& tap = taps[i];
            const auto distance = controls.get(tap.radius);
            radii[i] = distance;
            const auto seconds = synced ? (1 + std::round(15.0f * distance)) * 60.0 / (16 * tempo)
                                        : 0.025 + 1.2 * distance * distance;
            delays[i] = static_cast<float>(std::min<double>(size - 2, rate * seconds));
            if (tap.delay == 0) tap.delay = delays[i];
            const auto air = std::lerp(350.0f, 14500.0f, std::pow(controls.get(tap.height), 1.7f));
            opening[i] = static_cast<float>(1 - std::exp(-tau * std::min(air, static_cast<float>(rate * 0.43)) / rate));
            directions[i] = juce::degreesToRadians(controls.get(tap.azimuth));
        }
        const bool preview = mask != 0;
        auto phase = moving == 0 ? 0.0f : preview && wasPreviewing ? auditionPhase.load(std::memory_order_relaxed)
                                                                    : orbitPhase.load(std::memory_order_relaxed);
        wasPreviewing = preview;
        const auto pulseRelease = static_cast<float>(std::exp(-1.0 / (0.014 * rate)));
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
        const auto stereoInput = right != nullptr && getTotalNumInputChannels() > 1;
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            const auto sourceLeft = left[frame];
            const auto sourceRight = stereoInput ? right[frame] : sourceLeft;
            const auto dryLevel = std::max(std::abs(sourceLeft), std::abs(sourceRight));
            const auto stereoWidth = spread.getNextValue();
            const auto direct = directLevel.getNextValue();
            const auto before = envelope;
            envelope = std::max(dryLevel, envelope * pulseRelease);
            if (framesSincePulse < size) ++framesSincePulse;
            if (envelope > 0.025f && envelope > 2.0f * before && framesSincePulse > rate * 0.075)
                framesSincePulse = 0;
            float sceneLeft = 0, sceneRight = 0, feedbackSum = 0;
            for (size_t i = 0; i < taps.size(); ++i)
            {
                auto& tap = taps[i];
                tap.delay += coordinateSmoothing * (delays[i] - tap.delay);
                const auto count = static_cast<int>(tap.delay);
                const auto index = (head + size - count) % size;
                // The two reflection pairs start on opposite sides of the room.
                const auto& channel = history[i % history.size()];
                const auto value = count <= written
                    ? std::lerp(channel[static_cast<size_t>(index)],
                        count < written ? channel[static_cast<size_t>((index + size - 1) % size)] : 0.0f, tap.delay - count)
                    : 0.0f;
                tap.filtered += opening[i] * (value - tap.filtered);
                const auto pan = radii[i] * std::sin(directions[i] + phase) * stereoWidth;
                const auto reflection = tap.filtered * weights[i];
                sceneLeft += reflection * std::sqrt(0.5f * (1 - pan));
                sceneRight += reflection * std::sqrt(0.5f * (1 + pan));
                feedbackSum += reflection;
                peaks[i] = std::max(peaks[i], std::abs(reflection));
            }
            history[0][static_cast<size_t>(head)] = sourceLeft + regeneration * feedbackSum;
            history[1][static_cast<size_t>(head)] = sourceRight + regeneration * feedbackSum;
            head = (head + 1) % size;
            written = std::min(size, written + 1);
            left[frame] = sourceLeft * direct + wet * (right ? sceneLeft : (sceneLeft + sceneRight) * 0.5f);
            if (right) right[frame] = sourceRight * direct + wet * sceneRight;
            phase += phaseStep;
            if (phase >= tau) phase -= tau;
        }
        if (preview) auditionPhase = phase;
        else orbitPhase.store(phase, std::memory_order_relaxed);
        for (size_t i = 0; i < taps.size(); ++i)
        {
            auto& tap = taps[i];
            tap.glow.store(peaks[i], std::memory_order_relaxed);
            tap.flight.store(framesSincePulse <= tap.delay ? framesSincePulse / tap.delay : -1.0f, std::memory_order_relaxed);
        }
    }

private:
    // Timing, motion, orbit period, feedback, mix; four direction/distance/height triples; dry, width.
    static constexpr std::array groups {"Short rooms", "Tempo echoes", "Moving spaces"};
    static constexpr std::array factory {
        FactoryEffectPreset<19>{"Hallway Slap", 0,
            {0, 0, 2, 10, 26, -38, .16f, .58f, 47, .23f, .50f, -108, .29f, .38f, 115, .34f, .28f, 100, 73}},
        FactoryEffectPreset<19>{"Warm Back Wall", 0,
            {0, 0, 2, 17, 23, -23, .21f, .36f, 27, .33f, .29f, -92, .39f, .25f, 96, .51f, .20f, 100, 55}},
        FactoryEffectPreset<19>{"Empty Loading Bay", 0,
            {0, 0, 2, 30, 39, -58, .42f, .74f, 65, .58f, .56f, -135, .73f, .41f, 150, .91f, .27f, 94, 92}},
        FactoryEffectPreset<19>{"Side Street Doubles", 1,
            {1, 0, 2, 18, 42, -76, .20f, .77f, 75, .33f, .65f, -111, .46f, .45f, 123, .60f, .29f, 100, 100}},
        FactoryEffectPreset<19>{"Long Beat Mirrors", 1,
            {1, 0, 2, 37, 51, -80, .33f, .70f, 75, .47f, .57f, -112, .73f, .47f, 107, .99f, .35f, 95, 100}},
        FactoryEffectPreset<19>{"Clockwork Orbit", 2,
            {1, 1, 1, 24, 36, -46, .27f, .84f, 69, .38f, .64f, -127, .56f, .48f, 137, .71f, .32f, 100, 85}},
        FactoryEffectPreset<19>{"Slow Copper Drift", 2,
            {0, 1, 3, 29, 44, -33, .31f, .52f, 65, .47f, .43f, -143, .59f, .32f, 154, .83f, .22f, 93, 100}},
        FactoryEffectPreset<19>{"Orbit After Dark", 2,
            {1, 1, 2, 38, 55, -88, .47f, .43f, 41, .56f, .35f, -116, .72f, .25f, 151, .86f, .18f, 89, 96}},
        FactoryEffectPreset<19>{"Lateral Flutter", 1,
            {1, 0, 2, 29, 43, -86, .12f, .70f, 89, .28f, .54f, -91, .51f, .46f, 103, .78f, .34f, 98, 91}},
        FactoryEffectPreset<19>{"Wide Slow Orbit", 2,
            {0, 1, 3, 34, 51, -72, .22f, .85f, 57, .38f, .65f, -141, .67f, .46f, 163, .97f, .28f, 90, 100}}
    };
    float editValue(const juce::RangedAudioParameter& parameter, unsigned mask) const
    {
        const auto index = parameter.getParameterIndex();
        if ((mask & (1u << index)) != 0) return pending[static_cast<size_t>(index)].load(std::memory_order_relaxed);
        return parameter.convertFrom0to1(parameter.getValue());
    }

    float editValue(const juce::RangedAudioParameter& parameter) const
    {
        return editValue(parameter, editMask.load(std::memory_order_acquire));
    }

    void edit(juce::RangedAudioParameter& parameter, float value)
    {
        const auto index = parameter.getParameterIndex();
        const auto normalized = parameter.convertTo0to1(value);
        if (normalized == parameter.getValue())
            editMask.fetch_and(~(1u << index), std::memory_order_release);
        else
        {
            pending[static_cast<size_t>(index)].store(parameter.convertFrom0to1(normalized), std::memory_order_relaxed);
            editMask.fetch_or(1u << index, std::memory_order_release);
        }
    }

    void applyEdits()
    {
        const auto mask = editMask.load();
        for (auto* base : getParameters())
        {
            auto& parameter = static_cast<juce::RangedAudioParameter&>(*base);
            if ((mask & (1u << parameter.getParameterIndex())) == 0) continue;
            juce::ParameterAttachment attachment(parameter, [](float) {});
            attachment.setValueAsCompleteGesture(editValue(parameter, mask));
        }
        if (mask != 0 && motion->getIndex() == 2) orbitPhase.store(auditionPhase.load());
        editMask.store(0);
    }

    std::atomic<unsigned> editMask {0};
    std::array<std::atomic<float>, 19> pending {};
    std::atomic<float> auditionPhase {0};
    bool wasPreviewing = false;
    bool presetPanelOpen = false;
    class Editor;
    class Room;
    static constexpr float tau = juce::MathConstants<float>::twoPi;
    struct Tap
    {
        juce::AudioParameterFloat *azimuth = nullptr, *radius = nullptr, *height = nullptr;
        std::atomic<float> glow {0}, flight {-1};
        float delay = 0, filtered = 0;
    };

    double bpm() const
    {
        if (const auto* playhead = getPlayHead())
            if (const auto position = playhead->getPosition())
                return std::clamp(position->getBpm().orFallback(120.0), 20.0, 400.0);
        return 120;
    }

    juce::AudioParameterChoice *timing, *motion, *speed;
    juce::AudioParameterFloat *feedback, *mix, *dry, *width;
    std::array<Tap, 4> taps;
    std::array<std::vector<float>, 2> history;
    std::atomic<float> orbitPhase {0};
    juce::SmoothedValue<float> directLevel, spread;
    double rate = 48000;
    int head = 0, written = 0, framesSincePulse = 0;
    float envelope = 0, coordinateSmoothing = 0;
};

class EchoChamber::Room final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
    using Point = juce::Point<float>;
    static constexpr std::array<juce::uint32, 4> colours {0xffbae9c7, 0xffe4a054, 0xff88ced0, 0xffd9d9a6};

public:
    explicit Room(EchoChamber& owner) : effect(owner)
    {
        setTitle(tr("Echo Chamber room"));
        setComponentID("echo-chamber-room");
        setTooltip(tr("Drag a reflection to move it. Shift-drag vertically to change its brightness."));
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        startTimerHz(30);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        dragging = false;
        const auto camera = scene();
        float nearest = 28.0f;
        for (size_t i = 0; i < effect.taps.size(); ++i)
        {
            const auto distance = event.position.getDistanceFrom(point(camera, i));
            if (distance < nearest) { selected = static_cast<int>(i); nearest = distance; }
        }
        if (nearest == 28.0f || !event.mods.isLeftButtonDown()) return;
        grabKeyboardFocus();
        auto& tap = effect.taps[static_cast<size_t>(selected)];
        verticalDrag = event.mods.isShiftDown();
        down = event.position;
        initial = point(camera, static_cast<size_t>(selected));
        initialHeight = effect.editValue(*tap.height);
        dragging = true;
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!dragging) return;
        auto& tap = effect.taps[static_cast<size_t>(selected)];
        const auto camera = scene();
        const auto delta = event.position - down;
        if (verticalDrag)
        {
            effect.edit(*tap.height, std::clamp(initialHeight - delta.y / camera.lift, 0.0f, 1.0f));
            return;
        }
        const auto destination = initial + delta - camera.origin;
        const auto z = (destination.y + initialHeight * camera.lift) / camera.depth;
        const auto x = (destination.x - z * camera.skew) / camera.width;
        const auto angle = std::atan2(x, z) - phase();
        effect.edit(*tap.azimuth, juce::radiansToDegrees(std::remainder(angle, tau)));
        effect.edit(*tap.radius, std::clamp(std::hypot(x, z), 0.08f, 1.0f));
    }

    void mouseUp(const juce::MouseEvent&) override { dragging = false; }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto code = key.getKeyCode();
        if (code >= '1' && code <= '4')
        {
            selected = code - '1';
            repaint();
            return true;
        }
        auto& tap = effect.taps[static_cast<size_t>(selected)];
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
        {
            effect.edit(*tap.azimuth, std::remainder(effect.editValue(*tap.azimuth) + (code == juce::KeyPress::leftKey ? -5 : 5), 360.0f));
            return true;
        }
        if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
        {
            const auto direction = code == juce::KeyPress::upKey ? 1.0f : -1.0f;
            auto& parameter = key.getModifiers().isShiftDown() ? *tap.height : *tap.radius;
            effect.edit(parameter, std::clamp(effect.editValue(parameter) + 0.05f * direction, parameter.range.start, parameter.range.end));
            return true;
        }
        return false;
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        reverbLab::screen(g,bounds);
        const auto camera = scene();
        const auto source = camera.project(0, 0, 0.15f);
        const auto line = [&](Point a, Point b, float width = 1.0f) { g.drawLine({a, b}, width); };
        const auto plane = [&](Point a, Point b, Point c, Point d, juce::Colour fill) {
            juce::Path surface;
            surface.startNewSubPath(a);
            surface.lineTo(b);
            surface.lineTo(c);
            surface.lineTo(d);
            surface.closeSubPath();
            g.setColour(fill);
            g.fillPath(surface);
        };
        plane(camera.project(-1, -1), camera.project(1, -1), camera.project(1, 1), camera.project(-1, 1),
              juce::Colour(0xff192d25));
        plane(camera.project(-1, -1), camera.project(1, -1), camera.project(1, -1, 1), camera.project(-1, -1, 1),
              juce::Colour(0xff1d3027));
        plane(camera.project(-1, -1), camera.project(-1, 1), camera.project(-1, 1, 1), camera.project(-1, -1, 1),
              juce::Colour(0xff15251e));
        g.setColour(reverbLab::mint.withAlpha(0.25f));
        for (int i = -6; i <= 6; ++i)
        {
            const auto q = i / 6.0f;
            line(camera.project(q, -1), camera.project(q, 1), 0.65f);
            line(camera.project(-1, q), camera.project(1, q), 0.65f);
            line(camera.project(q, -1), camera.project(q, -1, 1), 0.7f);
        }
        for (int i = 0; i <= 4; ++i)
        {
            line(camera.project(-1, -1, i * 0.25f), camera.project(1, -1, i * 0.25f), 0.7f);
            line(camera.project(-1, -1, i * 0.25f), camera.project(-1, 1, i * 0.25f), 0.7f);
        }
        for (size_t i = 0; i < effect.taps.size(); ++i)
        {
            const auto tint = juce::Colour(colours[i]);
            const auto& tap = effect.taps[i];
            const auto target = point(camera, i);
            const auto brightness = effect.editValue(*tap.height);
            flash[i] = std::max(flash[i] * 0.85f, std::clamp(tap.glow.load(std::memory_order_relaxed) * 13, 0.0f, 1.0f));

            const auto floor = target + Point(0, camera.lift * brightness);
            g.setColour(tint.withAlpha(0.36f));
            line(floor, target);
            g.drawEllipse(juce::Rectangle<float>(12, 6).withCentre(floor), 1.f);
            g.setColour(tint.withAlpha(0.48f));
            line(source, target, 1.25f);
            const auto progress = tap.flight.load(std::memory_order_relaxed);
            if (progress >= 0)
            {
                const auto pulse = source + (target - source) * progress;
                g.setColour(tint.withAlpha(0.26f));
                g.fillEllipse(juce::Rectangle<float>(22, 22).withCentre(pulse));
                g.setColour(tint.brighter(0.5f));
                g.fillEllipse(juce::Rectangle<float>(8, 8).withCentre(pulse));
            }
            g.setGradientFill(juce::ColourGradient(tint.withAlpha(0.46f), target, tint.withAlpha(0.0f), target + Point(32, 0), true));
            const auto glow = 22.f + 24.f * brightness + 25.f * flash[i];
            g.fillEllipse(juce::Rectangle<float>(glow, glow).withCentre(target));
            g.setColour(juce::Colour(0xff0e241a));
            g.fillEllipse(juce::Rectangle<float>(22, 22).withCentre(target));
            g.setColour(tint);
            g.drawEllipse(juce::Rectangle<float>(22, 22).withCentre(target), static_cast<int>(i) == selected ? 2.4f : 1.25f);
            g.setFont(juce::FontOptions(12, juce::Font::bold));
            g.drawText(juce::String(i + 1), juce::Rectangle<float>(20, 20).withCentre(target), juce::Justification::centred, false);
        }
        g.setColour(juce::Colour(0xffdcefff));
        g.fillEllipse(juce::Rectangle<float>(8, 8).withCentre(source));
        g.setFont(juce::FontOptions(12, juce::Font::bold));
        g.drawText(tr("Source"), juce::Rectangle<float>(80, 20).withCentre(source + Point(0, 15)), juce::Justification::centred, false);
        g.setColour(juce::Colour(0xffa5bdad));
        g.setFont(juce::FontOptions(12));
        g.drawText(tr("Drag to place. Shift-drag for brightness."), bounds.reduced(22, 12), juce::Justification::bottomLeft, false);
    }

private:
    struct Camera
    {
        Point origin;
        float width, depth, lift, skew;
        Point project(float x, float z, float y = 0) const { return origin + Point(x * width + z * skew, z * depth - y * lift); }
    };
    Camera scene() const { return {{getWidth() * 0.5f, getHeight() * 0.66f}, getWidth() * 0.38f, getHeight() * 0.22f,
                                   getHeight() * 0.27f, getWidth() * 0.08f}; }
    float phase() const
    {
        if (effect.editValue(*effect.motion) == 0) return 0;
        return effect.editMask.load() ? effect.auditionPhase.load() : effect.orbitPhase.load();
    }

    Point point(const Camera& camera, size_t i) const
    {
        const auto& tap = effect.taps[i];
        const auto angle = juce::degreesToRadians(effect.editValue(*tap.azimuth)) + phase();
        const auto radius = effect.editValue(*tap.radius);
        return camera.project(std::sin(angle) * radius, std::cos(angle) * radius, effect.editValue(*tap.height));
    }

    void timerCallback() override { repaint(); }
    EchoChamber& effect;
    std::array<float, 4> flash {};
    bool dragging = false;
    Point down, initial;
    int selected = 0;
    float initialHeight = 0;
    bool verticalDrag = false;
};

class EchoChamber::Editor final : public ReverbEditor, private juce::Timer
{
    struct SwitchGroup final : public juce::Component
    {
        void resized() override
        {
            auto row = getLocalBounds().removeFromTop(reverbLab::selectorSize);
            for (auto* key : getChildren())
            {
                key->setBounds(row.removeFromLeft(reverbLab::selectorSize));
                row.removeFromLeft(SettingsPanel::padding);
            }
        }

        void paint(juce::Graphics& g) override
        {
            g.setColour(reverbLab::ink);
            g.setFont(juce::FontOptions(static_cast<float>(SpaceControls::selectorCaptionFontSize), juce::Font::bold));
            g.drawFittedText(getTitle(), getLocalBounds().withTrimmedTop(reverbLab::selectorSize),
                             juce::Justification::centred, 1);
        }
    };

    struct ChoiceButton final : public instrumentPanel::SwitchButton
    {
        ChoiceButton()
        {
            icon = [](juce::Graphics& g, int position) {
                drawChoice(g, groupFor(position), selectionFor(position));
            };
        }

        static int groupFor(int position) { return position < 2 ? 0 : position < 5 ? 1 : 2; }
        static int selectionFor(int position)
        {
            constexpr std::array offsets {0, 2, 5};
            return position - offsets[groupFor(position)];
        }

        static void drawChoice(juce::Graphics& g, int group, int choice)
        {
            if (group == 2)
                instrumentPanel::drawBeatCycleIcon(g, 2 << choice);
            else if (group == 0 && choice == 0)
            {
                juce::Path wave;
                wave.startNewSubPath(-10, 1);
                wave.cubicTo(-4, -14, 1, 14, 10, -1);
                g.strokePath(wave, juce::PathStrokeType(1.8f));
            }
            else if (group == 0)
            {
                for (int i : {-3, 3})
                {
                    g.drawLine(static_cast<float>(i), -8, static_cast<float>(i), 8, 1.5f);
                    g.drawLine(-8, static_cast<float>(i), 8, static_cast<float>(i), 1.5f);
                }
            }
            else if (choice == 0)
            {
                g.fillRoundedRectangle(-5, -6, 3, 12, 1);
                g.fillRoundedRectangle(2, -6, 3, 12, 1);
            }
            else if (choice == 1)
            {
                g.drawEllipse(-9, -5, 18, 10, 1.6f);
                g.fillEllipse(-1.7f, -1.7f, 3.4f, 3.4f);
                g.fillEllipse(4, -6, 4, 4);
            }
            else
            {
                for (int i = 0; i < 6; ++i)
                {
                    const auto angle = static_cast<float>(i) * juce::MathConstants<float>::pi / 3;
                    juce::Path branch;
                    branch.startNewSubPath(0, 0); branch.lineTo(0, -8);
                    branch.startNewSubPath(-2.5f, -5); branch.lineTo(0, -3); branch.lineTo(2.5f, -5);
                    g.strokePath(branch, juce::PathStrokeType(1.3f), juce::AffineTransform::rotation(angle));
                }
            }
        }
    };

public:
    explicit Editor(EchoChamber& processor)
        : ReverbEditor(processor, processor.presetPanelOpen), effect(processor), room(processor),
          choices {effect.timing, effect.motion, effect.speed}, amounts {effect.feedback, effect.mix, effect.dry, effect.width}
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(room);
        page.addAndMakeVisible(controls);
        controls.addAndMakeVisible(knobPlate);
        size_t index = 0;
        for (size_t group = 0; group < choices.size(); ++group)
        {
            auto& parameter = *choices[group];
            banks[group].setTitle(tr(parameter.getName(80)));
            knobPlate.addAndMakeVisible(banks[group]);
            for (int i = 0; i < parameter.choices.size(); ++i)
            {
                auto& button = buttons[index];
                button.choice = static_cast<int>(index++);
                styleButton(button);
                const auto title = tr(parameter.getName(80)) + ": " + tr(parameter.choices[i]);
                button.setTitle(title);
                button.setTooltip(title);
                button.setComponentID("echo-" + parameter.getParameterID() + "-" + juce::String(i));
                button.setWantsKeyboardFocus(true);
                button.setToggleable(true);
                button.onClick = [this, group, i] { effect.edit(*choices[group], static_cast<float>(i)); refresh(); };
                banks[group].addAndMakeVisible(button);
            }
        }
        for (size_t i = 0; i < amounts.size(); ++i)
        {
            juce::RangedAudioParameter& parameter = *amounts[i];
            auto& dial = dials[i];
            const auto name = parameter.getName(80);
            const auto range = parameter.getNormalisableRange();
            styleDial(dial, name);
            dial.setRange(range.start, range.end, range.interval);
            dial.setDoubleClickReturnValue(true, parameter.convertFrom0to1(parameter.getDefaultValue()));
            dial.setTextValueSuffix(" " + parameter.getLabel());
            dial.onValueChange = [this, i] { effect.edit(*amounts[i], static_cast<float>(dials[i].getValue())); refresh(); };
            SettingsPanel::styleLabel(labels[i], name);
            labels[i].setJustificationType(juce::Justification::centred);
            knobPlate.addAndMakeVisible(dial);
            knobPlate.addAndMakeVisible(labels[i]);
        }
        for (auto* button : {&cancel, &ok})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            button->setWantsKeyboardFocus(true);
            addAndMakeVisible(*button);
        }
        ok.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        instrumentPanel::useFooterIcon(cancel, instrumentPanel::FooterAction::cancel);
        instrumentPanel::useFooterIcon(ok, instrumentPanel::FooterAction::accept);
        ok.setComponentID("echo-edit-ok");
        cancel.setComponentID("echo-edit-cancel");
        ok.onClick = [this] { effect.applyEdits(); closeEditorWindow(); };
        cancel.onClick = [this] { effect.editMask.store(0); refresh(); closeEditorWindow(); };
        SoundPresetBrowser::Options options {"Echo Chamber presets", "Place four reflections in a room.",
                                             TrackBadge::effects, "effect-presets", {}, {}};
        for (const auto* group : groups) options.groups.push_back(tr(group));
        for (size_t i = 0; i < factory.size(); ++i)
            options.factory.push_back({tr(factory[i].name), options.groups[factory[i].group], {}, factory[i].group, i});
        addPresetPanel(page, std::move(options), "effect-factory-presets", "effect-presets-browser",
            [this](size_t preset) {
                for (auto* base : effect.getParameters())
                {
                    auto& parameter = static_cast<juce::RangedAudioParameter&>(*base);
                    effect.edit(parameter, factory[preset].values[static_cast<size_t>(parameter.getParameterIndex())]);
                }
                refresh();
            }, cancel.onClick, [this]() -> std::optional<size_t> {
                for (size_t i = 0; i < factory.size(); ++i)
                {
                    const auto& values = factory[i].values;
                    const auto matches = [&](const juce::AudioProcessorParameter* base) {
                        const auto& parameter = static_cast<const juce::RangedAudioParameter&>(*base);
                        const auto target = values[static_cast<size_t>(parameter.getParameterIndex())];
                        return std::abs(parameter.convertTo0to1(effect.editValue(parameter)) - parameter.convertTo0to1(target)) < 0.00001f;
                    };
                    if (std::all_of(effect.getParameters().begin(), effect.getParameters().end(), matches)) return i;
                }
                return std::nullopt;
            });
        page.layout = [this](juce::Rectangle<int> area) {
            constexpr int groupGap = SpaceControls::groupGap;
            auto row = layoutKnobPlate(area, room, controls, knobPlate, dials, labels, standardSpaceDialSize);
            int rowWidth = (static_cast<int>(banks.size()) - 1) * groupGap;
            for (const auto& bank : banks)
                rowWidth += reverbLab::selectorRowWidth(bank.getNumChildComponents());
            row = row.withSizeKeepingCentre(rowWidth, row.getHeight());
            for (auto& bank : banks)
            {
                bank.setBounds(row.removeFromLeft(reverbLab::selectorRowWidth(bank.getNumChildComponents())));
                row.removeFromLeft(groupGap);
            }
        };
        refresh();
        setSpaceEditorSize();
        startTimerHz(20);
    }

    ~Editor() override
    {
        effect.editMask.store(0);
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }

    void resized() override
    {
        layoutSpaceFooter(page, cancel, ok);
    }


private:
    void timerCallback() override { refresh(); }
    void refresh()
    {
        for (auto& button : buttons)
        {
            const auto selected = effect.editValue(*choices[ChoiceButton::groupFor(button.choice)]);
            button.setToggleState(ChoiceButton::selectionFor(button.choice) == static_cast<int>(selected),
                                  juce::dontSendNotification);
        }
        for (size_t i = 0; i < dials.size(); ++i)
            dials[i].setValue(effect.editValue(*amounts[i]), juce::dontSendNotification);
    }

    EchoChamber& effect;
    SettingsPage page {"Echo Chamber", "Place four reflections in a room.", TrackBadge::effects, 0};
    juce::Component controls;
    KnobPlate knobPlate;
    Room room;
    std::array<juce::AudioParameterChoice*, 3> choices;
    std::array<juce::AudioParameterFloat*, 4> amounts;
    std::array<SwitchGroup, 3> banks;
    std::array<ChoiceButton, 9> buttons;
    std::array<ValueHintSlider, 4> dials;
    std::array<StampedLegend, 4> labels;
    instrumentPanel::SwitchButton cancel {tr("Cancel")}, ok {tr("OK")};
    juce::TooltipWindow tips {this, 550};
};

inline juce::AudioProcessorEditor* EchoChamber::createEditor() { return new Editor(*this); }
}
