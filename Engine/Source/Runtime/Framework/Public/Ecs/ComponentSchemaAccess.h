#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "ComponentRegistration.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace DSM
{
    DSM_RUNTIME_API std::span<const ComponentRegistration::ComponentSchemaDescriptor>
    GetComponentSchemas(WorldHandle world);

    DSM_RUNTIME_API bool SaveComponentValue(
        WorldHandle world,
        EntityId entity,
        ComponentTypeId type,
        SerializationValue& output);

    DSM_RUNTIME_API bool ValidateComponentValue(
        WorldHandle world,
        ComponentTypeId type,
        const SerializationValue& input) noexcept;

    DSM_RUNTIME_API bool LoadComponentValue(
        WorldHandle world,
        EntityId entity,
        ComponentTypeId type,
        const SerializationValue& input,
        bool replace);

    namespace Detail
    {
        DSM_RUNTIME_API bool InstallComponentSchema(
            WorldHandle world,
            ComponentRegistration::ComponentSchemaDescriptor descriptor);

        DSM_RUNTIME_API bool CanInstallComponentSchemas(WorldHandle world) noexcept;

        // 只在该 World 不处于运行或清理阶段时调用。
        DSM_RUNTIME_API std::uint32_t RemoveComponentOwnerSchemas(
            WorldHandle world,
            std::string_view ownerModuleId);
    }
}
