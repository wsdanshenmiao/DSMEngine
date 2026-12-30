#include "ComponentSchemaInstaller.h"

#include "ComponentSchemaAccess.h"
#include "ComponentSchemaCatalog.h"
#include "RuntimeWorlds.h"

#include <algorithm>

namespace DSM::Runtime::Detail
{
    ComponentSchemaInstaller& ComponentSchemaInstaller::Get()
    {
        static ComponentSchemaInstaller installer{};
        return installer;
    }

    bool ComponentSchemaInstaller::IsActive(
        std::string_view ownerModuleId) const noexcept
    {
        return std::ranges::find(m_ActiveOwners, ownerModuleId) !=
            m_ActiveOwners.end();
    }

    bool ComponentSchemaInstaller::InstallOwnerIntoWorld(
        std::string_view ownerModuleId,
        World world)
    {
        const auto snapshot =
            ComponentSchemaCatalog::Get().GetOwnerSnapshot(ownerModuleId);
        if(snapshot.HasError())
        {
            return false;
        }
        for(const auto& schema : snapshot.schemas)
        {
            if(!::DSM::Detail::InstallComponentSchema(world.GetHandle(), schema))
            {
                return false;
            }
        }
        return true;
    }

    bool ComponentSchemaInstaller::RemoveOwnerFromWorld(
        std::string_view ownerModuleId,
        World world)
    {
        if(!world.IsValid())
        {
            return true;
        }
        (void)::DSM::Detail::RemoveComponentOwnerSchemas(
            world.GetHandle(),
            ownerModuleId);
        return true;
    }

    ComponentRegistration::ComponentOwnerActivationOutcome
    ComponentSchemaInstaller::ActivateOwner(std::string_view ownerModuleId)
    {
        using namespace ComponentRegistration;
        ComponentOwnerActivationOutcome outcome{};
        if(IsActive(ownerModuleId))
        {
            outcome.result = ComponentOwnerActivationResult::OwnerAlreadyActive;
            return outcome;
        }

        const auto snapshot =
            ComponentSchemaCatalog::Get().GetOwnerSnapshot(ownerModuleId);
        if(snapshot.HasError())
        {
            outcome.result = ComponentOwnerActivationResult::RegistrationFailed;
            outcome.registrationError = snapshot.firstError;
            return outcome;
        }

        const std::vector<World> worlds = GetRuntimeWorlds();
        for(const World world : worlds)
        {
            if(!::DSM::Detail::CanInstallComponentSchemas(world.GetHandle()))
            {
                outcome.result = ComponentOwnerActivationResult::WorldBusy;
                return outcome;
            }
        }

        std::vector<World> installed{};
        installed.reserve(worlds.size());
        for(const World world : worlds)
        {
            if(!InstallOwnerIntoWorld(ownerModuleId, world))
            {
                for(const World rollbackWorld : installed)
                {
                    (void)RemoveOwnerFromWorld(ownerModuleId, rollbackWorld);
                }
                (void)RemoveOwnerFromWorld(ownerModuleId, world);
                outcome.result =
                    ComponentOwnerActivationResult::WorldInstallFailed;
                return outcome;
            }
            installed.push_back(world);
        }

        m_ActiveOwners.emplace_back(ownerModuleId);
        std::sort(m_ActiveOwners.begin(), m_ActiveOwners.end());
        return outcome;
    }

    ModuleUnloadResult ComponentSchemaInstaller::RemoveOwner(
        std::string_view ownerModuleId)
    {
        if(!IsActive(ownerModuleId))
        {
            (void)ComponentSchemaCatalog::Get().RemoveOwner(ownerModuleId);
            return ModuleUnloadResult::Ready;
        }

        const std::vector<World> worlds = GetRuntimeWorlds();
        for(const World world : worlds)
        {
            if(!::DSM::Detail::CanInstallComponentSchemas(world.GetHandle()))
            {
                return ModuleUnloadResult::Pending;
            }
        }
        for(const World world : worlds)
        {
            (void)RemoveOwnerFromWorld(ownerModuleId, world);
        }
        std::erase(m_ActiveOwners, std::string{ownerModuleId});
        (void)ComponentSchemaCatalog::Get().RemoveOwner(ownerModuleId);
        return ModuleUnloadResult::Ready;
    }

    bool ComponentSchemaInstaller::InstallIntoWorld(World world)
    {
        for(const std::string& owner : m_ActiveOwners)
        {
            if(!InstallOwnerIntoWorld(owner, world))
            {
                return false;
            }
        }
        return true;
    }

    void ComponentSchemaInstaller::ResetActiveOwners() noexcept
    {
        m_ActiveOwners.clear();
    }
}
