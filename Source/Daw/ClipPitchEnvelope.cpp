#include "ClipPitchEnvelope.h"
#include "ClipProcessRender.h"
#include <cmath>

namespace studio
{
namespace
{
bool pitchStep(const ClipProcessStep& step) { return step.kind == ClipProcessKind::pitchEnvelope; }

std::span<const ClipProcessStep> pitchSuffix(const Clip& clip)
{
    if (!clip.hasProcessHistory()) return {};
    const auto& steps = clip.processHistory->steps;
    const auto boundary = std::find_if_not(steps.rbegin(), steps.rend(), pitchStep).base();
    return {boundary, steps.end()};
}

int64_t bytes(const AudioSource& audio)
{
    return static_cast<int64_t>(audio.frameCount()) * audio.channels() * static_cast<int64_t>(sizeof(float));
}
}

bool validClipPitchEnvelope(std::span<const ClipPitchPoint> points)
{
    if (points.size() > maxClipPitchPoints) return false;
    double previous = -1;
    for (const auto& point : points)
    {
        if (!std::isfinite(point.position) || point.position < 0 || point.position > 1 || point.position <= previous ||
            !std::isfinite(point.semitones) || std::abs(point.semitones) > maxClipPitchShift) return false;
        previous = point.position;
    }
    return true;
}

bool changesClipPitch(std::span<const ClipPitchPoint> points)
{
    return std::any_of(points.begin(), points.end(), [](const auto& point) { return point.semitones != 0; });
}

float clipPitchAt(std::span<const ClipPitchPoint> points, double position)
{
    if (points.empty()) return 0;
    const auto next = std::upper_bound(points.begin(), points.end(), position,
        [](double x, const auto& point) { return x < point.position; });
    if (next == points.begin()) return next->semitones;
    if (next == points.end()) return points.back().semitones;
    const auto& before = *std::prev(next);
    const auto fraction = static_cast<float>((position - before.position) / (next->position - before.position));
    return std::lerp(before.semitones, next->semitones, fraction);
}

bool hasClipPitchSuffix(const Clip& clip) { return !pitchSuffix(clip).empty(); }

ClipPitchEnvelope visibleClipPitchEnvelope(const Clip& clip)
{
    const auto suffix = pitchSuffix(clip);
    const auto span = clip.out - clip.in;
    if (span <= 0 || suffix.empty()) return {};
    if (const auto& last = suffix.back(); last.enabled && last.first == clip.in && last.last == clip.out)
        return last.pitchEnvelope;
    const auto atSource = [&](double time) {
        for (auto step = suffix.rbegin(); step != suffix.rend(); ++step)
            if (step->enabled && time >= step->first && time <= step->last)
                return clipPitchAt(step->pitchEnvelope, (time - step->first) / (step->last - step->first));
        return 0.f;
    };
    std::vector<double> times{clip.in, clip.out};
    const auto add = [&](double time) { if (time > clip.in && time < clip.out) times.push_back(time); };
    const auto sample = 1 / clip.source->rate;
    for (const auto& step : suffix)
        if (step.enabled && step.last > clip.in && step.first < clip.out)
        {
            add(step.first - sample);
            add(step.first);
            add(step.last);
            add(step.last + sample);
            for (const auto& point : step.pitchEnvelope) add(std::lerp(step.first, step.last, point.position));
        }
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    ClipPitchEnvelope result;
    const auto count = std::min(times.size(), maxClipPitchPoints);
    for (size_t i = 0; i < count; ++i)
    {
        const auto time = times[i * (times.size() - 1) / (count - 1)];
        result.push_back({std::clamp((time - clip.in) / span, 0.0, 1.0), atSource(time)});
    }
    if (!changesClipPitch(result)) result.clear();
    return result;
}

juce::String updateClipPitchEnvelope(Clip& clip, ClipPitchEnvelope points, int64_t budget)
{
    if (!validClipPitchEnvelope(points)) return "Choose a valid transposition envelope.";
    if (!clip.validSourceBounds() || clip.loop || clip.compound || clip.source->disk || clip.offlineFx)
        return "Choose a regular rendered audio clip for the transposition envelope.";
    const auto opening = visibleClipPitchEnvelope(clip);
    if (opening == points || (!changesClipPitch(opening) && !changesClipPitch(points))) return {};
    auto steps = clip.hasProcessHistory() ? clip.processHistory->steps : std::vector<ClipProcessStep>{};
    ClipProcessStep step{ClipProcessKind::pitchEnvelope, true, clip.in, clip.out};
    step.pitchEnvelope = std::move(points);
    if (!steps.empty() && pitchStep(steps.back()) && steps.back().enabled && steps.back().first == clip.in && steps.back().last == clip.out)
    {
        if (!changesClipPitch(step.pitchEnvelope) && (steps.size() == 1 || !pitchStep(steps[steps.size() - 2]))) steps.pop_back();
        else steps.back() = std::move(step);
    }
    else steps.push_back(std::move(step));
    return renderClipProcesses(clip, std::move(steps), budget);
}

juce::String stretchClipPitchEnvelope(Clip& clip, double duration, int64_t budget)
{
    const auto suffix = pitchSuffix(clip);
    if (suffix.empty()) return "Choose a clip with a transposition envelope.";
    auto points = visibleClipPitchEnvelope(clip);
    auto dry = clip;
    auto steps = dry.processHistory->steps;
    steps.resize(steps.size() - suffix.size());
    if (const auto error = renderClipProcesses(dry, std::move(steps), budget); error.isNotEmpty()) return error;
    const auto intermediateBytes = dry.source != clip.processHistory->original ? bytes(*dry.source) : 0;
    if (const auto error = Session::renderStretchedClip(dry, duration, budget - intermediateBytes); error.isNotEmpty()) return error;
    if (changesClipPitch(points))
        if (const auto error = updateClipPitchEnvelope(dry, std::move(points), budget - bytes(*dry.source)); error.isNotEmpty()) return error;
    clip = std::move(dry);
    return {};
}
}
