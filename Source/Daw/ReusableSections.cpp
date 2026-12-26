#include "Session.h"

juce::String Session::saveReusableSection(const juce::File& file, TimeRange range)
{
    if (!file.hasFileExtension("udawsection")) return "Choose a uDAW section file.";
    std::optional<TimeClipboard> copied;
    if (const auto error = editTime(range, TimeEdit::copy, copied); error.isNotEmpty()) return error;
    if (!copied) return "Select an arrangement range to save as a reusable section.";
    auto content = std::move(copied->content);
    for (auto& track : content.tracks)
    {
        track.frozen = false;
        track.editLock = EditLock::none;
        track.inputDevice.clear();
        track.midiInput.clear();
        track.midiInputName.clear();
        track.monitor = false;
    }
    std::erase_if(content.clips, [](const Clip& clip) { return clip.lane == Clip::frozenLane; });
    content.trackAlternatives.clear();
    const auto addSectionName = std::none_of(content.markers.begin(), content.markers.end(), [&](const auto& marker) {
        return marker.time == range.start && marker.end == range.end;
    });
    if (addSectionName && content.markers.size() < 256)
    {
        content.markers.push_back({file.getFileNameWithoutExtension().substring(0, 120), range.start, range.end});
        std::stable_sort(content.markers.begin(), content.markers.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
    }
    content.range = range;
    Session section;
    section.state = std::move(content);
    return section.saveProject(file, true, {}, nullptr, {}, ProjectSaveMode::templateProject);
}

juce::String Session::readReusableSection(const juce::File& file, TimeClipboard& result)
{
    if (!file.hasFileExtension("udawsection")) return "Choose a uDAW section file.";
    PreparedProject saved;
    if (const auto error = prepareProject(file, saved); error.isNotEmpty()) return error;
    if (!saved.arrangement.range.valid()) return "The section file does not have a valid arrangement range.";
    const auto range = saved.arrangement.range;
    result = {std::move(saved.arrangement), range};
    return {};
}
