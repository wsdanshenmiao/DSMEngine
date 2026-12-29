#include "EcsState.h"
#include "Gameplay/BehaviourInvocation.h"
#include "Component/EntityInfo.h"
#include "Component/Hierarchy.h"
#include "Component/Transform.h"
#include "Component/Camera.h"
#include "Component/Light.h"
#include "Component/MeshRenderer.h"
#include "Behaviour.h"
#include "EcsView.h"
#include "ComponentRegistration.h"
#include <algorithm>

namespace DSM
{
    EcsState::EcsState()
    {
        const ComponentRegistrationOptions builtin{
            "DSMEngineRuntime"};
        (void)m_Components.Register(
            MakeComponentRegistrationDescriptor<EntityInfo>(builtin));
        (void)m_Components.Register(
            MakeComponentRegistrationDescriptor<Hierarchy>(builtin));
        (void)m_Components.Register(
            MakeComponentRegistrationDescriptor<LocalTransformData>(builtin));
        (void)m_Components.Register(
            MakeComponentRegistrationDescriptor<WorldTransformData>(builtin));
        (void)m_Components.Register(
            MakeComponentRegistrationDescriptor<CameraData>(builtin));
        (void)m_Components.Register(
            MakeComponentRegistrationDescriptor<LightData>(builtin));
        (void)m_Components.Register(
            MakeComponentRegistrationDescriptor<MeshRendererData>(builtin));
    }

    EntityId EcsState::CreateEntity(std::string_view name)
    {
        const auto entity = m_Registry.create();
        m_Registry.emplace<EntityLifecycleState>(entity);
        ++m_LogicalEntityCount;
        const EntityId id = FromEntt(entity);
        m_Roots.push_back(id);

        auto ownInfo = EntityInfo{
            name.empty() ? std::string{"GameObject"} : std::string{name}};
        auto hierarchy = Hierarchy{};
        auto local = LocalTransformData{};
        auto world = WorldTransformData{};
        (void)m_Components.Emplace(
            m_Registry, id, typeid(EntityInfo), &ownInfo, false);
        (void)m_Components.Emplace(
            m_Registry, id, typeid(Hierarchy), &hierarchy, false);
        (void)m_Components.Emplace(
            m_Registry, id, typeid(LocalTransformData), &local, false);
        (void)m_Components.Emplace(
            m_Registry, id, typeid(WorldTransformData), &world, false);
        ++m_StructureVersion;
        return id;
    }

    void EcsState::DestroyEntityNow(EntityId id)
    {
        const auto entity = ToEntt(id);
        if(!m_Registry.valid(entity))
        {
            return;
        }

        if(const auto* lifecycle = m_Registry.try_get<EntityLifecycleState>(entity))
        {
            if(lifecycle->pendingDestroy)
            {
                if(m_PendingDestroyCount > 0)
                {
                    --m_PendingDestroyCount;
                }
            }
            else if(m_LogicalEntityCount > 0)
            {
                --m_LogicalEntityCount;
            }
        }
        else if(m_LogicalEntityCount > 0)
        {
            --m_LogicalEntityCount;
        }

        const auto* hierarchy = m_Registry.try_get<Hierarchy>(entity);
        if(hierarchy != nullptr && hierarchy->parent.IsValid())
        {
            const auto parent = ToEntt(hierarchy->parent);
            if(auto* parentHierarchy = m_Registry.try_get<Hierarchy>(parent))
            {
                std::erase(parentHierarchy->children, id);
            }
        }
        else
        {
            RemoveRoot(id);
        }
        m_Components.OnEntityDestroying(m_Registry, id);
        m_Registry.destroy(entity);
        ++m_StructureVersion;
    }

    bool EcsState::IsPendingDestroy(EntityId id) const noexcept
    {
        const auto entity = ToEntt(id);
        const auto* state = m_Registry.valid(entity)
            ? m_Registry.try_get<EntityLifecycleState>(entity)
            : nullptr;
        return state != nullptr && state->pendingDestroy;
    }

    bool EcsState::MarkPendingDestroy(EntityId id) noexcept
    {
        const auto entity = ToEntt(id);
        auto* state = m_Registry.valid(entity)
            ? m_Registry.try_get<EntityLifecycleState>(entity)
            : nullptr;
        if(state == nullptr || state->pendingDestroy)
        {
            return false;
        }
        // 标记本身不触碰 registry 结构；真正 destroy 留给安全边界，避免回调中失效。
        state->pendingDestroy = true;
        state->activeInHierarchy = false;
        if(m_LogicalEntityCount > 0)
        {
            --m_LogicalEntityCount;
        }
        ++m_PendingDestroyCount;
        return true;
    }

    bool EcsState::IsEntityValid(EntityId id) const noexcept
    {
        const auto entity = ToEntt(id);
        return m_Registry.valid(entity) && !IsPendingDestroy(id);
    }

    std::vector<EntityId> EcsState::GetRootEntities() const
    {
        std::vector<EntityId> roots{};
        roots.reserve(m_Roots.size());
        for(const EntityId root : m_Roots)
        {
            if(IsEntityValid(root))
            {
                roots.push_back(root);
            }
        }
        return roots;
    }

    bool EcsState::SetEntityEnabled(EntityId id, bool enabled)
    {
        const auto entity = ToEntt(id);
        if(!IsEntityValid(id))
        {
            return false;
        }
        auto& info = m_Registry.get<EntityInfo>(entity);
        if(info.enabled == enabled)
        {
            return false;
        }
        info.enabled = enabled;
        RecomputeSubtree(entity);
        return true;
    }

    bool EcsState::SetParent(EntityId childId, EntityId parentId)
    {
        const auto child = ToEntt(childId);
        const auto parent = ToEntt(parentId);
        if(!IsEntityValid(childId) ||
            parent != entt::null && !IsEntityValid(parentId))
        {
            return false;
        }
        const bool wasRoot =
            m_Registry.valid(child) &&
            m_Registry.all_of<Hierarchy>(child) &&
            !m_Registry.get<Hierarchy>(child).parent.IsValid();

        if(!m_HierarchySystem.SetParent(m_Registry, child, parent))
        {
            return false;
        }
        if(wasRoot && parent != entt::null)
        {
            RemoveRoot(childId);
        }
        else if(!wasRoot && parent == entt::null)
        {
            AddRoot(childId);
        }
        RecomputeSubtree(child);
        ++m_StructureVersion;
        return true;
    }

    bool EcsState::IsEnabled(EntityId id) const noexcept
    {
        const auto entity = ToEntt(id);
        const auto* info = m_Registry.valid(entity)
            ? m_Registry.try_get<EntityInfo>(entity)
            : nullptr;
        return info != nullptr && info->enabled;
    }

    bool EcsState::IsActiveInHierarchy(EntityId id) const noexcept
    {
        const auto entity = ToEntt(id);
        const auto* state = m_Registry.valid(entity)
            ? m_Registry.try_get<EntityLifecycleState>(entity)
            : nullptr;
        return state != nullptr && state->activeInHierarchy && !state->pendingDestroy;
    }

    int EcsState::GetDepth(EntityId id) const noexcept
    {
        int depth = 0;
        auto entity = ToEntt(id);
        while(m_Registry.valid(entity))
        {
            const auto* hierarchy = m_Registry.try_get<Hierarchy>(entity);
            if(hierarchy == nullptr || !hierarchy->parent.IsValid())
            {
                break;
            }
            entity = ToEntt(hierarchy->parent);
            if(++depth > 65535)
            {
                break;
            }
        }
        return depth;
    }

    bool EcsState::RegisterDataSystem(SystemDescriptor descriptor)
    {
        return m_Scheduler.RegisterData(std::move(descriptor));
    }

    bool EcsState::RegisterStructuralSystem(StructuralSystemDescriptor descriptor)
    {
        return m_Scheduler.RegisterStructural(std::move(descriptor));
    }

    void EcsState::RunDataSystems(UpdatePhase phase, WorldHandle world, float deltaTime)
    {
        SystemContext context{world, deltaTime};
        m_Scheduler.RunDataPhase(phase, context);
    }

    void EcsState::RunStructuralSystems(UpdatePhase phase, WorldHandle world, float deltaTime)
    {
        StructuralSystemContext context{world, deltaTime};
        m_Scheduler.RunStructuralPhase(phase, context);
    }

    void EcsState::RunMaintenance()
    {
        m_TransformSystem.UpdateWorldTransforms(m_Registry, m_StructureVersion);
    }

    void EcsState::Clear() noexcept
    {
        m_Registry.clear();
        m_Components.Clear();
        m_LogicalEntityCount = 0;
        m_PendingDestroyCount = 0;
        m_Roots.clear();
        m_Scheduler.Clear();
    }

    void EcsState::RecomputeSubtree(entt::entity entity)
    {
        if(!m_Registry.valid(entity))
        {
            return;
        }
        auto* lifecycle = m_Registry.try_get<EntityLifecycleState>(entity);
        const auto* info = m_Registry.try_get<EntityInfo>(entity);
        const auto* hierarchy = m_Registry.try_get<Hierarchy>(entity);
        bool parentActive = true;
        if(hierarchy != nullptr && hierarchy->parent.IsValid())
        {
            const auto parent = ToEntt(hierarchy->parent);
            const auto* parentState = m_Registry.valid(parent)
                ? m_Registry.try_get<EntityLifecycleState>(parent)
                : nullptr;
            parentActive = parentState != nullptr && parentState->activeInHierarchy;
        }
        // 父节点先更新，再沿着 Hierarchy 缓存后代最终状态，Behaviour 检查保持 O(1)。
        if(lifecycle != nullptr)
        {
            lifecycle->activeInHierarchy =
                !lifecycle->pendingDestroy &&
                parentActive &&
                info != nullptr &&
                info->enabled;
        }
        RecomputeChildren(entity);
    }

    void EcsState::RecomputeChildren(entt::entity entity)
    {
        const auto* hierarchy = m_Registry.try_get<Hierarchy>(entity);
        if(hierarchy == nullptr)
        {
            return;
        }
        const auto children = hierarchy->children;
        for(const EntityId childId : children)
        {
            const auto child = ToEntt(childId);
            if(m_Registry.valid(child))
            {
                RecomputeSubtree(child);
            }
        }
    }

    void EcsState::RemoveRoot(EntityId entity)
    {
        std::erase(m_Roots, entity);
    }

    void EcsState::AddRoot(EntityId entity)
    {
        if(std::find(m_Roots.begin(), m_Roots.end(), entity) == m_Roots.end())
        {
            m_Roots.push_back(entity);
        }
    }
}
