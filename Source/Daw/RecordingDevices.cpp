#include "RecordingDevices.h"
#include "WindowsLoopback.h"
#include "WindowsProcessLoopback.h"
#include <cmath>
#include <iostream>
#include <map>
#include <utility>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mmdeviceapi.h>
 #include <propsys.h>
 #include <wrl/client.h>
#endif

namespace
{
juce::StringArray readChannels(juce::AudioIODevice* input)
{
    if (input == nullptr || input->getLastError().isNotEmpty() || input->getAvailableSampleRates().isEmpty())
        return {};
    auto channels = input->getInputChannelNames();
    if (channels.size() > 256)
        channels.removeRange(256, channels.size() - 256);
    return channels;
}

bool isPlaybackAsio(const juce::String& driver, const juce::AudioIODevice* playback)
{
    return playback && playback->getTypeName() == "ASIO" && playback->getName() == driver;
}

void readAsioDetails(RecordingDevices::Input& input, auto* device)
{
    // Keep failed probes retryable by the default-input picker. Never mix
    // capabilities from an earlier connection with the latest driver result.
    input.inspected = false;
    input.channels.clear();
    input.supportedRates.clear();
    input.preferredRate = 0;
    input.unavailableReason = device ? device->getLastError() : studio::tr("Could not create the ASIO input device.");
    if (input.unavailableReason.isNotEmpty()) return;
    for (const auto rate : device->getAvailableSampleRates())
        if (std::isfinite(rate) && rate > 0) input.supportedRates.add(rate);
    if (input.supportedRates.isEmpty())
    {
        input.unavailableReason = studio::tr("The input has no supported sample rate.");
        return;
    }
    input.channels = device->getInputChannelNames();
    if (input.channels.isEmpty())
    {
        input.unavailableReason = studio::tr("No available channels");
        return;
    }
    if (input.channels.size() > 256) input.channels.removeRange(256, input.channels.size() - 256);
    input.preferredRate = device->getCurrentSampleRate();
    input.inspected = true;
}

void inspectAsioInput(RecordingDevices::Input& input, const auto& endpoints, const auto& create)
{
    // Single-client drivers can reject a second instance while monitoring.
    for (const auto& endpoint : endpoints)
        if (auto* live = endpoint->asioInput(input.asioDriver))
            return readAsioDetails(input, live);
    const auto probe = create(input.asioDriver);
    readAsioDetails(input, probe.get());
}

#if JUCE_WINDOWS
void addInactiveWindowsInputs(RecordingDevices::Catalog& catalog)
{
    using Microsoft::WRL::ComPtr;
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDeviceCollection> inputs;
    UINT count = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(enumerator.GetAddressOf()))) ||
        FAILED(enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_DISABLED | DEVICE_STATE_UNPLUGGED,
                                               inputs.GetAddressOf())) ||
        FAILED(inputs->GetCount(&count)))
        return;

    constexpr PROPERTYKEY friendlyName { {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14 };
    for (UINT i = 0; i < count; ++i)
    {
        ComPtr<IMMDevice> input;
        ComPtr<IPropertyStore> properties;
        DWORD state = 0;
        if (FAILED(inputs->Item(i, input.GetAddressOf())) || FAILED(input->GetState(&state)) ||
            (state & (DEVICE_STATE_DISABLED | DEVICE_STATE_UNPLUGGED)) == 0 ||
            FAILED(input->OpenPropertyStore(STGM_READ, properties.GetAddressOf())))
            continue;
        PROPVARIANT value {};
        const juce::ScopeGuard clear{[&] { PropVariantClear(&value); }};
        if (FAILED(properties->GetValue(friendlyName, &value)) || value.vt != VT_LPWSTR || value.pwszVal == nullptr)
            continue;
        const juce::String name(value.pwszVal);
        if (name.isNotEmpty() && catalog.find(name) == nullptr)
        {
            const auto reason = (state & DEVICE_STATE_DISABLED) != 0 ? "disabled in Windows" : "unplugged";
            catalog.devices.push_back({name, {}, {}, true, reason});
        }
    }
}
#endif

// Publish only complete device packets. All lanes share the same view of the
// producer position for a playback callback so stereo drift correction matches.
struct InputClock
{
    void beginRead(uint64_t batch, double seconds) noexcept
    {
        if (batch == lastBatch)
            return;
        lastBatch = batch;
        playbackBlockSeconds = seconds;
        readLimit = writeIndex.load(std::memory_order_acquire);
        packetAge = juce::jlimit(0.0, 0.100, (juce::Time::getMillisecondCounterHiRes() -
            lastPacketTime.load(std::memory_order_relaxed)) * 0.001);
    }

    void publish(size_t end) noexcept
    {
        lastPacketTime.store(juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
        writeIndex.store(end, std::memory_order_release);
    }

    // Each queue observes packet loss independently, even for shared stereo endpoints.
    std::atomic<uint64_t> droppedFrames {0};
    std::atomic<size_t> writeIndex {0};
    std::atomic<double> lastPacketTime {0};
    uint64_t lastBatch = 0;
    size_t readLimit = 0;
    double packetAge = 0, playbackBlockSeconds = 0;
};

class InputQueue final : public CaptureInput
{
public:
    explicit InputQueue(std::shared_ptr<InputClock> streamClock) : clock(std::move(streamClock)) {}

    void prepare(double sampleRate, int latency, int blockSize)
    {
        rate = sampleRate;
        packetSize = std::max(1, blockSize);
        hardwareDelay = std::max(0, latency) / rate;
        delay = packetSize / rate + hardwareDelay;
        ring.resize(static_cast<size_t>(std::max({4096.0, rate * 2, 4.0 * packetSize})));
        readIndex.store(0);
        fraction = 0;
        filteredOutputRate = 0;
        primed = false;
        observedDrops = clock->droppedFrames.load(std::memory_order_relaxed);
        running.store(true, std::memory_order_release);
    }

    size_t writable(size_t write) const noexcept
    {
        const auto read = readIndex.load(std::memory_order_acquire);
        return available() ? ring.size() - (write - read) : 0;
    }

    void push(const float* data, size_t write, size_t count) noexcept
    {
        for (size_t i = 0; i < count; ++i)
            ring[(write + i) % ring.size()] = data == nullptr ? 0.0f : data[i];
    }

    void beginReadBatch(uint64_t batch, double seconds) noexcept override { clock->beginRead(batch, seconds); }

    void read(float* destination, int frames, double outputRate) noexcept override
    {
        // Monitoring can re-prime after a gap. A take must keep its continuous prefix.
        readForTake(destination, frames, outputRate);
    }

    bool readForTake(float* destination, int frames, double outputRate) noexcept override
    {
        if (frames <= 0) return true;
        const auto drops = clock->droppedFrames.load(std::memory_order_acquire);
        const auto lostPacket = std::exchange(observedDrops, drops) != drops;
        const auto wasPrimed = primed;
        auto read = readIndex.load(std::memory_order_relaxed);
        const auto write = clock->readLimit;
        // Cover the entire output callback plus one input packet for independent device clocks.
        // Include interpolation lookahead and the fastest allowed clock correction.
        const auto desired = std::min(static_cast<double>(ring.size() - 1),
            packetSize + std::ceil(1.005 * clock->playbackBlockSeconds * rate) + 2.0);
        const auto fill = static_cast<double>(write - read);
        bool reanchored = false;
        if (!primed || fill > 2.5 * desired)
        {
            if (fill < desired)
            {
                juce::FloatVectorOperations::clear(destination, frames);
                return true;
            }
            read = write - static_cast<size_t>(desired);
            fraction = 0;
            primed = true;
            reanchored = true;
        }

        const bool downsampling = outputRate < rate;
        if (downsampling && (reanchored || filteredOutputRate != outputRate))
        {
            inputFilter.setCoefficients(juce::IIRCoefficients::makeLowPass(rate, outputRate * 0.46));
            inputFilter.reset();
            filterCursor = read;
            filteredA = filteredB = 0;
        }
        filteredOutputRate = downsampling ? outputRate : 0;

        // Separate devices rarely run at exactly the same rate. Drain faster or
        // slower by a small amount to keep the buffered delay near its target.
        const auto error = (static_cast<double>(write - read) - desired) / desired;
        const auto step = rate / outputRate * (1 + juce::jlimit(-0.005, 0.005, error * 0.008));
        delay = (write - read - fraction) / rate + hardwareDelay + clock->packetAge;
        int i = 0;
        for (; i < frames && read + 1 < write; ++i)
        {
            auto a = ring[read % ring.size()];
            auto b = ring[(read + 1) % ring.size()];
            if (downsampling)
            {
                while (filterCursor <= read + 1)
                {
                    filteredA = filteredB;
                    filteredB = inputFilter.processSingleSampleRaw(ring[filterCursor % ring.size()]);
                    ++filterCursor;
                }
                a = filteredA;
                b = filteredB;
            }
            destination[i] = a + (b - a) * static_cast<float>(fraction);
            fraction += step;
            const auto advance = static_cast<size_t>(fraction);
            read = std::min(write, read + advance);
            fraction -= advance;
        }
        if (i != frames)
        {
            juce::FloatVectorOperations::clear(destination + i, frames - i);
            read = write;
            primed = false;
        }
        readIndex.store(read, std::memory_order_release);
        return i == frames && !(wasPrimed && (reanchored || lostPacket));
    }

   #if defined(UDAW_ENABLE_TESTS)
    bool isPrimedForTest() const noexcept { return primed; }
   #endif
    double delaySeconds() const noexcept override { return delay; }
    double sampleRate() const noexcept override { return rate; }
    bool available() const noexcept override { return running.load(std::memory_order_acquire); }
    bool primedForTake() const noexcept
    {
        return available() && clock->writeIndex.load(std::memory_order_acquire) >= static_cast<size_t>(packetSize);
    }
    void stop() noexcept { running.store(false, std::memory_order_release); }

private:
    std::vector<float> ring;
    std::shared_ptr<InputClock> clock;
    std::atomic<size_t> readIndex {0};
    std::atomic<bool> running {false};
    int packetSize = 0;
    double rate = 48000, hardwareDelay = 0, delay = 0, fraction = 0;
    juce::IIRFilter inputFilter;
    double filteredOutputRate = 0;
    size_t filterCursor = 0;
    float filteredA = 0, filteredB = 0;
    uint64_t observedDrops = 0;
    bool primed = false;
};
}

class RecordingDevices::Endpoint final : private juce::AudioIODeviceCallback
{
public:
    Endpoint(std::unique_ptr<juce::AudioIODevice> input, const juce::String& driver)
        : device(std::move(input)), asioDriver(driver) {}
    juce::AudioIODevice* asioInput(const juce::String& driver) const
    {
        return driver == asioDriver ? device.get() : nullptr;
    }
    ~Endpoint() override { device->stop(); device->close(); }

    juce::String start(const std::set<int>& requested, int recordingRate)
    {
        if (const auto error = device->getLastError(); error.isNotEmpty())
            return error;
        juce::BigInteger mask;
        const auto channelCount = device->getInputChannelNames().size();
        for (const auto channel : requested)
        {
            if (!juce::isPositiveAndBelow(channel, channelCount))
                return "The assigned channel is unavailable.";
            mask.setBit(channel);
            queues.emplace(channel, std::make_shared<InputQueue>(clock));
        }
        auto rates = device->getAvailableSampleRates();
        if (rates.isEmpty())
            return "The input has no supported sample rate.";
        juce::Array<double> candidates;
        if (rates.contains(static_cast<double>(recordingRate))) candidates.add(recordingRate);
        const auto currentRate = device->getCurrentSampleRate();
        if (rates.contains(currentRate)) candidates.addIfNotAlreadyThere(currentRate);
        if (rates.contains(48000.0)) candidates.addIfNotAlreadyThere(48000.0);
        for (const auto rate : rates)
            if (std::isfinite(rate) && rate > 0) candidates.addIfNotAlreadyThere(rate);
        juce::String error = "The input has no usable sample rate.";
        for (const auto rate : candidates)
        {
            const auto fallback = device->getDefaultBufferSize();
            int preferred = fallback;
            for (int size : device->getAvailableBufferSizes())
                if (size > 0 && size <= fallback && std::abs(size - rate * 0.005) < std::abs(preferred - rate * 0.005))
                    preferred = size;
            error = device->open(mask, {}, rate, preferred);
            if (error.isNotEmpty() && preferred != fallback)
            {
                device->close();
                error = device->open(mask, {}, rate, fallback);
            }
            if (error.isEmpty()) break;
            device->close();
        }
        if (error.isNotEmpty())
            return error;
        auto active = device->getActiveInputChannels();
        for (const auto& [channel, queue] : queues)
        {
            if (!active[channel])
                return "Windows did not enable the assigned input channel.";
            int offset = 0;
            for (int i = 0; i < channel; ++i)
                if (active[i])
                    ++offset;
            sources.emplace_back(offset, queue);
        }
        device->start(this);
        if (device->isPlaying()) return {};
        const auto problem = device->getLastError();
        return problem.isNotEmpty() ? problem : studio::tr("Windows could not start this input.");
    }

    std::map<int, std::shared_ptr<InputQueue>> queues;

private:
    void audioDeviceAboutToStart(juce::AudioIODevice* input) override
    {
        // A restarted endpoint can change its sample rate. End the current take
        // instead of replacing a ring the playback callback may still be reading.
        if (std::exchange(prepared, true))
        {
            audioDeviceStopped();
            return;
        }
        for (auto& [channel, queue] : sources)
            queue->prepare(input->getCurrentSampleRate(), input->getInputLatencyInSamples(), input->getCurrentBufferSizeSamples());
    }

    void audioDeviceStopped() override
    {
        for (auto& [channel, queue] : sources)
            queue->stop();
    }

    void audioDeviceIOCallbackWithContext(const float* const* inputs, int inputCount, float* const*, int, int frames,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        const auto write = clock->writeIndex.load(std::memory_order_relaxed);
        auto count = static_cast<size_t>(frames);
        for (const auto& [channel, queue] : sources)
            count = std::min(count, queue->writable(write));
        if (count < static_cast<size_t>(frames))
            clock->droppedFrames.fetch_add(static_cast<size_t>(frames) - count, std::memory_order_release);
        if (count == 0) return;
        for (const auto& [channel, queue] : sources)
        {
            if (channel >= inputCount || !inputs || !inputs[channel])
            {
                clock->droppedFrames.fetch_add(count, std::memory_order_release);
                queue->push(nullptr, write, count);
            }
            else queue->push(inputs[channel], write, count);
        }
        clock->publish(write + count);
    }

    std::unique_ptr<juce::AudioIODevice> device;
    const juce::String asioDriver;
    std::shared_ptr<InputClock> clock = std::make_shared<InputClock>();
    std::vector<std::pair<int, std::shared_ptr<InputQueue>>> sources;
    bool prepared = false;
};

RecordingDevices::RecordingDevices()
    : windows(juce::AudioIODeviceType::createAudioIODeviceType_WASAPI(juce::WASAPIDeviceMode::shared)),
      asio(juce::AudioIODeviceType::createAudioIODeviceType_ASIO())
{
    refreshAsioDrivers();
    if (windows != nullptr) windows->addListener(this);
}

RecordingDevices::~RecordingDevices()
{
    if (windows != nullptr) windows->removeListener(this);
    close();
}

const RecordingDevices::Input* RecordingDevices::Catalog::find(const juce::String& route) const
{
    const auto& name = route == defaultInput ? systemDefault : route;
    if (name.isEmpty())
        return nullptr;
    const auto found = std::find_if(devices.begin(), devices.end(), [&](const Input& input) { return input.name == name; });
    return found == devices.end() ? nullptr : &*found;
}

RecordingDevices::Availability RecordingDevices::Catalog::availability(const juce::String& route, int channel,
                                                                       const EnabledInputs& enabled, bool stereo) const
{
    const auto* input = find(route);
    if (input == nullptr)
        return Availability::unavailable;
    if (!input->isEnabled(enabled))
        return Availability::disabled;
    return juce::isPositiveAndBelow(channel, input->channels.size() - static_cast<int>(stereo))
        ? Availability::available : Availability::unavailable;
}

void RecordingDevices::refreshAsioDrivers()
{
    cachedRevision = 0;
    if (asio == nullptr)
        return;
    asio->scanForDevices();
    asioDrivers = asio->getDeviceNames(true);
    std::erase_if(inspectedAsio, [this](const auto& entry) { return !asioDrivers.contains(entry.first); });
}

void RecordingDevices::refreshApplications()
{
    applications.clear();
   #if JUCE_WINDOWS
    for (const auto& app : WindowsProcessLoopback::visibleApplications())
    {
        const auto name = juce::String(studio::RecordingInput::applicationPrefix) + juce::String(app.executable.c_str()) +
            " (PID " + juce::String(app.pid) + ") [" + juce::String::toHexString(static_cast<juce::int64>(app.created)) + "]";
        applications.emplace(name, std::pair{app.pid, app.created});
    }
   #endif
}

RecordingDevices::Catalog RecordingDevices::scan(juce::AudioIODevice* playback)
{
    const auto revision = hardwareRevision.load();
    if (revision != cachedRevision)
    {
        Catalog result;
        if (windows != nullptr)
        {
            windows->scanForDevices();
            const auto names = windows->getDeviceNames(true);
            result.systemDefault = names[windows->getDefaultDeviceIndex(true)];
            for (const auto& name : names)
            {
                std::unique_ptr<juce::AudioIODevice> input(windows->createDevice({}, name));
                Input entry {name, readChannels(input.get()), {}, true, {}};
                if (input)
                {
                    entry.supportedRates = input->getAvailableSampleRates();
                    entry.preferredRate = input->getCurrentSampleRate();
                }
                result.devices.push_back(std::move(entry));
            }
        }
        windowsInputs = std::move(result);
       #if JUCE_WINDOWS
        auto all = windowsInputs;
        addInactiveWindowsInputs(all);
        inactiveInputs.assign(all.devices.begin() + static_cast<std::ptrdiff_t>(windowsInputs.devices.size()), all.devices.end());
        loopbackSource.reset();
        if (auto loopback = WindowsLoopback::create(loopbackInput))
        {
            Input source {loopbackInput, readChannels(loopback.get()), {}, true, loopback->getLastError()};
            source.supportedRates = loopback->getAvailableSampleRates();
            source.preferredRate = loopback->getCurrentSampleRate();
            loopbackSource = std::move(source);
        }
       #endif
        cachedRevision = revision;
    }
    // Refresh active ASIO ownership and per-process sources on every query.
    auto result = windowsInputs;
    for (const auto& name : asioDrivers)
    {
        const auto known = inspectedAsio.find(name);
        if (isPlaybackAsio(name, playback))
        {
            Input input {asioRoute(name), {}, name, true, {}};
            readAsioDetails(input, playback);
            inspectedAsio[name] = input;
            result.devices.push_back(std::move(input));
        }
        else if (known != inspectedAsio.end()) result.devices.push_back(known->second);
        else result.devices.push_back({asioRoute(name), {}, name, false, {}});
    }
    #if JUCE_WINDOWS
    result.devices.insert(result.devices.end(), inactiveInputs.begin(), inactiveInputs.end());
    for (const auto& item : applications)
    {
        if (!WindowsProcessLoopback::stillRunning(item.second.first, item.second.second)) continue;
        constexpr auto rate = WindowsProcessLoopback::Stream::sampleRate;
        result.devices.push_back({item.first, {"Left", "Right"}, {}, true, {}, {static_cast<double>(rate)}, rate});
    }
    if (loopbackSource) result.devices.push_back(*loopbackSource);
    #endif
    return result;
}

void RecordingDevices::inspectAsioInputs(Catalog& catalog, const EnabledInputs& enabled, juce::AudioIODevice* playback,
                                        const Arrangement* assigned)
{
    if (asio == nullptr)
        return;
    for (auto& input : catalog.devices)
    {
        if (input.asioDriver.isEmpty() || !input.isEnabled(enabled) || isPlaybackAsio(input.asioDriver, playback))
            continue;
        if (assigned != nullptr && std::none_of(assigned->tracks.begin(), assigned->tracks.end(), [&](const Track& track) {
                return track.inputDevice == input.name;
            }))
            continue;

        inspectAsioInput(input, endpoints, [this](const juce::String& driver) {
            return std::unique_ptr<juce::AudioIODevice>(asio->createDevice({}, driver));
        });
        inspectedAsio[input.asioDriver] = input;
    }
}

juce::String RecordingDevices::open(const Arrangement& project, const std::set<int>& armed, const EnabledInputs& enabled,
                                   std::vector<RecordRoute>& routes, int recordingRate, juce::AudioIODevice* playback,
                                   uint64_t playbackGeneration)
{
    close();
    if (armed.empty())
        return "Arm at least one track.";
    const auto catalog = scan(playback);
    const auto activeInputs = playback ? playback->getActiveInputChannels() : juce::BigInteger{};
    std::map<juce::String, std::set<int>> requested;
    for (const auto index : armed)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())))
            return "An armed track is missing.";
        const auto& track = project.tracks[static_cast<size_t>(index)];
        const auto* input = catalog.find(track.inputDevice);
        if (input == nullptr)
            return "Choose an available input on " + track.name + ".";
        if (!input->isEnabled(enabled))
            return "The assigned input on " + track.name + " is disabled in Settings.";
        // A separate ASIO input is re-created below. A failed inspection must
        // not prevent a fresh attempt after the driver becomes available.
        if (input->unavailableReason.isNotEmpty() && input->asioDriver.isEmpty())
            return input->name + " is " + input->unavailableReason + ". Check the input assigned to " + track.name + ".";
        const auto pair = track.usesInputPair();
        if (isPlaybackAsio(input->asioDriver, playback))
        {
            if (input->unavailableReason.isNotEmpty()) return input->name + ": " + input->unavailableReason;
            if (!juce::isPositiveAndBelow(track.inputChannel, input->channels.size() - static_cast<int>(pair)) ||
                !activeInputs[track.inputChannel] ||
                (pair && !activeInputs[track.inputChannel + 1]))
                return "The assigned ASIO input on " + track.name + " is inactive on the playback device.";
            continue;
        }
        if (input->asioDriver.isEmpty() && catalog.availability(track.inputDevice, track.inputChannel, enabled, pair) != Availability::available)
            return "The assigned " + juce::String(pair ? "stereo pair" : "channel") + " on " + track.name + " is unavailable.";
        requested[input->name].insert(track.inputChannel);
        if (pair)
            requested[input->name].insert(track.inputChannel + 1);
    }

    std::vector<std::unique_ptr<Endpoint>> staged;
    std::map<juce::String, Endpoint*> opened;
    for (const auto& [name, channelsToOpen] : requested)
    {
        const auto* route = catalog.find(name);
        std::unique_ptr<juce::AudioIODevice> input;
        if (studio::RecordingInput::isApplication(name))
        {
            const auto target = applications.find(name);
            if (target == applications.end()) return studio::tr("Select the application again in Settings.");
            input = WindowsLoopback::createApplication(name, target->second.first, target->second.second);
        }
        else if (name == loopbackInput) input = WindowsLoopback::create(name);
        else input.reset(route->asioDriver.isEmpty() ? windows->createDevice({}, name) : asio->createDevice({}, route->asioDriver));
        if (route->asioDriver.isNotEmpty())
        {
            auto& details = inspectedAsio[route->asioDriver];
            details = *route;
            readAsioDetails(details, input.get());
            if (details.unavailableReason.isNotEmpty()) return name + ": " + details.unavailableReason;
        }
        if (!input) return "Could not open " + name + ".";
        auto endpoint = std::make_unique<Endpoint>(std::move(input), route->asioDriver);
        if (const auto error = endpoint->start(channelsToOpen, recordingRate); error.isNotEmpty())
            return name + ": " + error;
        opened.emplace(name, endpoint.get());
        staged.push_back(std::move(endpoint));
    }
    const auto allPrimed = [&] {
        for (const auto& endpoint : staged)
            for (const auto& entry : endpoint->queues)
                if (!entry.second->primedForTake())
                    return false;
        return true;
    };
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 900;
    while (!allPrimed() && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::Thread::sleep(5);
    if (!allPrimed())
        return "An assigned input did not deliver audio. Check the device and Windows microphone access.";
    for (const auto& [name, endpoint] : opened)
        observedRates[name] = {recordingRate, endpoint->queues.begin()->second->sampleRate()};
    for (const auto index : armed)
    {
        const auto& track = project.tracks[static_cast<size_t>(index)];
        const auto* input = catalog.find(track.inputDevice);
        RecordRoute route {index, track.inputChannel, {}, false, track.stereoInput};
        route.duplicateInput = track.duplicateInput;
        route.monitorAudible = !isLoopback(input->name);
        if (isPlaybackAsio(input->asioDriver, playback))
        {
            // JUCE packs active channels in ascending hardware channel order.
            route.channel = activeInputs.getBitRange(0, track.inputChannel).countNumberOfSetBits();
            route.directStream = playbackGeneration;
        }
        else
        {
            const auto& queues = opened.at(input->name)->queues;
            route.input = queues.at(track.inputChannel);
            if (track.usesInputPair()) route.rightInput = queues.at(track.inputChannel + 1);
        }
        routes.push_back(std::move(route));
    }
    endpoints = std::move(staged);
    return {};
}

juce::String RecordingDevices::rateDescription(const Input& input, int recordingRate) const
{
    const auto destination = " -> " + ProjectAudioRates::label(recordingRate) + " WAV";
    if (const auto found = observedRates.find(input.name); found != observedRates.end() && found->second.first == recordingRate)
        return ProjectAudioRates::label(found->second.second) + " input" + destination;
    if (input.supportedRates.isEmpty())
        return "Input rate detected at start" + destination;
    auto expected = static_cast<double>(recordingRate);
    if (!input.supportedRates.contains(expected))
        expected = input.supportedRates.contains(input.preferredRate) ? input.preferredRate
                 : input.supportedRates.contains(48000.0) ? 48000.0 : input.supportedRates[0];
    return "Expected " + ProjectAudioRates::label(expected) + " input" + destination;
}

void RecordingDevices::close() { endpoints.clear(); }

#if defined(UDAW_ENABLE_TESTS)
namespace
{
struct AsioTimingProbe final : juce::AudioIODeviceCallback
{
    explicit AsioTimingProbe(int rate, bool useLoopback, bool useMonitor)
        : recorded(static_cast<size_t>(4 * rate)), monitored(useMonitor ? recorded.size() : 0), spacing(rate),
          pulseEnabled(useLoopback), engine(useMonitor ? std::make_unique<Session>() : nullptr)
    {
        for (auto& sample : pulse)
            sample = random.nextBool() ? 0.015625f : -0.015625f;
    }

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override
    {
        if (!engine) return;
        engine->setOutputVolume(100);
        engine->audioDeviceAboutToStart(device);
        const int track = engine->addTrack("Timing probe");
        auto mix = engine->arrangement().tracks[static_cast<size_t>(track)].mix;
        mix.effectsEnabled = false;
        engine->setTrackMix(track, mix);
        engine->setMonitoring({RecordRoute{track, 0}});
    }
    void audioDeviceStopped() override { if (engine) engine->audioDeviceStopped(); }
    void audioDeviceIOCallbackWithContext(const float* const* input, int inputs, float* const* output, int outputs,
                                          int frames, const juce::AudioIODeviceCallbackContext& context) override
    {
        const auto now = juce::Time::getHighResolutionTicks();
        if (blocks > 8 && now - previous > 1.5 * ticksPerSecond * previousFrames / spacing) ++late;
        ++blocks;
        previous = now;
        previousFrames = frames;
        if (engine) engine->audioDeviceIOCallbackWithContext(input, inputs, output, outputs, frames, context);
        for (int ch = 0; ch < (engine ? std::min(outputs, 1) : outputs); ++ch)
            if (output[ch]) juce::FloatVectorOperations::clear(output[ch], frames);
        const auto size = static_cast<int>(recorded.size());
        const auto count = std::min(frames, size - written);
        if (pulseEnabled && count > 0)
        {
            if (inputs > 0 && input[0])
                juce::FloatVectorOperations::copy(recorded.data() + written, input[0], count);
            if (engine && inputs > 1 && input[1])
                juce::FloatVectorOperations::copy(monitored.data() + written, input[1], count);
            for (int beat = 1; beat <= 3 && outputs > 0 && output[0]; ++beat)
            {
                const auto start = beat * spacing;
                const auto first = std::max(written, start);
                const auto end = std::min(written + count, start + static_cast<int>(pulse.size()));
                if (end > first)
                    juce::FloatVectorOperations::copy(output[0] + first - written, pulse.data() + first - start, end - first);
            }
        }
        written += count;
        if (written == size) finished.store(true, std::memory_order_release);
    }

    bool measure(const std::function<void(const juce::String&)>& print) const
    {
        const auto format = [&](int offset) {
            return juce::String(offset) + " samples (" + juce::String(offset * 1000.0 / spacing, 2) + " ms)";
        };
        bool measured = true;
        for (int beat = 1; beat <= 3; ++beat)
        {
            const auto correlate = [&](const std::vector<float>& samples) -> std::optional<int> {
                const auto start = beat * spacing;
                const auto limit = std::min(written - static_cast<int>(pulse.size()), start + spacing / 2);
                float best = 0;
                int offset = 0;
                for (int pos = start; pos <= limit; ++pos)
                {
                    float dot = 0, energy = 0;
                    for (size_t i = 0; i < pulse.size(); ++i)
                    {
                        const auto sample = samples[static_cast<size_t>(pos) + i];
                        dot += sample * pulse[i];
                        energy += sample * sample;
                    }
                    if (energy < 1.0e-10f) continue;
                    const float score = std::abs(dot) / (0.015625f * std::sqrt(energy * static_cast<float>(pulse.size())));
                    if (score > best) { best = score; offset = pos - start; }
                }
                if (best >= 0.6f) return offset;
                return {};
            };
            const auto raw = correlate(recorded);
            print(raw ? "Digital loopback: " + format(*raw) : "Digital loopback pulse could not be identified.");
            measured &= raw.has_value();
            if (engine)
            {
                const auto returned = correlate(monitored);
                const auto valid = raw && returned && *returned >= *raw;
                print(valid ? "uDAW live monitoring via digital loopback: " + format(*returned - *raw)
                            : "uDAW monitoring pulse could not be identified.");
                measured &= valid;
            }
        }
        return measured;
    }

    juce::Random random {147091};
    std::array<float, 255> pulse {};
    std::vector<float> recorded, monitored;
    const int spacing;
    const bool pulseEnabled;
    std::unique_ptr<Session> engine;
    const double ticksPerSecond = static_cast<double>(juce::Time::getHighResolutionTicksPerSecond());
    int written = 0, late = 0, blocks = 0, previousFrames = 0;
    juce::int64 previous = 0;
    std::atomic<bool> finished {false};
};
}

int runAsioTimingTest(const juce::StringArray& arguments)
{
    std::unique_ptr<juce::AudioIODeviceType> asio(juce::AudioIODeviceType::createAudioIODeviceType_ASIO());
    const auto report = [](const juce::String& line) { std::cout << line.toStdString() << '\n' << std::flush; };
    const auto driver = arguments[1];
    const int rate = arguments[2].getIntValue(), buffer = arguments[3].getIntValue();
    if (!asio || driver.isEmpty() || rate < 8000 || rate > 384000 || buffer < 1 || buffer > 8192)
    {
        report("Usage: --asio-timing-test \"ASIO driver\" sample-rate buffer [--loopback | --monitor]");
        return 1;
    }
    const bool testMonitor = arguments.contains("--monitor");
    const bool testLoopback = testMonitor || arguments.contains("--loopback");
    asio->scanForDevices();
    if (!asio->getDeviceNames(false).contains(driver)) { report("ASIO driver unavailable: " + driver); return 2; }
    std::unique_ptr<juce::AudioIODevice> device(asio->createDevice(driver, driver));
    if (!device) { report("Could not create ASIO device: " + driver); return 2; }
    const auto inputs = device->getInputChannelNames(), outputs = device->getOutputChannelNames();
    const auto loopback = inputs.indexOf("Loopback 1", true);
    if (inputs.isEmpty() || outputs.isEmpty() || (testLoopback && loopback < 0) ||
        (testMonitor && (outputs.size() < 2 || !inputs[loopback + 1].equalsIgnoreCase("Loopback 2"))))
    {
        report("Available inputs: " + inputs.joinIntoString(", "));
        report("Available outputs: " + outputs.joinIntoString(", "));
        return 3;
    }
    juce::BigInteger in, out;
    in.setBit(testLoopback ? loopback : 0);
    out.setBit(0);
    if (testMonitor)
    {
        in.setBit(loopback + 1);
        out.setBit(1);
    }
    if (const auto error = device->open(in, out, rate, buffer); error.isNotEmpty()) { report(error); return 4; }
    const auto actualRate = device->getCurrentSampleRate();
    if (!std::isfinite(actualRate) || actualRate < 8000 || actualRate > 384000) return 4;

    AsioTimingProbe probe(juce::roundToInt(actualRate), testLoopback, testMonitor);

    report(driver + " at " + juce::String(actualRate, 0) + " Hz, " + juce::String(device->getCurrentBufferSizeSamples()) + " samples per buffer");
    report("Driver-reported input/output latency in samples: " + juce::String(device->getInputLatencyInSamples()) + " / " +
           juce::String(device->getOutputLatencyInSamples()));
    if (testLoopback) report("Sending three -36 dBFS test pulses on " + outputs[0] + " and reading " + inputs[loopback]);
    if (testMonitor) report("Monitoring " + inputs[loopback] + " through a dry uDAW track and reading " + inputs[loopback + 1]);
    device->start(&probe);
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 6000;
    while (!probe.finished.load(std::memory_order_acquire) && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::Thread::sleep(20);
    device->stop();
    const int xruns = device->getXRunCount();
    report("Callbacks: " + juce::String(probe.blocks) + ", late callback intervals: " + juce::String(probe.late) +
           ", device x-runs: " + (xruns >= 0 ? juce::String(xruns) : juce::String("unavailable")));
    if (probe.engine)
        report("uDAW callback conflicts: " + juce::String(static_cast<juce::int64>(probe.engine->audioCallbackConflicts())));
    device->close();
    if (!probe.finished.load()) return 5;
    if (testLoopback && !probe.measure(report)) return 6;
    return 0;
}

int runRecordingInputTest(const juce::String& deviceName)
{
    using Device = RecordingDevices;
    using Availability = Device::Availability;
    if (deviceName.isNotEmpty())
    {
        Device recording;
        auto catalog = recording.scan();
        if (catalog.find(deviceName) == nullptr)
            return 113;
        const Device::EnabledInputs enabled {juce::StringArray {deviceName}};
        recording.inspectAsioInputs(catalog, enabled, nullptr);
        if (catalog.availability(deviceName, 0, enabled) != Availability::available)
            return 114;
        if (deviceName == Device::loopbackInput)
        {
            Arrangement playback;
            playback.tracks.emplace_back().inputDevice = deviceName;
            std::vector<RecordRoute> routes;
            if (recording.open(playback, {0}, enabled, routes).isNotEmpty() || routes.size() != 1 || !routes.front().available(0, 0))
                return 117;
        }
        return 0;
    }

    {
        // Two different ASIO routes. Probing a single-client capture driver
        // again would fail while the existing endpoint is monitoring.
        struct MockAsio
        {
            juce::String name, error;
            juce::Array<double> rates {48000.0};
            juce::StringArray channels {"Left", "Right"};
            MockAsio* asioInput(const juce::String& driver) { return driver == name ? this : nullptr; }
            juce::String getLastError() const { return error; }
            juce::Array<double> getAvailableSampleRates() const { return rates; }
            juce::StringArray getInputChannelNames() const { return channels; }
            double getCurrentSampleRate() const { return 48000; }
        };
        MockAsio capture {"USB capture", {}};
        const std::array endpoints {&capture};
        Device::Input input {Device::asioRoute(capture.name), {}, capture.name, false, {}};
        int probes = 0;
        const auto inspect = [&] {
            inspectAsioInput(input, endpoints, [&](const juce::String&) {
                ++probes;
                return std::unique_ptr<MockAsio>{};
            });
        };
        inspect();
        if (probes != 0 || !input.inspected || input.channels != capture.channels ||
            input.supportedRates != capture.rates || input.preferredRate != 48000) return 4690;
        capture.error = "Driver busy";
        inspect();
        if (input.inspected || input.unavailableReason != capture.error || !input.channels.isEmpty() ||
            !input.supportedRates.isEmpty() || input.preferredRate != 0) return 4691;
        capture.error.clear();
        capture.rates.clear();
        inspect();
        if (input.inspected || input.unavailableReason != studio::tr("The input has no supported sample rate.")) return 4692;
        capture.rates.add(48000);
        capture.channels.clear();
        inspect();
        if (input.inspected || input.unavailableReason != studio::tr("No available channels")) return 4693;
        capture.name = "Other interface";
        inspect();
        if (probes != 1 || input.inspected || input.unavailableReason != studio::tr("Could not create the ASIO input device."))
            return 4694;
        inspectAsioInput(input, endpoints, [](const juce::String&) { return std::make_unique<MockAsio>(); });
        if (!input.inspected || input.unavailableReason.isNotEmpty() || input.channels.size() != 2) return 4695;
    }
    {
        AsioTimingProbe probe(8000, true, true);
        probe.written = static_cast<int>(probe.recorded.size());
        const auto ignore = [](const juce::String&) {};
        if (probe.measure(ignore)) return 118;
        for (int beat = 1; beat <= 3; ++beat)
            std::copy(probe.pulse.begin(), probe.pulse.end(), probe.recorded.begin() + beat * probe.spacing + 16);
        if (probe.measure(ignore)) return 118;
        for (int beat = 1; beat <= 3; ++beat)
            std::copy(probe.pulse.begin(), probe.pulse.end(), probe.monitored.begin() + beat * probe.spacing + 32);
        if (!probe.measure(ignore)) return 118;
    }

    const auto app = juce::String(studio::RecordingInput::applicationPrefix) + "Fixture.exe (PID 42) [abc]";
    const Device::Catalog catalog {
        {{"Windows input", {"Mic"}, {}, true, {}}, {"ASIO: USB interface", {"Channel 1", "Channel 2"}, "USB interface", true, {}},
         {"Unplugged input", {}, {}, true, "unplugged"}, {Device::loopbackInput, {"Left", "Right"}, {}, true, {}},
         {app, {"Left", "Right"}, {}, true, {}}},
        "Windows input"
    };
    const Device::EnabledInputs onlyAsio {juce::StringArray {"ASIO: USB interface"}};
    const auto available = [&](const juce::String& name, int channel, const Device::EnabledInputs& enabled) {
        return catalog.availability(name, channel, enabled);
    };
    if (!Device::isLoopback(app) || !Device::routeName(app).endsWith("(PID 42)") ||
        available(app, 0, {}) != Availability::disabled ||
        available(app, 0, juce::StringArray{Device::loopbackInput}) != Availability::disabled ||
        catalog.availability(app, 0, juce::StringArray{app}, true) != Availability::available ||
        available(app + "stale", 0, juce::StringArray{app}) != Availability::unavailable ||
        available(Device::defaultInput, 0, {}) != Availability::available ||
        available(Device::loopbackInput, 0, {}) != Availability::disabled ||
        catalog.availability(Device::loopbackInput, 0, juce::StringArray{Device::loopbackInput}, true) != Availability::available ||
        available("ASIO: USB interface", 0, {}) != Availability::disabled ||
        available(Device::defaultInput, 0, onlyAsio) != Availability::disabled ||
        available("ASIO: USB interface", 1, onlyAsio) != Availability::available ||
        available("ASIO: USB interface", 2, onlyAsio) != Availability::unavailable ||
        available("Unplugged input", 0, {}) != Availability::unavailable ||
        catalog.availability(Device::defaultInput, 0, {}, true) != Availability::unavailable ||
        catalog.availability("ASIO: USB interface", 0, onlyAsio, true) != Availability::available ||
        catalog.availability("ASIO: USB interface", 1, onlyAsio, true) != Availability::unavailable)
        return 115;
    const auto clock = std::make_shared<InputClock>();
    InputQueue left(clock), right(clock);
    left.prepare(48000, 0, 256);
    right.prepare(48000, 0, 256);
    std::array<float, 3712> packet {};
    for (size_t i = 0; i < packet.size(); ++i)
        packet[i] = static_cast<float>(i) / static_cast<float>(packet.size());
    left.push(packet.data(), 0, 3200);
    right.push(packet.data(), 0, 3200);
    clock->publish(3200);
    std::array<float, 256> leftOut {}, rightOut {};
    left.beginReadBatch(1, 256.0 / 44100);
    left.read(leftOut.data(), static_cast<int>(leftOut.size()), 44100);
    left.push(packet.data() + 3200, 3200, 512);
    right.push(packet.data() + 3200, 3200, 512);
    clock->publish(3712);
    right.beginReadBatch(1, 256.0 / 44100);
    right.read(rightOut.data(), static_cast<int>(rightOut.size()), 44100);
    if (leftOut != rightOut || leftOut.back() <= leftOut.front())
        return 116;
    // A shared producer loss must be visible to both consumers. A later gap
    // must stop at the last complete block, even if the endpoint still runs.
    clock->droppedFrames.fetch_add(32);
    for (auto* queue : {&left, &right})
    {
        queue->beginReadBatch(2, 256.0 / 44100);
        if (queue->readForTake(leftOut.data(), 256, 44100)) return 4525;
    }
    bool starved = false;
    for (int batch = 3; batch <= 20; ++batch)
    {
        left.beginReadBatch(batch, 256.0 / 44100);
        if (!left.readForTake(leftOut.data(), 256, 44100)) starved = true;
    }
    if (!starved || !left.available()) return 4526;
    left.push(packet.data(), 3712, 3200);
    clock->publish(6912);
    left.beginReadBatch(21, 256.0 / 44100);
    if (!left.readForTake(leftOut.data(), 256, 44100)) return 4527;
    left.push(packet.data(), 6912, 3200);
    clock->publish(10112);
    left.beginReadBatch(22, 256.0 / 44100);
    if (left.readForTake(leftOut.data(), 256, 44100)) return 4528;
    {
        constexpr int packetFrames = 128;
        constexpr int outputFrames = 256;
        constexpr double sampleRate = 48000.;
        auto stream = std::make_shared<InputClock>();
        InputQueue queue(stream);
        queue.prepare(sampleRate, 0, packetFrames);
        std::array<float, packetFrames> input {};
        std::array<float, outputFrames> output {};
        size_t written = 0;
        const auto produce = [&](int packets, float level) {
            input.fill(level);
            for (int i = 0; i < packets; ++i)
            {
                queue.push(input.data(), written, input.size());
                written += input.size();
                stream->publish(written);
            }
        };
        const auto consume = [&](uint64_t batch) {
            queue.beginReadBatch(batch, outputFrames / sampleRate);
            return queue.readForTake(output.data(), outputFrames, sampleRate);
        };
        const auto allSamplesAre = [&](float level) {
            return std::all_of(output.begin(), output.end(), [level](float sample) { return sample == level; });
        };

        if (queue.isPrimedForTest()) return 4543;
        produce(3, .25f);
        // Three packets satisfy the device-open check but are four frames below the consumer's desired fill.
        if (!queue.primedForTake() || !consume(1) || queue.isPrimedForTest() || !allSamplesAre(0.f))
            return 4544;
        produce(1, .25f);
        if (!consume(2) || !queue.isPrimedForTest() || !allSamplesAre(.25f)) return 4545;

        // A producer drop invalidates the take block even when the ring can still fill the output.
        stream->droppedFrames.fetch_add(packetFrames);
        produce(2, .25f);
        if (consume(3) || !queue.isPrimedForTest() || !allSamplesAre(.25f)) return 4546;
        if (consume(4) || queue.isPrimedForTest() || !queue.available()) return 4547;

        produce(3, .5f);
        if (!consume(5) || queue.isPrimedForTest() || !allSamplesAre(0.f)) return 4548;
        produce(1, .5f);
        if (!consume(6) || !queue.isPrimedForTest() || !allSamplesAre(.5f)) return 4549;
    }
    // Exercise both callback orderings, including a producer backlog when the monitor is first armed.
    for (const auto [packetFrames, outputFrames] : {std::pair{128, 512}, std::pair{480, 128}, std::pair{256, 256}})
    {
        auto stream = std::make_shared<InputClock>();
        InputQueue queue(stream);
        queue.prepare(48000, 0, packetFrames);
        std::vector<float> ramp(48000);
        for (size_t i = 0; i < ramp.size(); ++i)
            ramp[i] = static_cast<float>(i + 1);
        int written = 0;
        std::vector<float> output(static_cast<size_t>(outputFrames));
        for (int callback = 0; callback < 60; ++callback)
        {
            const int end = ((12000 + callback * outputFrames) / packetFrames) * packetFrames;
            queue.push(ramp.data() + written, written, end - written);
            written = end;
            stream->publish(written);
            queue.beginReadBatch(callback + 1, outputFrames / 48000.0);
            queue.read(output.data(), outputFrames, 48000);
            if (output.front() <= 0 || output.back() <= output.front() ||
                written - output.front() > 2 * packetFrames + outputFrames + 8)
                return 118;
        }
    }
    return 0;
}
#endif
