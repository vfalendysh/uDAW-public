#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <optional>

namespace studio
{
struct RenderLoudness
{
    std::optional<double> integrated;
    double truePeak = -std::numeric_limits<double>::infinity();
    std::optional<double> range;
};

struct LiveLoudness
{
    std::optional<double> momentary, shortTerm;
    double truePeak = -std::numeric_limits<double>::infinity();
};

class StereoLoudnessMeter
{
public:
    static constexpr int blockSize = 4096;

    explicit StereoLoudnessMeter(double rate, bool collectIntegrated = true)
        : hop(std::max(1, juce::roundToInt(rate * 0.1))),
          collectIntegrated(collectIntegrated),
          upsample(2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true)
    {
        for (auto& channel : filters)
        {
            channel[0] = shelf(rate);
            channel[1] = rlb(rate);
        }
        upsample.initProcessing(blockSize);
    }

    void add(const juce::AudioBuffer<float>& buffer, int count)
    {
        readPeak(buffer, count);
        const auto* left = buffer.getReadPointer(0);
        const auto* right = buffer.getReadPointer(1);
        for (int i = 0; i < count; ++i)
        {
            const auto l = filters[0][1].tick(filters[0][0].tick(left[i]));
            const auto r = filters[1][1].tick(filters[1][0].tick(right[i]));
            power += l * l + r * r;
            if (++samples != hop) continue;
            segments[next] = power / hop;
            next = (next + 1) % segments.size();
            power = 0;
            samples = 0;
            segmentCount = std::min(segmentCount + 1, segments.size());
            if (collectIntegrated && segmentCount >= 4)
                blocks.push_back(energyFor(4));
            if (collectRange && segmentCount >= 30 && ++rangeTick == 10)
            {
                rangeTick = 0;
                shortTerm.push_back(energyFor(30));
            }
        }
    }

    LiveLoudness live() const
    {
        const auto level = [this](size_t segmentsInWindow) -> std::optional<double> {
            if (segmentCount < segmentsInWindow) return {};
            const auto energy = energyFor(segmentsInWindow);
            return energy > 0 ? -0.691 + 10 * std::log10(energy) : -std::numeric_limits<double>::infinity();
        };
        return {level(4), level(30), peak > 0 ? 20 * std::log10(static_cast<double>(peak))
                                             : -std::numeric_limits<double>::infinity()};
    }

    void reset()
    {
        samples = 0;
        next = segmentCount = 0;
        power = peak = 0;
        blocks.clear();
        shortTerm.clear();
        rangeTick = 9;
        for (auto& channel : filters)
            for (auto& filter : channel)
                filter.s1 = filter.s2 = 0;
        upsample.reset();
    }

    RenderLoudness finish()
    {
        juce::AudioBuffer<float> silence(2, 256);
        silence.clear();
        readPeak(silence, silence.getNumSamples());
        RenderLoudness result;
        if (peak > 0) result.truePeak = 20 * std::log10(static_cast<double>(peak));
        const auto above = [&](double gate) -> std::optional<double> {
            double energy = 0;
            size_t count = 0;
            for (const auto block : blocks)
                if (block > gate)
                {
                    energy += block;
                    ++count;
                }
            return count != 0 ? std::optional<double>{energy / count} : std::nullopt;
        };
        constexpr auto offset = -0.691;
        const auto absoluteGate = std::pow(10.0, (-70 - offset) * 0.1);
        if (const auto absolute = above(absoluteGate))
            if (const auto gated = above(std::max(absoluteGate, *absolute * 0.1)))
                result.integrated = offset + 10 * std::log10(*gated);
        if (collectRange)
        {
            std::vector<double> levels;
            for (auto energy : shortTerm)
                if (energy >= absoluteGate) levels.push_back(energy);
            if (!levels.empty())
            {
                const auto relativeGate = std::accumulate(levels.begin(), levels.end(), 0.0) / levels.size() * 0.01;
                std::erase_if(levels, [relativeGate](double energy) { return energy < relativeGate; });
                std::sort(levels.begin(), levels.end());
                if (levels.size() >= 2)
                {
                    const auto percentile = [&](double fraction) {
                        const auto index = fraction * (levels.size() - 1);
                        const auto low = static_cast<size_t>(index);
                        const auto a = 10 * std::log10(levels[low]);
                        const auto b = 10 * std::log10(levels[std::min(low + 1, levels.size() - 1)]);
                        return std::lerp(a, b, index - low);
                    };
                    result.range = percentile(0.95) - percentile(0.10);
                }
            }
        }
        return result;
    }

    void enableRange() { collectRange = true; }

private:
    double energyFor(size_t segmentsInWindow) const
    {
        double sum = 0;
        for (size_t i = 1; i <= segmentsInWindow; ++i)
            sum += segments[(next + segments.size() - i) % segments.size()];
        return sum / segmentsInWindow;
    }

    struct Biquad
    {
        double b0, b1, b2, a1, a2;
        double s1 = 0, s2 = 0;
        double tick(double x)
        {
            const auto y = b0 * x + s1;
            s1 = b1 * x - a1 * y + s2;
            s2 = b2 * x - a2 * y;
            return y;
        }
    };

    // BS.1770 K-weighting. Map the two analogue sections to the output sample rate.
    static Biquad shelf(double rate)
    {
        const auto k = std::tan(juce::MathConstants<double>::pi * 1681.974450955533 / rate);
        const auto q = k / 0.7071752369554196;
        const auto h = std::pow(10.0, 3.999843853973347 / 20);
        const auto b = std::pow(h, 0.4996667741545416);
        const auto squared = k * k;
        const auto d = 1 + q + squared;
        return {(h + b * q + squared) / d, 2 * (squared - h) / d, (h - b * q + squared) / d,
                2 * (squared - 1) / d, (1 - q + squared) / d};
    }

    static Biquad rlb(double rate)
    {
        const auto k = std::tan(juce::MathConstants<double>::pi * 38.13547087602444 / rate);
        const auto q = k / 0.5003270373238773;
        const auto squared = k * k;
        const auto d = 1 + q + squared;
        return {1, -2, 1, 2 * (squared - 1) / d, (1 - q + squared) / d};
    }

    void readPeak(const juce::AudioBuffer<float>& buffer, int count)
    {
        const auto signal = juce::dsp::AudioBlock<const float>(buffer).getSubBlock(0, static_cast<size_t>(count));
        const auto reconstructed = upsample.processSamplesUp(signal);
        for (size_t channel = 0; channel < 2; ++channel)
        {
            peak = std::max(peak, buffer.getMagnitude(static_cast<int>(channel), 0, count));
            const auto magnitude = juce::FloatVectorOperations::findMinAndMax(reconstructed.getChannelPointer(channel),
                static_cast<int>(reconstructed.getNumSamples()));
            peak = std::max({peak, std::abs(magnitude.getStart()), std::abs(magnitude.getEnd())});
        }
    }

    const int hop;
    const bool collectIntegrated;
    int samples = 0;
    size_t next = 0, segmentCount = 0;
    double power = 0;
    float peak = 0;
    std::array<double, 30> segments {};
    std::vector<double> blocks;
    std::vector<double> shortTerm;
    int rangeTick = 9;
    bool collectRange = false;
    std::array<std::array<Biquad, 2>, 2> filters {};
    juce::dsp::Oversampling<float> upsample;
};

inline std::optional<RenderLoudness> measureRenderedWav(const juce::File& file, const std::function<bool()>& continueReading)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
    if (!reader || reader->numChannels != 2 || reader->sampleRate < 32000) return {};
    const juce::ScopedNoDenormals suppressDenormals;
    StereoLoudnessMeter meter(reader->sampleRate);
    juce::AudioBuffer<float> block(2, StereoLoudnessMeter::blockSize);
    for (int64_t start = 0; start < reader->lengthInSamples;)
    {
        if (continueReading && !continueReading()) return {};
        const auto count = static_cast<int>(std::min<int64_t>(reader->lengthInSamples - start, block.getNumSamples()));
        if (!reader->read(&block, 0, count, start, true, true)) return {};
        meter.add(block, count);
        start += count;
    }
    return meter.finish();
}
}
