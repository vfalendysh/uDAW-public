#pragma once

#include "PluginLoading.h"
#include "SoundLibrary.h"

namespace studio
{
class TrackPatchLoad : public std::enable_shared_from_this<TrackPatchLoad>
{
public:
    using Complete = std::function<void(Track, TrackPatchScope, juce::String)>;

    TrackPatchLoad(double sampleRate, std::function<bool()> stillWanted, Complete ready,
                   std::function<juce::Array<juce::PluginDescription>()> enabledPlugins = {})
        : rate(sampleRate), wanted(std::move(stillWanted)), complete(std::move(ready)), available(std::move(enabledPlugins)) {}

    void start(Track sound, TrackPatchScope contents)
    {
        patch = std::move(sound);
        scope = contents;
        loadNext();
    }

    bool start(TrackPatchEntry entry, int64_t budget)
    {
        return juce::Thread::launch([job = shared_from_this(), entry = std::move(entry), budget] {
            juce::String error;
            try
            {
                if (entry.builtIn())
                {
                    job->patch = buildFactoryTrackPatch(entry.preset);
                    if (entry.type == TrackPatchType::mixAndFx) job->scope = TrackPatchScope::mixAndFx;
                }
                else error = Session::readTrackPatch(entry.file, job->patch, budget, &job->scope);
            }
            catch (const std::exception&)
            {
                error = "Could not load the patch.";
            }
            juce::MessageManager::callAsync([job, error] {
                if (!job->wanted()) return;
                if (error.isNotEmpty()) job->finish(error);
                else if (job->available && !trackPatchPluginsAvailable(job->patch, job->available()))
                    job->finish("A plug-in required by this patch is unavailable.");
                else job->loadNext();
            });
        });
    }

private:
    void finish(const juce::String& error)
    {
        if (wanted()) complete(std::move(patch), scope, error);
    }

    void loadNext()
    {
        const auto instrument = std::exchange(instrumentPending, false) && patch.instrument.has_value();
        if (!instrument && nextInsert == patch.plugins.size())
        {
            finish({});
            return;
        }
        auto& slot = instrument ? *patch.instrument : patch.plugins[nextInsert++];
        if (!loadPluginAsync(slot, rate, instrument, wanted, [job = shared_from_this(), target = &slot](PluginSlot loaded, juce::String error) {
                if (error.isNotEmpty() || !loaded.live)
                {
                    job->finish(error.isNotEmpty() ? error : trf("Could not load plug-in {0}.", {loaded.name}));
                    return;
                }
                *target = std::move(loaded);
                job->loadNext();
            }))
            finish("Could not start plug-in loading.");
    }

    double rate;
    std::function<bool()> wanted;
    Complete complete;
    std::function<juce::Array<juce::PluginDescription>()> available;
    Track patch;
    TrackPatchScope scope = TrackPatchScope::full;
    size_t nextInsert = 0;
    bool instrumentPending = true;
};
}
