#include "ComponentRegistration.h"
#include "World/WorldState.h"
#include "World/WorldTable.h"

namespace DSM
{
    ComponentRegistrationResult RegisterComponentRaw(
        WorldHandle world,
        ComponentRegistrationDescriptor descriptor)
    {
        WorldState* state = GetWorldTable().Resolve(world);
        if(state == nullptr)
        {
            return ComponentRegistrationResult::InvalidOwner;
        }
        if(!state->CanRegisterTypes())
        {
            return ComponentRegistrationResult::WorldRunning;
        }
        return state->GetEcsState().Components().Register(std::move(descriptor));
    }

    ComponentRegistrationResult UnregisterComponent(
        WorldHandle world,
        ComponentTypeId type,
        std::string_view ownerModuleId)
    {
        WorldState* state = GetWorldTable().Resolve(world);
        if(state == nullptr)
        {
            return ComponentRegistrationResult::InvalidOwner;
        }
        if(!state->CanRegisterTypes())
        {
            return ComponentRegistrationResult::WorldRunning;
        }
        return state->GetEcsState().Components().Unregister(type, ownerModuleId);
    }
}
