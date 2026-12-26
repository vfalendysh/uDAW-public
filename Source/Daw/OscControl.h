#pragma once

#include "ControlEventQueue.h"
#include <juce_osc/juce_osc.h>
#include <array>
#include <cmath>
#include <mutex>
#include <optional>
#include <random>
#include <vector>

struct OscSettings
{
    int mode = 0; // Off, this PC, local network.
    int port = 9000;
    juce::String key;
    bool operator==(const OscSettings&) const = default;

    bool valid() const
    {
        return mode >= 0 && mode <= 2 && port >= 1024 && port <= 65535 &&
               (key.isEmpty() ? mode < 2 : key.length() == 32 && key.containsOnly("0123456789abcdef"));
    }

    juce::String prefix() const { return key.isEmpty() ? "/udaw/" : "/udaw/" + key + "/"; }

    static juce::String newKey() try
    {
        std::random_device random;
        juce::String result;
        for (int i = 0; i < 32; ++i)
            result += juce::juce_wchar("0123456789abcdef"[random() & 15]);
        return result;
    }
    catch (const std::exception&)
    {
        return {};
    }
};

struct OscControlCommand
{
    enum Action { play, stop, record, back, forward, mute, solo, arm, gain, pan };
    Action action;
    int track = -1;
    float value = 0;
};

class OscControlQueue
{
public:
    void clear()
    {
        const std::scoped_lock lock(mutex);
        queue.clear();
    }

    void push(const OscControlCommand& command)
    {
        constexpr int trackCount = 64;
        const auto action = command.action;
        const auto continuous = action == OscControlCommand::gain || action == OscControlCommand::pan;
        const auto release = action >= OscControlCommand::mute && action <= OscControlCommand::arm && command.value == 0;
        const auto critical = release || action == OscControlCommand::stop;
        const auto key = action >= OscControlCommand::mute
            ? static_cast<size_t>(1 + (action - OscControlCommand::mute) * trackCount + command.track) : 0;
        const std::scoped_lock lock(mutex);
        queue.push(command, critical ? ControlEventKind::critical :
            continuous ? ControlEventKind::continuous : ControlEventKind::normal, key);
    }

    std::vector<OscControlCommand> take(size_t* overflow = nullptr)
    {
        const std::scoped_lock lock(mutex);
        return queue.take(overflow);
    }

private:
    std::mutex mutex;
    ControlEventQueue<OscControlCommand, 128, 1 + 3 * 64> queue;
};

class OscControl final : private juce::OSCReceiver::Listener<juce::OSCReceiver::RealtimeCallback>
{
public:
    OscControl() { receiver.addListener(this); }
    ~OscControl() override { stop(); }

    bool configure(const OscSettings& settings)
    {
        stop();
        if (!settings.valid())
            return false;
        if (settings.mode == 0)
            return true;
        currentPrefix = settings.prefix();
        socket = std::make_unique<juce::DatagramSocket>();
        if (socket->bindToPort(settings.port, settings.mode == 2 ? "0.0.0.0" : "127.0.0.1") &&
            receiver.connectToSocket(*socket))
            return true;
        stop();
        return false;
    }

    std::vector<OscControlCommand> take(size_t* overflow = nullptr) { return queue.take(overflow); }

    static std::optional<OscControlCommand> decode(const juce::OSCMessage& message, const juce::String& prefix)
    {
        const auto address = message.getAddressPattern().toString();
        if (!address.startsWith(prefix))
            return {};
        const auto path = address.substring(prefix.length());
        if (message.size() == 0)
        {
            constexpr std::array names {"play", "stop", "record", "back", "forward"};
            const auto found = std::find(names.begin(), names.end(), path);
            if (found != names.end())
                return OscControlCommand{static_cast<OscControlCommand::Action>(found - names.begin())};
            return {};
        }
        if (message.size() != 1 || (!message[0].isFloat32() && !message[0].isInt32()))
            return {};
        const auto fields = juce::StringArray::fromTokens(path, "/", {});
        if (fields.size() != 3 || fields[0] != "track" || !fields[1].containsOnly("0123456789") ||
            fields[1].length() < 1 || fields[1].length() > 2)
            return {};
        const auto track = fields[1].getIntValue() - 1;
        if (!juce::isPositiveAndBelow(track, 64))
            return {};
        const auto amount = message[0].isFloat32() ? message[0].getFloat32() : static_cast<float>(message[0].getInt32());
        if (!std::isfinite(amount))
            return {};
        constexpr std::array names {"mute", "solo", "arm", "gain", "pan"};
        const auto found = std::find(names.begin(), names.end(), fields[2]);
        if (found == names.end())
            return {};
        const auto action = static_cast<OscControlCommand::Action>(OscControlCommand::mute + (found - names.begin()));
        if (action == OscControlCommand::gain ? (amount < -36 || amount > 6) :
            action == OscControlCommand::pan ? (amount < -1 || amount > 1) : (amount != 0 && amount != 1))
            return {};
        return OscControlCommand{action, track, amount};
    }

private:
    void stop()
    {
        if (socket) socket->shutdown();
        receiver.disconnect();
        socket.reset();
        queue.clear();
    }

    void oscMessageReceived(const juce::OSCMessage& message) override
    {
        if (const auto command = decode(message, currentPrefix)) queue.push(*command);
    }

    void oscBundleReceived(const juce::OSCBundle& bundle) override
    {
        for (const auto& item : bundle)
            if (item.isMessage())
                oscMessageReceived(item.getMessage());
    }

    std::unique_ptr<juce::DatagramSocket> socket;
    juce::OSCReceiver receiver;
    juce::String currentPrefix;
    OscControlQueue queue;
};
