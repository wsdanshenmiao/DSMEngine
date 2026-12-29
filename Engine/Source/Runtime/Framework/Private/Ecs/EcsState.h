#pragma once

#include <entt/entt.hpp>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>
#include "Component/EntityInfo.h"
#include "Component/Hierarchy.h"
#include "Component/Transform.h"
#include "EntityLifecycle.h"
#include "ComponentRegistry.h"
#include "HierarchySystem.h"
#include "SystemScheduler.h"
#include "TransformSystem.h"

namespace DSM
{
    class EcsState final
    {
    public:
        EcsState();

        EntityId CreateEntity(std::string_view name);
        void DestroyEntityNow(EntityId entity);
        bool IsPendingDestroy(EntityId entity) const noexcept;
        bool MarkPendingDestroy(EntityId entity) noexcept;
        bool IsEntityValid(EntityId entity) const noexcept;
        bool SetEntityEnabled(EntityId entity, bool enabled);
        bool SetParent(EntityId child, EntityId parent);
        bool IsEnabled(EntityId entity) const noexcept;
        bool IsActiveInHierarchy(EntityId entity) const noexcept;
        int GetDepth(EntityId entity) const noexcept;

        bool RegisterDataSystem(SystemDescriptor descriptor);
        bool RegisterStructuralSystem(StructuralSystemDescriptor descriptor);
        void RunDataSystems(UpdatePhase phase, WorldHandle world, float deltaTime);
        void RunStructuralSystems(UpdatePhase phase, WorldHandle world, float deltaTime);
        void RunMaintenance();
        void Clear() noexcept;

        entt::registry& Registry() noexcept { return m_Registry; }
        const entt::registry& Registry() const noexcept { return m_Registry; }
        ComponentRegistry& Components() noexcept { return m_Components; }
        const ComponentRegistry& Components() const noexcept { return m_Components; }
        size_t GetEntityCount() const noexcept { return m_LogicalEntityCount; }
        size_t GetPendingDestroyCount() const noexcept { return m_PendingDestroyCount; }
        std::vector<EntityId> GetRootEntities() const;

    private:
        void RecomputeSubtree(entt::entity entity);
        void RecomputeChildren(entt::entity entity);
        void RemoveRoot(EntityId entity);
        void AddRoot(EntityId entity);

        entt::registry m_Registry{};
        ComponentRegistry m_Components{};
        size_t m_LogicalEntityCount{};
        size_t m_PendingDestroyCount{};
        std::vector<EntityId> m_Roots{};
        SystemScheduler m_Scheduler{};
        HierarchySystem m_HierarchySystem{};
        TransformSystem m_TransformSystem{};
        uint64_t m_StructureVersion{1};
    };
}
