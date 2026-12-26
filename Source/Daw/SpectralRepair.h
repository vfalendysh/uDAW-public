#pragma once

#include "Mixer.h"
#include <juce_dsp/juce_dsp.h>
#include <juce_graphics/juce_graphics.h>

namespace studio
{
struct SpectralBand
{
    double low = 200, high = 2000, reduction = 18;
};

namespace spectral
{
constexpr int order = 12, size = 1 << order, hop = size / 4;

inline std::array<float, size> window()
{
    std::array<float, size> result {};
    for (int i = 0; i < size; ++i)
        result[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * i / size));
    return result;
}

inline double binFromFrequency(double frequency, double rate) { return frequency * size / rate; }

inline double frequencyAt(double fraction, double nyquist)
{
    return 20 * std::pow(nyquist / 20, std::clamp(fraction, 0.0, 1.0));
}

inline double frequencyFraction(double hz, double nyquist)
{
    return std::clamp(std::log(std::max(20.0, hz) / 20) / std::log(nyquist / 20), 0.0, 1.0);
}
}

inline juce::String attenuateSpectrum(Clip& clip, TimeRange region, SpectralBand band, int64_t available) try
{
    if (!clip.validSourceBounds() || clip.loop || clip.compound)
        return "Choose a regular audio clip for spectral repair.";
    if (!region.valid() || region.start < clip.start || region.end > clip.end() ||
        !std::isfinite(region.start) || !std::isfinite(region.end))
        return "Select a time range inside one audio clip.";
    const auto& original = *clip.source;
    const auto rate = original.rate;
    if (!std::isfinite(band.low) || !std::isfinite(band.high) || !std::isfinite(band.reduction) ||
        band.low < 20 || band.high <= band.low || band.high > rate * 0.5 || band.reduction <= 0 || band.reduction > 60)
        return "Choose a valid frequency range and reduction.";
    const auto first = static_cast<int>(std::clamp<int64_t>(std::llround((clip.in + region.start - clip.start) * rate), 0,
                                                           original.samples.getNumSamples()));
    const auto last = static_cast<int>(std::clamp<int64_t>(std::llround((clip.in + region.end - clip.start) * rate), 0,
                                                          original.samples.getNumSamples()));
    if (last - first < 2) return "Select a time range at least two samples long.";
    const auto channels = original.samples.getNumChannels();
    const auto bytes = static_cast<int64_t>(original.samples.getNumSamples()) * channels * static_cast<int64_t>(sizeof(float));
    if (bytes > available || bytes > (1LL << 30) - 4096) return "There is not enough audio memory for this edit.";
    auto audio = std::make_shared<AudioSource>();
    audio->name = original.name.substring(0, 160) + " (Spectral repair)";
    audio->rate = rate;
    audio->samples.makeCopyOf(original.samples);
    audio->format = "Rendered WAV";

    constexpr auto size = spectral::size, hop = spectral::hop;
    const auto window = spectral::window();
    const auto low = spectral::binFromFrequency(band.low, rate);
    const auto high = spectral::binFromFrequency(band.high, rate);
    const auto bandwidth = std::max(1.0, std::min(2.0, (high - low) * 0.5));
    const auto amount = juce::Decibels::decibelsToGain(static_cast<float>(-band.reduction)) - 1;
    std::array<float, size / 2 + 1> adjustment {};
    for (int bin = 0; bin <= size / 2; ++bin)
    {
        const auto margin = std::min(bin - low, high - bin);
        adjustment[static_cast<size_t>(bin)] = static_cast<float>(std::clamp((margin + bandwidth) / (2 * bandwidth), 0.0, 1.0)) * amount;
    }
    const auto edge = std::max(1, std::min(juce::roundToInt(rate * 0.008), (last - first) / 2));
    juce::dsp::FFT fft(spectral::order);
    std::array<float, 2 * size> frame {};
    for (int channel = 0; channel < channels; ++channel)
    {
        const auto* input = original.samples.getReadPointer(channel);
        auto* output = audio->samples.getWritePointer(channel);
        for (int at = first - size + hop; at < last; at += hop)
        {
            frame.fill(0);
            for (int i = std::max(0, -at); i < size && at + i < original.samples.getNumSamples(); ++i)
                frame[static_cast<size_t>(i)] = input[at + i] * window[static_cast<size_t>(i)];
            fft.performRealOnlyForwardTransform(frame.data(), true);
            for (size_t bin = 0; bin < adjustment.size(); ++bin)
            {
                frame[bin * 2] *= adjustment[bin];
                frame[bin * 2 + 1] *= adjustment[bin];
            }
            fft.performRealOnlyInverseTransform(frame.data());
            for (int i = std::max(first, at); i < std::min(last, at + size); ++i)
            {
                const auto pos = static_cast<size_t>(i - at);
                const auto fade = std::min({1.0f, static_cast<float>(i - first) / edge, static_cast<float>(last - 1 - i) / edge});
                // Four periodic Hann windows overlap with a constant squared weight of 1.5.
                output[i] += frame[pos] * window[pos] * fade * (2.0f / 3);
            }
        }
    }
    Session::buildPeaks(*audio);
    clip.rememberAudioBeforeEdit();
    clip.source = std::move(audio);
    return {};
}
catch (const std::bad_alloc&) { return "Could not allocate audio for this edit."; }

inline juce::Image spectralImage(const Clip& clip, TimeRange range)
{
    constexpr auto width = 220, height = 120;
    juce::Image image(juce::Image::RGB, width, height, true);
    juce::Image::BitmapData pixels(image, juce::Image::BitmapData::writeOnly);
    const auto& samples = clip.source->samples;
    const auto rate = clip.source->rate;
    const auto window = spectral::window();
    juce::dsp::FFT fft(spectral::order);
    std::array<float, 2 * spectral::size> frame {};
    for (int x = 0; x < width; ++x)
    {
        const auto at = range.start + (x + 0.5) * range.length() / width;
        const auto center = static_cast<int>(std::llround((clip.in + at - clip.start) * rate));
        const auto origin = center - spectral::size / 2;
        std::array<float, spectral::size / 2 + 1> amplitudes {};
        for (int channel = 0; channel < samples.getNumChannels(); ++channel)
        {
            frame.fill(0);
            for (int i = std::max(0, -origin); i < spectral::size && origin + i < samples.getNumSamples(); ++i)
                frame[static_cast<size_t>(i)] = samples.getSample(channel, origin + i) * window[static_cast<size_t>(i)];
            fft.performRealOnlyForwardTransform(frame.data(), true);
            for (size_t bin = 0; bin < amplitudes.size(); ++bin)
                amplitudes[bin] = std::max(amplitudes[bin], std::hypot(frame[bin * 2], frame[bin * 2 + 1]));
        }
        for (int y = 0; y < height; ++y)
        {
            const auto hz = spectral::frequencyAt(1.0 - static_cast<double>(y) / (height - 1), rate * 0.5);
            const auto bin = static_cast<size_t>(std::clamp(juce::roundToInt(spectral::binFromFrequency(hz, rate)), 0, spectral::size / 2));
            const auto amplitude = amplitudes[bin] / (spectral::size * 0.25f);
            const auto strength = std::clamp((juce::Decibels::gainToDecibels(amplitude, -80.0f) + 80) / 80, 0.0f, 1.0f);
            const auto colour = juce::Colour(0xff15203b).interpolatedWith(juce::Colour(0xff28aaac), std::min(1.0f, strength * 1.45f))
                .interpolatedWith(juce::Colour(0xffffe6a3), std::max(0.0f, strength * 2.7f - 1.7f));
            pixels.setPixelColour(x, y, colour);
        }
    }
    return image;
}

inline std::shared_ptr<const AudioSource> renderRepairPreview(std::shared_ptr<const AudioSource> source,
                                                             double playbackRate, int64_t budget)
{
    const auto samples = source->samples.getNumSamples();
    const auto channels = source->samples.getNumChannels();
    if (samples <= 0 || channels <= 0) return {};
    if (source->rate == playbackRate && channels == 2) return source;

    const auto frames = std::max(1, juce::roundToInt(source->duration() * playbackRate));
    if ((static_cast<int64_t>(frames) * 2 + static_cast<int64_t>(samples) * channels) *
        static_cast<int64_t>(sizeof(float)) > budget) return {};
    auto preview = std::make_shared<AudioSource>();
    preview->name = source->name;
    preview->rate = playbackRate;
    preview->samples.setSize(2, frames);
    preview->samples.clear();
    Clip clip {source, 0, 0, source->duration()};
    Mixer::renderClip(clip, preview->samples.getWritePointer(0), preview->samples.getWritePointer(1),
                      frames, 0, playbackRate);
    return preview;
}

inline std::shared_ptr<const AudioSource> previewSpectralRepair(Clip clip, TimeRange region, SpectralBand band,
                                                               int64_t budget, bool removed, double playbackRate) try
{
    const auto original = clip.source;
    const auto rate = original->rate;
    const auto count = static_cast<int>(std::llround(std::min(region.length(), 20.0) * rate));
    const auto channels = original->samples.getNumChannels();
    const auto previewBytes = static_cast<int64_t>(count) * channels * static_cast<int64_t>(sizeof(float));
    if (count <= 0 || attenuateSpectrum(clip, region, band, budget - previewBytes).isNotEmpty()) return {};
    const auto offset = static_cast<int>(std::llround((clip.in + region.start - clip.start) * rate));
    auto preview = std::make_shared<AudioSource>();
    preview->name = removed ? "Removed spectral audio" : "Spectral repair preview";
    preview->rate = rate;
    preview->samples.setSize(channels, std::min(count, clip.source->samples.getNumSamples() - offset));
    for (int channel = 0; channel < channels; ++channel)
    {
        const auto length = preview->samples.getNumSamples();
        const auto& from = removed ? original : clip.source;
        preview->samples.copyFrom(channel, 0, from->samples, channel, offset, length);
        if (removed) preview->samples.addFrom(channel, 0, clip.source->samples, channel, offset, length, -1);
        const auto fade = std::min(160, length / 2);
        preview->samples.applyGainRamp(channel, 0, fade, 0, 1);
        preview->samples.applyGainRamp(channel, length - fade, fade, 1, 0);
    }
    clip.source.reset();
    return renderRepairPreview(std::move(preview), playbackRate, budget);
}
catch (const std::bad_alloc&) { return {}; }
}
