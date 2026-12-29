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
        return state->GetEcsState().Components().Unregister(
            state->GetEcsState().Registry(),
            type,
            ownerModuleId);
    }

    std::vector<SerializableComponentType>
    GetSerializableComponentTypes(WorldHandle world)
    {
        WorldState* state = GetWorldTable().Resolve(world);
        return state != nullptr
            ? state->GetEcsState().Components().GetSerializableTypes()
            : std::vector<SerializableComponentType>{};
    }

    bool SaveComponentValue(
        WorldHandle world,
        EntityId entity,
        ComponentTypeId type,
        std::string& output)
    {
        WorldState* state = GetWorldTable().Resolve(world);
        return state != nullptr &&
            state->IsEntityValid(entity) &&
            state->GetEcsState().Components().Save(
                state->GetEcsState().Registry(),
                entity,
                type,
                output);
    }

    bool ValidateComponentValue(
        WorldHandle world,
        ComponentTypeId type,
        std::string_view input) noexcept
    {
        WorldState* state = GetWorldTable().Resolve(world);
        return state != nullptr &&
            state->GetEcsState().Components().Validate(type, input);
    }

    bool LoadComponentValue(
        WorldHandle world,
        EntityId entity,
        ComponentTypeId type,
        std::string_view input)
    {
        WorldState* state = GetWorldTable().Resolve(world);
        return state != nullptr &&
            state->IsEntityValid(entity) &&
            state->GetEcsState().Components().Load(
                state->GetEcsState().Registry(),
                entity,
                type,
                input);
    }
}
