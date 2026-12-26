#pragma once

#include "../Session.h"
#include "../DiskRecording.h"

#include <algorithm>
#include <new>

class Session::CaptureSpool final : private juce::TimeSliceClient
{
public:
    static constexpr int bufferFrames = 131072;

    CaptureSpool(juce::TimeSliceThread& worker, double sampleRate, int channels, bool summarize = false)
        : thread(worker), buffer(channels, bufferFrames), summarize(summarize)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file->path.createOutputStream();
        writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withNumChannels(channels)
            .withSampleRate(sampleRate).withBitsPerSample(32)
            .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer) thread.addTimeSliceClient(this);
    }

    ~CaptureSpool() override { close(); }
    bool ready() const { return writer != nullptr; }

    bool canWrite(int frames) const noexcept
    {
        return !closed && !failed.load(std::memory_order_acquire) && fifo.getFreeSpace() >= frames;
    }

    void push(const std::array<std::vector<float>, 2>* samples, int frames) noexcept
    {
        std::array<const float*, 2> channels {};
        if (samples != nullptr)
            for (size_t ch = 0; ch < channels.size(); ++ch) channels[ch] = (*samples)[ch].data();
        pushFrames(samples ? channels.data() : nullptr, frames);
    }

    void pushFrames(const float* const* samples, int frames) noexcept
    {
        auto region = fifo.write(frames);
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            if (samples != nullptr)
            {
                const auto* input = samples[channel];
                buffer.copyFrom(channel, region.startIndex1, input, region.blockSize1);
                buffer.copyFrom(channel, region.startIndex2, input + region.blockSize1, region.blockSize2);
            }
            else
            {
                buffer.clear(channel, region.startIndex1, region.blockSize1);
                buffer.clear(channel, region.startIndex2, region.blockSize2);
            }
        }
    }

    std::unique_ptr<DiskRecording::CheckedReader> finish()
    {
        close();
        return DiskRecording::CheckedReader::open(path());
    }

    bool writeFailed() const { return failed.load(std::memory_order_acquire); }
    std::shared_ptr<DiskRecording> reopenDisk(int frames) const { return DiskRecording::open(path(), file, frames); }
    juce::File path() const { return file->path; }

    void markForRecovery() noexcept { recoveryNeeded = true; }
    bool needsRecovery() const noexcept { return recoveryNeeded; }

    juce::File preserve()
    {
        file->retain = true;
        try
        {
            close();
            if (path().getSize() == 0) return {};
            const auto directory = path().getSiblingFile("uDAW Recovered Recordings");
            if (directory.createDirectory().wasOk())
            {
                const auto recovered = directory.getChildFile(juce::Uuid().toString() + ".wav");
                if (file.use_count() == 1 && path().moveFileTo(recovered)) return recovered;
            }
        }
        catch (const std::exception&) {}
        return path().existsAsFile() ? path() : juce::File{};
    }

    std::vector<WaveformPeak> waveform(int readableFrames) const
    {
        const auto frames = std::min(readableFrames, writtenFrames);
        const auto count = std::min(4096, frames);
        std::vector<WaveformPeak> result(static_cast<size_t>(count));
        for (int bin = 0; bin < count; ++bin)
        {
            const auto first = static_cast<int>(static_cast<int64_t>(bin) * frames / count) / peakFrames;
            const auto lastFrame = static_cast<int>(static_cast<int64_t>(bin + 1) * frames / count) - 1;
            auto& peak = result[static_cast<size_t>(bin)];
            for (int index = first; index <= lastFrame / peakFrames; ++index)
                for (size_t channel = 0; channel < 2; ++channel)
                {
                    peak.low[channel] = std::min(peak.low[channel], peaks[static_cast<size_t>(index)].low[channel]);
                    peak.high[channel] = std::max(peak.high[channel], peaks[static_cast<size_t>(index)].high[channel]);
                }
        }
        return result;
    }

private:
    void collectPeaks(int offset, int frames)
    {
        while (frames > 0)
        {
            const auto within = writtenFrames % peakFrames;
            if (within == 0) peaks.emplace_back();
            const auto count = std::min(frames, peakFrames - within);
            peaks.back().include(buffer, offset, count);
            writtenFrames += count;
            offset += count;
            frames -= count;
        }
    }

    int useTimeSlice() override
    {
        if (writeFailed()) return 10;
        const auto region = fifo.read(16384);
        if (region.blockSize1 == 0) return 2;
        if (!writer->writeFromAudioSampleBuffer(buffer, region.startIndex1, region.blockSize1) ||
            (region.blockSize2 != 0 && !writer->writeFromAudioSampleBuffer(buffer, region.startIndex2, region.blockSize2)))
            failed.store(true, std::memory_order_release);
        else if (summarize)
        {
            try
            {
                collectPeaks(region.startIndex1, region.blockSize1);
                collectPeaks(region.startIndex2, region.blockSize2);
            }
            catch (const std::bad_alloc&) { summarize = false; }
        }
        return 0;
    }

    void close()
    {
        if (!writer) return;
        thread.removeTimeSliceClient(this);
        closed = true;
        while (useTimeSlice() == 0) {}
        if (!writer->flush()) failed.store(true, std::memory_order_release);
        writer.reset();
    }

    juce::TimeSliceThread& thread;
    struct CaptureFile
    {
        juce::File path = juce::File::createTempFile(".wav");
        bool retain = false;
        ~CaptureFile() { if (!retain) path.deleteFile(); }
    };
    std::shared_ptr<CaptureFile> file = std::make_shared<CaptureFile>();
    juce::AbstractFifo fifo {bufferFrames};
    juce::AudioBuffer<float> buffer;
    bool summarize;
    bool closed = false, recoveryNeeded = false;
    static constexpr int peakFrames = 32768;
    int writtenFrames = 0;
    std::vector<WaveformPeak> peaks;
    std::unique_ptr<juce::AudioFormatWriter> writer;
    std::atomic<bool> failed {false};
};
