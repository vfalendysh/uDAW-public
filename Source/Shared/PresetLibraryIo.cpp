#include "PresetLibraryIo.h"
#include <juce_core/juce_core.h>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace studio
{
void cancelPresetLibraryIo(std::thread& worker) noexcept
{
   #if JUCE_WINDOWS
    if (worker.joinable()) CancelSynchronousIo(worker.native_handle());
   #else
    juce::ignoreUnused(worker);
   #endif
}
}
