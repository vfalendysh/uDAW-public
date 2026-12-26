#include "ClipProcessRender.h"
#include "NotePitchEditing.h"
#include "RecordingTools.h"

namespace studio
{
juce::String renderClipProcesses(Clip& clip, std::vector<ClipProcessStep> steps, int64_t budget, bool append)
{
    if (!clip.validSourceBounds() || clip.loop || clip.compound) return "Choose a regular audio clip to edit its processing.";
    const auto history = clip.hasProcessHistory() ? clip.processHistory : nullptr;
    const auto raw = history ? history->original : clip.source;
    const auto appended = append && history ? history->steps.size() : 0;
    const auto rebuildPitch = appended && !steps.empty() && steps.front().kind == ClipProcessKind::pitchEnvelope &&
        history->steps.back().kind == ClipProcessKind::pitchEnvelope;
    const auto first = rebuildPitch ? 0 : appended;
    if (appended + steps.size() > ClipProcessHistory::limit) return "A clip can store up to 128 processing steps.";
    if (history && append) steps.insert(steps.begin(), history->steps.begin(), history->steps.end());
    if (history && steps == history->steps) return {};
    if (std::any_of(steps.begin(), steps.end(), [&](const ClipProcessStep& step) { return !step.valid(raw->duration()); }))
        return "A clip processing step is outside the source or its supported settings.";
    auto work = clip;
    work.source = append && !rebuildPitch ? clip.source : raw;
    work.offlineFx.reset();
    work.processHistory.reset();
    const auto mediaBytes = static_cast<int64_t>(raw->samples.getNumSamples()) * raw->samples.getNumChannels() * sizeof(float);
    auto generated = false;
    for (size_t i = first; i < steps.size(); ++i)
    {
        const auto& step = steps[i];
        if (step.kind == ClipProcessKind::pitchEnvelope)
        {
            // Consecutive regions use the same input. A later region replaces
            // earlier pitch only inside its own bounds rather than adding a shift.
            auto end = i + 1;
            while (end < steps.size() && steps[end].kind == ClipProcessKind::pitchEnvelope) ++end;
            const auto input = work.source;
            if (const auto error = renderClipPitchGroup(work, std::span<const ClipProcessStep>(steps).subspan(i, end - i),
                budget - (generated ? static_cast<int64_t>(mediaBytes) : 0)); error.isNotEmpty()) return error;
            generated = generated || work.source != input;
            i = end - 1;
            continue;
        }
        if (!step.enabled) continue;
        work.in = step.first;
        work.out = step.last;
        work.start = 0;
        auto input = work.source;
        const auto available = budget - (generated ? static_cast<int64_t>(mediaBytes) : 0);
        juce::String error;
        if (step.noteDetail)
            error = renderEditablePitchNote(work, step, available);
        else if (step.kind == ClipProcessKind::cleanup)
            error = cleanRecording(work, step.cleanup, available);
        else
            error = Session::renderTransposedClip(work, step.semitones, available, true);
        if (error.isNotEmpty()) return error;
        generated = generated || work.source != input;
        work.offlineFx.reset();
    }
    clip.source = std::move(work.source);
    if (steps.empty()) clip.processHistory.reset();
    else clip.processHistory = std::make_shared<const ClipProcessHistory>(ClipProcessHistory{raw, clip.source->id, std::move(steps)});
    return {};
}

ClipProcessStep cleanupStep(const Clip& clip, CleanupSettings settings)
{
    ClipProcessStep step{ClipProcessKind::cleanup, true, clip.in, clip.out};
    step.cleanup = settings;
    return step;
}
}
