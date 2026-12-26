#include "VocalSlicer.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace studio::vocalSlicer
{
namespace
{
// Bound decoded memory independently of duration. Leave room for the VST3
// host envelope inside the project's binary state budget.
constexpr int maxSamples = 160 * 1024 * 1024 / static_cast<int>(sizeof(float));
constexpr int stateMagic = 0x31534c56;
constexpr int nameBytes = 1024;
constexpr int maxStateBytes = maxSamples * static_cast<int>(sizeof(float)) + 2048;
constexpr std::array<const char*, 2> factoryNames {"Vowel Cuts", "Soft Syllables"};
constexpr std::array<const char*, 4> parameterIds {"root", "pitch", "formant", "level"};
constexpr std::array<float, 4> defaults {60.f, 0.f, 0.f, -9.f};
// Suppress only synchronous notifications from this preview's own writes.
// A host writing on another thread still advances the parameter revision.
thread_local const juce::AudioProcessorParameter* previewWrite = nullptr;

juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID {"root", 1}, "Root key", 0, 127, 60));
    const auto add = [&layout](const char* id, const char* name, float minimum, float maximum,
                               float initial, const char* unit)
    {
        layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID {id, 1}, name,
            juce::NormalisableRange<float> {minimum, maximum, 0.1f}, initial,
            juce::AudioParameterFloatAttributes().withLabel(unit)));
    };
    add("pitch", "Pitch", -24.f, 24.f, defaults[1], "st");
    add("formant", "Formant", -12.f, 12.f, defaults[2], "st");
    add("level", "Level", -36.f, 6.f, defaults[3], "dB");
    return layout;
}

void split(Processor::Sample& sample)
{
    const auto length = sample.audio.getNumSamples();
    for (int index = 0; index <= Processor::sliceCount; ++index)
        sample.boundaries[static_cast<size_t>(index)] = index * length / Processor::sliceCount;
}

// Estimate the source period near the middle of a chop for the overlap-add
// formant control. Downsample a bounded analysis window off the audio thread.
double estimatePeriod(const Processor::Sample& sample, int slice)
{
    const auto start = sample.boundaries[static_cast<size_t>(slice)];
    const auto end = sample.boundaries[static_cast<size_t>(slice + 1)];
    const auto rate = sample.sampleRate;
    const auto stride = std::max(1, juce::roundToInt(rate / 6000.0));
    const auto low = std::max(2, juce::roundToInt(rate / (stride * 500.0)));
    const auto high = juce::roundToInt(rate / (stride * 65.0));
    const auto length = std::min(160, (end - start) / stride - high);
    const auto* audio = sample.audio.getReadPointer(0);
    if (length < 24)
        return rate / 150.0;

    const auto first = start + ((end - start) - (length + high) * stride) / 2;
    std::array<double, 180> scores {};
    auto best = 0.30;
    auto period = rate / 150.0;
    for (int lag = low; lag <= high; ++lag)
    {
        double cross = 0.0, energyA = 0.0, energyB = 0.0;
        for (int point = 0; point < length; ++point)
        {
            const auto a = audio[first + point * stride];
            const auto b = audio[first + (point + lag) * stride];
            cross += a * b;
            energyA += a * a;
            energyB += b * b;
        }
        scores[static_cast<size_t>(lag)] = cross / std::sqrt(1.0e-12 + energyA * energyB);
        best = std::max(best, scores[static_cast<size_t>(lag)]);
    }
    for (int lag = low + 1; lag < high; ++lag)
    {
        const auto score = scores[static_cast<size_t>(lag)];
        if (score >= best * 0.92 && score >= scores[static_cast<size_t>(lag - 1)]
                                 && score >= scores[static_cast<size_t>(lag + 1)])
        {
            period = lag * stride;
            break;
        }
    }
    return period;
}

void analyse(Processor::Sample& sample)
{
    for (int slice = 0; slice < Processor::sliceCount; ++slice)
        sample.periods[static_cast<size_t>(slice)] = estimatePeriod(sample, slice);
}

bool validRate(double rate)
{
    return std::isfinite(rate) && rate >= 8000.0 && rate <= 384000.0;
}

std::shared_ptr<const Processor::Sample> makeFactory(int index)
{
    constexpr int rate = 24000;
    constexpr int framesPerSlice = 5400;
    constexpr std::array<std::array<double, 3>, 5> vowels {{
        {800.0, 1200.0, 2650.0}, {430.0, 2000.0, 2800.0}, {300.0, 2300.0, 3100.0},
        {500.0, 900.0, 2350.0}, {320.0, 750.0, 2250.0}
    }};
    auto audio = std::make_shared<juce::AudioBuffer<float>>(1, framesPerSlice * Processor::sliceCount);
    auto* output = audio->getWritePointer(0);
    const auto base = 261.625565;
    constexpr auto twoPi = 2.0 * std::numbers::pi;
    for (int slice = 0; slice < Processor::sliceCount; ++slice)
    {
        const auto vowel = vowels[static_cast<size_t>((slice + index * 3) % 5)];
        std::array<double, 32> harmonics {};
        for (size_t part = 0; part < harmonics.size(); ++part)
        {
            const auto harmonic = static_cast<double>(part + 1);
            const auto hz = harmonic * base;
            harmonics[part] = 0.16 / harmonic;
            for (size_t band = 0; band < vowel.size(); ++band)
            {
                const auto distance = (hz - vowel[band]) / (125.0 + 70.0 * static_cast<double>(band));
                harmonics[part] += (0.85 / std::sqrt(harmonic)) / (1.0 + distance * distance);
            }
        }

        auto phase = 0.0;
        uint32_t noise = 17073u + static_cast<uint32_t>(slice);
        for (int frame = 0; frame < framesPerSlice; ++frame)
        {
            const auto progress = frame / static_cast<double>(framesPerSlice);
            const auto glide = (0.025 + 0.008 * slice) * std::exp(-18.0 * progress);
            phase += twoPi * base * (1.0 - glide + 0.004 * std::sin(twoPi * progress)) / rate;
            const auto attack = std::min(1.0, progress * (index == 0 ? 60.0 : 22.0));
            const auto decay = std::min(1.0, (1.0 - progress) * (index == 0 ? 4.0 : 2.0));
            noise = 1664525u * noise + 1013904223u;
            const auto breath = (static_cast<double>(noise >> 16) / 32768.0 - 1.0)
                              * (index == 0 ? .013 : .026) * std::exp(-7.0 * progress);
            auto signal = breath;
            for (size_t part = 0; part < harmonics.size(); ++part)
                signal += harmonics[part] * std::sin(static_cast<double>(part + 1) * phase);
            output[slice * framesPerSlice + frame] = static_cast<float>(0.55 * std::tanh(signal) * attack * decay);
        }
    }
    auto sample = std::make_shared<Processor::Sample>(audio);
    sample->sampleRate = rate;
    sample->name = factoryNames[static_cast<size_t>(index)];
    sample->factory = index;
    split(*sample);
    sample->periods.fill(rate / base);
    return sample;
}

float interpolate(const float* data, double position, int start, int end)
{
    position = juce::jlimit(static_cast<double>(start), static_cast<double>(end - 1), position);
    const auto frame = static_cast<int>(position);
    const auto mix = static_cast<float>(position - frame);
    return data[frame] + mix * (data[std::min(frame + 1, end - 1)] - data[frame]);
}

float playSample(const float* data, double position, int start, int end, double period, double formant)
{
    if (formant == 1.0)
        return interpolate(data, position, start, end);

    const auto grain = (position - start) / period;
    const auto mix = grain - std::floor(grain);
    const auto weight = mix * mix * (3.0 - 2.0 * mix);
    const auto left = position + mix * period * (formant - 1.0);
    const auto right = position + (mix - 1.0) * period * (formant - 1.0);
    const auto a = interpolate(data, left, start, end);
    const auto b = interpolate(data, right, start, end);
    return a + static_cast<float>(weight) * (b - a);
}
}

Processor::Processor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "VocalSlicer", makeLayout())
{
    for (size_t index = 0; index < parameterIds.size(); ++index)
    {
        liveParameters[index] = parameters.getRawParameterValue(parameterIds[index]);
        hostParameters[index] = parameters.getParameter(parameterIds[index]);
        hostParameters[index]->addListener(this);
    }
    loadFactorySample();
}

Processor::~Processor()
{
    for (auto* parameter : hostParameters)
        parameter->removeListener(this);
}

void Processor::parameterValueChanged(int index, float)
{
    for (size_t i = 0; i < hostParameters.size(); ++i)
        if (hostParameters[i]->getParameterIndex() == index)
        {
            if (hostParameters[i] != previewWrite)
                parameterRevisions[i].fetch_add(1, std::memory_order_relaxed);
            return;
        }
}

bool Processor::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto output = layout.getMainOutputChannelSet();
    return layout.inputBuses.isEmpty()
        && (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo());
}

std::shared_ptr<const Processor::Sample> Processor::getSample() const
{
    const juce::SpinLock::ScopedLockType lock(sampleLock);
    return editorSample;
}

bool Processor::publish(std::shared_ptr<const Sample> next, const Sample* expected)
{
    const juce::ScopedLock edit(stateEditLock);
    std::shared_ptr<const Sample> previous, retired;
    {
        const juce::SpinLock::ScopedLockType lock(sampleLock);
        if (expected != nullptr && expected != editorSample.get())
            return false;
        previous = std::move(editorSample);
        retired = std::move(pendingSample);
        editorSample = next;
        pendingSample = std::move(next);
        pendingChange = true;
        ++stateRevision;
    }
    return true;
}

std::shared_ptr<const Processor::Sample> Processor::readSample(const juce::File& file, const std::atomic<bool>& cancelled)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || !validRate(reader->sampleRate) || reader->numChannels == 0
        || reader->lengthInSamples < sliceCount || reader->numChannels > 2
        || reader->lengthInSamples > maxSamples / reader->numChannels || cancelled.load())
        return {};

    auto audio = std::make_shared<juce::AudioBuffer<float>>(reader->numChannels > 1 ? 2 : 1,
                                                           static_cast<int>(reader->lengthInSamples));
    constexpr int block = 65536;
    for (int start = 0; start < audio->getNumSamples(); start += block)
        if (cancelled.load() || !reader->read(audio.get(), start, std::min(block, audio->getNumSamples() - start),
                                              start, true, true)) return {};
    for (int channel = 0; channel < audio->getNumChannels(); ++channel)
        for (auto* frame = audio->getWritePointer(channel), *end = frame + audio->getNumSamples(); frame != end; ++frame)
            *frame = std::isfinite(*frame) ? juce::jlimit(-8.0f, 8.0f, *frame) : 0.0f;

    auto sample = std::make_shared<Sample>(audio);
    sample->name = file.getFileNameWithoutExtension().substring(0, 250);
    sample->sampleRate = reader->sampleRate;
    split(*sample);
    analyse(*sample);
    return sample;
}

bool Processor::installSample(std::shared_ptr<const Sample> sample, const Sample* expected)
{
    if (!sample || !publish(std::move(sample), expected)) return false;
    updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
    return true;
}

void Processor::loadFactorySample(int index)
{
    if (index < 0 || index >= getNumPrograms())
        return;
    // Shared and immutable across instances. The audio callback never constructs factory samples.
    static const std::array factory {makeFactory(0), makeFactory(1)};
    publish(factory[static_cast<size_t>(index)]);
}

void Processor::setBoundary(int index, int sampleFrame)
{
    const auto current = getSample();
    if (current == nullptr || index <= 0 || index >= sliceCount)
        return;
    const auto boundary = static_cast<size_t>(index);
    const auto frame = juce::jlimit(current->boundaries[boundary - 1] + 1,
                                   current->boundaries[boundary + 1] - 1, sampleFrame);
    if (frame == current->boundaries[boundary])
        return;
    auto edited = std::make_shared<Sample>(*current);
    edited->boundaries[boundary] = frame;
    edited->periods[boundary - 1] = estimatePeriod(*edited, index - 1);
    edited->periods[boundary] = estimatePeriod(*edited, index);
    publish(std::move(edited), current.get());
    updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

void Processor::auditionSlice(int index)
{
    if (index >= 0 && index < sliceCount)
        audition.store(index, std::memory_order_relaxed);
}

void Processor::stopAudition()
{
    audition.store(stopAuditionCommand, std::memory_order_relaxed);
}

int Processor::getCurrentProgram()
{
    const auto sample = getSample();
    return sample == nullptr ? 0 : std::max(0, sample->factory);
}

void Processor::setCurrentProgram(int index)
{
    if (index < 0 || index >= getNumPrograms())
        return;
    const juce::ScopedLock edit(stateEditLock);
    for (size_t parameter = 0; parameter < parameterIds.size(); ++parameter)
        if (auto* target = parameters.getParameter(parameterIds[parameter]))
            target->setValueNotifyingHost(target->convertTo0to1(defaults[parameter]));
    loadFactorySample(index);
}

void Processor::previewFactory(FactoryPreview& preview, int index)
{
    if (!juce::isPositiveAndBelow(index, getNumPrograms())) return;
    const juce::ScopedLock edit(stateEditLock);
    const bool newBaseline = !preview.original || preview.revision != stateRevision;
    if (newBaseline) preview.original = getSample();
    for (size_t i = 0; i < parameterIds.size(); ++i)
    {
        auto* parameter = hostParameters[i];
        const auto revision = parameterRevisions[i].load(std::memory_order_relaxed);
        if (newBaseline || revision != preview.parameterRevisions[i])
            preview.parameters[i] = parameter->getValue();
        preview.parameterRevisions[i] = revision;
        const juce::ScopedValueSetter<const juce::AudioProcessorParameter*> writingPreview(previewWrite, parameter);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(defaults[i]));
    }
    loadFactorySample(index);
    preview.revision = stateRevision;
}

void Processor::cancelFactoryPreview(FactoryPreview& preview)
{
    const juce::ScopedLock edit(stateEditLock);
    if (preview.original && preview.revision == stateRevision)
    {
        for (size_t i = 0; i < parameterIds.size(); ++i)
        {
            if (parameterRevisions[i].load(std::memory_order_relaxed) == preview.parameterRevisions[i])
                hostParameters[i]->setValueNotifyingHost(preview.parameters[i]);
        }
        publish(preview.original);
    }
    preview = {};
}

const juce::String Processor::getProgramName(int index)
{
    return index >= 0 && index < getNumPrograms() ? factoryNames[static_cast<size_t>(index)] : juce::String{};
}

void Processor::prepareToPlay(double sampleRate, int)
{
    playbackRate = std::isfinite(sampleRate) && sampleRate > 0.0 ? sampleRate : 48000.0;
    reset();
}

void Processor::reset()
{
    voices = {};
    nextAudition = noAuditionCommand;
    audition.store(noAuditionCommand, std::memory_order_relaxed);
}

void Processor::trigger(int slice, int note, int channel, float velocity)
{
    auto* target = &voices.front();
    for (auto& voice : std::span(voices).first<midiVoiceCount>())
    {
        if (voice.velocity == 0.0f)
        {
            target = &voice;
            break;
        }
        if (voice.age > target->age)
            target = &voice;
    }
    *target = Voice {static_cast<double>(audioSample->boundaries[static_cast<size_t>(slice)]),
                     slice, note, channel, 0, -1, velocity};
}


void Processor::render(juce::AudioBuffer<float>& output, int start, int end, float root,
                       float pitch, double formant, float level)
{
    const auto& sample = *audioSample;
    const auto fade = std::max(1, juce::roundToInt(playbackRate * 0.004));
    const auto releaseFrames = std::max(fade, juce::roundToInt(playbackRate * 0.016));
    const auto left = sample.audio.getReadPointer(0);
    const auto stereo = sample.audio.getNumChannels() == 2;
    const auto right = stereo ? sample.audio.getReadPointer(1) : left;
    auto* leftOut = output.getWritePointer(0);
    auto* rightOut = output.getNumChannels() > 1 ? output.getWritePointer(1) : nullptr;

    for (auto& voice : voices)
    {
        if (voice.velocity == 0.0f)
            continue;
        const auto slice = static_cast<size_t>(voice.slice);
        const auto first = sample.boundaries[slice];
        const auto last = sample.boundaries[slice + 1];
        const auto directSlice = voice.note >= firstSliceNote && voice.note < firstSliceNote + sliceCount;
        const auto notePitch = directSlice ? 0.0f : voice.note - root;
        const auto step = sample.sampleRate / playbackRate * std::exp2(juce::jlimit(-60.0, 60.0, static_cast<double>(notePitch + pitch)) / 12.0);
        const auto period = sample.periods[slice];
        for (int frame = start; frame < end; ++frame)
        {
            if (voice.position >= last || voice.release == 0)
            {
                voice.velocity = 0.0f;
                break;
            }

            auto envelope = std::min({1.0, static_cast<double>(voice.age) / fade,
                                     (last - voice.position) / (step * fade)});
            if (voice.release >= 0)
                envelope *= static_cast<double>(voice.release--) / releaseFrames;
            const auto gain = static_cast<float>(envelope) * voice.velocity * level;
            const auto a = playSample(left, voice.position, first, last, period, formant);
            const auto b = stereo ? playSample(right, voice.position, first, last, period, formant) : a;
            leftOut[frame] += (rightOut == nullptr ? (a + b) * 0.5f : a) * gain;
            if (rightOut != nullptr)
                rightOut[frame] += b * gain;
            ++voice.age;
            voice.position += step;
        }
    }
}

void Processor::processBlock(juce::AudioBuffer<float>& output, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    output.clear();
    {
        // The audio thread never waits or drops the last reference to sample storage.
        const juce::SpinLock::ScopedTryLockType lock(sampleLock);
        if (lock.isLocked() && pendingChange)
        {
            const auto changedAudio = audioSample == nullptr || audioSample->storage != pendingSample->storage;
            audioSample.swap(pendingSample);
            pendingChange = false;
            if (changedAudio)
            {
                voices = {};
                nextAudition = noAuditionCommand;
            }
            else
                for (auto& voice : voices)
                    if (voice.position < audioSample->boundaries[static_cast<size_t>(voice.slice)])
                        voice.velocity = 0.0f;
        }
    }

    const auto frames = output.getNumSamples();
    if (audioSample != nullptr && frames > 0 && output.getNumChannels() > 0)
    {
        const auto root = liveParameters[0]->load(std::memory_order_relaxed);
        const auto pitch = liveParameters[1]->load(std::memory_order_relaxed);
        const auto formant = std::exp2(liveParameters[2]->load(std::memory_order_relaxed) / 12.0);
        const auto level = juce::Decibels::decibelsToGain(liveParameters[3]->load(std::memory_order_relaxed));
        const auto requested = audition.exchange(noAuditionCommand, std::memory_order_relaxed);
        auto& preview = voices.back();
        if (isNonRealtime())
        {
            preview = {};
            nextAudition = noAuditionCommand;
        }
        else
        {
            if (requested != noAuditionCommand)
            {
                const bool same = requested == nextAudition ||
                    (preview.velocity != 0.0f && preview.release < 0 && preview.slice == requested);
                nextAudition = same || requested == stopAuditionCommand ? noAuditionCommand : requested;
                if (preview.velocity != 0.0f && preview.release < 0)
                    preview.release = std::max(1, juce::roundToInt(playbackRate * 0.016));
            }

            if (preview.velocity == 0.0f && nextAudition >= 0)
            {
                const auto slice = nextAudition;
                preview = Voice {static_cast<double>(audioSample->boundaries[static_cast<size_t>(slice)]),
                                 slice, firstSliceNote + slice, 0, 0, -1, 0.8f};
                nextAudition = noAuditionCommand;
            }
        }

        auto cursor = 0;
        for (const auto event : midi)
        {
            const auto time = juce::jlimit(0, frames, event.samplePosition);
            if (time == frames || event.numBytes == 0 || event.numBytes > 3)
                continue;
            render(output, cursor, time, root, pitch, formant, level);
            cursor = time;
            const auto message = event.getMessage();
            if (message.isNoteOn())
            {
                const auto note = message.getNoteNumber();
                const auto slice = note - firstSliceNote;
                trigger(slice >= 0 && slice < sliceCount ? slice : 0,
                        note, message.getChannel(), message.getFloatVelocity());
            }
            else if (message.isNoteOff() || message.isAllNotesOff() || message.isAllSoundOff())
            {
                const auto allNotes = !message.isNoteOff();
                const auto release = std::max(1, juce::roundToInt(playbackRate * 0.016));
                for (auto& voice : voices)
                    if (voice.channel == message.getChannel() && (allNotes || voice.note == message.getNoteNumber()))
                    {
                        if (message.isAllSoundOff())
                            voice.velocity = 0.0f;
                        else if (voice.release < 0)
                            voice.release = release;
                    }
            }
        }
        render(output, cursor, frames, root, pitch, formant, level);
    }
    midi.clear();
}

void Processor::processBlockBypassed(juce::AudioBuffer<float>& output, juce::MidiBuffer& midi)
{
    reset();
    output.clear();
    midi.clear();
}

void Processor::getStateInformation(juce::MemoryBlock& destination)
{
    const auto sample = getSample();
    if (sample == nullptr)
        return;
    juce::MemoryOutputStream stream(destination, false);
    stream.writeInt(stateMagic);
    for (const auto* id : parameterIds)
        stream.writeFloat(parameters.getParameter(id)->getValue());
    stream.writeInt(sample->factory);
    stream.writeDouble(sample->sampleRate);
    stream.writeInt(sample->audio.getNumChannels());
    stream.writeInt(sample->audio.getNumSamples());
    const auto nameLength = std::min(nameBytes, static_cast<int>(sample->name.getNumBytesAsUTF8()));
    stream.writeInt(nameLength);
    stream.write(sample->name.toRawUTF8(), static_cast<size_t>(nameLength));
    for (auto boundary : sample->boundaries)
        stream.writeInt(boundary);
    for (auto period : sample->periods)
        stream.writeDouble(period);
    for (int channel = 0; channel < sample->audio.getNumChannels(); ++channel)
    {
        const auto* values = sample->audio.getReadPointer(channel);
        const auto count = static_cast<size_t>(sample->audio.getNumSamples());
        if (juce::ByteOrder::isBigEndian())
            for (const auto value : std::span(values, count)) stream.writeFloat(value);
        else
            stream.write(values, count * sizeof(float));
    }
}

void Processor::setStateInformation(const void* data, int size)
{
    constexpr int headerBytes = 44;
    if (data == nullptr || size < headerBytes || size > maxStateBytes)
        return;
    juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
    if (stream.readInt() != stateMagic)
        return;
    std::array<float, parameterIds.size()> values {};
    for (auto& value : values)
    {
        value = stream.readFloat();
        if (!std::isfinite(value) || value < 0.0f || value > 1.0f)
            return;
    }
    const auto factory = stream.readInt();
    const auto rate = stream.readDouble();
    const auto channels = stream.readInt();
    const auto frames = stream.readInt();
    const auto nameLength = stream.readInt();
    if (!validRate(rate) || factory < -1 || factory >= getNumPrograms()
        || channels < 1 || channels > 2 || frames < sliceCount || frames > maxSamples / channels
        || nameLength < 0 || nameLength > nameBytes)
        return;
    const auto expectedBytes = nameLength + sizeof(int32_t) * (sliceCount + 1) + sizeof(double) * sliceCount
                             + sizeof(float) * static_cast<size_t>(frames) * static_cast<size_t>(channels);
    if (static_cast<size_t>(stream.getNumBytesRemaining()) != expectedBytes)
        return;

    std::array<char, nameBytes + 1> name {};
    if (stream.read(name.data(), nameLength) != nameLength)
        return;
    std::array<int, sliceCount + 1> boundaries {};
    for (auto& boundary : boundaries)
        boundary = stream.readInt();
    if (boundaries.front() != 0 || boundaries.back() != frames)
        return;
    for (size_t index = 1; index < boundaries.size(); ++index)
        if (boundaries[index] <= boundaries[index - 1])
            return;
    std::array<double, sliceCount> periods {};
    for (auto& period : periods)
    {
        period = stream.readDouble();
        if (!std::isfinite(period) || period < 1.0 || period > rate / 40.0)
            return;
    }

    auto audio = std::make_shared<juce::AudioBuffer<float>>(channels, frames);
    for (int channel = 0; channel < channels; ++channel)
    {
        auto* destination = audio->getWritePointer(channel);
        const auto bytes = frames * static_cast<int>(sizeof(float));
        if (juce::ByteOrder::isBigEndian())
        {
            for (int frame = 0; frame < frames; ++frame) destination[frame] = stream.readFloat();
        }
        else if (stream.read(destination, bytes) != bytes) return;
        for (const auto value : std::span(destination, static_cast<size_t>(frames)))
            if (!std::isfinite(value) || std::abs(value) > 8.0f) return;
    }

    auto sample = std::make_shared<Sample>(audio);
    sample->name = juce::String::fromUTF8(name.data(), nameLength);
    sample->sampleRate = rate;
    sample->factory = factory;
    sample->boundaries = boundaries;
    sample->periods = periods;
    const juce::ScopedLock edit(stateEditLock);
    for (size_t index = 0; index < values.size(); ++index)
        parameters.getParameter(parameterIds[index])->setValueNotifyingHost(values[index]);
    publish(std::move(sample));
}

bool Processor::writeMidiPattern(const juce::File& file) const
{
    juce::MidiMessageSequence track;
    track.addEvent(juce::MidiMessage::textMetaEvent(3, "uDAW Vocal Slicer"), 0.0);
    constexpr std::array<int, 8> notes {0, 2, 1, 3, 4, 6, 5, 7};
    for (size_t step = 0; step < notes.size(); ++step)
    {
        const auto start = static_cast<double>(step) * 240.0;
        const auto note = firstSliceNote + notes[step];
        track.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(step % 2 == 0 ? 107 : 90)), start);
        track.addEvent(juce::MidiMessage::noteOff(1, note), start + 215.0);
    }
    track.addEvent(juce::MidiMessage::endOfTrack(), 1920.0);
    track.updateMatchedPairs();
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(480);
    midi.addTrack(track);
    juce::TemporaryFile temporary(file);
    {
        auto stream = temporary.getFile().createOutputStream();
        if (stream == nullptr || !stream->openedOk() || !midi.writeTo(*stream, 0))
            return false;
        stream->flush();
        if (stream->getStatus().failed())
            return false;
    }
    return temporary.overwriteTargetFileWithTemporary();
}
}
