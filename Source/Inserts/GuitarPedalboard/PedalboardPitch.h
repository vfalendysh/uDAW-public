#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <signalsmith-linear/fft.h>

namespace studio
{
class PedalboardPitch
{
public:
    enum class Quality : size_t { normal, compact, dense };

    void prepare(double rate)
    {
        const auto frames = static_cast<int>(Fft::fastSizeAbove(static_cast<size_t>(std::clamp(juce::roundToInt(rate * 0.0425), 512, 4096))));
        windows[0].prepare(frames, 0.75f);
        windows[1].prepare(std::min(frames, 1536), 0.25f);
        windows[2].prepare(std::min(frames, 1280), 0.25f);
        fadeStep = static_cast<float>(1.0 / (0.008 * rate));
        reset();
    }

    int latency(Quality quality) const { return windows[static_cast<size_t>(quality)].frames; }

    void reset()
    {
        for (auto& window : windows) window.reset();
    }

    void process(juce::AudioBuffer<float>& audio, float semitones, float mix, float level, Quality quality)
    {
        auto& window = windows[static_cast<size_t>(quality)];
        if (window.frames == 0) return;
        if (quality != activeQuality)
        {
            window.reset();
            activeQuality = quality;
        }
        const auto wanted = semitones == 0 ? 0.0f : mix;
        const auto shift = wanted > 0 || window.wetMix > 0;
        if (wanted > 0) window.ratio = std::exp2(semitones / 12.0f);
        if (!shift && window.warm > 0) window.clearAnalysis();
        std::array samples {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto target = window.warm >= window.frames ? wanted : 0.0f;
            window.wetMix += std::clamp(target - window.wetMix, -fadeStep, fadeStep);
            for (size_t channel = 0; channel < samples.size(); ++channel)
            {
                auto& sample = samples[channel][i];
                auto& state = window.channels[channel];
                const auto index = static_cast<size_t>(window.cursor);
                const auto dry = std::exchange(state.input[index], sample);
                const auto wet = std::exchange(state.output[index], 0.0f);
                sample = std::lerp(dry, wet * level, window.wetMix);
            }
            if (++window.cursor == window.frames) window.cursor = 0;
            if (shift && window.warm < window.frames) ++window.warm;
            if (--window.untilAnalysis == 0)
            {
                window.untilAnalysis = window.hop;
                if (shift) window.render();
            }
        }
    }

private:
    using Fft = signalsmith::linear::RealFFT<float>;
    using Bin = std::complex<float>;
    static constexpr auto cycle = juce::MathConstants<float>::twoPi;

    struct Channel
    {
        std::vector<float> input, output, lastPhase, phase, lastAnchor, anchor;
    };

    struct Window
    {
        void prepare(int size, float taper)
        {
            fft.resize(static_cast<size_t>(size));
            frames = static_cast<int>(fft.size());
            hop = frames / 8;
            bins = frames / 2;
            inputWindow.resize(frames);
            outputWindow.resize(frames);
            frame.resize(frames);
            spectrum.resize(bins);
            output.resize(bins);
            energy.resize(bins);
            peaks.reserve(bins);
            std::vector<float> weight(static_cast<size_t>(hop), 0.0f);
            for (int i = 0; i < frames; ++i)
            {
                const auto edge = static_cast<float>(2 * std::min(i, frames - i)) / frames;
                const auto w = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * std::min(1.0f, edge / taper));
                inputWindow[i] = w;
                weight[static_cast<size_t>(i % hop)] += w * w;
            }
            for (int i = 0; i < frames; ++i) outputWindow[i] = inputWindow[i] / (frames * weight[static_cast<size_t>(i % hop)]);
            for (auto& channel : channels)
            {
                channel.input.resize(frames);
                channel.output.resize(frames);
                channel.lastPhase.resize(bins);
                channel.phase.resize(bins);
                channel.lastAnchor.resize(bins);
                channel.anchor.resize(bins);
            }
            reset();
        }

        void clearAnalysis()
        {
            for (auto& channel : channels)
            {
                std::fill(channel.output.begin(), channel.output.end(), 0.0f);
                std::fill(channel.lastPhase.begin(), channel.lastPhase.end(), 0.0f);
                std::fill(channel.lastAnchor.begin(), channel.lastAnchor.end(), absent);
            }
            warm = 0;
        }

        void reset()
        {
            for (auto& channel : channels) std::fill(channel.input.begin(), channel.input.end(), 0.0f);
            clearAnalysis();
            cursor = 0;
            untilAnalysis = hop;
            wetMix = 0;
        }

        void render()
        {
            for (auto& channel : channels)
            {
                auto at = cursor;
                for (int i = 0; i < frames; ++i)
                {
                    frame[i] = channel.input[at] * inputWindow[i];
                    if (++at == frames) at = 0;
                }
                fft.fft(frame.data(), spectrum.data());
                spectrum[0] = {};
                auto strongest = 0.0f;
                for (int i = 1; i < bins; ++i)
                {
                    energy[i] = std::norm(spectrum[i]);
                    strongest = std::max(strongest, energy[i]);
                    channel.phase[i] = std::arg(spectrum[i]);
                }
                peaks.clear();
                for (int i = 1; i < bins - 1; ++i)
                    if (energy[i] > strongest * 0.000016f && energy[i] > energy[i - 1] && energy[i] >= energy[i + 1])
                        peaks.push_back(i);
                std::fill(channel.anchor.begin(), channel.anchor.end(), absent);
                std::fill(output.begin(), output.end(), Bin{});
                for (size_t peak = 0; peak < peaks.size(); ++peak)
                {
                    const auto bin = peaks[peak];
                    const auto advance = cycle * bin * hop / frames;
                    const auto change = std::remainder(channel.phase[bin] - channel.lastPhase[bin] - advance, cycle);
                    const auto previous = previousAnchor(channel, bin);
                    const auto phase = previous == absent ? channel.phase[bin] : std::remainder(previous + (advance + change) * ratio, cycle);
                    channel.anchor[bin] = phase;
                    const auto rotation = std::polar(1.0f, phase - channel.phase[bin]);
                    const auto shiftBy = juce::roundToInt(bin * (ratio - 1.0f));
                    const auto begin = peak == 0 ? 1 : (peaks[peak - 1] + bin) / 2 + 1;
                    const auto end = peak + 1 == peaks.size() ? bins : (peaks[peak + 1] + bin) / 2 + 1;
                    // Keep each peak and its neighboring bins together as they move to the new pitch.
                    for (int i = std::max(begin, 1 - shiftBy); i < std::min(end, bins - shiftBy); ++i)
                        output[i + shiftBy] += spectrum[i] * rotation;
                }
                channel.phase.swap(channel.lastPhase);
                channel.anchor.swap(channel.lastAnchor);
                if (peaks.empty()) continue;
                fft.ifft(output.data(), frame.data());
                at = cursor;
                for (int i = 0; i < frames; ++i)
                {
                    channel.output[at] += frame[i] * outputWindow[i];
                    if (++at == frames) at = 0;
                }
            }
        }

        static float previousAnchor(const Channel& channel, int bin)
        {
            for (const auto offset : {0, -1, 1})
                if (const auto value = channel.lastAnchor[bin + offset]; value != absent) return value;
            return absent;
        }

        static constexpr float absent = 1000.0f;
        Fft fft;
        std::array<Channel, 2> channels;
        std::vector<float> inputWindow, outputWindow, frame, energy;
        std::vector<Bin> spectrum, output;
        std::vector<int> peaks;
        int frames = 0, bins = 0, hop = 0, cursor = 0, untilAnalysis = 0, warm = 0;
        float ratio = 1, wetMix = 0;
    };

    std::array<Window, 3> windows;
    float fadeStep = 1;
    Quality activeQuality = Quality::normal;
};
}
