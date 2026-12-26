#pragma once

#include "Session.h"
#include "RecordingInput.h"
#include "../Shared/Ui/UiLanguage.h"
#include <atomic>
#include <map>
#include <optional>
#include <set>

class RecordingDevices : private juce::AudioIODeviceType::Listener
{
public:
    static constexpr auto defaultInput = studio::RecordingInput::systemDefault;
    static constexpr auto loopbackInput = "System audio (Windows loopback)";
    static bool isLoopback(const juce::String& route) { return route == loopbackInput || studio::RecordingInput::isApplication(route); }
    static juce::String routeName(const juce::String& route)
    {
        if (studio::RecordingInput::isApplication(route))
        {
            const auto caption = route.upToLastOccurrenceOf(" [", false, false);
            return studio::trf("Application + children: {0}", {caption.substring(juce::String(studio::RecordingInput::applicationPrefix).length())});
        }
        return route == defaultInput ? "Windows default" : route;
    }
    static juce::String asioRoute(const juce::String& driver) { return "ASIO: " + driver; }
    using EnabledInputs = std::optional<juce::StringArray>;
    enum class Availability { available, disabled, unavailable };
    struct Input
    {
        juce::String name;
        juce::StringArray channels;
        juce::String asioDriver;
        bool inspected = true;
        juce::String unavailableReason;
        juce::Array<double> supportedRates;
        double preferredRate = 0;
        bool isEnabled(const EnabledInputs& enabled) const
        {
            return enabled ? enabled->contains(name) : asioDriver.isEmpty() && !isLoopback(name);
        }
    };
    struct Catalog
    {
        std::vector<Input> devices;
        juce::String systemDefault;
        const Input* find(const juce::String& route) const;
        Availability availability(const juce::String& route, int channel, const EnabledInputs&, bool stereo = false) const;
    };

    RecordingDevices();
    ~RecordingDevices();
    void refreshAsioDrivers();
    void refreshApplications();
    Catalog scan(juce::AudioIODevice* playback = nullptr);
    struct Reconnect
    {
        bool pending = false;
        uint32_t last = 0;

        bool due(uint32_t now, bool changed, bool busy)
        {
            if (changed) { last = now; pending = true; }
            if (!pending || busy || now - last < 600) return false;
            pending = false;
            return true;
        }
    } reconnect;
    bool takeDeviceChange() { return deviceChanged.exchange(false); }
    void inspectAsioInputs(Catalog&, const EnabledInputs&, juce::AudioIODevice* playback, const Arrangement* assigned = nullptr);
    juce::String open(const Arrangement&, const std::set<int>& armed, const EnabledInputs&, std::vector<RecordRoute>&,
                      int recordingRate = 48000, juce::AudioIODevice* playback = nullptr, uint64_t playbackGeneration = 0);
    juce::String rateDescription(const Input&, int recordingRate) const;
    void close();

private:
    void audioDeviceListChanged() override { ++hardwareRevision; deviceChanged = true; }

    // Only the notification counter is touched by the device listener.
    std::atomic<uint64_t> hardwareRevision {1};
    uint64_t cachedRevision = 0;
    Catalog windowsInputs;
    std::vector<Input> inactiveInputs;
    std::optional<Input> loopbackSource;

    class Endpoint;
    std::atomic<bool> deviceChanged {false};
    std::unique_ptr<juce::AudioIODeviceType> windows, asio;
    juce::StringArray asioDrivers;
    std::map<juce::String, std::pair<uint32_t, uint64_t>> applications;
    std::map<juce::String, Input> inspectedAsio;
    std::map<juce::String, std::pair<int, double>> observedRates;
    std::vector<std::unique_ptr<Endpoint>> endpoints;
};

int runRecordingInputTest(const juce::String& deviceName);
int runAsioTimingTest(const juce::StringArray& arguments);
