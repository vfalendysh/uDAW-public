#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <bit>
#include <optional>

class DiskRecording final : private juce::TimeSliceClient
{
    static constexpr int pageFrames = 8192;
    static constexpr size_t pageCount = 12, lookAhead = 4;
    static constexpr int pagesPerRequestWord = 64;

    // JUCE's WAV decoder pads short reads with zeros and returns success.
    struct CheckedInput final : juce::FileInputStream
    {
        using juce::FileInputStream::FileInputStream;
        int read(void* buffer, int bytes) override
        {
            const auto count = FileInputStream::read(buffer, bytes);
            failed |= count != bytes;
            return count;
        }
        bool setPosition(juce::int64 position) override
        {
            const auto success = FileInputStream::setPosition(position);
            failed |= !success;
            return success;
        }
        bool failed = false;
    };

public:
    class CheckedReader
    {
    public:
        static std::unique_ptr<CheckedReader> open(const juce::File& file, bool wavOnly = true)
        {
            juce::WavAudioFormat wav;
            auto input = std::make_unique<CheckedInput>(file);
            if (!input->openedOk()) return {};
            std::unique_ptr<juce::AudioFormatReader> reader;
            if (wavOnly)
                reader.reset(wav.createReaderFor(input.release(), true));
            else
            {
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                reader.reset(formats.createReaderFor(std::move(input)));
            }
            if (!reader) return {};
            const auto isWav = reader->getFormatName() == wav.getFormatName();
            return std::unique_ptr<CheckedReader>(new CheckedReader(std::move(reader), isWav));
        }

        juce::int64 length() const { return reader->lengthInSamples; }
        double sampleRate() const { return reader->sampleRate; }
        unsigned channels() const { return reader->numChannels; }
        unsigned bitDepth() const { return reader->bitsPerSample; }
        bool floatingPoint() const { return reader->usesFloatingPointData; }
        const juce::String& format() const { return reader->getFormatName(); }

        bool hasLastFrame() const { return readableLength(false) == length() && length() > 0; }

        juce::int64 readableLength(bool recoverPrefix = true) const
        {
            if (length() <= 0 || channels() < 1 || channels() > 2) return 0;
            juce::AudioBuffer<float> sample(static_cast<int>(channels()), 1);
            if (read(sample, 0, length() - 1, 1)) return length();
            if (!recoverPrefix) return 0;

            // Only the capture spool may recover a physically truncated WAV. Find its last complete frame.
            juce::int64 first = 0, last = length() - 1;
            while (first < last)
            {
                const auto middle = first + (last - first) / 2;
                if (read(sample, 0, middle, 1))
                    first = middle + 1;
                else
                    last = middle;
            }
            return first;
        }

        bool read(juce::AudioBuffer<float>& output, int destination, juce::int64 from, int length) const
        {
            if (!checkReads) return reader->read(&output, destination, length, from, true, true);
            auto& stream = *static_cast<CheckedInput*>(reader->input);
            stream.failed = false;
            return reader->read(&output, destination, length, from, true, true) && !stream.failed;
        }

    private:
        CheckedReader(std::unique_ptr<juce::AudioFormatReader> source, bool check)
            : reader(std::move(source)), checkReads(check) {}
        std::unique_ptr<juce::AudioFormatReader> reader;
        const bool checkReads;
    };

    static std::shared_ptr<DiskRecording> open(const juce::File& file, std::shared_ptr<void> lease = {},
                                               std::optional<int> recoveredFrames = {})
    {
        auto background = CheckedReader::open(file);
        if (!background || background->length() > std::numeric_limits<int>::max())
            return {};
        const auto frames = recoveredFrames.value_or(static_cast<int>(background->length()));
        const auto readable = [&](const CheckedReader& reader) {
            if (frames <= 0 || frames > reader.length() || reader.channels() < 1 || reader.channels() > 2) return false;
            juce::AudioBuffer<float> sample(static_cast<int>(reader.channels()), 1);
            return reader.read(sample, 0, frames - 1, 1);
        };
        if (!readable(*background)) return {};
        auto offline = CheckedReader::open(file);
        if (!offline || offline->length() != background->length() || offline->sampleRate() != background->sampleRate() ||
            offline->channels() != background->channels() || !readable(*offline))
            return {};
        return std::shared_ptr<DiskRecording>(new DiskRecording(std::move(background), std::move(offline), std::move(lease), frames));
    }

    ~DiskRecording() override { worker().removeTimeSliceClient(this); }
    int length() const { return frames; }
    bool hasCompleteBackingFile() const { return frames == offline->length(); }
    int numChannels() const { return channels; }
    double sampleRate() const { return rate; }
    int bitDepth() const { return bits; }
    bool floatingPoint() const { return floating; }

    bool read(juce::AudioBuffer<float>& output, int destination, int from, int length) const
    {
        const juce::ScopedLock lock(offlineLock);
        return offline->read(output, destination, from, length);
    }

    void request(int sample) const noexcept
    {
        if (sample < 0 || sample >= frames) return;
        requestPage(sample / pageFrames);
    }

    bool prepareRange(int first, int last) const noexcept
    {
        first = std::max(0, first);
        last = std::min(last, frames - 1);
        if (first > last) return true;
        // An extreme stretch can cross more pages than the cache can hold. Prime its
        // first pages and let reads request the rest as playback reaches them.
        const auto firstPage = first / pageFrames;
        const auto lastPage = std::min(last / pageFrames, firstPage + static_cast<int>(pageCount) - 1);
        bool ready = true;
        for (int page = firstPage; page <= lastPage; ++page)
        {
            if (auto* present = findPage(page))
                present->lastUse = ++stamp;
            else
            {
                requestPage(page);
                ready = false;
            }
        }
        return ready;
    }

    bool readBuffered(juce::AudioBuffer<float>& output, int from, int count) const noexcept
    {
        int done = 0;
        bool ready = true;
        while (done < count)
        {
            const auto sample = from + done;
            const auto page = sample / pageFrames;
            const auto within = sample % pageFrames;
            const auto size = std::min(count - done, pageFrames - within);
            bool copied = false;
            if (auto* present = findPage(page))
            {
                // Pin only this slot and verify it still holds the page seen by findPage.
                const juce::SpinLock::ScopedTryLockType guard(present->lock);
                if (guard.isLocked() && present->number.load() == page)
                {
                    present->lastUse = ++stamp;
                    for (int channel = 0; channel < channels; ++channel)
                        output.copyFrom(channel, done, present->samples, channel, within, size);
                    copied = true;
                }
            }
            if (!copied)
            {
                ready = false;
                request(sample);
                output.clear(done, size);
            }
            if (done + size == count)
                for (int next = page + 1; next < page + static_cast<int>(lookAhead) && next <= (frames - 1) / pageFrames; ++next)
                    if (!findPage(next)) requestPage(next);
            done += size;
        }
        return ready;
    }

private:
    friend int runTransportTest();

    struct Page
    {
        juce::SpinLock lock;
        std::atomic<int> number {-1};
        std::atomic<uint64_t> lastUse {0};
        juce::AudioBuffer<float> samples;
    };

    static juce::TimeSliceThread& worker()
    {
        struct ReaderThread final : juce::TimeSliceThread
        {
            ReaderThread() : juce::TimeSliceThread("Recorded audio read-ahead") { startThread(); }
        };
        static ReaderThread thread;
        return thread;
    }

    DiskRecording(std::unique_ptr<CheckedReader> backgroundReader,
                  std::unique_ptr<CheckedReader> offlineReader,
                  std::shared_ptr<void> keepFile, int readableFrames)
        : frames(readableFrames), channels(static_cast<int>(backgroundReader->channels())),
          rate(backgroundReader->sampleRate()), bits(static_cast<int>(backgroundReader->bitDepth())),
          floating(backgroundReader->floatingPoint()), lease(std::move(keepFile)),
          background(std::move(backgroundReader)), offline(std::move(offlineReader)), scratch(channels, pageFrames),
          requestWords(1 + ((frames - 1) / pageFrames) / pagesPerRequestWord),
          requests(std::make_unique<std::atomic<uint64_t>[]>(requestWords))
    {
        for (auto& page : pages) page.samples.setSize(channels, pageFrames);
        for (int page = 0; page < static_cast<int>(lookAhead) && page <= (frames - 1) / pageFrames; ++page)
            requestPage(page);
        worker().addTimeSliceClient(this);
    }

    Page* findPage(int number) const noexcept
    {
        const auto found = std::find_if(pages.begin(), pages.end(), [&](const auto& page) { return page.number == number; });
        return found == pages.end() ? nullptr : &*found;
    }

    void requestPage(int page) const noexcept
    {
        const auto mask = uint64_t{1} << (page % pagesPerRequestWord);
        requests[page / pagesPerRequestWord].fetch_or(mask, std::memory_order_relaxed);
        pending.store(true, std::memory_order_release);
    }

    void loadPage(int page)
    {
        if (findPage(page)) return;
        const auto from = page * pageFrames;
        const auto length = std::min(pageFrames, frames - from);
        if (!background->read(scratch, 0, from, length)) return;
        scratch.clear(length, pageFrames - length);
        // Only this worker replaces slots. Read each age once as the callback updates them.
        auto* victim = &pages.front();
        auto oldest = victim->lastUse.load();
        for (auto& candidate : pages)
        {
            const auto age = candidate.lastUse.load();
            if (age < oldest) { victim = &candidate; oldest = age; }
        }
        const juce::SpinLock::ScopedLockType lock(victim->lock);
        std::swap(victim->samples, scratch);
        victim->number = page;
        victim->lastUse = ++stamp;
    }

    int useTimeSlice() override
    {
        if (scanRemaining == 0 && activeRequests == 0)
        {
            if (!pending.exchange(false, std::memory_order_acquire)) return 3;
            scanRemaining = requestWords;
        }
        // Preserve an incomplete scan across time slices so one source cannot monopolize the worker.
        for (int loaded = 0; loaded < static_cast<int>(lookAhead);)
        {
            if (activeRequests == 0)
            {
                if (scanRemaining == 0) break;
                scanWord = (scanWord + 1) % requestWords;
                activeRequests = requests[scanWord].exchange(0, std::memory_order_relaxed);
                --scanRemaining;
                continue;
            }
            const auto page = scanWord * pagesPerRequestWord + std::countr_zero(activeRequests);
            activeRequests &= activeRequests - 1;
            loadPage(page);
            ++loaded;
        }
        return 3;
    }

    const int frames, channels;
    const double rate;
    const int bits;
    const bool floating;
    const std::shared_ptr<void> lease;
    std::unique_ptr<CheckedReader> background, offline;
    juce::AudioBuffer<float> scratch;
    mutable juce::CriticalSection offlineLock;
    mutable std::array<Page, pageCount> pages;
    const int requestWords;
    const std::unique_ptr<std::atomic<uint64_t>[]> requests;
    mutable std::atomic<bool> pending {false};
    // Only the background reader touches the in-progress scan.
    int scanWord = -1, scanRemaining = 0;
    uint64_t activeRequests = 0;
    mutable std::atomic<uint64_t> stamp {0};
};
