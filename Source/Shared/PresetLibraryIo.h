#pragma once

#include <thread>

namespace studio
{
void cancelPresetLibraryIo(std::thread& worker) noexcept;
}
