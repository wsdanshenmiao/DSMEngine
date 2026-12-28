#include "GameObject.h"
#include "World/WorldState.h"
#include "World/WorldTable.h"

namespace DSM::Detail
{
    namespace
    {
        WorldState* ResolveForComponent(WorldHandle world, EntityId entity) noexcept
        {
            WorldState* state = GetWorldTable().Resolve(world);
            return state != nullptr && state->IsEntityValid(entity)
                ? state
                : nullptr;
        }
    }

    bool HasGameObjectComponent(
        WorldHandle world,
        EntityId entity,
        std::type_index type) noexcept
    {
        WorldState* state = ResolveForComponent(world, entity);
        return state != nullptr &&
            state->GetEcsState().Components().Has(
                state->GetEcsState().Registry(),
                entity,
                type);
    }

    void* TryGetGameObjectComponent(
        WorldHandle world,
        EntityId entity,
        std::type_index type,
        bool) noexcept
    {
        WorldState* state = ResolveForComponent(world, entity);
        return state != nullptr
            ? state->GetEcsState().Components().TryGet(
                  state->GetEcsState().Registry(),
                  entity,
                  type)
            : nullptr;
    }

    void* SetGameObjectComponent(
        WorldHandle world,
        EntityId entity,
        std::type_index type,
        void* value,
        bool replace)
    {
        WorldState* state = ResolveForComponent(world, entity);
        return state != nullptr
            ? state->GetEcsState().Components().Emplace(
                  state->GetEcsState().Registry(),
                  entity,
                  type,
                  value,
                  replace)
            : nullptr;
    }

    void RemoveGameObjectComponent(
        WorldHandle world,
        EntityId entity,
        std::type_index type)
    {
        WorldState* state = ResolveForComponent(world, entity);
        if(state != nullptr)
        {
            (void)state->GetEcsState().Components().Remove(
                state->GetEcsState().Registry(),
                entity,
                type);
        }
    }
}
