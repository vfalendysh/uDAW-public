#pragma once

#include "ControlEventQueue.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <array>
#include <bitset>
#include <mutex>
#include <optional>
#include <vector>

enum class SurfaceAction
{
    play, stop, record, looper, back, forward,
    gain, pan, mute, solo, previousBank, nextBank, arm, select, masterGain,
    jogBack, jogForward, liveLoopCapture, echoChamberFreeze, pedalboardExpression,
    pedalboardNextScene, pedalboardPreviousScene, pedalboardTap, pedalboardLooper, pedalboardLooperStop, count
};

inline constexpr std::array surfaceActionNames {
    "Play / Pause", "Stop", "Record / End Take", "Live Looper", "Previous Bar", "Next Bar",
    "Track Gain", "Track Pan / Balance", "Track Mute", "Track Solo", "Previous Track Bank", "Next Track Bank",
    "Arm Track", "Select Track", "Master Gain", "Jog Back", "Jog Forward", "Capture / Release Live Loop FX",
    "Freeze / Resume Echo Chamber", "Pedalboard Expression",
    "Pedalboard Next Scene", "Pedalboard Previous Scene", "Pedalboard Tap Tempo",
    "Pedalboard Looper Record / Play / Overdub", "Pedalboard Looper Stop"
};

inline bool isPedalboardCommand(SurfaceAction action)
{
    return action >= SurfaceAction::pedalboardNextScene && action <= SurfaceAction::pedalboardLooperStop;
}

inline bool isSurfaceTrackAction(SurfaceAction action)
{
    return (action >= SurfaceAction::gain && action <= SurfaceAction::solo) ||
           action == SurfaceAction::arm || action == SurfaceAction::select || action == SurfaceAction::liveLoopCapture ||
           action == SurfaceAction::echoChamberFreeze || action == SurfaceAction::pedalboardExpression || isPedalboardCommand(action);
}

inline bool isSurfaceFader(SurfaceAction action)
{
    return action == SurfaceAction::gain || action == SurfaceAction::pan || action == SurfaceAction::masterGain ||
           action == SurfaceAction::pedalboardExpression;
}

struct SurfaceKey
{
    int channel = 1, number = 0;
    bool note = false;
    bool pitch = false;
    bool valid() const { return channel >= 1 && channel <= 16 && number >= 0 && number <= 127; }
    bool operator==(const SurfaceKey&) const = default;

    juce::MidiMessage message(int value) const
    {
        if (pitch) return juce::MidiMessage::pitchWheel(channel, value);
        if (!note) return juce::MidiMessage::controllerEvent(channel, number, value);
        return value > 0 ? juce::MidiMessage::noteOn(channel, number, static_cast<juce::uint8>(value))
                         : juce::MidiMessage::noteOff(channel, number);
    }

    juce::String description() const
    {
        if (pitch) return "Fader / Ch " + juce::String(channel);
        return juce::String(note ? "Note " : "CC ") + juce::String(number) + " / Ch " + juce::String(channel);
    }
};

struct SurfaceBinding
{
    SurfaceKey key;
    SurfaceAction action = SurfaceAction::play;
    int slot = -1;
    bool operator==(const SurfaceBinding&) const = default;

    bool valid() const
    {
        return key.valid() && action >= SurfaceAction::play && action < SurfaceAction::count &&
               (isSurfaceTrackAction(action) ? slot >= -1 && slot < 8 : slot == -1) &&
               (!isSurfaceFader(action) || !key.note);
    }

    juce::String name() const
    {
        auto title = juce::String(surfaceActionNames[static_cast<size_t>(action)]);
        if (isSurfaceTrackAction(action))
            title += slot < 0 ? " / Selected track" : " / Bank strip " + juce::String(slot + 1);
        return title;
    }
};

struct MidiSurfaceSettings
{
    static constexpr size_t maxBindings = surfaceActionNames.size() + 32;
    juce::String input, inputName, output, outputName;
    std::vector<SurfaceBinding> bindings;
    bool mackie = false;
    bool operator==(const MidiSurfaceSettings&) const = default;
};

inline constexpr std::array fourSwitchPresetActions {
    SurfaceAction::jogBack, SurfaceAction::jogForward, SurfaceAction::play, SurfaceAction::record
};

inline bool applyFourSwitchPreset(MidiSurfaceSettings& settings)
{
    auto bindings = settings.bindings;
    for (size_t i = 0; i < fourSwitchPresetActions.size(); ++i)
    {
        const SurfaceBinding next {{1, 20 + static_cast<int>(i)}, fourSwitchPresetActions[i]};
        std::erase_if(bindings, [&](const SurfaceBinding& binding) {
            return binding.key == next.key || binding.action == next.action;
        });
        bindings.push_back(next);
    }
    if (bindings.size() > MidiSurfaceSettings::maxBindings)
        return false;
    settings.bindings = std::move(bindings);
    return true;
}

inline std::vector<SurfaceBinding> activeSurfaceBindings(const MidiSurfaceSettings& settings)
{
    if (!settings.mackie)
        return settings.bindings;
    std::vector<SurfaceBinding> bindings;
    const auto button = [&bindings](int note, SurfaceAction action, int strip = -1) {
        bindings.push_back({{1, note, true}, action, strip});
    };
    button(0x5b, SurfaceAction::back);
    button(0x5c, SurfaceAction::forward);
    button(0x5d, SurfaceAction::stop);
    button(0x5e, SurfaceAction::play);
    button(0x5f, SurfaceAction::record);
    button(0x2e, SurfaceAction::previousBank);
    button(0x2f, SurfaceAction::nextBank);
    for (int strip = 0; strip < 8; ++strip)
    {
        button(0x00 + strip, SurfaceAction::arm, strip);
        button(0x08 + strip, SurfaceAction::solo, strip);
        button(0x10 + strip, SurfaceAction::mute, strip);
        button(0x18 + strip, SurfaceAction::select, strip);
        bindings.push_back({{strip + 1, 0, false, true}, SurfaceAction::gain, strip});
        bindings.push_back({{1, 0x10 + strip, false}, SurfaceAction::pan, strip});
    }
    bindings.push_back({{9, 0, false, true}, SurfaceAction::masterGain});
    return bindings;
}

using HostMacroMidiKeys = std::bitset<16 * 129>;
inline size_t hostMacroMidiIndex(SurfaceKey key) noexcept
{
    return static_cast<size_t>((key.channel - 1) * 129 + (key.pitch ? 128 : key.number));
}

struct SurfaceSignal
{
    SurfaceKey control;
    int value = 0;
    bool learned = false;
    bool hostMacro = false;
};

class MidiSurfaceQueue
{
public:
    void configure(const MidiSurfaceSettings& mapping)
    {
        const std::scoped_lock lock(mutex);
        settings = mapping;
        settings.bindings = activeSurfaceBindings(mapping);
        queue.clear();
        recent = {};
    }

    void configureHostMacros(HostMacroMidiKeys keys)
    {
        const std::scoped_lock lock(mutex);
        macroKeys = keys;
    }

    void learn(juce::String input, bool forHostMacro = false)
    {
        const std::scoped_lock lock(mutex);
        learning = std::move(input);
        learnHostMacro = forHostMacro;
        queue.clear();
    }

    bool receive(const juce::String& input, const juce::MidiMessage& event)
    {
        const auto pitch = event.isPitchWheel();
        const auto controller = event.isController();
        if (!pitch && !controller && !event.isNoteOnOrOff())
            return false;
        const auto key = SurfaceKey{event.getChannel(), pitch ? 0 : controller ? event.getControllerNumber() : event.getNoteNumber(),
                                    !controller && !pitch, pitch};
        const auto value = pitch ? event.getPitchWheelValue() : controller ? event.getControllerValue()
                               : event.isNoteOn() ? event.getVelocity() : 0;
        const std::scoped_lock lock(mutex);
        const auto binding = std::find_if(settings.bindings.begin(), settings.bindings.end(), [&](const SurfaceBinding& candidate) {
            return candidate.key == key;
        });
        const auto mapped = binding != settings.bindings.end();
        const auto capture = !learning.isEmpty() && learning == input && (!learnHostMacro || !mapped);
        if (capture && (learnHostMacro ? key.note : pitch)) return false;
        if (!capture && (settings.input.isEmpty() || settings.input != input)) return false;
        const auto hostMacro = capture ? learnHostMacro : !mapped && !key.note && macroKeys.test(hostMacroMidiIndex(key));
        if (!capture && !mapped && !hostMacro) return false;
        if (!capture && !settings.output.isEmpty())
        {
            const auto now = juce::Time::getMillisecondCounter();
            if (std::any_of(recent.begin(), recent.end(), [&](const Echo& echo) {
                    return echo.value == value && echo.key == key && now - echo.time < 45;
                }))
                return true;
        }
        const SurfaceSignal signal {key, value, capture, hostMacro};
        if (capture)
            queue.push(signal, ControlEventKind::normal, 0);
        else if (hostMacro)
            queue.push(signal, ControlEventKind::continuous, 2 * MidiSurfaceSettings::maxBindings + hostMacroMidiIndex(key));
        else
        {
            const auto index = static_cast<size_t>(binding - settings.bindings.begin());
            const auto action = binding->action;
            if (isSurfaceFader(action))
            {
                // Mackie pan messages encode deltas, so each one must reach the dispatcher.
                queue.push(signal, settings.mackie && action == SurfaceAction::pan
                    ? ControlEventKind::normal : ControlEventKind::continuous, index);
            }
            else
            {
                const auto released = value < (key.note ? 1 : 64);
                const auto stop = action == SurfaceAction::stop || action == SurfaceAction::pedalboardLooperStop;
                queue.push(signal, released || stop ? ControlEventKind::critical : ControlEventKind::normal,
                           2 * index + static_cast<size_t>(released));
            }
        }
        return true;
    }

    void sent(SurfaceKey key, int value)
    {
        const std::scoped_lock lock(mutex);
        recent[echoIndex++ % recent.size()] = {key, value, juce::Time::getMillisecondCounter()};
    }

    std::vector<SurfaceSignal> take(size_t* overflow = nullptr)
    {
        const std::scoped_lock lock(mutex);
        return queue.take(overflow);
    }

private:
    struct Echo { SurfaceKey key; int value = -1; uint32_t time = 0; };
    std::mutex mutex;
    juce::String learning;
    HostMacroMidiKeys macroKeys;
    bool learnHostMacro = false;
    MidiSurfaceSettings settings;
    ControlEventQueue<SurfaceSignal, 256, 2 * MidiSurfaceSettings::maxBindings> queue;
    std::array<Echo, 64> recent;
    size_t echoIndex = 0;
};
