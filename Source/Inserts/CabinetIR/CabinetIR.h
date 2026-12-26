#pragma once

#include "../../Shared/Ui/EffectEditor.h"
#include "CabinetVisual.h"
#include "../../Shared/Ui/PluginParameterDraft.h"
#include "../../Shared/UserWorkspace.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <span>

namespace studio
{
class CabinetIR : public ParameterEffect
{
public:
    static constexpr auto identifier = "udaw.cabinet-ir";
    static constexpr double maxSeconds = 0.5;
    enum class Factory { princeton, deluxe, twin, bassman, chime, british, rectifier, silverCone, studioClean, openCombo, acousticNearfield,
        paperPocket, ovalRadio, softAlnico, ceramicPair, deepBass, tallBass, compactBass, warmBassPair, brightPractice, acousticCompact, compactStereo, ironBass,
        fliptopBass, silverFour, alnicoSolo, openBritishPair, openFifteen, compactCeramic };
    // Amp Studio saves its original cabinet choices as normalized host parameters.
    static constexpr size_t legacyFactoryCount = static_cast<size_t>(Factory::paperPocket);
    static constexpr std::array factoryNames {"Small Open 1x10", "American Open 1x12", "American Open 2x12",
        "Tweed Alnico 4x10", "Chime Alnico 2x12", "British Sealed 4x12", "Oversized Ceramic 4x12", "Silver Cone Open 2x12",
        "Studio Clean 1x12", "Open Combo 1x12", "Acoustic nearfield",
        "Pocket Paper 1x6", "Oval Radio 1x5", "Soft Alnico 1x8", "Sealed Ceramic 2x10", "Deep Bass 1x15", "Tall Bass 4x10", "Compact Bass 1x10", "Warm Bass 2x10",
        "Bright Practice 1x8", "Acoustic 1x6.5", "Stereo Open 2x6.5", "Bass 1x12",
         "Fliptop Bass 1x15", "Silver Open 4x10", "Chime Open 1x12", "British Open 2x12",
         "American Open 1x15", "Compact Ceramic 1x12"};
    static_assert(factoryNames.size() == cabinetShapes.size());
    static juce::PluginDescription description() { return describe(identifier, "Cabinet IR Loader", 205); }

    CabinetIR() { addControls(); }
    explicit CabinetIR(juce::dsp::ConvolutionMessageQueue& queue) : convolution(queue) { addControls(); }

    void fillInPluginDescription(juce::PluginDescription& target) const override { target = description(); }
    const juce::String getName() const override { return tr("Cabinet IR Loader"); }

    void prepareToPlay(double sampleRate, int frames) override
    {
        scratch.setSize(2, frames, false, false, true);
        convolution.prepare({sampleRate, static_cast<juce::uint32>(frames), 2});
        convolution.reset();
    }

    void reset() override { convolution.reset(); }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const auto inputs = getTotalNumInputChannels(), outputs = getTotalNumOutputChannels();
        if (inputs < 1 || inputs > 2 || outputs < 1 || outputs > 2 || audio.getNumChannels() < std::max(inputs, outputs))
            return;
        if (response.getNumSamples() == 0)
        {
            if (inputs == 1 && outputs == 2)
                audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
            return;
        }
        const auto blend = auditionGains ? (*auditionGains)[0] : mix->get() * 0.01f;
        const auto trimDb = auditionGains ? trim->convertFrom0to1((*auditionGains)[1]) : trim->get();
        const auto output = juce::Decibels::decibelsToGain(trimDb);
        // The VST3 adapter supplies a duplicated stereo work block for mono-to-mono.
        const auto workChannels = std::min(audio.getNumChannels(), 2);
        for (int at = 0; at < audio.getNumSamples();)
        {
            const auto size = std::min(scratch.getNumSamples(), audio.getNumSamples() - at);
            if (size <= 0) return;
            for (int side = 0; side < 2; ++side) scratch.copyFrom(side, 0, audio, std::min(side, inputs - 1), at, size);
            auto block = juce::dsp::AudioBlock<float>(scratch).getSubBlock(0, static_cast<size_t>(size));
            convolution.process(juce::dsp::ProcessContextReplacing<float>(block));
            if (inputs == 1 && outputs == 2) audio.copyFrom(1, at, audio, 0, at, size);
            for (int side = 0; side < workChannels; ++side)
            {
                auto* samples = audio.getWritePointer(side, at);
                const auto* wet = scratch.getReadPointer(side);
                for (int i = 0; i < size; ++i) samples[i] = output * std::lerp(samples[i], wet[i], blend);
            }
            at += size;
        }
    }

    double getTailLengthSeconds() const override { return mix->get() > 0 ? tail.load(std::memory_order_relaxed) : 0; }
    juce::AudioProcessorEditor* createEditor() override;

    juce::String loadFactory(Factory model, bool preview = false)
    {
        struct Voice { double high, low, resonance, ring, reflection, distance; };
        constexpr std::array voices {
            Voice{5100, 112, 188, 0.16, 0.16, 0.00048},
            Voice{5600, 88, 151, 0.18, 0.14, 0.00063},
            Voice{6200, 80, 128, 0.22, 0.19, 0.00078},
            Voice{4740, 94, 142, 0.25, 0.22, 0.00094},
            Voice{6550, 91, 172, 0.19, 0.24, 0.00088},
            Voice{4900, 76, 112, 0.31, 0.10, 0.00054},
            Voice{4530, 65, 92, 0.37, 0.09, 0.00068},
            Voice{7200, 84, 141, 0.10, 0.15, 0.00092}
        };
        static_assert(voices.size() == static_cast<size_t>(Factory::studioClean));
        const auto index = static_cast<size_t>(model);
        if (index >= factoryNames.size()) return "Could not read the cabinet impulse response.";
        if (index >= voices.size()) return loadPatchCabinet(index, preview);
        const auto& voice = voices[index];
        constexpr double rate = 48000;
        constexpr double tau = juce::MathConstants<double>::twoPi;
        constexpr int frames = 2048;
        const auto pole = [](double hz) { return -std::expm1(-tau * hz / rate); };
        const auto conePole = pole(voice.high);
        const auto lowPole = pole(voice.low);
        const auto reflectionSample = juce::roundToInt(voice.distance * rate);
        juce::AudioBuffer<float> impulse(1, frames);
        auto* data = impulse.getWritePointer(0);
        double cone = 0, coneRollOff = 0, low = 0, calibrationReal = 0, calibrationImag = 0;
        for (int i = 0; i < frames; ++i)
        {
            const auto seconds = i / rate;
            const auto source = i == 0 ? 1.0 : i == reflectionSample ? voice.reflection
                                                         : i == reflectionSample * 2 + 11 ? -voice.reflection * 0.48 : 0.0;
            cone += conePole * (source - cone);
            coneRollOff += conePole * (cone - coneRollOff);
            const auto enclosure = voice.ring * 0.035 * std::exp(-seconds * 270) * std::sin(tau * voice.resonance * seconds);
            const auto signal = coneRollOff + enclosure;
            low += lowPole * (signal - low);
            data[i] = static_cast<float>((signal - low) * std::min(1.0, (frames - 1 - i) / 240.0));
            calibrationReal += data[i] * std::cos(tau * 900 * seconds);
            calibrationImag += data[i] * std::sin(tau * 900 * seconds);
        }
        const auto reference = std::hypot(calibrationReal, calibrationImag);
        impulse.applyGain(static_cast<float>(0.8 / std::max(0.4, reference)));
        return setResponse(std::move(impulse), rate, factoryNames[index], preview);
    }

    juce::String loadWav(const juce::File& file, bool preview = false)
    {
        juce::AudioBuffer<float> audio;
        double rate = 0;
        if (const auto error = readWav(file, audio, rate); error.isNotEmpty()) return error;
        return setResponse(std::move(audio), rate, file.getFileName(), preview);
    }

    static juce::String readWav(const juce::File& file, juce::AudioBuffer<float>& audio, double& rate)
    {
        juce::WavAudioFormat wav;
        auto stream = file.createInputStream();
        const std::unique_ptr<juce::AudioFormatReader> reader(stream ? wav.createReaderFor(stream.release(), true) : nullptr);
        if (!reader || reader->numChannels < 1 || reader->numChannels > 2 || reader->lengthInSamples <= 0 ||
            !std::isfinite(reader->sampleRate) || reader->sampleRate < 8000 || reader->sampleRate > 384000)
            return "Choose a valid mono or stereo WAV impulse response.";
        const auto maximum = juce::roundToInt(reader->sampleRate * maxSeconds);
        const auto size = static_cast<int>(std::min<int64_t>(maximum, reader->lengthInSamples));
        audio.setSize(static_cast<int>(reader->numChannels), size);
        if (!reader->read(&audio, 0, size, 0, true, reader->numChannels == 2))
            return "Could not read the cabinet impulse response.";
        if (reader->lengthInSamples > size)
        {
            const auto fade = std::min(size, juce::roundToInt(reader->sampleRate * 0.005));
            audio.applyGainRamp(size - fade, fade, 1, 0);
        }
        rate = reader->sampleRate;
        return {};
    }

    juce::String setResponse(juce::AudioBuffer<float> audio, double rate, const juce::String& name, bool preview = false)
    {
        if (!std::isfinite(rate) || rate < 8000 || rate > 384000 || audio.getNumChannels() < 1 ||
            audio.getNumChannels() > 2 || audio.getNumSamples() <= 0 || audio.getNumSamples() > juce::roundToInt(rate * maxSeconds) ||
            !validSamples(audio))
            return "Could not read the cabinet impulse response.";
        changeResponse(std::move(audio), rate, name.substring(0, 180), preview);
        return {};
    }

    void clear(bool preview = false) { changeResponse({}, 0, {}, preview); }

    const juce::String& loadedName() const { return responseName; }

    void getStateInformation(juce::MemoryBlock& result) override
    {
        const juce::ScopedLock guard(getCallbackLock());
        juce::MemoryOutputStream stream(result, false);
        stream.writeInt(1);
        writeParameters(stream);
        const auto& saved = beforeAudition ? beforeAudition->audio : response;
        stream.writeString(beforeAudition ? beforeAudition->name : responseName);
        stream.writeDouble(beforeAudition ? beforeAudition->rate : responseRate);
        stream.writeInt(saved.getNumChannels());
        stream.writeInt(saved.getNumSamples());
        for (int side = 0; side < saved.getNumChannels(); ++side)
            for (int i = 0; i < saved.getNumSamples(); ++i)
                stream.writeFloat(saved.getSample(side, i));
    }

    void setStateInformation(const void* data, int size) override { restoreResponseState(data, size); }

    bool restoreResponseState(const void* data, int size)
    {
        if (size < 4 + parameterBytes() + 17) return false;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() != 1 || !stream.setPosition(4 + parameterBytes())) return false;
        const auto name = stream.readString().substring(0, 180);
        if (stream.getNumBytesRemaining() < 16) return false;
        const auto rate = stream.readDouble();
        const auto channels = stream.readInt();
        const auto frames = stream.readInt();
        if (channels == 0 && frames == 0 && stream.getNumBytesRemaining() == 0)
        {
            if (name.isNotEmpty() || rate != 0) return false;
            stream.setPosition(4);
            readParameters(stream);
            const juce::ScopedLock guard(getCallbackLock());
            beforeAudition.reset();
            auditionGains.reset();
            install({}, 0, {});
            return true;
        }
        if (channels < 1 || channels > 2 || !std::isfinite(rate) || rate < 8000 || rate > 384000 ||
            frames <= 0 || frames > juce::roundToInt(rate * maxSeconds) ||
            stream.getNumBytesRemaining() != static_cast<int64_t>(channels) * frames * sizeof(float))
            return false;
        juce::AudioBuffer<float> audio(channels, frames);
        for (int side = 0; side < channels; ++side)
            for (int i = 0; i < frames; ++i)
                audio.setSample(side, i, stream.readFloat());
        if (!validSamples(audio)) return false;
        stream.setPosition(4);
        readParameters(stream);
        const juce::ScopedLock guard(getCallbackLock());
        beforeAudition.reset();
        auditionGains.reset();
        install(std::move(audio), rate, factoryDisplayName(name));
        return true;
    }

private:
    static juce::String factoryDisplayName(const juce::String& name)
    {
        // Older states store a display label alongside the IR. Recognize those factory labels
        // without exposing them or changing unrelated names from a user's imported files.
        switch (static_cast<juce::uint64>(name.hashCode64()))
        {
            case 0x45c42fb9d53d555aULL: return factoryNames[static_cast<size_t>(Factory::deluxe)];
            case 0x45c42fb9d54d0df7ULL: return factoryNames[static_cast<size_t>(Factory::twin)];
            case 0x763ad99e97984debULL: return factoryNames[static_cast<size_t>(Factory::rectifier)];
            default: return name;
        }
    }

    friend class CabinetIREditor;

    void addControls()
    {
        mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
        trim = amount("trim", "Output trim", -24, 24, 0.1f, 0, "dB");
    }

    juce::String loadPatchCabinet(size_t index, bool preview)
    {
        struct Voice
        {
            double cutoff;
            float body;
            double highPass = 76, resonance = 230;
            int reflection = 15;
            float level = 0.11f;
        };
        constexpr std::array voices {
            Voice{4800, 0.19f}, Voice{3900, 0.28f}, Voice{9200, 0.09f},
            Voice{3300, 0.30f, 215, 485, 10, 0.09f},
            Voice{2450, 0.36f, 370, 760, 14, 0.18f},
            Voice{4400, 0.27f, 138, 345, 12, 0.13f},
            Voice{5700, 0.13f, 94, 166, 30, 0.08f},
            Voice{3100, 0.37f, 32, 108, 28, 0.15f},
            Voice{4950, 0.28f, 43, 143, 22, 0.17f},
            Voice{6650, 0.18f, 48, 151, 17, 0.10f},
            Voice{4380, 0.30f, 39, 119, 25, 0.14f},
            Voice{5200, 0.17f, 110, 275, 14, 0.13f},
            Voice{10400, 0.09f, 96, 178, 10, 0.07f},
            Voice{6350, 0.12f, 122, 260, 19, 0.12f},
            Voice{5200, 0.27f, 39, 137, 23, 0.11f},
            Voice{2850, 0.42f, 36, 97, 26, 0.14f},
            Voice{5880, 0.24f, 86, 146, 36, 0.18f},
            Voice{6250, 0.16f, 96, 175, 25, 0.16f},
            Voice{5300, 0.25f, 81, 126, 34, 0.17f},
            Voice{4530, 0.32f, 60, 112, 30, 0.16f},
            Voice{5050, 0.28f, 87, 189, 13, 0.105f}
        };
        static_assert(voices.size() + static_cast<size_t>(Factory::studioClean) == factoryNames.size());
        const auto& voice = voices[index - static_cast<size_t>(Factory::studioClean)];
        constexpr double rate = 48000;
        constexpr int length = 1536;
        const auto pole = [](double hz) { return static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * hz / rate)); };
        const auto top = pole(voice.cutoff);
        const auto bottom = pole(voice.highPass);
        const auto resonance = pole(voice.resonance);
        juce::AudioBuffer<float> impulse(1, length);
        auto* samples = impulse.getWritePointer(0);
        float low = 0, cone = 0, resonant = 0, dc = 0;
        for (int i = 0; i < length; ++i)
        {
            const auto tap = i == 0 ? 1.0f : i == voice.reflection ? voice.level : i == voice.reflection * 2 + 7 ? -0.065f : 0.0f;
            low += top * (tap - low);
            cone += top * (low - cone);
            resonant += resonance * (cone - resonant);
            const auto signal = cone + voice.body * resonant;
            dc += bottom * (signal - dc);
            samples[i] = (signal - dc) * std::min(1.0f, (length - 1 - i) / 192.0f);
        }
        return setResponse(std::move(impulse), rate, factoryNames[index], preview);
    }

    using GainDraft = std::array<float, 2>;

    struct SavedResponse
    {
        juce::AudioBuffer<float> audio;
        double rate;
        juce::String name;
    };

    void changeResponse(juce::AudioBuffer<float> audio, double rate, const juce::String& name, bool preview)
    {
        const juce::ScopedLock guard(getCallbackLock());
        if (preview && !beforeAudition) beforeAudition.emplace(SavedResponse{std::move(response), responseRate, responseName});
        if (!preview) beforeAudition.reset();
        install(std::move(audio), rate, name);
        if (!preview) updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
    }

    void finishPreview(bool keep)
    {
        const juce::ScopedLock guard(getCallbackLock());
        auditionGains.reset();
        if (!beforeAudition) return;
        if (!keep) install(std::move(beforeAudition->audio), beforeAudition->rate, beforeAudition->name);
        beforeAudition.reset();
        if (keep) updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
    }

    static bool validSamples(const juce::AudioBuffer<float>& buffer)
    {
        float peak = 0;
        for (int side = 0; side < buffer.getNumChannels(); ++side)
            for (const auto* sample = buffer.getReadPointer(side); sample != buffer.getReadPointer(side) + buffer.getNumSamples(); ++sample)
            {
                if (!std::isfinite(*sample) || std::abs(*sample) > 16) return false;
                peak = std::max(peak, std::abs(*sample));
            }
        return peak > 1.0e-7f;
    }

    void install(juce::AudioBuffer<float> buffer, double rate, const juce::String& name)
    {
        responseName = name;
        responseRate = rate;
        response = std::move(buffer);
        const auto length = response.getNumSamples();
        if (length > 0)
        {
            const auto bins = static_cast<int>(responsePeaks.size());
            for (int i = 0; i < bins; ++i)
            {
                const auto from = i * length / bins;
                const auto count = std::max(1, (i + 1) * length / bins - from);
                responsePeaks[static_cast<size_t>(i)] = response.getMagnitude(from, count);
            }
            auto prepared = response;
            convolution.loadImpulseResponse(std::move(prepared), responseRate, juce::dsp::Convolution::Stereo::yes,
                                            juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
            tail.store((response.getNumSamples() - 1) / rate, std::memory_order_relaxed);
        }
        else
        {
            convolution.reset();
            tail.store(0, std::memory_order_relaxed);
        }
        responseRevision.fetch_add(1, std::memory_order_release);
    }

    juce::AudioParameterFloat *mix = nullptr, *trim = nullptr;
    juce::AudioBuffer<float> response, scratch;
    std::optional<SavedResponse> beforeAudition;
    std::optional<GainDraft> auditionGains;
    std::array<float, 192> responsePeaks {};
    juce::dsp::Convolution convolution;
    juce::String responseName;
    std::atomic<double> tail {0};
    std::atomic<unsigned> responseRevision {0};
    double responseRate = 0;
};

class CabinetIREditor final : public juce::AudioProcessorEditor, private juce::Timer,
                               public juce::FileDragAndDropTarget
{
    using Grid = SettingsPanel;
    using Controls = instrumentPanel::SpaceControls;
    static constexpr auto customSlot = CabinetIR::factoryNames.size();
    static constexpr auto keyCount = customSlot + 1;
    static constexpr int keysPerRow = static_cast<int>((keyCount + 1) / 2);

    static void drawCabinetIcon(juce::Graphics& g, int index)
    {
        if (index == static_cast<int>(customSlot))
        {
            instrumentPanel::drawImpulseIcon(g);
            return;
        }

        const auto shape = cabinetShapeFor(index);
        const auto width = juce::jmap(shape.widthCm, 29.f, 77.5f, 13.f, 25.f);
        const auto height = juce::jmap(shape.heightCm, 22.f, 82.5f, 10.f, 24.f);
        const auto enclosure = juce::Rectangle<float>(width, height).withCentre({0, 0});
        g.drawRoundedRectangle(enclosure, 1.8f, 1.3f);
        const auto columns = shape.speakers == 1 ? 1 : 2;
        const auto rows = shape.speakers / columns;
        const auto clearance = .36f * std::min(width / columns, height / rows);
        const auto radius = std::min(clearance, juce::jmap(shape.diameterCm, 12.7f, 38.1f, 2.6f, 5.7f));
        for (int i = 0; i < shape.speakers; ++i)
        {
            const auto cone = shape.cone(i, false);
            const juce::Point<float> centre {cone.x * width / (2.f * shape.width()), cone.y * height / (2.f * shape.height())};
            const auto rim = juce::Rectangle<float>(2.f * radius, 2.f * radius).withCentre(centre);
            g.drawEllipse(rim, 1.f);
            g.fillEllipse(rim.withSizeKeepingCentre(1.4f, 1.4f));
        }
    }

    class CabinetPreview final : public juce::Component
    {
    public:
        void showCabinet(int factoryIndex, bool hasResponse)
        {
            shape = cabinetShapeFor(hasResponse ? factoryIndex : static_cast<int>(CabinetIR::Factory::british));
            loaded = hasResponse;
            repaint();
        }

        void paint(juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();

            using Point = juce::Point<float>;
            const auto w = shape.width(), h = shape.height(), depth = shape.depth();
            const auto scale = std::min((area.getWidth() - 32) / (2 * w + depth * 0.38f),
                                        (area.getHeight() - 37) / (2 * h + w * 0.28f + depth * 0.24f));
            const auto centre = area.getCentre() + Point(depth * 0.19f * scale, depth * 0.12f * scale);
            const auto project = [centre, scale](float x, float y, float z = 0) {
                return centre + Point(x + 0.38f * z, y - 0.14f * x + 0.24f * z) * scale;
            };
            const auto casing = juce::Colour(shape.finish).interpolatedWith(juce::Colour(0xff4d505b), loaded ? 0.06f : 0.65f);
            const auto shade = [&](std::initializer_list<Point> corners, juce::Colour light, juce::Colour dark) {
                juce::Path path;
                path.startNewSubPath(*corners.begin());
                for (auto at = corners.begin() + 1; at != corners.end(); ++at) path.lineTo(*at);
                path.closeSubPath();
                const auto box = path.getBounds();
                g.setGradientFill({light, box.getTopLeft(), dark, box.getBottomRight(), false});
                g.fillPath(path);
                g.setColour(casing.brighter(0.22f).withAlpha(0.72f));
                g.strokePath(path, juce::PathStrokeType(1));
            };
            const auto left = project(-w, -h), right = project(w, -h);
            const auto bottomLeft = project(-w, h), bottomRight = project(w, h);
            const auto rearLeft = project(-w, -h, -depth), rearRight = project(w, -h, -depth);
            const auto shadow = juce::Rectangle<float>(2.50f * w * scale, 19).withCentre({area.getCentreX(), bottomLeft.y + 3});
            g.setColour(juce::Colours::black.withAlpha(0.37f));
            g.fillEllipse(shadow);
            shade({rearLeft, rearRight, right, left}, casing.darker(0.24f), casing.darker(0.8f));
            shade({rearLeft, left, bottomLeft, project(-w, h, -depth)}, casing.darker(0.75f), casing.darker(1.60f));
            shade({left, right, bottomRight, bottomLeft}, casing.darker(0.34f), casing.darker(0.82f));
            const juce::AffineTransform face(scale, 0, centre.x, -0.14f * scale, scale, centre.y);
            const juce::Graphics::ScopedSaveState save(g);
            g.addTransform(face);
            const auto shell = juce::Rectangle<float>(-w, -h, 2 * w, 2 * h);
            const auto baffle = shell.reduced(0.11f);
            g.setColour(juce::Colour(0xff15171e));
            g.fillRoundedRectangle(baffle.expanded(0.025f), 0.047f);
            g.setGradientFill({casing.darker(0.78f), baffle.getTopLeft(), juce::Colour(0xff17191e), baffle.getBottomRight(), false});
            g.fillRoundedRectangle(baffle, 0.03f);
            g.setColour(casing.brighter(0.26f));
            g.drawRoundedRectangle(baffle, 0.03f, 0.017f);
            g.setColour(juce::Colours::black.withAlpha(0.18f));
            for (auto y = baffle.getY() + 0.018f; y < baffle.getBottom(); y += 0.035f)
                g.drawLine(baffle.getX(), y, baffle.getRight(), y, 0.008f);
            for (int i = 0; i < shape.speakers; ++i) drawCabinetCone(g, shape.cone(i, false), shape.radius());
            for (const auto x : {-w + 0.07f, w - 0.07f})
                for (const auto y : {-h + 0.07f, h - 0.07f})
                {
                    const auto corner = juce::Rectangle<float>(0.14f, 0.14f).withCentre({x, y});
                    g.setColour(juce::Colour(0xff25282a));
                    g.fillRoundedRectangle(corner, 0.021f);
                    g.setColour(casing.brighter(0.36f));
                    g.fillEllipse(corner.withSizeKeepingCentre(0.026f, 0.026f));
                }
        }

    private:
        CabinetShape shape = cabinetShapeFor(static_cast<int>(CabinetIR::Factory::british));
        bool loaded = false;
    };


    class CabinetDisplay final : public juce::Component
    {
    public:
        explicit CabinetDisplay(CabinetIR& processor) : effect(processor)
        {
            setComponentID("cabinet-ir-screen");
            setTitle(tr("Cabinet and impulse response"));
            preview.setComponentID("cabinet-ir-preview");
            addAndMakeVisible(preview);
            addAndMakeVisible(readout);
            readout.customName = [this] { return name; };
            status.setColour(juce::Label::textColourId, reverbLab::amber);
            status.setColour(juce::Label::backgroundColourId, reverbLab::glass);
            status.setJustificationType(juce::Justification::centred);
            status.setBorderSize({});
            addChildComponent(status);
        }

        void setResponse(juce::String newName, int factory)
        {
            name = newName.isEmpty() ? tr("No impulse response loaded") : std::move(newName);
            preview.showCabinet(factory, factory >= 0);
            readout.refresh();
            repaint();
        }

        void setError(const juce::String& error)
        {
            status.setText(tr(error), juce::dontSendNotification);
            status.setVisible(error.isNotEmpty());
        }

        void resized() override
        {
            auto body = getLocalBounds().reduced(reverbLab::screenGlassInset + Grid::padding);
            auto errorArea = body;
            status.setBounds(errorArea.removeFromBottom(18));
            const auto title = body.removeFromTop(22);
            readout.placeOnScreen(getLocalBounds().toFloat());
            readout.setBounds(title);
            body.removeFromTop(Grid::padding);
            preview.setBounds(body.removeFromLeft(body.getWidth() * 53 / 100));
            body.removeFromLeft(Grid::padding);
            waveform = body.reduced(0, Grid::padding);
        }

        void paint(juce::Graphics& g) override
        {
            reverbLab::screen(g, getLocalBounds().toFloat());
            auto bounds = waveform;
            g.setColour(reverbLab::mint.withAlpha(.75f));
            g.setFont(juce::FontOptions(12.f, juce::Font::bold));
            g.drawFittedText(tr("Impulse response"), bounds.removeFromTop(18), juce::Justification::centredLeft, 1);
            bounds.removeFromTop(Grid::padding);
            auto plot = bounds.toFloat();
            const auto centre = plot.getCentreY();
            g.setColour(reverbLab::mint.withAlpha(.14f));
            for (int i = 0; i <= 4; ++i)
            {
                const auto x = plot.getX() + i * plot.getWidth() / 4.f;
                g.drawLine(x, plot.getY(), x, plot.getBottom());
            }
            g.setColour(reverbLab::mint.withAlpha(.40f));
            g.drawHorizontalLine(juce::roundToInt(centre), plot.getX(), plot.getRight());

            std::array<float, 192> peaks;
            {
                const juce::ScopedTryLock guard(effect.getCallbackLock());
                if (!guard.isLocked() || effect.response.getNumSamples() == 0) return;
                peaks = effect.responsePeaks;
            }
            g.setColour(reverbLab::mint.withAlpha(.86f));
            for (size_t i = 0; i < peaks.size(); ++i)
            {
                const auto x = plot.getX() + (static_cast<float>(i) + .5f) * plot.getWidth() / static_cast<float>(peaks.size());
                const auto half = std::min(1.f, std::sqrt(peaks[i])) * plot.getHeight() * .46f;
                g.drawLine(x, centre - half, x, centre + half, 1.4f);
            }
        }

    private:
        CabinetIR& effect;
        CabinetPreview preview;
        instrumentPanel::PresetName readout {"cabinet-ir-name"};
        juce::Label status;
        juce::String name;
        juce::Rectangle<int> waveform;
    };

public:
    explicit CabinetIREditor(CabinetIR& processor)
        : AudioProcessorEditor(processor), effect(processor), draft(processor), display(processor)
    {
        addAndMakeVisible(page);
        page.useInstrumentHeader();
        page.addAndMakeVisible(display);

        for (auto* button : {&open, &clear, &cancel, &ok})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            addAndMakeVisible(*button);
        }
        open.setComponentID("cabinet-ir-open");
        clear.setComponentID("cabinet-ir-clear");
        cancel.setComponentID("cabinet-ir-cancel");
        instrumentPanel::useFooterIcon(cancel, instrumentPanel::FooterAction::cancel);
        instrumentPanel::useFooterIcon(ok, instrumentPanel::FooterAction::accept);
        instrumentPanel::useFooterIcon(open, instrumentPanel::FooterAction::open);
        instrumentPanel::useFooterIcon(clear, instrumentPanel::FooterAction::clear);
        ok.setComponentID("cabinet-ir-ok");
        ok.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        setUiTooltip(open, "Choose a mono or stereo cabinet impulse response. Long responses are shortened to 500 ms.");
        setUiTooltip(clear, "Remove the loaded impulse response.");
        open.onClick = [this] { choose(); };
        clear.onClick = [this] {
            customIR.reset();
            effect.clear(true);
            showResult({});
        };
        cancel.onClick = [this] { finish(false); };
        ok.onClick = [this] { finish(true); };

        for (size_t i = 0; i < buttons.size(); ++i)
        {
            auto& button = buttons[i];
            const auto isIR = i == customSlot;
            const auto title = tr(isIR ? "IR" : CabinetIR::factoryNames[i]);
            button.setComponentID(isIR ? "cabinet-ir-custom" : "cabinet-ir-model-" + juce::String(i));
            button.setButtonText(title);
            button.setTitle(title);
            button.setTooltip(title);
            button.setToggleable(true);
            button.setWantsKeyboardFocus(true);
            button.icon = drawCabinetIcon;
            button.choice = static_cast<int>(i);
            button.onClick = [this, i] { audition(i); };
            page.addAndMakeVisible(button);
        }

        configure(0, *effect.mix);
        configure(1, *effect.trim);
        draft.onPreview = [this](const auto& gains) {
            const juce::ScopedLock guard(effect.getCallbackLock());
            effect.auditionGains = gains;
        };

        page.layout = [this](juce::Rectangle<int> area) {
            const auto rack = Controls::reserve(area);
            constexpr int size = reverbLab::selectorSize;
            constexpr int pickerHeight = 2 * size + 3 * Grid::padding;
            auto picker = area.removeFromBottom(pickerHeight - Controls::dialTop)
                              .withHeight(pickerHeight).reduced(0, Grid::padding);
            display.setBounds(area);
            for (size_t first = 0; first < buttons.size(); first += keysPerRow)
            {
                const auto count = static_cast<int>(std::min<size_t>(keysPerRow, buttons.size() - first));
                auto row = picker.removeFromTop(size).withSizeKeepingCentre(reverbLab::selectorRowWidth(count), size);
                for (auto& button : std::span(buttons).subspan(first, static_cast<size_t>(count)))
                {
                    button.setBounds(row.removeFromLeft(size));
                    row.removeFromLeft(Grid::padding);
                }
                picker.removeFromTop(Grid::padding);
            }
            Controls::placeDials(rack, dials, labels);
        };
        const auto sideInset = reverbLab::faceplateInset + Grid::padding;
        const auto pickerWidth = reverbLab::selectorRowWidth(keysPerRow) + 2 * sideInset;
        setSize(std::max(Controls::width, pickerWidth), Controls::height);
        refresh();
        startTimerHz(12);
    }

    ~CabinetIREditor() override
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
    void audition(size_t index)
    {
        if (index < customSlot)
        {
            if (!buttons[index].getToggleState())
                showResult(effect.loadFactory(static_cast<CabinetIR::Factory>(index), true));
            return;
        }
        if (customIR && !buttons[customSlot].getToggleState())
            showResult(effect.setResponse(customIR->audio, customIR->rate, customIR->name, true));
    }

    void configure(size_t index, juce::RangedAudioParameter& parameter)
    {
        auto& dial = dials[index];
        auto& label = labels[index];
        instrumentPanel::styleHardwareDial(dial, label, look, parameter);
        dial.setComponentID("cabinet-ir-" + parameter.paramID);
        page.addAndMakeVisible(dial);
        page.addAndMakeVisible(label);
        attachments[index] = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(parameter), dial);
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        return userWorkspace::droppedAudioFile(files, ".wav") != juce::File{};
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        if (const auto file = userWorkspace::droppedAudioFile(files, ".wav"); file != juce::File{})
            auditionFile(file);
    }

    void auditionFile(const juce::File& file)
    {
        const auto error = effect.loadWav(file, true);
        if (error.isEmpty())
            userWorkspace::rememberFileFolder(userWorkspace::impulseResponses, file.getParentDirectory());
        showResult(error);
    }

    void choose()
    {
        if (chooser) return;
        chooser = std::make_unique<juce::FileChooser>(tr("Choose a cabinet impulse response"),
                                                     userWorkspace::lastFileFolder(userWorkspace::impulseResponses), "*.wav",
                                                     true, false, getTopLevelComponent());
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<CabinetIREditor>(this)](const juce::FileChooser& picker) {
                const auto path = picker.getResult();
                juce::MessageManager::callAsync([safe, path] {
                    if (!safe) return;
                    safe->chooser.reset();
                    if (path != juce::File{}) safe->auditionFile(path);
                });
            });
    }

    void finish(bool keep)
    {
        draft.finish(keep);
        effect.finishPreview(keep);
        customIR.reset();
        showResult({});
        closePluginEditorWindow(*this);
    }

    void showResult(const juce::String& error)
    {
        display.setError(error);
        refresh();
    }

    void refresh()
    {
        juce::String loaded;
        bool hasResponse = false;
        int model = -1;
        {
            const juce::ScopedLock guard(effect.getCallbackLock());
            loaded = effect.loadedName();
            hasResponse = effect.response.getNumSamples() > 0;
            const auto found = std::find(CabinetIR::factoryNames.begin(), CabinetIR::factoryNames.end(), loaded);
            if (found != CabinetIR::factoryNames.end())
                model = static_cast<int>(found - CabinetIR::factoryNames.begin());
            const auto revision = effect.responseRevision.load(std::memory_order_relaxed);
            if (hasResponse && model < 0 && (!customIR || revision != observedRevision))
                customIR = CabinetIR::SavedResponse{effect.response, effect.responseRate, loaded};
            observedRevision = revision;
        }
        for (size_t i = 0; i < customSlot; ++i)
            buttons[i].setToggleState(static_cast<int>(i) == model, juce::dontSendNotification);
        auto& ir = buttons[customSlot];
        if (customIR)
        {
            ir.setEnabled(true);
            ir.setToggleState(hasResponse && model < 0, juce::dontSendNotification);
        }
        else
        {
            ir.setToggleState(false, juce::dontSendNotification);
            ir.setEnabled(false);
        }
        ir.setTooltip(customIR ? customIR->name : tr("Use Open... to load a WAV impulse response."));
        display.setResponse(model < 0 ? loaded : tr(CabinetIR::factoryNames[static_cast<size_t>(model)]), model);
        clear.setEnabled(hasResponse);
    }

    void timerCallback() override
    {
        if (observedRevision != effect.responseRevision.load(std::memory_order_acquire)) refresh();
    }

    CabinetIR& effect;
    PluginParameterDraft<CabinetIR::GainDraft> draft;
    unsigned observedRevision = 0;
    reverbLab::HardwareLook look;
    SettingsPage page {"Cabinet IR Loader", "Choose a modeled cabinet or load a WAV impulse response.", TrackBadge::speaker, 0};
    CabinetDisplay display;
    std::array<instrumentPanel::SwitchButton, keyCount> buttons;
    std::optional<CabinetIR::SavedResponse> customIR;
    instrumentPanel::SwitchButton open {tr("Open...")}, clear {tr("Clear")}, cancel {tr("Cancel")}, ok {tr("OK")};
    std::array<ValueHintSlider, 2> dials;
    std::array<juce::Label, 2> labels;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 2> attachments;
    std::unique_ptr<juce::FileChooser> chooser;
};

inline juce::AudioProcessorEditor* CabinetIR::createEditor() { return new CabinetIREditor(*this); }
}
