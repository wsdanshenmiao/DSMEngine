#pragma once

#include "World.h"

#include <string_view>
#include <vector>

namespace DSM::Runtime::Detail {
void ResetRuntimeWorlds();
void ShutdownRuntimeWorlds();
void TickRuntimeWorlds(float deltaTime);
World GetActiveRuntimeWorld();
std::vector<World> GetRuntimeWorlds();
bool UnloadRuntimeModule(std::string_view ownerModuleId);
} // namespace DSM::Runtime::Detail
