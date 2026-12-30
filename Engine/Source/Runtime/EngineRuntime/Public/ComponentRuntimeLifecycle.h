#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "ComponentSchemaTypes.h"
#include "World.h"

#include <string_view>

namespace DSM::Runtime {
DSM_RUNTIME_API ComponentRegistration::ComponentOwnerActivationOutcome
    ActivateComponentOwner(std::string_view ownerModuleId);

DSM_RUNTIME_API ModuleUnloadResult RemoveComponentOwner(std::string_view ownerModuleId);
} // namespace DSM::Runtime
