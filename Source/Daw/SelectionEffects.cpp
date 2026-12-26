#include "SelectionEffects.h"
#include "Mixer.h"
#include "PluginHost.h"
#include <limits>

juce::String SelectionEffects::prepareChain(std::vector<PluginSlot>& effects, double rate) try
{
    if (effects.size() > PluginRuntime::maxSlots)
        return "The FX chain contains too many inserts.";
    for (auto& slot : effects)
        if (!slot.bypassed)
        {
            juce::String error;
            slot.live = slot.live ? PluginRuntime::cloneForOffline(slot, rate, error)
                                  : PluginRuntime::load(slot, rate, true, error);
            if (!slot.live)
                return error.isEmpty() ? juce::String("Could not load the VST3 plug-in.") : error;
        }
    return {};
}
catch (const std::exception&) { return "Could not prepare the selection FX chain."; }

juce::String SelectionEffects::render(const Clip& clip, std::vector<PluginSlot> effects, TempoMap timing,
                                      double rate, int64_t budget, const std::atomic<bool>& cancelled,
                                      std::shared_ptr<AudioSource>& rendered) try
{
    const auto frameCount = std::ceil(clip.duration() * rate);
    if (!std::isfinite(frameCount) || frameCount < 1 || frameCount > std::numeric_limits<int>::max() ||
        frameCount * 2 * sizeof(float) > static_cast<double>(budget))
        return "The selection exceeds the project audio memory budget.";
    if (frameCount * 2 * sizeof(float) > (1LL << 30) - 4096)
        return "The edit would exceed the 1 GiB audio file limit.";
    Arrangement project;
    project.bpm = timing.bpm;
    project.signature = timing.meter;
    project.tempoChanges.assign(timing.changes.begin(), timing.changes.end());
    auto& track = project.tracks.emplace_back();
    auto selection = clip;
    selection.track = selection.lane = 0;
    selection.muted = false;
    project.clips.push_back(std::move(selection));
    track.plugins = std::move(effects);
    if (PluginRuntime::chainLatency(track) > PluginRuntime::maxChainLatency)
        return "The selection FX chain exceeds the supported plug-in delay.";

    auto source = std::make_shared<AudioSource>();
    source->name = clip.displayName().substring(0, 112) + " FX";
    source->rate = rate;
    source->format = "Rendered WAV";
    source->bitDepth = 32;
    source->floatingPoint = true;
    const auto frames = static_cast<int>(frameCount);
    const auto first = static_cast<int64_t>(std::llround(clip.start * rate));
    source->samples.setSize(2, frames);
    Mixer mixer(rate, 1, false);
    for (int position = 0; position < frames; position += Mixer::blockSize)
    {
        if (cancelled.load(std::memory_order_relaxed)) return {};
        const auto count = std::min(Mixer::blockSize, frames - position);
        float* output[] {source->samples.getWritePointer(0, position), source->samples.getWritePointer(1, position)};
        mixer.render(project, output, 2, count, first + position);
        if (const auto error = mixer.mediaReadError(); error.isNotEmpty()) return error;
        for (auto* channel : output)
            for (int i = 0; i < count; ++i)
                if (!std::isfinite(channel[i])) return "An insert produced invalid audio.";
    }
    Session::buildPeaks(*source);
    rendered = std::move(source);
    return {};
}
catch (const std::exception&) { return "Could not render the selected audio."; }
