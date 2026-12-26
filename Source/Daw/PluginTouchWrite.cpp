#include "PluginHost.h"

namespace
{
bool editorThread()
{
    const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
    return messages && messages->isThisTheMessageThread();
}
}

void PluginRuntime::armTouchWrite(bool armed)
{
    if (touchArmed.exchange(armed, std::memory_order_acq_rel) == armed) return;
    if (!armed) closeTouchWrite();
    touchClock.store(-1, std::memory_order_relaxed);
}

void PluginRuntime::publishTouch(TouchEvent event)
{
    const auto write = touchQueue.write(1);
    if (write.blockSize1 != 0)
        touchEvents[static_cast<size_t>(write.startIndex1)] = event;
    else
        touchOverflow.store(true, std::memory_order_release);
}

bool PluginRuntime::takeTouchEvent(TouchEvent& event)
{
    const auto read = touchQueue.read(1);
    if (read.blockSize1 == 0) return false;
    event = touchEvents[static_cast<size_t>(read.startIndex1)];
    return true;
}

bool PluginRuntime::takeTouchOverflow()
{
    return touchOverflow.exchange(false, std::memory_order_acquire);
}

std::optional<PluginRuntime::Parameter> PluginRuntime::touchParameter(int index) const
{
    const auto found = std::find_if(parameters.begin(), parameters.end(),
        [&](const auto& entry) { return entry.control->getParameterIndex() == index; });
    if (found == parameters.end()) return {};
    return Parameter{found->id, found->name.isNotEmpty() ? found->name : found->id, found->control->getValue()};
}

void PluginRuntime::beginTouchWrite(int index)
{
    if (!touchArmed.load(std::memory_order_relaxed) || !editorThread()) return;
    const auto sample = touchClock.load(std::memory_order_relaxed);
    if (sample < 0) return;
    closeTouchWrite();
    const auto parameter = touchParameter(index);
    if (!parameter) return;
    touchBase.store(parameter->value, std::memory_order_relaxed);
    touchValue.store(parameter->value, std::memory_order_relaxed);
    publishTouch({TouchEvent::Kind::begin, index, sample, parameter->value});
    touchIndex.store(index, std::memory_order_release);
}

bool PluginRuntime::writeTouchValue(int index, float normalized)
{
    if (touchIndex.load(std::memory_order_acquire) != index || index < 0 ||
        !std::isfinite(normalized) || !editorThread()) return false;
    touchValue.store(normalized, std::memory_order_relaxed);
    const auto sample = touchClock.load(std::memory_order_relaxed);
    if (sample >= 0) publishTouch({TouchEvent::Kind::value, index, sample, normalized});
    return true;
}

void PluginRuntime::closeTouchWrite()
{
    const auto index = touchIndex.exchange(-1, std::memory_order_acq_rel);
    if (index < 0) return;
    const auto sample = touchClock.load(std::memory_order_relaxed);
    if (sample >= 0) publishTouch({TouchEvent::Kind::end, index, sample, touchValue.load(std::memory_order_relaxed)});
    const auto found = std::find_if(parameters.begin(), parameters.end(),
        [&](const auto& entry) { return entry.control->getParameterIndex() == index; });
    if (found != parameters.end())
    {
        const juce::ScopedLock lock(instance->getCallbackLock());
        found->control->setValue(touchBase.load(std::memory_order_relaxed));
    }
}

void PluginRuntime::audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int index)
{
    if (touchIndex.load(std::memory_order_acquire) == index && editorThread()) closeTouchWrite();
}
