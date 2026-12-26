#include "EditLockChecks.h"
#include "ClipAutomation.h"
#include "Mixer.h"

std::optional<juce::Uuid> Session::duplicateLinkedMidiClip(const juce::Uuid& id)
{
    const std::scoped_lock guard(mutex);
    const auto found = std::find_if(state.midiClips.begin(), state.midiClips.end(), [&](const auto& clip) { return clip.id == id; });
    if (!takes.empty() || found == state.midiClips.end() || found->drummer || found->band ||
        studio::lockedClip(state, *found, false) || state.midiClips.size() >= 4096 ||
        found->end() + found->length > state.timing().quarterAtTime(maxTime)) return {};
    auto duplicate = *found;
    duplicate.id = juce::Uuid();
    duplicate.beat = found->end();
    duplicate.clipGroup = juce::Uuid::null();
    duplicate.editLock = EditLock::none;
    if (studio::lockedClip(state, duplicate)) return {};
    if (duplicate.patternLink.isNull()) duplicate.patternLink = juce::Uuid();
    const auto at = static_cast<size_t>(found - state.midiClips.begin());
    const auto result = duplicate.id;
    std::vector<studio::ClipAutomationTransfer> transfers;
    if (followClipAutomation) transfers.push_back(studio::midiAutomationTransfer(*found, duplicate, true));
    auto automation = studio::stageClipAutomation(state, transfers);
    if (!automation) return {};
    state.midiClips.reserve(state.midiClips.size() + 1);
    checkpoint();
    automationFollowNotice |= studio::applyClipAutomation(state, std::move(*automation));
    state.midiClips[at].patternLink = duplicate.patternLink;
    state.midiClips.push_back(std::move(duplicate));
    mixer->resetMidi();
    resetPlugins();
    return result;
}

bool Session::makeMidiPatternIndependent(const juce::Uuid& id)
{
    const std::scoped_lock guard(mutex);
    const auto found = std::find_if(state.midiClips.begin(), state.midiClips.end(), [&](const auto& clip) { return clip.id == id; });
    if (!takes.empty() || found == state.midiClips.end() || found->patternLink.isNull() || studio::lockedClip(state, *found, false))
        return false;
    checkpoint();
    found->patternLink = juce::Uuid::null();
    return true;
}
