#include "ProjectInternal.h"

namespace udaw::project
{
juce::var encodeHardwareInsert(const studio::HardwareInsertSettings& settings)
{
    juce::Array<juce::var> profiles;
    for (const auto& profile : settings.profiles)
        profiles.add(object({{"rate", profile.rate}, {"buffer", profile.buffer}, {"frames", profile.frames}}));
    return object({{"track", settings.track.toString()}, {"device", settings.device}, {"send", settings.send},
                   {"input", settings.input}, {"enabled", settings.enabled}, {"profiles", std::move(profiles)}});
}

bool decodeHardwareInsert(const juce::var& value, Arrangement& project)
{
    const auto* data = value.getDynamicObject();
    if (!data || !data->getProperty("track").isString() || !data->getProperty("device").isString() ||
        !data->getProperty("send").isInt() || !data->getProperty("input").isInt() || !data->getProperty("enabled").isBool())
        return false;
    const auto* profiles = data->getProperty("profiles").getArray();
    if (!profiles || profiles->size() > studio::hardwareProfileLimit) return false;
    studio::HardwareInsertSettings settings;
    const auto id = data->getProperty("track").toString();
    settings.track = juce::Uuid(id);
    if (settings.track.isNull() || settings.track.toString() != id) return false;
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const auto& item) { return item.id == settings.track; });
    if (track == project.tracks.end() || track->isGroup || track->isMidi) return false;
    settings.device = data->getProperty("device").toString();
    settings.send = static_cast<int>(data->getProperty("send"));
    settings.input = static_cast<int>(data->getProperty("input"));
    settings.enabled = static_cast<bool>(data->getProperty("enabled"));
    for (const auto& item : *profiles)
    {
        const auto* profile = item.getDynamicObject();
        if (!profile || !profile->getProperty("rate").isInt() || !profile->getProperty("buffer").isInt() ||
            !profile->getProperty("frames").isInt()) return false;
        settings.profiles.push_back({static_cast<int>(profile->getProperty("rate")),
                                     static_cast<int>(profile->getProperty("buffer")),
                                     static_cast<int>(profile->getProperty("frames"))});
    }
    if (!settings.valid()) return false;
    project.hardwareInsert = std::move(settings);
    return true;
}
}
