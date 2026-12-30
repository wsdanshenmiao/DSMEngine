#pragma once

#include "ComponentRegistration.h"
#include "World.h"

#include <string>
#include <string_view>
#include <vector>

namespace DSM::Runtime::Detail
{
    class ComponentSchemaInstaller final
    {
    public:
        static ComponentSchemaInstaller& Get();

        ComponentRegistration::ComponentOwnerActivationOutcome ActivateOwner(
            std::string_view ownerModuleId);
        ModuleUnloadResult RemoveOwner(std::string_view ownerModuleId);
        bool InstallIntoWorld(World world);
        void ResetActiveOwners() noexcept;

    private:
        bool IsActive(std::string_view ownerModuleId) const noexcept;
        bool InstallOwnerIntoWorld(
            std::string_view ownerModuleId,
            World world);
        bool RemoveOwnerFromWorld(
            std::string_view ownerModuleId,
            World world);

        std::vector<std::string> m_ActiveOwners{};
    };
}
