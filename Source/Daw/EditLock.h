#pragma once

enum class EditLock { none, position, all };

constexpr bool preventsEdit(EditLock lock, bool changesPosition)
{
    return lock == EditLock::all || (changesPosition && lock == EditLock::position);
}
