#include "EcsView.h"
#include "Entity.h"
#include "World/WorldState.h"
#include "World/WorldTable.h"

namespace DSM
{
    namespace
    {
        WorldState* ResolveState(WorldHandle handle) noexcept
        {
            return GetWorldTable().Resolve(handle);
        }

        entt::registry& EmptyRegistry() noexcept
        {
            static entt::registry empty;
            return empty;
        }
    }

    EcsView::EcsView() noexcept = default;
    EcsView::EcsView(WorldHandle handle) noexcept : m_Handle(handle) {}

    bool EcsView::IsValid() const noexcept
    {
        return ResolveState(m_Handle) != nullptr;
    }

    WorldHandle EcsView::GetWorldHandle() const noexcept
    {
        return m_Handle;
    }

    entt::registry& EcsView::MutableRegistry() noexcept
    {
        WorldState* state = ResolveState(m_Handle);
        // 公共调用方应先检查 IsValid；无效视图返回空静态池而不是访问悬空 WorldState。
        return state != nullptr ? state->GetEcsState().Registry() : EmptyRegistry();
    }

    const entt::registry& EcsView::Registry() const noexcept
    {
        return const_cast<EcsView*>(this)->MutableRegistry();
    }

    entt::entity EcsView::ToEntt(EntityId entity) noexcept
    {
        return DSM::ToEntt(entity);
    }

    bool EcsView::Contains(EntityId entity) const noexcept
    {
        WorldState* state = ResolveState(m_Handle);
        return state != nullptr && state->IsEntityValid(entity);
    }

    bool EcsView::IsActiveInHierarchy(EntityId entity) const noexcept
    {
        WorldState* state = ResolveState(m_Handle);
        return state != nullptr && state->IsEntityActiveInHierarchy(entity);
    }

    Entity EcsView::FindEntity(EntityId entity) const noexcept
    {
        return Contains(entity) ? Entity(m_Handle, entity) : Entity{};
    }

    size_t EcsView::GetEntityCount() const noexcept
    {
        WorldState* state = ResolveState(m_Handle);
        return state != nullptr ? state->GetEntityCount() : 0;
    }

    size_t EcsView::GetPendingDestroyCount() const noexcept
    {
        WorldState* state = ResolveState(m_Handle);
        return state != nullptr ? state->GetPendingDestroyCount() : 0;
    }

    bool Entity::IsValid() const noexcept
    {
        return EcsView(m_World).Contains(m_Id);
    }

    bool Entity::IsEnabled() const noexcept
    {
        WorldState* state = ResolveState(m_World);
        return state != nullptr && state->IsEntityEnabled(m_Id);
    }

    bool Entity::IsActiveInHierarchy() const noexcept
    {
        WorldState* state = ResolveState(m_World);
        return state != nullptr && state->IsEntityActiveInHierarchy(m_Id);
    }

    void Entity::SetEnabled(bool enabled) const
    {
        WorldState* state = ResolveState(m_World);
        if(state != nullptr)
        {
            state->SetEntityEnabled(m_Id, enabled);
        }
    }
}
