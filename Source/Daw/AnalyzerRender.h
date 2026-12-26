#pragma once

#include "Mixer.h"
#include "PluginHost.h"

namespace studio
{
struct AnalyzerRender
{
    static constexpr double passageLimit = 120.0;

    struct PitchFrame { double time = 0; std::array<float, 12> energy {}; };
    using Attack = TransientAttack;
    struct Section { TimelineMarker marker; RenderLoudness loudness; };

    TimeRange passage;
    std::vector<Attack> attacks;
    std::vector<PitchFrame> pitch;
    std::vector<TimelineMarker> chords;
    std::vector<Section> sections;

    static juce::String render(Mixer& mixer, const Arrangement& project, int rate, int channel, TimeRange range,
                               const std::atomic<bool>& cancelled, const Mixer::AnalysisTap& read)
    {
        const juce::ScopedNoDenormals suppressDenormals;
        juce::AudioBuffer<float> output(2, Mixer::blockSize);
        const auto first = std::llround(range.start * rate), end = std::llround(range.end * rate);
        const auto resetInserts = [](const Track& track) {
            if (track.instrument && !track.instrument->bypassed && track.instrument->live)
                track.instrument->live->requestReset();
            if (track.mix.effectsEnabled && !track.frozen)
                for (const auto& slot : track.plugins)
                    if (!slot.bypassed && slot.live) slot.live->requestReset();
        };
        for (const auto& track : project.tracks) resetInserts(track);
        resetInserts(project.master);
        mixer.reset();
        mixer.setAnalysisTap([&](int track, int64_t start, const float* left, const float* right, int count) {
            if (track != channel || start >= end || start + count <= first) return;
            const auto skip = static_cast<int>(std::max<int64_t>(0, first - start));
            read(track, start + skip, left + skip, right + skip, static_cast<int>(std::min<int64_t>(count, end - start)) - skip);
        });
        const juce::ScopeGuard release {[&] { mixer.setAnalysisTap({}); }};
        for (auto at = std::max<int64_t>(0, first - 2 * rate); at < end;)
        {
            if (cancelled.load(std::memory_order_relaxed)) break;
            const auto count = static_cast<int>(std::min<int64_t>(output.getNumSamples(), end - at));
            mixer.render(project, output.getArrayOfWritePointers(), 2, count, at, true, nullptr, 0, nullptr, false, {}, true);
            if (auto error = mixer.mediaReadError(); error.isNotEmpty()) return error;
            at += count;
        }
        return {};
    }

    static juce::String measure(const Session::ExportRequest& request, int channel, TimeRange passage, bool scanPassage,
                               bool scanSections, const std::atomic<bool>& cancelled, AnalyzerRender& result)
    {
        const auto& project = request.project;
        const auto rate = request.working;
        auto mixer = std::make_unique<Mixer>(rate, project.tracks.size(), false);
        result.passage = passage;

        if (scanPassage && passage.valid())
        {
            const auto timing = project.timing();
            for (size_t i = 0; i < project.chords.size(); ++i)
            {
                const auto& chord = project.chords[i];
                const auto start = timing.timeAtQuarter(chord.beat);
                const auto end = i + 1 < project.chords.size() ? timing.timeAtQuarter(project.chords[i + 1].beat) : passage.end;
                if (end > passage.start && start < passage.end)
                    result.chords.push_back({chord.label(), std::max(start, passage.start), std::min(end, passage.end)});
            }
            MasterSpectrum spectrum;
            std::array<float, Mixer::blockSize> leftBlock {}, rightBlock {};
            TransientDetector detector(rate);
            const auto pitchHop = std::max(static_cast<int>(MasterSpectrum::frames), rate / 15);
            int pitchSamples = 0;
            const auto error = render(*mixer, project, rate, channel, passage, cancelled,
                [&](int, int64_t at, const float* left, const float* right, int count) {
                std::copy_n(left, count, leftBlock.begin());
                std::copy_n(right, count, rightBlock.begin());
                float* channels[] {leftBlock.data(), rightBlock.data()};
                spectrum.append(channels, 2, count);
                pitchSamples += count;
                if (pitchSamples >= pitchHop)
                {
                    pitchSamples -= pitchHop;
                    MasterSpectrum::Detail detail;
                    MasterSpectrum::analyse(spectrum.snapshot(rate), &detail);
                    result.pitch.push_back({std::max(passage.start,
                        (at + count - static_cast<double>(MasterSpectrum::frames) * 0.5) / rate), detail.pitch});
                }
                for (int i = 0; i < count; ++i)
                    detector.add(left[i], right[i], at + i, [&](Attack hit) { result.attacks.push_back(hit); });
            });
            if (error.isNotEmpty()) return error;
        }
        if (scanSections)
        {
            std::vector<TimelineMarker> sections;
            for (const auto& marker : project.markers)
                if (marker.end && *marker.end > marker.time)
                    sections.push_back(marker);
            std::stable_sort(sections.begin(), sections.end(),
                [](const auto& left, const auto& right) { return left.time < right.time; });
            StereoLoudnessMeter meter(rate);
            meter.enableRange();
            for (const auto& marker : sections)
            {
                if (cancelled.load(std::memory_order_relaxed)) break;
                meter.reset();
                const auto error = render(*mixer, project, rate, channel, {marker.time, *marker.end}, cancelled,
                    [&](int, int64_t, const float* left, const float* right, int count) {
                    float* data[2] {const_cast<float*>(left), const_cast<float*>(right)};
                    const juce::AudioBuffer<float> input(data, 2, count);
                    meter.add(input, count);
                });
                if (error.isNotEmpty()) return error;
                if (!cancelled.load(std::memory_order_relaxed)) result.sections.push_back({marker, meter.finish()});
            }
        }
        return {};
    }

    static juce::String preview(const Session::ExportRequest& request, int channel, TimeRange range, double centre,
                               const std::atomic<bool>& cancelled, AudioSource& audio)
    {
        const auto rate = request.working;
        const auto first = std::llround(range.start * rate);
        const auto frames = static_cast<int>(std::llround(range.end * rate) - first);
        if (frames <= 0) return "No audio in this passage";
        audio.rate = rate;
        audio.samples.setSize(2, frames);
        audio.samples.clear();
        auto mixer = std::make_unique<Mixer>(rate, request.project.tracks.size(), false);
        std::array<juce::dsp::IIR::Filter<float>, 2> filters;
        if (centre > 0)
        {
            auto coefficients = juce::dsp::IIR::Coefficients<float>::makeBandPass(rate,
                static_cast<float>(std::clamp(centre, 20.0, rate * 0.45)), 1.4f);
            for (auto& filter : filters) filter.coefficients = coefficients;
        }
        const auto error = render(*mixer, request.project, rate, channel, range, cancelled,
            [&](int, int64_t at, const float* left, const float* right, int count) {
                const auto offset = static_cast<int>(at - first);
                const float* input[2] {left, right};
                for (int side = 0; side < 2; ++side)
                {
                    auto* output = audio.samples.getWritePointer(side, offset);
                    for (int i = 0; i < count; ++i)
                        output[i] = centre > 0 ? filters[side].processSample(input[side][i]) : input[side][i];
                }
            });
        const auto fade = std::min(rate / 160, frames / 2);
        if (fade > 0)
        {
            audio.samples.applyGainRamp(0, fade, 0.0f, 1.0f);
            audio.samples.applyGainRamp(frames - fade, fade, 1.0f, 0.0f);
        }
        return error;
    }

#if defined(UDAW_ENABLE_TESTS)
    static std::shared_ptr<const AnalyzerRender> testFixture()
    {
        Session::ExportRequest request;
        request.working = 48000;
        request.project.tracks.emplace_back();
        request.project.markers = {{"Intro", 0, 4.0}, {"Verse", 4, 8.0}};
        request.project.chords = {{0, 0, 0}, {8, 9, 1}};
        auto tone = std::make_shared<AudioSource>();
        tone->rate = request.working;
        tone->samples.setSize(2, 8 * request.working);
        const std::array<double, 2> frequencies {261.626, 440.0};
        for (int frame = 0; frame < tone->samples.getNumSamples(); ++frame)
        {
            const auto time = frame / tone->rate;
            const auto envelope = std::exp(-4.0 * std::fmod(time, 0.5));
            const auto hz = frequencies[time >= 4.0];
            const auto value = static_cast<float>(envelope * std::sin(2 * std::numbers::pi * hz * time) *
                                                   (time < 4.0 ? 0.23 : 0.38));
            tone->samples.setSample(0, frame, value);
            tone->samples.setSample(1, frame, value * 0.6f);
        }
        request.project.clips.push_back({tone, 0, 0, tone->duration(), 1, false, 0});
        auto result = std::make_shared<AnalyzerRender>();
        const std::atomic<bool> cancelled {false};
        if (measure(request, 0, {0, 8}, true, true, cancelled, *result).isNotEmpty() ||
            result->attacks.size() < 12 || result->pitch.size() < 32 || result->sections.size() != 2 ||
            !result->sections[0].loudness.integrated || !result->sections[1].loudness.integrated ||
            *result->sections[1].loudness.integrated <= *result->sections[0].loudness.integrated ||
            result->chords.size() != 2 || result->pitch[10].energy[0] < 0.9f ||
            result->pitch[result->pitch.size() - 10].energy[9] < 0.9f)
            return {};
        AudioSource previewAudio;
        if (preview(request, 0, {0, 1}, frequencies[0], cancelled, previewAudio).isNotEmpty() ||
            previewAudio.samples.getNumSamples() != request.working || previewAudio.samples.getMagnitude(0, request.working) <= 0.05f)
            return {};
        return result;
    }
#endif
};
}
