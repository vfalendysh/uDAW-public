#if defined(_WIN32) && !defined(NOMINMAX)
 #define NOMINMAX
#endif
#include "NamLoader.h"
#include "../../Shared/UserWorkspace.h"
#include "../../Shared/Ui/PluginParameterDraft.h"
#include "../../Shared/Ui/InstrumentPanel.h"
#include "../../Shared/Ui/PluginPresetPanel.h"

#include <get_dsp.h>
#include <mutex>
#include <numbers>
#include <type_traits>
#include <variant>

#ifdef min
 #undef min
#endif
#ifdef max
 #undef max
#endif

// The standalone resampler headers still expect these two iPlug constants.
namespace iplug { inline constexpr auto PI = std::numbers::pi; }
namespace dsp { inline constexpr auto DEFAULT_BLOCK_SIZE = 256; }
#include <dsp/ResamplingContainer/ResamplingContainer.h>

namespace studio
{
namespace
{
// Lanczos lookup tables are lazily initialized and shared by all instances.
std::mutex converterSetup;

void validateCaptureModel(const nlohmann::json& model)
{
    const auto& version = model.at("version");
    const auto& architecture = model.at("architecture");
    const auto& config = model.at("config");
    const auto& weights = model.at("weights");
    if (!version.is_string() || !architecture.is_string() || !config.is_object() || !weights.is_array())
        throw std::invalid_argument("Invalid NAM model");
    if (const auto rate = model.find("sample_rate"); rate != model.end()
        && (!rate->is_number() || rate->get<double>() < 8000 || rate->get<double>() > 384000))
        throw std::invalid_argument("Invalid NAM model sample rate");

    const auto channelCount = [&config](const char* key) -> int64_t {
        const auto setting = config.find(key);
        if (setting == config.end()) return 1;
        if (!setting->is_number_integer() || (*setting != 1 && *setting != 2))
            throw std::invalid_argument("Unsupported NAM channel count");
        return setting->get<int64_t>();
    };
    const auto in = channelCount("in_channels");
    const auto out = channelCount("out_channels");
    const auto dimension = [&config, &weights](const char* key, int minimum) -> int64_t {
        const auto& value = config.at(key);
        if (!value.is_number_integer() || value < minimum || value > weights.size())
            throw std::invalid_argument("Invalid NAM model dimensions");
        return value.get<int64_t>();
    };

    if (architecture == "LSTM")
    {
        const auto layers = dimension("num_layers", 0);
        const auto inputs = dimension("input_size", 1);
        const auto hidden = dimension("hidden_size", layers == 0 ? 0 : 1);
        if (inputs != in || hidden > 512 || layers > 32)
            throw std::invalid_argument("Unsupported NAM LSTM dimensions");

        const auto firstLayer = 4 * hidden * (inputs + hidden) + 6 * hidden;
        const auto nextLayer = 8 * hidden * hidden + 6 * hidden;
        const auto head = out * (hidden + 1);
        const auto expected = layers == 0 ? head : head + firstLayer + (layers - 1) * nextLayer;
        if (weights.size() != static_cast<size_t>(expected))
            throw std::invalid_argument("Invalid NAM LSTM weights");
    }
    else if (architecture == "Linear")
    {
        const auto field = dimension("receptive_field", 1);
        const auto bias = config.at("bias").get<bool>();
        if (weights.size() != static_cast<size_t>(field * in * out + (bias ? out : 0)))
            throw std::invalid_argument("Invalid NAM linear weights");
    }
}

template<int In, int Out>
using Converter = dsp::ResamplingContainer<float, In, 12, Out>;

class CapturePlayer
{
public:
    explicit CapturePlayer(std::unique_ptr<nam::DSP> source) : model(std::move(source)) {}

    int inputs() const { return model->NumInputChannels(); }
    int outputs() const { return model->NumOutputChannels(); }
    double modelRate() const
    {
        const auto rate = model->GetExpectedSampleRate();
        return rate > 0 ? rate : 48000.0;
    }

    void prepare(double hostRate, int frames)
    {
        const auto rate = modelRate();
        if (!std::isfinite(rate) || rate < 8000 || rate > 384000 || !juce::isPositiveAndBelow(inputs() - 1, 2) ||
            !juce::isPositiveAndBelow(outputs() - 1, 2))
            throw std::runtime_error("Unsupported sample rate or channel count");

        conversion = std::monostate{};
        delay = 0;
        if (hostRate == rate || model->SupportsArbitrarySampleRate())
        {
            model->ResetAndPrewarm(hostRate, frames);
            return;
        }

        model->ResetAndPrewarm(rate, static_cast<int>(std::ceil(frames * rate / hostRate)));
        if (inputs() == 2)
        {
            if (outputs() == 2) prepareConverter<2, 2>(rate, hostRate, frames);
            else prepareConverter<2, 1>(rate, hostRate, frames);
        }
        else if (outputs() == 2) prepareConverter<1, 2>(rate, hostRate, frames);
        else prepareConverter<1, 1>(rate, hostRate, frames);
    }

    void process(float** input, float** output, int frames)
    {
        const auto render = [processor = model.get()](float** in, float** out, int count) {
            processor->process(in, out, count);
        };
        std::visit([&](auto& converter) {
            if constexpr (std::is_same_v<std::decay_t<decltype(converter)>, std::monostate>)
                render(input, output, frames);
            else
                converter->ProcessBlock(input, output, frames, render);
        }, conversion);
    }

    int delay = 0;

private:
    template<int In, int Out>
    void prepareConverter(double targetRate, double sourceRate, int frames)
    {
        const std::scoped_lock setup(converterSetup);
        auto converter = std::make_unique<Converter<In, Out>>(targetRate);
        converter->Reset(sourceRate, frames);
        delay = converter->GetLatency();
        conversion = std::move(converter);
    }

    std::unique_ptr<nam::DSP> model;
    std::variant<std::monostate, std::unique_ptr<Converter<1, 1>>, std::unique_ptr<Converter<1, 2>>,
                 std::unique_ptr<Converter<2, 1>>, std::unique_ptr<Converter<2, 2>>> conversion;
};
}

struct NamLoader::Capture
{
    juce::String name;
    juce::MemoryBlock compressed;
    int bytes = 0;
};

struct NamLoader::Engine
{
    Engine(std::shared_ptr<const Capture> origin, const nlohmann::json& model, double rate)
        : capture(std::move(origin)), first(nam::get_dsp(model, {false})), sampleRate(rate),
          tail(model.at("architecture") == "Linear"
                   ? (model.at("config").at("receptive_field").get<int>() - 1) / first.modelRate()
                   : 0.1)
    {
        if (first.inputs() == 1 && first.outputs() == 1)
            second = std::make_unique<CapturePlayer>(nam::get_dsp(model, {false}));
        reset();
        // At most 48:1 with the supported rates and 12-frame Lanczos filters.
        if (first.delay < 0 || first.delay >= dryCapacity)
            throw std::runtime_error("Unsupported resampling latency");
    }

    void reset()
    {
        first.prepare(sampleRate, modelBlock);
        if (second) second->prepare(sampleRate, modelBlock);
    }

    void process(juce::AudioBuffer<float>& audio, int offset, int frames, int inputChannels,
                 int outputChannels, float inGain, float outGain, float& inputMax, float& outputMax)
    {
        auto* left = input.getWritePointer(0);
        auto* right = input.getWritePointer(1);
        const auto* inLeft = audio.getReadPointer(0, offset);
        const auto* inRight = inputChannels == 2 ? audio.getReadPointer(1, offset) : inLeft;
        for (int i = 0; i < frames; ++i)
        {
            left[i] = inLeft[i] * inGain;
            right[i] = inRight[i] * inGain;
            inputMax = std::max({inputMax, std::abs(left[i]), std::abs(right[i])});
        }
        if (first.inputs() == 1 && first.outputs() == 2 && inputChannels == 2)
            for (int i = 0; i < frames; ++i) left[i] = 0.5f * (left[i] + right[i]);

        std::array in {left, right};
        std::array out {output.getWritePointer(0), output.getWritePointer(1)};
        first.process(in.data(), out.data(), frames);
        const auto stereo = first.outputs() == 2 || (second && inputChannels == 2);
        if (second && inputChannels == 2)
            second->process(in.data() + 1, out.data() + 1, frames);

        auto* outLeft = audio.getWritePointer(0, offset);
        auto* outRight = outputChannels == 2 ? audio.getWritePointer(1, offset) : nullptr;
        for (int i = 0; i < frames; ++i)
        {
            const auto modelLeft = std::isfinite(out[0][i]) ? out[0][i] * outGain : 0.f;
            const auto modelRight = stereo && std::isfinite(out[1][i]) ? out[1][i] * outGain : modelLeft;
            outLeft[i] = outRight ? modelLeft : 0.5f * (modelLeft + modelRight);
            if (outRight) outRight[i] = modelRight;
            outputMax = std::max({outputMax, std::abs(modelLeft), std::abs(modelRight)});
        }
    }

    const std::shared_ptr<const Capture> capture;
    CapturePlayer first;
    std::unique_ptr<CapturePlayer> second;
    const double sampleRate, tail;
    juce::AudioBuffer<float> input {2, modelBlock}, output {2, modelBlock};
};

struct NamLoader::RewindThread final : juce::TimeSliceThread
{
    RewindThread() : juce::TimeSliceThread("NAM reset preparation") { startThread(); }
};

NamLoader::NamLoader()
    : inputGain(amount("input", "Input", -24, 24, 0.1f, 0, "dB")),
      outputGain(amount("output", "Output", -36, 12, 0.1f, 0, "dB"))
{
    rewindThread->addTimeSliceClient(this);
}

NamLoader::~NamLoader() { rewindThread->removeTimeSliceClient(this); }

void NamLoader::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.nam-loader", "NAM Loader", 357);
}

bool NamLoader::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto in = layout.getMainInputChannelSet(), out = layout.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono && out == mono) || (in == mono && out == stereo) || (in == stereo && out == stereo);
}

NamLoader::ModelSlot NamLoader::build(std::shared_ptr<const Capture> capture, double rate, bool prepareSpare)
{
    juce::MemoryInputStream source(capture->compressed, false);
    juce::GZIPDecompressorInputStream data(source);
    juce::MemoryBlock text(static_cast<size_t>(capture->bytes));
    char trailing;
    if (data.read(text.getData(), capture->bytes) != capture->bytes || data.read(&trailing, 1) > 0)
        throw std::runtime_error("Invalid capture data");
    const auto* begin = static_cast<const char*>(text.getData());
    const auto model = nlohmann::json::parse(begin, begin + text.getSize());
    validateCaptureModel(model);
    ModelSlot slot;
    slot.live = std::make_shared<Engine>(capture, model, rate);
    if (prepareSpare) slot.spare = std::make_shared<Engine>(std::move(capture), model, rate);
    return slot;
}

juce::String NamLoader::loadCapture(const juce::File& file) { return loadCapture(file, false); }

juce::String NamLoader::loadCapture(const juce::File& file, bool preview)
{
    if (!file.hasFileExtension(".nam")) return tr("Choose a .nam capture.");
    juce::FileInputStream stream(file);
    const auto length = stream.getTotalLength();
    if (!stream.openedOk() || length <= 0 || length > maximumCaptureBytes)
        return tr("Could not read this NAM capture.");
    auto capture = std::make_shared<Capture>();
    capture->name = file.getFileNameWithoutExtension().substring(0, 200);
    capture->bytes = static_cast<int>(length);
    juce::MemoryBlock raw(static_cast<size_t>(length));
    if (stream.read(raw.getData(), capture->bytes) != capture->bytes) return tr("Could not read this NAM capture.");
    {
        juce::MemoryOutputStream destination(capture->compressed, false);
        juce::GZIPCompressorOutputStream encoder(destination);
        if (!encoder.write(raw.getData(), raw.getSize())) return tr("Could not store this NAM capture.");
    }
    if (capture->compressed.getSize() > maximumEmbeddedBytes) return tr("This NAM capture is too large to save in a project.");
    const juce::ScopedLock edit(edits);
    try { setModel(build(std::move(capture), hostRate.load(std::memory_order_relaxed)), preview); }
    catch (const std::exception&) { return tr("This NAM capture is invalid or uses an unsupported model."); }
    return {};
}

NamLoader::Engine* NamLoader::activeModel() const { return (auditioning ? audition : committed).live.get(); }

void NamLoader::setModel(ModelSlot model, bool preview)
{
    {
        juce::SpinLock::ScopedLockType lock(engineLock);
        if (preview)
        {
            std::swap(audition, model);
            auditioning = true;
        }
        else std::swap(committed, model);
    }
    reportLatency();
    if (!preview) updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

void NamLoader::reportLatency()
{
    auto delay = 0;
    double tail = 0;
    {
        juce::SpinLock::ScopedLockType lock(engineLock);
        if (auto* engine = activeModel())
        {
            delay = engine->first.delay;
            tail = engine->tail;
        }
    }
    tailSeconds.store(tail, std::memory_order_relaxed);
    dryLatency.store(delay, std::memory_order_relaxed);
    const auto changedLatency = getLatencySamples() != delay;
    if (changedLatency) setLatencySamples(delay);
}

void NamLoader::setPreviewGains(const GainDraft& values)
{
    juce::SpinLock::ScopedLockType lock(engineLock);
    auditionGains = values;
}

void NamLoader::finishPreview(bool keep)
{
    const juce::ScopedLock edit(edits);
    ModelSlot retired;
    bool changed = false;
    {
        juce::SpinLock::ScopedLockType lock(engineLock);
        changed = keep && auditioning;
        if (changed) std::swap(committed, audition);
        std::swap(audition, retired);
        auditioning = false;
        auditionGains.reset();
    }
    reportLatency();
    if (changed) updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

std::pair<juce::String, double> NamLoader::captureInfo() const
{
    juce::SpinLock::ScopedLockType lock(engineLock);
    if (const auto* engine = activeModel()) return {engine->capture->name, engine->first.modelRate()};
    return {};
}

void NamLoader::prepareToPlay(double sampleRate, int)
{
    if (!std::isfinite(sampleRate) || sampleRate < 8000 || sampleRate > 384000) return;
    if (hostRate.load(std::memory_order_acquire) == sampleRate)
    {
        reset();
        return;
    }

    const juce::ScopedLock edit(edits);
    std::shared_ptr<Engine> saved, preview;
    {
        juce::SpinLock::ScopedLockType lock(engineLock);
        saved = committed.live;
        preview = audition.live;
    }
    const auto refresh = [sampleRate](const auto& engine) -> ModelSlot {
        if (!engine) return {};
        try { return build(engine->capture, sampleRate); }
        catch (const std::exception&) { return {}; }
    };
    auto next = refresh(saved);
    auto nextPreview = refresh(preview);
    {
        juce::SpinLock::ScopedLockType lock(engineLock);
        hostRate.store(sampleRate, std::memory_order_release);
        std::swap(committed, next);
        std::swap(audition, nextPreview);
    }
    clearDryPending.store(true, std::memory_order_release);
    reportLatency();
}

void NamLoader::reset()
{
    rewindRequested.store(true, std::memory_order_release);
    clearDryPending.store(true, std::memory_order_release);
    inputPeak.store(0, std::memory_order_relaxed);
    outputPeak.store(0, std::memory_order_relaxed);
}

void NamLoader::rewind(ModelSlot& slot)
{
    if (!slot.used || slot.waiting) return;
    if (slot.spare && !slot.refill)
    {
        slot.live.swap(slot.spare);
        slot.used = false;
    }
    else
        slot.waiting = true;
    slot.refill = true;
}

int NamLoader::useTimeSlice()
{
    ModelSlot* target = nullptr;
    std::shared_ptr<Engine> source;
    {
        const juce::SpinLock::ScopedTryLockType lock(engineLock);
        if (lock.isLocked())
        {
            if (committed.refill) target = &committed;
            else if (audition.refill) target = &audition;
            if (target) source = target->live;
        }
    }
    if (!source) return 20;

    std::shared_ptr<Engine> fresh;
    try { fresh = build(source->capture, source->sampleRate, false).live; }
    catch (const std::exception&) {}

    {
        juce::SpinLock::ScopedLockType lock(engineLock);
        if (target->live == source && target->refill)
        {
            target->spare.swap(fresh);
            target->refill = false;
            if (target->waiting && target->spare)
            {
                target->live.swap(target->spare);
                target->used = false;
                target->refill = true;
            }
            target->waiting = false;
        }
    }
    return 0;
}

void NamLoader::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (audio.getNumChannels() == 0 || audio.getNumSamples() == 0) return;
    trackDry(audio, 0, audio.getNumSamples(), 0, false);
    renderModel(audio);
}

void NamLoader::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (audio.getNumChannels() == 0 || audio.getNumSamples() == 0) return;
    const auto delay = dryLatency.load(std::memory_order_relaxed);
    const auto channels = std::min(audio.getNumChannels(), 2);
    const auto lastInput = std::max(0, std::min(channels, getMainBusNumInputChannels()) - 1);
    for (int offset = 0; offset < audio.getNumSamples(); offset += modelBlock)
    {
        const auto frames = std::min(audio.getNumSamples() - offset, modelBlock);
        for (int ch = 0; ch < channels; ++ch)
            bypassWork.copyFrom(ch, 0, audio, std::min(ch, lastInput), offset, frames);
        juce::AudioBuffer<float> wet(bypassWork.getArrayOfWritePointers(), channels, frames);
        renderModel(wet);
        trackDry(audio, offset, frames, delay, true);
    }
}

void NamLoader::trackDry(juce::AudioBuffer<float>& audio, int offset, int frames, int delay, bool bypassed)
{
    if (clearDryPending.exchange(false, std::memory_order_acq_rel)) dryHead = dryReady = 0;
    auto* left = audio.getWritePointer(0, offset);
    auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1, offset) : nullptr;
    const bool stereoInput = right && getMainBusNumInputChannels() > 1;
    for (int i = 0; i < frames; ++i)
    {
        const GainDraft incoming {left[i], stereoInput ? right[i] : left[i]};
        dryHistory[dryHead] = incoming;
        if (bypassed)
        {
            const auto read = (dryHead + dryCapacity - delay) % dryCapacity;
            const auto sample = dryReady >= delay ? dryHistory[read] : GainDraft{};
            left[i] = sample[0];
            if (right) right[i] = sample[1];
        }
        if (++dryHead == dryCapacity) dryHead = 0;
        dryReady = std::min(dryCapacity, dryReady + 1);
    }
}

void NamLoader::renderModel(juce::AudioBuffer<float>& audio)
{
    juce::ScopedNoDenormals guard;
    const auto inputChannels = getTotalNumInputChannels(), outputChannels = getTotalNumOutputChannels();
    if (audio.getNumSamples() == 0 || audio.getNumChannels() < outputChannels || inputChannels == 0) return;
    float inPeak = 0, outPeak = 0;
    {
        const juce::SpinLock::ScopedTryLockType lock(engineLock);
        if (lock.isLocked() && rewindRequested.exchange(false, std::memory_order_acq_rel))
        {
            rewind(committed);
            rewind(audition);
        }
        auto* slot = lock.isLocked() ? &(auditioning ? audition : committed) : nullptr;
        if (slot && slot->waiting)
        {
            audio.clear();
        }
        else if (auto* engine = slot ? slot->live.get() : nullptr)
        {
            slot->used = true;
            const auto inDb = auditionGains ? inputGain->convertFrom0to1((*auditionGains)[0]) : inputGain->get();
            const auto outDb = auditionGains ? outputGain->convertFrom0to1((*auditionGains)[1]) : outputGain->get();
            const auto inGain = juce::Decibels::decibelsToGain(inDb), outGain = juce::Decibels::decibelsToGain(outDb);
            for (int offset = 0; offset < audio.getNumSamples(); offset += modelBlock)
                engine->process(audio, offset, std::min(modelBlock, audio.getNumSamples() - offset),
                                inputChannels, outputChannels, inGain, outGain, inPeak, outPeak);
        }
        else
        {
            inPeak = audio.getMagnitude(0, 0, audio.getNumSamples());
            if (inputChannels == 2)
                inPeak = std::max(inPeak, audio.getMagnitude(1, 0, audio.getNumSamples()));
            outPeak = inPeak;
            if (inputChannels == 1 && outputChannels == 2)
                audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
        }
    }
    const auto release = static_cast<float>(std::exp(-audio.getNumSamples() / (0.22 * std::max(getSampleRate(), 1.0))));
    inputPeak.store(std::max(inPeak, inputPeak.load(std::memory_order_relaxed) * release), std::memory_order_relaxed);
    outputPeak.store(std::max(outPeak, outputPeak.load(std::memory_order_relaxed) * release), std::memory_order_relaxed);
}

void NamLoader::getStateInformation(juce::MemoryBlock& state)
{
    std::shared_ptr<const Capture> capture;
    {
        juce::SpinLock::ScopedLockType lock(engineLock);
        if (committed.live) capture = committed.live->capture;
    }
    juce::MemoryOutputStream stream(state, false);
    stream.writeInt(1);
    writeParameters(stream);
    stream.writeString(capture ? capture->name : juce::String{});
    stream.writeInt(capture ? capture->bytes : 0);
    if (capture) stream.write(capture->compressed.getData(), capture->compressed.getSize());
}

void NamLoader::setStateInformation(const void* data, int size)
{
    if (!data || size < 17 || size > maximumEmbeddedBytes + 1024) return;
    juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
    if (stream.readInt() != 1) return;
    const GainDraft gains {stream.readFloat(), stream.readFloat()};
    if (!std::all_of(gains.begin(), gains.end(), [](float x) { return std::isfinite(x) && x >= 0 && x <= 1; })) return;
    const auto name = stream.readString();
    if (stream.getNumBytesRemaining() < 4) return;
    const auto bytes = stream.readInt(), packed = static_cast<int>(stream.getNumBytesRemaining());
    if (name.length() > 200 || bytes < 0 || bytes > maximumCaptureBytes || packed > maximumEmbeddedBytes ||
        (bytes == 0) != (packed == 0) || (bytes == 0 && name.isNotEmpty())) return;

    const juce::ScopedLock edit(edits);
    ModelSlot restored;
    if (bytes != 0)
    {
        auto capture = std::make_shared<Capture>();
        capture->name = name;
        capture->bytes = bytes;
        stream.readIntoMemoryBlock(capture->compressed, packed);
        try { restored = build(std::move(capture), hostRate.load(std::memory_order_relaxed)); }
        catch (const std::exception&) { return; }
    }
    finishPreview(false);
    inputGain->setValueNotifyingHost(gains[0]);
    outputGain->setValueNotifyingHost(gains[1]);
    setModel(std::move(restored), false);
}

class NamLoaderEditor final : public juce::AudioProcessorEditor, private juce::Timer,
                              public juce::FileDragAndDropTarget
{
    using Controls = instrumentPanel::SpaceControls;
    static constexpr auto padding = SettingsPanel::padding;

    class Display final : public juce::Component
    {
    public:
        explicit Display(NamLoader& processor) : effect(processor)
        {
            setComponentID("nam-screen");
            setTitle(tr("Capture and signal levels"));
        }

        void paint(juce::Graphics& g) override
        {
            const auto frame = getLocalBounds();
            reverbLab::screen(g, frame.toFloat());
            auto area = frame.reduced(reverbLab::screenGlassInset + padding);
            const auto [name, rate] = effect.captureInfo();
            drawText(g, area.removeFromTop(21), rate > 0 ? name : tr("No capture loaded"), 18, reverbLab::mint, true);
            area.removeFromTop(padding);
            const auto rateText = juce::String(rate * .001, 3).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " kHz";
            drawText(g, area.removeFromTop(18), rate > 0 ? rateText : tr("Open a .nam file to load a capture."), 12,
                     reverbLab::mint.withAlpha(.75f));

            constexpr int rowHeight = 25;
            auto meters = area.withSizeKeepingCentre(area.getWidth(), 2 * rowHeight + padding);
            drawMeter(g, meters.removeFromTop(rowHeight), tr("Input"), effect.inputPeak.load(std::memory_order_relaxed));
            meters.removeFromTop(padding);
            drawMeter(g, meters, tr("Output"), effect.outputPeak.load(std::memory_order_relaxed));
            if (error.isNotEmpty()) drawText(g, area.removeFromBottom(18), error, 12, reverbLab::amber);
        }

        juce::String error;

    private:
        static void drawText(juce::Graphics& g, juce::Rectangle<int> bounds, const juce::String& caption,
                             float height, juce::Colour colour, bool bold = false)
        {
            g.setColour(colour);
            g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), height, bold ? juce::Font::bold : 0));
            g.drawFittedText(caption, bounds, juce::Justification::centredLeft, 1);
        }

        static void drawMeter(juce::Graphics& g, juce::Rectangle<int> row, const juce::String& label, float peak)
        {
            const auto db = juce::Decibels::gainToDecibels(peak, -60.f);
            drawText(g, row.removeFromLeft(60), label, 13, reverbLab::mint);
            drawText(g, row.removeFromRight(68), peak > 0.f ? juce::String(db, 1) + " dB" : "-inf dB",
                     12, db >= 0.f ? reverbLab::amber : reverbLab::mint.withAlpha(.75f));
            const auto bar = row.withTrimmedRight(padding).toFloat().reduced(0, 6);
            constexpr int segments = 40;
            const auto pitch = bar.getWidth() / segments;
            const auto active = juce::roundToInt(segments * juce::jlimit(0.f, 1.f, (db + 60.f) / 60.f));
            for (int i = 0; i < segments; ++i)
            {
                const auto colour = i >= segments - 4 ? reverbLab::amber : reverbLab::mint;
                g.setColour(colour.withAlpha(i < active ? .9f : .12f));
                g.fillRoundedRectangle(bar.getX() + i * pitch, bar.getY(), pitch - 2.f, bar.getHeight(), 1.f);
            }
        }

        NamLoader& effect;
    };

public:
    explicit NamLoaderEditor(NamLoader& source)
        : AudioProcessorEditor(source), effect(source), draft(source), display(source)
    {
        addAndMakeVisible(page);
        page.useInstrumentHeader();
        page.addAndMakeVisible(display);
        const std::array parameters {effect.inputGain, effect.outputGain};
        for (size_t i = 0; i < parameters.size(); ++i)
        {
            auto& parameter = *parameters[i];
            auto& dial = dials[i];
            auto& label = labels[i];
            instrumentPanel::styleHardwareDial(dial, label, look, parameter);
            dial.setComponentID("nam-" + parameter.paramID);
            page.addAndMakeVisible(dial);
            page.addAndMakeVisible(label);
            attachments[i] = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(parameter), dial);
        }

        for (auto* button : {&open, &clear, &cancel, &ok})
        {
            setUiTitle(*button, button->getButtonText());
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        open.setComponentID("nam-open");
        clear.setComponentID("nam-clear");
        cancel.setComponentID("nam-cancel");
        instrumentPanel::useFooterIcon(cancel, instrumentPanel::FooterAction::cancel);
        instrumentPanel::useFooterIcon(ok, instrumentPanel::FooterAction::accept);
        instrumentPanel::useFooterIcon(open, instrumentPanel::FooterAction::open);
        instrumentPanel::useFooterIcon(clear, instrumentPanel::FooterAction::clear);
        ok.setComponentID("nam-ok");
        ok.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        setUiTooltip(open, "Open a Neural Amp Modeler capture (.nam).");
        setUiTooltip(clear, "Remove the loaded capture.");
        open.onClick = [this] { choose(); };
        clear.onClick = [this] {
            const juce::ScopedLock edit(effect.edits);
            effect.setModel({}, true);
            display.error.clear();
            refresh();
        };
        cancel.onClick = [this] { finish(false); };
        ok.onClick = [this] { finish(true); };
        draft.onPreview = [this](const auto& gains) { effect.setPreviewGains(gains); };

        page.layout = [this](juce::Rectangle<int> area) {
            const auto rack = Controls::reserve(area);
            display.setBounds(area);
            Controls::placeDials(rack, dials, labels);
        };
        setSize(Controls::width, Controls::height);
        refresh();
        startTimerHz(24);
    }

    ~NamLoaderEditor() override
    {
        effect.finishPreview(false);
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
        for (auto* button : {&open, &clear, &cancel, &ok}) button->setLookAndFeel(nullptr);
    }

    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

    void resized() override
    {
        instrumentPanel::layout(getLocalBounds(), page, cancel, ok);
        instrumentPanel::layoutFileButtons(getLocalBounds(), open, clear);
    }

private:
    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        return userWorkspace::droppedAudioFile(files, ".nam") != juce::File{};
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        if (const auto file = userWorkspace::droppedAudioFile(files, ".nam"); file != juce::File{})
            auditionFile(file);
    }

    void auditionFile(const juce::File& file)
    {
        display.error = effect.loadCapture(file, true);
        if (display.error.isEmpty())
            userWorkspace::rememberFileFolder(userWorkspace::namCaptures, file.getParentDirectory());
        refresh();
    }

    void choose()
    {
        if (chooser) return;
        const auto initialFolder = userWorkspace::lastFileFolder(userWorkspace::namCaptures);
        chooser = std::make_unique<juce::FileChooser>(tr("Choose a NAM capture"), initialFolder, "*.nam",
                                                      true, false, getTopLevelComponent());
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<NamLoaderEditor>(this)](const juce::FileChooser& picker) {
                const auto selected = picker.getResult();
                juce::MessageManager::callAsync([safe, selected] {
                    if (!safe) return;
                    safe->chooser.reset();
                    if (selected != juce::File{}) safe->auditionFile(selected);
                });
            });
    }

    void finish(bool keep)
    {
        draft.finish(keep);
        effect.finishPreview(keep);
        closePluginEditorWindow(*this);
    }

    void refresh()
    {
        clear.setEnabled(effect.captureInfo().second > 0);
        display.repaint();
    }

    void timerCallback() override { refresh(); }

    NamLoader& effect;
    PluginParameterDraft<NamLoader::GainDraft> draft;
    reverbLab::HardwareLook look;
    SettingsPage page {"NAM Loader", "Play a Neural Amp Modeler capture through your track.", TrackBadge::amplifier, 0};
    Display display;
    std::array<ValueHintSlider, 2> dials;
    std::array<juce::Label, 2> labels;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 2> attachments;
    instrumentPanel::SwitchButton open {tr("Open...")}, clear {tr("Clear")}, cancel {tr("Cancel")}, ok {tr("OK")};
    std::unique_ptr<juce::FileChooser> chooser;
};

juce::AudioProcessorEditor* NamLoader::createEditor() { return new NamLoaderEditor(*this); }
}
