#pragma once

#include "Mixer.h"
#include "ExportLoudness.h"
#include "AiCommand.h"

namespace studio
{
struct MixAnalysis
{
    RenderLoudness master;
    std::vector<float> trackDb;
    std::array<float, 5> bandDb {};
    double correlation = 0;
};

inline juce::String analyseMix(const Arrangement& offline, int rate, TimeRange range,
                              const std::atomic<bool>& cancelled, MixAnalysis& result)
{
    const juce::ScopedNoDenormals suppressDenormals;
    auto mixer = std::make_unique<Mixer>(rate, offline.tracks.size(), false);
    juce::AudioBuffer<float> audio(2, Mixer::blockSize);
    StereoLoudnessMeter loudness(rate);
    MasterSpectrum spectrum;
    constexpr std::array bandEdges {25.0, 80.0, 250.0, 2000.0, 6000.0, 14001.0};
    std::array<double, 5> bandPower {};
    std::vector<double> trackPower(offline.tracks.size());
    double leftPower = 0, rightPower = 0, cross = 0;
    int snapshots = 0, spectrumFrames = 0;
    const auto end = static_cast<int64_t>(std::round(range.end * rate));
    const auto first = static_cast<int64_t>(std::round(range.start * rate));
    // Warm instruments and effects before the excerpt, without rendering the entire preceding song.
    for (auto frame = std::max<int64_t>(0, first - 2 * rate); frame < end;)
    {
        const auto stop = frame < first ? first : end;
        const auto count = static_cast<int>(std::min<int64_t>(audio.getNumSamples(), stop - frame));
        if (cancelled.load(std::memory_order_relaxed)) return "Mix analysis canceled.";
        mixer->render(offline, audio.getArrayOfWritePointers(), 2, count, frame);
        if (auto error = mixer->mediaReadError(); error.isNotEmpty()) return error;
        const auto measuring = frame >= first;
        frame += count;
        if (!measuring) continue;
        loudness.add(audio, count);
        spectrum.append(audio.getArrayOfWritePointers(), 2, count);
        for (int i = 0; i < count; ++i)
        {
            const auto left = static_cast<double>(audio.getSample(0, i));
            const auto right = static_cast<double>(audio.getSample(1, i));
            leftPower += left * left;
            rightPower += right * right;
            cross += left * right;
        }
        const auto levels = mixer->levels();
        for (size_t i = 0; i < std::min(levels.tracks.size(), trackPower.size()); ++i)
        {
            const auto peak = static_cast<double>(levels.tracks[i].maximum());
            trackPower[i] = std::max(trackPower[i], peak);
        }
        spectrumFrames += count;
        if (spectrumFrames >= rate / 4)
        {
            spectrumFrames = 0;
            const auto trace = MasterSpectrum::analyse(spectrum.snapshot(rate));
            for (size_t i = 0; i < trace.size(); ++i)
            {
                const auto hz = 25.0 * std::pow(14000.0 / 25.0, i / static_cast<double>(trace.size() - 1));
                const auto band = std::upper_bound(bandEdges.begin(), bandEdges.end(), hz) - bandEdges.begin() - 1;
                bandPower[static_cast<size_t>(band)] += std::pow(10.0, trace[i] * 0.1);
            }
            ++snapshots;
        }
    }
    result = {};
    result.master = loudness.finish();
    result.correlation = leftPower > 0 && rightPower > 0 ? std::clamp(cross / std::sqrt(leftPower * rightPower), -1.0, 1.0) : 0;
    for (const auto peak : trackPower)
        result.trackDb.push_back(static_cast<float>(juce::Decibels::gainToDecibels(peak, -90.0)));
    for (size_t i = 0; i < result.bandDb.size(); ++i)
        result.bandDb[i] = static_cast<float>(10 * std::log10(std::max(1e-9, bandPower[i] / std::max(1, snapshots))));
    return {};
}

inline juce::String describeMixAnalysis(const MixAnalysis& measured, TimeRange range)
{
    juce::StringArray peaks;
    for (size_t i = 0; i < measured.trackDb.size(); ++i)
        peaks.add("t" + juce::String(static_cast<int>(i + 1)) + "=" + juce::String(measured.trackDb[i], 1));
    juce::StringArray bands;
    for (const auto value : measured.bandDb) bands.add(juce::String(value, 1));
    const auto number = [](std::optional<double> value) {
        return value && std::isfinite(*value) ? juce::String(*value, 1) : juce::String("silence");
    };
    return "Offline mix measurements for " + juce::String(range.start, 2) + " to " + juce::String(range.end, 2) + " seconds. "
        "Master integrated LUFS " + number(measured.master.integrated) + ", true peak dBTP " + number(std::optional{measured.master.truePeak})
        + ", stereo correlation " + juce::String(measured.correlation, 2) + ". "
        "Track meter peaks in dBFS: " + peaks.joinIntoString(", ") + ". "
        "Master spectrum band estimates from 25-80, 80-250, 250-2000, 2000-6000, and 6000-14000 Hz: "
        + bands.joinIntoString(", ") + ".";
}

inline juce::String analyseMixSafely(const Session::ExportRequest& request, const std::atomic<bool>& cancelled, MixAnalysis& result)
{
    try { return analyseMix(request.project, request.working, request.range, cancelled, result); }
    catch (const std::exception&) { return "Could not measure the mix."; }
}

inline void applyMixBalance(Arrangement& project, const ProjectEdits& edits)
{
    for (const auto& edit : edits.mixes)
    {
        auto& channel = edit.track < 0 ? project.master : project.tracks[static_cast<size_t>(edit.track)];
        channel.mix.gain = edit.gain;
        channel.mix.pan = edit.pan;
    }
}

inline ai::Plan previewMixBalance(const Arrangement& project, juce::String response)
{
    const auto reject = [] {
        ai::Plan plan;
        plan.summary = tr("Mix refinement can only adjust unlocked faders and pans without active automation.");
        plan.rejected = true;
        return plan;
    };
    response = response.trim();
    if (response.startsWith("```") && response.endsWith("```"))
        response = response.fromFirstOccurrenceOf("\n", false, false).dropLastCharacters(3).trim();
    const auto parsed = juce::JSON::parse(response);
    const auto* root = parsed.getDynamicObject();
    const auto* actions = root ? root->getProperty("actions").getArray() : nullptr;
    if (!actions || actions->size() > 130) return reject();
    for (const auto& raw : *actions)
    {
        const auto* action = raw.getDynamicObject();
        if (!action) return reject();
        const auto op = action->getProperty("op").toString();
        if (op != "gainDb" && op != "gainDeltaDb" && op != "pan") return reject();
    }
    auto plan = ai::preview(project, std::move(response));
    for (const auto& edit : plan.edits.mixes)
    {
        const auto& channel = edit.track < 0 ? project.master : project.tracks[static_cast<size_t>(edit.track)];
        const auto automated = [&](AutomationParameter param) {
            const auto lane = static_cast<size_t>(param);
            return !channel.automation[lane].empty() && !channel.automationLanes[lane].bypassed;
        };
        if (channel.editLock != EditLock::none || channel.frozen || channel.mix.muted ||
            (edit.gain != channel.mix.gain && automated(AutomationParameter::gain)) ||
            (edit.pan != channel.mix.pan && automated(AutomationParameter::balance))) return reject();
    }
    return plan;
}

inline juce::String mixBalanceReadings(const MixAnalysis& before, const MixAnalysis& after, bool compare = true)
{
    const auto display = [](std::optional<double> value) {
        return value && std::isfinite(*value) ? juce::String(*value, 1) : tr("Silence");
    };
    if (!compare)
        return tr("Measured mix") + "\n"
            + tr("Integrated loudness") + "  " + display(before.master.integrated) + " LUFS\n"
            + tr("True peak") + "  " + display(before.master.truePeak) + " dBTP\n"
            + tr("Stereo correlation") + "  " + juce::String(before.correlation, 2);
    return tr("Measured before → after") + "\n"
        + tr("Integrated loudness") + "  " + display(before.master.integrated) + " → " + display(after.master.integrated) + " LUFS\n"
        + tr("True peak") + "  " + display(before.master.truePeak) + " → " + display(after.master.truePeak) + " dBTP\n"
        + tr("Stereo correlation") + "  " + juce::String(before.correlation, 2) + " → " + juce::String(after.correlation, 2);
}
}
