#pragma once

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #undef MessageBox

namespace studio::app
{
template <typename Condition>
bool dispatchWindowMessagesUntil(const Condition& finished)
{
    const auto start = juce::Time::getMillisecondCounter();
    while (!finished() && juce::Time::getMillisecondCounter() - start < 5000)
    {
        MSG message {};
        if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        else
            juce::Thread::sleep(1);
    }
    return finished();
}
}
#endif
