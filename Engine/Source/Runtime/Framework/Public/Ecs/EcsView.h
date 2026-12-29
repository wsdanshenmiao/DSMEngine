#pragma once

#include <entt/entt.hpp>
#include "DSM/Engine/ModuleExport.h"
#include "FrameworkTypes.h"

namespace DSM
{
    class Entity;

    class DSM_RUNTIME_API EcsView
    {
    public:
        EcsView() noexcept;
        explicit EcsView(WorldHandle handle) noexcept;

        bool IsValid() const noexcept;
        WorldHandle GetWorldHandle() const noexcept;
        // 只读原生出口；不会把 pendingDestroy 实体从原生 view 中过滤掉。
        const entt::registry& Registry() const noexcept;

        template <typename... Components>
        auto View() noexcept
        {
            return MutableRegistry().view<Components...>();
        }

        template <typename... Components>
        auto View() const noexcept
        {
            return Registry().view<Components...>();
        }

        template <typename... Components, typename Func>
        void Each(Func&& function)
        {
            MutableRegistry().view<Components...>().each(std::forward<Func>(function));
        }

        template <typename... Components, typename Func>
        void Each(Func&& function) const
        {
            Registry().view<Components...>().each(std::forward<Func>(function));
        }

        template <typename T>
        bool Has(EntityId entity) const noexcept
        {
            const auto raw = ToEntt(entity);
            return raw != entt::null && Registry().valid(raw) && Registry().all_of<T>(raw);
        }

        template <typename T>
        T* TryGet(EntityId entity) noexcept
        {
            const auto raw = ToEntt(entity);
            return raw != entt::null && MutableRegistry().valid(raw)
                ? MutableRegistry().try_get<T>(raw)
                : nullptr;
        }

        template <typename T>
        const T* TryGet(EntityId entity) const noexcept
        {
            const auto raw = ToEntt(entity);
            return raw != entt::null && Registry().valid(raw)
                ? Registry().try_get<T>(raw)
                : nullptr;
        }

        template <typename T>
        T& Get(EntityId entity)
        {
            return MutableRegistry().get<T>(ToEntt(entity));
        }

        template <typename T>
        const T& Get(EntityId entity) const
        {
            return Registry().get<T>(ToEntt(entity));
        }

        // 逻辑查询排除 pendingDestroy；与原生 Registry().valid() 的语义不同。
        bool Contains(EntityId entity) const noexcept;
        // 返回自身开关与全部祖先共同决定的最终启用状态，并排除 pendingDestroy。
        bool IsActiveInHierarchy(EntityId entity) const noexcept;
        static EntityId FromEnttEntity(entt::entity entity) noexcept
        {
            return entity == entt::null
                ? EntityId{}
                : EntityId{static_cast<uint64_t>(entity) + 1};
        }
        static entt::entity ToEnttEntity(EntityId entity) noexcept
        {
            return entity.value == 0
                ? entt::null
                : static_cast<entt::entity>(entity.value - 1);
        }
        Entity FindEntity(EntityId entity) const noexcept;
        size_t GetEntityCount() const noexcept;
        size_t GetPendingDestroyCount() const noexcept;

    private:
        entt::registry& MutableRegistry() noexcept;
        static entt::entity ToEntt(EntityId entity) noexcept;
        WorldHandle m_Handle{};
    };
}
