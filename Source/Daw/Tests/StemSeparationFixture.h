#pragma once

#include "../StemSeparation.h"

namespace stem_tests
{
struct Fixture
{
    std::atomic<bool> missingDependency{false}, cached{false}, cachedSix{false}, fail{false}, hold{false},
                      entered{false}, omitGuitar{false};
    std::atomic<int> downloads{0}, sixDownloads{0}, renders{0};

    static juce::File python() { return juce::File::getSpecialLocation(juce::File::currentExecutableFile); }

    studio::stemSeparation::Execution run(const juce::StringArray& arguments, const std::atomic<bool>& cancelled)
    {
        namespace stem = studio::stemSeparation;
        using Result = stem::Execution;
        const auto isSix = arguments[6] == "htdemucs_6s";
        if (!isSix && arguments[6] != "htdemucs") return Result::failed;
        const auto spec = stem::modelSpec(isSix ? stem::Model::six : stem::Model::four);
        auto& modelCached = isSix ? cachedSix : cached;
        if (arguments[5] == "check" || arguments[5] == "download")
        {
            if (arguments[5] == "download")
            {
                ++(isSix ? sixDownloads : downloads);
                modelCached = true;
            }
            const auto data = missingDependency ? R"({"status":"dependencies","imports":[true,true,false,true],"detail":"torchaudio is missing"})" :
                modelCached ? R"({"status":"ready","imports":[true,true,true,true],"detail":""})" :
                         R"({"status":"missingModel","imports":[true,true,true,true],"detail":""})";
            return juce::File(arguments[arguments.size() - 1]).replaceWithText(data) ? Result::succeeded : Result::failed;
        }
        ++renders;
        entered.store(true);
        const auto start = juce::Time::getMillisecondCounter();
        while (hold && !cancelled && juce::Time::getMillisecondCounter() - start < 4000)
            juce::Thread::sleep(2);
        if (cancelled) return Result::cancelled;
        if (fail || hold || !modelCached) return Result::failed;
        const auto source = juce::File(arguments[arguments.size() - 1]);
        const auto folder = source.getParentDirectory().getChildFile(spec.id).getChildFile("source");
        if (folder.createDirectory().failed()) return Result::failed;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(source.createInputStream().release(), true));
        if (!reader || reader->sampleRate != stem::outputRate || reader->numChannels != 2 || reader->lengthInSamples <= 0)
            return Result::failed;
        const auto frames = static_cast<int>(reader->lengthInSamples);
        juce::AudioBuffer<float> original(2, frames), part(2, frames);
        if (!reader->read(&original, 0, frames, 0, true, true)) return Result::failed;
        const auto parts = spec.outputs.size();
        const auto divisor = static_cast<float>(parts * (parts + 1) / 2);
        for (size_t i = 0; i < parts; ++i)
        {
            const auto& output = spec.outputs[i];
            if (omitGuitar && juce::String(output.file) == "guitar.wav") continue;
            std::unique_ptr<juce::OutputStream> stream = folder.getChildFile(output.file).createOutputStream();
            auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(stem::outputRate)
                .withNumChannels(2).withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
            for (int channel = 0; channel < 2; ++channel)
                part.copyFrom(channel, 0, original.getReadPointer(channel), frames, static_cast<float>(i + 1) / divisor);
            if (!writer || !writer->writeFromAudioSampleBuffer(part, 0, frames)) return Result::failed;
        }
        return Result::succeeded;
    }

    static std::shared_ptr<AudioSource> tone()
    {
        auto source = std::make_shared<AudioSource>();
        source->rate = studio::stemSeparation::outputRate;
        source->name = "Original fixture";
        source->samples.setSize(2, studio::stemSeparation::outputRate);
        for (int frame = 0; frame < source->frameCount(); ++frame)
        {
            const auto time = static_cast<double>(frame) / source->rate;
            source->samples.setSample(0, frame, static_cast<float>(0.25 * std::sin(220 * juce::MathConstants<double>::twoPi * time)));
            source->samples.setSample(1, frame, static_cast<float>(0.18 * std::cos(330 * juce::MathConstants<double>::twoPi * time)));
        }
        Session::buildPeaks(*source);
        return source;
    }
};
}
