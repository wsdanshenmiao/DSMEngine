#include "ComponentSchemaAccess.h"

#include "World/WorldState.h"
#include "World/WorldTable.h"

namespace DSM
{
    std::span<const ComponentRegistration::ComponentSchemaDescriptor>
    GetComponentSchemas(WorldHandle world)
    {
        WorldState* state = GetWorldTable().Resolve(world);
        return state != nullptr
            ? state->GetEcsState().Components().GetSchemas()
            : std::span<const ComponentRegistration::ComponentSchemaDescriptor>{};
    }

    bool SaveComponentValue(
        WorldHandle world,
        EntityId entity,
        ComponentTypeId type,
        SerializationValue& output)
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
        const SerializationValue& input) noexcept
    {
        WorldState* state = GetWorldTable().Resolve(world);
        return state != nullptr &&
            state->GetEcsState().Components().Validate(type, input);
    }

    bool LoadComponentValue(
        WorldHandle world,
        EntityId entity,
        ComponentTypeId type,
        const SerializationValue& input,
        bool replace)
    {
        WorldState* state = GetWorldTable().Resolve(world);
        return state != nullptr &&
            state->IsEntityValid(entity) &&
            state->GetEcsState().Components().Load(
                state->GetEcsState().Registry(),
                entity,
                type,
                input,
                replace);
    }

    namespace Detail
    {
        bool InstallComponentSchema(
            WorldHandle world,
            ComponentRegistration::ComponentSchemaDescriptor descriptor)
        {
            WorldState* state = GetWorldTable().Resolve(world);
            return state != nullptr &&
                state->CanRegisterTypes() &&
                state->GetEcsState().Components().InstallSchema(
                    std::move(descriptor));
        }

        bool CanInstallComponentSchemas(WorldHandle world) noexcept
        {
            const WorldState* state = GetWorldTable().Resolve(world);
            return state != nullptr && state->CanRegisterTypes();
        }

        std::uint32_t RemoveComponentOwnerSchemas(
            WorldHandle world,
            std::string_view ownerModuleId)
        {
            WorldState* state = GetWorldTable().Resolve(world);
            return state != nullptr && state->CanRegisterTypes()
                ? state->GetEcsState().Components().DestroyOwnerStorage(
                      state->GetEcsState().Registry(),
                      ownerModuleId)
                : 0;
        }
    }
}
