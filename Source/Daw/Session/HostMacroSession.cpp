#include "../Session.h"

std::optional<studio::HostMacroBank> Session::hostMacroBank(const juce::Uuid& channel) const
{
    const std::scoped_lock lock(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == channel; });
    return track == state.tracks.end() ? std::nullopt : track->hostMacros;
}

HostMacroMidiKeys Session::hostMacroMidiKeys() const
{
    const std::scoped_lock lock(mutex);
    HostMacroMidiKeys keys;
    for (const auto& track : state.tracks)
        if (track.hostMacros)
            for (const auto& macro : track.hostMacros->controls)
                if (macro.midi) keys.set(hostMacroMidiIndex(*macro.midi));
    return keys;
}

bool Session::setHostMacros(const juce::Uuid& channel, studio::HostMacroBank bank, uint64_t revision)
{
    if (!bank.valid()) return false;
    const std::scoped_lock lock(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == channel; });
    if (track == state.tracks.end() || !takes.empty() || state.revision != revision) return false;
    if (track->hostMacros == bank) return true;
    for (size_t i = 0; i < bank.controls.size(); ++i)
    {
        auto& macro = bank.controls[i];
        const auto* previous = track->hostMacros ? &track->hostMacros->controls[i] : nullptr;
        for (auto& item : macro.assignments)
            if (!previous || (previous->bypass && !macro.bypass) ||
                std::none_of(previous->assignments.begin(), previous->assignments.end(), [&](const auto& saved) {
                    return studio::sameHostMacroTarget(saved.target, item.target);
                })) item.anchor = macro.value;
    }
    checkpoint();
    track->hostMacros = std::move(bank);
    return true;
}

bool Session::setHostMacroValue(const juce::Uuid& channel, size_t index, float value, bool undoable)
{
    if (index >= studio::HostMacroBank::count || !std::isfinite(value) || value < 0 || value > 1) return false;
    const std::scoped_lock lock(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == channel; });
    if (track == state.tracks.end() || !track->hostMacros || track->hostMacros->controls[index].value == value) return false;
    checkpoint(undoable);
    track->hostMacros->controls[index].value = value;
    return true;
}

bool Session::receiveHostMacroMidi(SurfaceKey key, float value, bool undoable)
{
    if (!std::isfinite(value) || value < 0 || value > 1) return false;
    const std::scoped_lock lock(mutex);
    bool changed = false;
    for (auto& track : state.tracks)
        if (track.hostMacros)
            for (auto& macro : track.hostMacros->controls)
                if (macro.midi == key && macro.value != value)
                {
                    if (!changed) checkpoint(undoable);
                    macro.value = value;
                    changed = true;
                }
    return changed;
}
