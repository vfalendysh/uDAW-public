#include "../AutomationTargets.h"
#include "../DeviceTouchState.h"

namespace
{
void drain(PluginRuntime& runtime)
{
    PluginRuntime::TouchEvent event;
    while (runtime.takeTouchEvent(event)) {}
    runtime.takeTouchOverflow();
}

bool armable(const Track& track, const PluginSlot* slot, int insert)
{
    return slot && slot->live && !slot->bypassed && !track.frozen && !preventsEdit(track.editLock, false) &&
           (insert < 0 || track.mix.effectsEnabled);
}

void retainSmoothShoulders(const PluginAutomation& original, double begin, double end, PluginAutomation& updated)
{
    if (original.shape != AutomationShape::smooth) return;
    for (size_t i = 1; i < original.points.size(); ++i)
    {
        const auto left = original.points[i - 1].time, right = original.points[i].time;
        const auto* old = original.smoothSlice(left, right);
        const auto add = [&](double from, double to) {
            if (to <= from) return;
            const auto fraction = [&](double time) {
                const auto part = (time - left) / (right - left);
                return old ? std::lerp(old->from, old->to, part) : part;
            };
            if (old || from != left || to != right)
                updated.smoothSlices.push_back({from, to, fraction(from), fraction(to)});
        };
        if (left < begin) add(left, std::min(right, begin));
        if (right > end) add(std::max(left, end), right);
    }
}

double secondsAt(int64_t sample, double rate)
{
    return std::clamp(sample / rate, 0.0, Session::maxTime);
}
}

void Session::setDeviceTouchWrite(bool enabled)
{
    const std::scoped_lock lock(mutex);
    if (enabled == static_cast<bool>(deviceTouches)) return;
    if (enabled)
    {
        deviceTouches = std::make_unique<DeviceTouchState>();
        serviceDeviceTouches(false);
    }
    else
    {
        serviceDeviceTouches(true);
        resetDeviceTouches();
    }
}

bool Session::deviceTouchWriteEnabled() const
{
    const std::scoped_lock lock(mutex);
    return deviceTouches != nullptr;
}

bool Session::updateDeviceTouchWrite()
{
    const std::scoped_lock lock(mutex);
    return serviceDeviceTouches(false);
}

void Session::resetDeviceTouches()
{
    if (!deviceTouches) return;
    for (const auto& runtime : deviceTouches->armed)
    {
        runtime->armTouchWrite(false);
        drain(*runtime);
    }
    deviceTouches.reset();
}

bool Session::serviceDeviceTouches(bool finish)
{
    if (!deviceTouches) return false;
    auto& touches = *deviceTouches;
    const auto writing = playing && takes.empty() && !finish;
    const auto wasArmed = [&](const auto& runtime) {
        return std::find(touches.armed.begin(), touches.armed.end(), runtime) != touches.armed.end();
    };
    bool changed = false;
    std::vector<std::shared_ptr<PluginRuntime>> active;
    const auto forTrack = [&](Track& track) {
        for (int insert = -1; insert < static_cast<int>(track.plugins.size()); ++insert)
        {
            auto* slot = pluginAutomationSlot(track, insert);
            if (!slot || !slot->live || (!wasArmed(slot->live) && !writing)) continue;
            auto& runtime = *slot->live;
            const auto editable = armable(track, slot, insert);
            const auto ready = writing && editable;
            if (ready && !wasArmed(slot->live)) drain(runtime);
            runtime.armTouchWrite(ready);
            if (ready) active.push_back(slot->live);
            const auto match = [&](const DeviceTouchState::Gesture& item) { return item.runtime == slot->live; };
            if (runtime.takeTouchOverflow() || !editable || !takes.empty())
            {
                std::erase_if(touches.pending, match);
                drain(runtime);
                continue;
            }
            PluginRuntime::TouchEvent event;
            while (runtime.takeTouchEvent(event))
            {
                using Kind = PluginRuntime::TouchEvent::Kind;
                if (event.kind == Kind::begin)
                {
                    std::erase_if(touches.pending, match);
                    const auto parameter = runtime.touchParameter(event.parameter);
                    if (!parameter) continue;
                    const auto key = studio::makePluginLaneKey(track, insert, parameter->id);
                    touches.pending.push_back({slot->live, key, parameter->name, event.parameter,
                                               state.revision, event.sample, event.sample, event.value, {}});
                    continue;
                }
                const auto pending = std::find_if(touches.pending.begin(), touches.pending.end(), match);
                if (pending == touches.pending.end() || pending->index != event.parameter) continue;
                if (event.sample < pending->last || pending->revision != state.revision)
                {
                    touches.pending.erase(pending);
                    continue;
                }
                pending->last = event.sample;
                if (event.kind == Kind::value)
                {
                    constexpr auto block = PluginRuntime::blockSize;
                    const auto sample = std::max(pending->begin + 1, ((event.sample + block - 1) / block) * block);
                    if (!pending->points.empty() && pending->points.back().first == sample)
                        pending->points.back().second = event.value;
                    else if (pending->points.size() <= PluginAutomation::maxPoints)
                        pending->points.emplace_back(sample, event.value);
                    continue;
                }

                auto gesture = std::move(*pending);
                touches.pending.erase(pending);
                if (gesture.points.empty() || event.sample <= gesture.begin + 1 ||
                    gesture.points.size() > PluginAutomation::maxPoints) continue;
                const auto old = std::find_if(slot->automation.begin(), slot->automation.end(),
                    [&](const auto& lane) { return lane.id == gesture.key.parameter; });
                if (old != slot->automation.end() && !old->enabled) continue;
                const auto begin = secondsAt(gesture.begin, rate);
                const auto end = secondsAt(event.sample, rate);
                if (end <= begin) continue;
                PluginAutomation update {gesture.key.parameter, {}, old == slot->automation.end() ? AutomationShape::linear : old->shape};
                const auto prior = [&](double time) { return old == slot->automation.end() ? gesture.base : old->valueAt(time); };
                if (old != slot->automation.end())
                    for (const auto& point : old->points)
                        if (point.time < begin) update.points.push_back(point);
                update.points.push_back({begin, prior(begin)});
                for (const auto& [sample, value] : gesture.points)
                {
                    if (sample >= event.sample) break;
                    const auto time = secondsAt(sample, rate);
                    const auto previous = secondsAt(sample - 1, rate);
                    if (update.points.back().time > begin && update.points.back().time < previous)
                        update.points.push_back({previous, update.points.back().value});
                    update.points.push_back({time, value});
                }
                const auto heldUntil = secondsAt(event.sample - 1, rate);
                if (update.points.back().time < heldUntil)
                    update.points.push_back({heldUntil, gesture.points.back().second});
                else
                    update.points.back().value = gesture.points.back().second;
                update.points.push_back({end, prior(end)});
                if (old != slot->automation.end())
                    for (const auto& point : old->points)
                        if (point.time > end) update.points.push_back(point);
                if (old != slot->automation.end()) retainSmoothShoulders(*old, begin, end, update);
                if (!update.valid() || (old != slot->automation.end() && *old == update) ||
                    (old == slot->automation.end() && slot->automation.size() >= PluginAutomation::maxLanes)) continue;
                const auto index = static_cast<size_t>(old - slot->automation.begin());
                const auto shown = std::find_if(slot->timelineLanes.begin(), slot->timelineLanes.end(),
                    [&](const auto& lane) { return lane.id == gesture.key.parameter; });
                const auto addLane = shown == slot->timelineLanes.end() && slot->timelineLanes.size() < PluginAutomation::maxLanes;
                if (addLane) slot->timelineLanes.reserve(slot->timelineLanes.size() + 1);
                if (index == slot->automation.size()) slot->automation.reserve(index + 1);
                checkpoint();
                if (index == slot->automation.size()) slot->automation.push_back(std::move(update));
                else slot->automation[index] = std::move(update);
                if (addLane)
                    slot->timelineLanes.push_back({gesture.key.parameter, gesture.name, gesture.base});
                else if (shown != slot->timelineLanes.end())
                    shown->visible = true;
                changed = true;
            }
        }
    };
    forTrack(state.master);
    for (auto& track : state.tracks) forTrack(track);
    for (const auto& runtime : touches.armed)
        if (std::find(active.begin(), active.end(), runtime) == active.end())
        {
            runtime->armTouchWrite(false);
            drain(*runtime);
        }
    std::erase_if(touches.pending, [&](const auto& item) {
        return item.revision != state.revision || std::find(active.begin(), active.end(), item.runtime) == active.end();
    });
    touches.armed = std::move(active);
    return changed;
}
