#pragma once

#include "World.h"

#include <string_view>

namespace DSM::Runtime::Detail
{
    void ResetRuntimeWorlds();
    void ShutdownRuntimeWorlds();
    void TickRuntimeWorlds(float deltaTime);
    World GetActiveRuntimeWorld();
    bool UnloadRuntimeModule(std::string_view ownerModuleId);
}
