#include "Editor.h"

namespace studio::app
{
bool Editor::usesComputerMidi(const std::vector<Track>& tracks, const Track& track) const
{
    if (!computerKeyboard.isVisible() || projectOpenJob || masterSelected || !track.isMidi || track.frozen || track.isGroup)
        return false;
    const auto index = timeline.selectedTrack;
    return juce::isPositiveAndBelow(index, static_cast<int>(tracks.size())) &&
           tracks[static_cast<size_t>(index)].id == track.id;
}

void Editor::updateComputerKeyboard(const Arrangement& project)
{
    const auto index = timeline.selectedTrack;
    if (computerKeyboard.isVisible() && !projectOpenJob && !masterSelected &&
        juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())))
    {
        const auto& track = project.tracks[static_cast<size_t>(index)];
        if (track.isMidi && !track.frozen && !track.isGroup)
        {
            computerKeyboard.setTarget(track.id, armed.contains(track.id)
                ? trf("{0} (armed)", {track.name}) : track.name);
            return;
        }
    }
    computerKeyboard.setTarget(juce::Uuid::null(), {});
}

void Editor::toggleVirtualKeyboard()
{
    const auto showing = !computerKeyboard.isVisible();
    if (!showing) computerKeyboard.releaseAll();
    computerKeyboard.setVisible(showing);
    updateControls();
    resized();
    if (showing) computerKeyboard.focusKeyboard();
    else grabKeyboardFocus();
}
}
