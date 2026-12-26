#include "ClipAutomation.h"
#include "PluginHost.h"

namespace studio
{
Session::AutomationClipSpan clipAutomationSpan(const Arrangement& project, const Clip& clip)
{
    if (clip.lane != 0 || !juce::isPositiveAndBelow(clip.track, static_cast<int>(project.tracks.size()))) return {};
    return {project.tracks[static_cast<size_t>(clip.track)].id, {clip.start, clip.end()}};
}

Session::AutomationClipSpan clipAutomationSpan(const MidiClip& clip)
{
    if (clip.takeLane != 0) return {};
    return {clip.track, {clip.beat, clip.end()}};
}

ClipAutomationTransfer audioAutomationTransfer(const Arrangement& project, const Clip& from, const Clip& to, bool copy)
{
    if (to.lane != 0 || !juce::isPositiveAndBelow(to.track, static_cast<int>(project.tracks.size())) ||
        std::abs(from.duration() - to.duration()) > 1.0e-9) return {};
    const auto source = clipAutomationSpan(project, from);
    return {source.track, source.interval, to.start - from.start, false, copy, project.tracks[static_cast<size_t>(to.track)].id};
}

ClipAutomationTransfer midiAutomationTransfer(const MidiClip& from, const MidiClip& to, bool copy)
{
    if (to.takeLane != 0 || from.length != to.length) return {};
    const auto source = clipAutomationSpan(from);
    return {source.track, source.interval, to.beat - from.beat, true, copy, to.track};
}

namespace
{
constexpr double tolerance = 1.0e-8;

double positionOf(const ClipAutomationTransfer& transfer, TempoMap timing, double time)
{
    return transfer.musical ? timing.quarterAtTime(time) : time;
}

bool contains(const ClipAutomationTransfer& transfer, TempoMap timing, double time)
{
    const auto position = positionOf(transfer, timing, time);
    return position >= transfer.interval.start - tolerance && position < transfer.interval.end - tolerance;
}

bool relevant(const Envelope& envelope, const ClipAutomationTransfer& transfer, TempoMap timing)
{
    return std::any_of(envelope.begin(), envelope.end(), [&](const auto& point) { return contains(transfer, timing, point.time); });
}

auto at(Envelope& points, double time)
{
    return std::lower_bound(points.begin(), points.end(), time - tolerance,
        [](const auto& point, double position) { return point.time < position; });
}

bool matched(const Envelope& points, Envelope::const_iterator found, double time)
{
    return found != points.end() && std::abs(found->time - time) <= tolerance;
}

using Moves = std::vector<std::pair<double, double>>;
bool transferPoints(const Envelope& original, Envelope& source, Envelope& target, const ClipAutomationTransfer& transfer,
                    TempoMap timing, size_t maximum, Moves* moved = nullptr)
{
    const auto apply = [&](const AutomationPoint& point) {
        if (!contains(transfer, timing, point.time)) return true;
        const auto coord = positionOf(transfer, timing, point.time) + transfer.shift;
        const auto destination = transfer.musical ? timing.timeAtQuarter(coord) : coord;
        if (!std::isfinite(destination) || destination < 0 || destination > Session::maxTime ||
            matched(target, at(target, destination), destination)) return true;
        if (!transfer.copy)
        {
            const auto prior = at(source, point.time);
            if (!matched(source, prior, point.time) || *prior != point) return true;
            source.erase(prior);
        }
        target.insert(at(target, destination), {destination, point.value});
        if (moved) moved->emplace_back(point.time, destination);
        return target.size() <= maximum;
    };
    // Take points out of the direction of a same-lane move first, so the moving
    // points do not mask their own destination.
    if (!transfer.copy && &source == &target && transfer.shift > 0)
        return std::all_of(original.rbegin(), original.rend(), apply);
    return std::all_of(original.begin(), original.end(), apply);
}

void keepLiveSlices(PluginAutomation& lane)
{
    std::erase_if(lane.smoothSlices, [&](const auto& slice) {
        const auto left = at(lane.points, slice.first);
        return !matched(lane.points, left, slice.first) || std::next(left) == lane.points.end() ||
               std::next(left)->time != slice.last;
    });
}

bool transferCurve(const PluginAutomation& original, PluginAutomation& source, PluginAutomation& target,
                   const ClipAutomationTransfer& transfer, TempoMap timing)
{
    Moves moved;
    if (!transferPoints(original.points, source.points, target.points, transfer, timing, PluginAutomation::maxPoints, &moved))
        return false;
    for (const auto& slice : original.smoothSlices)
    {
        const auto endpoint = [&](double time) {
            return std::find_if(moved.begin(), moved.end(), [&](const auto& mark) { return mark.first == time; });
        };
        const auto left = endpoint(slice.first), right = endpoint(slice.last);
        if (left == moved.end() || right == moved.end()) continue;
        if (std::none_of(target.smoothSlices.begin(), target.smoothSlices.end(), [&](const auto& same) {
                return same.first == left->second;
            }))
            target.smoothSlices.push_back({left->second, right->second, slice.from, slice.to});
    }
    std::sort(target.smoothSlices.begin(), target.smoothSlices.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    keepLiveSlices(target);
    if (&source != &target) keepLiveSlices(source);
    return target.points.empty() || target.valid();
}

bool sameDevice(const PluginSlot& a, const PluginSlot& b)
{
    if (!a.live || !b.live) return false;
    if (a.vst3ClassId.isNotEmpty() && b.vst3ClassId.isNotEmpty()) return a.vst3ClassId == b.vst3ClassId;
    return a.description == b.description;
}

PluginSlot* destinationDevice(const PluginSlot& original, Track& target, bool instrument, const juce::String& parameter)
{
    const auto matches = [&](const auto& slot) { return sameDevice(original, slot) && slot.live->hasAutomationParameter(parameter); };
    if (instrument) return target.instrument && matches(*target.instrument) ? &*target.instrument : nullptr;
    const auto match = std::find_if(target.plugins.begin(), target.plugins.end(), matches);
    if (match == target.plugins.end() || std::find_if(std::next(match), target.plugins.end(), matches) != target.plugins.end())
        return nullptr;
    return &*match;
}

bool transferDevice(const PluginSlot& original, PluginSlot& source, Track& destination, bool instrument,
                    const ClipAutomationTransfer& transfer, TempoMap timing, bool sameTrack, bool& skipped)
{
    for (const auto& lane : original.automation)
    {
        if (!relevant(lane.points, transfer, timing)) continue;
        const auto outgoing = std::find_if(source.automation.begin(), source.automation.end(),
            [&](const auto& candidate) { return candidate.id == lane.id; });
        if (outgoing == source.automation.end()) continue;
        if (sameTrack)
        {
            if (!transferCurve(lane, *outgoing, *outgoing, transfer, timing)) return false;
            continue;
        }
        auto* slot = destinationDevice(original, destination, instrument, lane.id);
        if (!slot) { skipped = true; continue; }
        const auto incoming = std::find_if(slot->automation.begin(), slot->automation.end(),
            [&](const auto& candidate) { return candidate.id == lane.id; });
        if (incoming != slot->automation.end())
        {
            if (!transferCurve(lane, *outgoing, *incoming, transfer, timing)) return false;
        }
        else
        {
            if (slot->automation.size() >= PluginAutomation::maxLanes) return false;
            PluginAutomation fresh {lane.id, {}, lane.shape, lane.enabled};
            if (!transferCurve(lane, *outgoing, fresh, transfer, timing)) return false;
            if (!fresh.points.empty())
            {
                slot->automation.push_back(std::move(fresh));
                if (slot->timelineLanes.size() < PluginAutomation::maxLanes &&
                    std::none_of(slot->timelineLanes.begin(), slot->timelineLanes.end(), [&](const auto& item) { return item.id == lane.id; }))
                    if (const auto parameter = slot->live->describeAutomationParameter(lane.id))
                        slot->timelineLanes.push_back({lane.id, parameter->name, parameter->value});
            }
        }
    }
    return true;
}
}

std::optional<ClipAutomationPlan> stageClipAutomation(const Arrangement& project, std::span<const ClipAutomationTransfer> transfers,
                                                       std::span<const Track> newTracks)
{
    ClipAutomationPlan plan;
    if (transfers.empty()) return plan;
    plan.tracks = project.tracks;
    plan.tracks.insert(plan.tracks.end(), newTracks.begin(), newTracks.end());
    const auto timing = project.timing();
    for (const auto& transfer : transfers)
    {
        const auto destination = transfer.target.isNull() ? transfer.track : transfer.target;
        if (transfer.track.isNull() || !transfer.interval.valid() || (transfer.shift == 0 && destination == transfer.track)) continue;
        const auto origin = std::find_if(project.tracks.begin(), project.tracks.end(),
            [&](const auto& track) { return track.id == transfer.track; });
        const auto target = std::find_if(plan.tracks.begin(), plan.tracks.end(),
            [&](const auto& track) { return track.id == destination; });
        const auto editable = [](const auto& track) { return !track.frozen && !track.isGroup && track.editLock == EditLock::none; };
        if (origin == project.tracks.end() || target == plan.tracks.end() || !editable(*origin) || !editable(*target) ||
            origin->isMidi != target->isMidi) continue;
        auto& source = plan.tracks[static_cast<size_t>(origin - project.tracks.begin())];
        const auto sameTrack = &source == &*target;
        for (size_t lane = 0; lane < source.automation.size(); ++lane)
        {
            const auto empty = target->automation[lane].empty();
            if (!transferPoints(origin->automation[lane], source.automation[lane], target->automation[lane], transfer, timing, 1024))
                return {};
            if (empty && !target->automation[lane].empty()) target->automationLanes[lane].shape = origin->automationLanes[lane].shape;
        }
        if (origin->instrument && !transferDevice(*origin->instrument, *source.instrument, *target, true,
                                                 transfer, timing, sameTrack, plan.skippedDevice)) return {};
        for (size_t device = 0; device < origin->plugins.size(); ++device)
            if (!transferDevice(origin->plugins[device], source.plugins[device], *target, false,
                                transfer, timing, sameTrack, plan.skippedDevice)) return {};
    }
    for (auto& track : plan.tracks)
    {
        const auto discardEmpty = [](PluginSlot& slot) {
            std::erase_if(slot.automation, [](const auto& item) { return item.points.empty(); });
        };
        if (track.instrument) discardEmpty(*track.instrument);
        for (auto& slot : track.plugins) discardEmpty(slot);
    }
    return plan;
}

bool applyClipAutomation(Arrangement& project, ClipAutomationPlan plan)
{
    for (size_t i = 0; i < std::min(project.tracks.size(), plan.tracks.size()); ++i)
    {
        auto& track = project.tracks[i];
        auto& next = plan.tracks[i];
        track.automation.swap(next.automation);
        track.automationLanes.swap(next.automationLanes);
        const auto applyDevice = [](PluginSlot& slot, PluginSlot& updated) {
            slot.automation.swap(updated.automation);
            slot.timelineLanes.swap(updated.timelineLanes);
        };
        if (track.instrument) applyDevice(*track.instrument, *next.instrument);
        for (size_t slot = 0; slot < track.plugins.size(); ++slot)
            applyDevice(track.plugins[slot], next.plugins[slot]);
    }
    return plan.skippedDevice;
}
}

void Session::setAutomationFollowsClips(bool enabled)
{
    const std::scoped_lock guard(mutex);
    followClipAutomation = enabled;
}

bool Session::automationFollowsClips() const
{
    const std::scoped_lock guard(mutex);
    return followClipAutomation;
}

bool Session::takeAutomationFollowNotice()
{
    const std::scoped_lock guard(mutex);
    return std::exchange(automationFollowNotice, false);
}
