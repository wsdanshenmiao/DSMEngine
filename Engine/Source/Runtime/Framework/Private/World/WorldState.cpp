#include "WorldState.h"
#include "Component/Hierarchy.h"
#include "Ecs/EntityLifecycle.h"
#include "World/WorldTable.h"
#include <algorithm>
#include <vector>

namespace DSM
{
    WorldState::WorldState(BehaviourFailureSink failureSink)
        : m_Gameplay{std::move(failureSink)}
    {
    }

    WorldState::~WorldState()
    {
        if(!m_Shutdown)
        {
            Shutdown();
        }
    }

    bool WorldState::CanRegisterTypes() const noexcept
    {
        return !m_Running && !m_InCleanup && !m_Shutdown;
    }

    EntityId WorldState::CreateEntity(std::string_view name)
    {
        return m_Shutdown ? EntityId{} : m_Ecs.CreateEntity(name);
    }

    void WorldState::QueueDestroy(EntityId entity)
    {
        if(m_Shutdown || !entity.IsValid())
        {
            return;
        }
        auto& registry = m_Ecs.Registry();
        const auto root = ToEntt(entity);
        if(!registry.valid(root) || m_Ecs.IsPendingDestroy(entity))
        {
            return;
        }

        std::vector<EntityId> order;
        auto collect = [&](auto&& self, EntityId id) -> void
        {
            const auto raw = ToEntt(id);
            if(!registry.valid(raw) || m_Ecs.IsPendingDestroy(id))
            {
                return;
            }
            if(const auto* hierarchy = registry.try_get<Hierarchy>(raw))
            {
                const auto children = hierarchy->children;
                for(const EntityId child : children)
                {
                    self(self, child);
                }
            }
            if(m_Ecs.MarkPendingDestroy(id))
            {
                order.push_back(id);
            }
        };
        collect(collect, entity);
        for(const EntityId id : order)
        {
            m_PendingDestroy.Append(id);
        }

        if(!m_Running && !m_InCleanup)
        {
            ProcessPendingCleanup();
        }
    }

    bool WorldState::IsEntityValid(EntityId entity) const noexcept
    {
        return !m_Shutdown && m_Ecs.IsEntityValid(entity);
    }

    size_t WorldState::GetEntityCount() const noexcept
    {
        return m_Ecs.GetEntityCount();
    }

    size_t WorldState::GetPendingDestroyCount() const noexcept
    {
        return m_Ecs.GetPendingDestroyCount();
    }

    std::vector<EntityId> WorldState::GetRootEntities() const
    {
        return m_Shutdown ? std::vector<EntityId>{} : m_Ecs.GetRootEntities();
    }

    bool WorldState::SetEntityEnabled(EntityId entity, bool enabled)
    {
        if(m_Shutdown)
        {
            return false;
        }
        const bool changed = m_Ecs.SetEntityEnabled(entity, enabled);
        if(changed && !m_Running && !m_InCleanup)
        {
            ProcessPendingCleanup();
        }
        return changed;
    }

    bool WorldState::SetParent(EntityId child, EntityId parent)
    {
        if(m_Shutdown)
        {
            return false;
        }
        const bool changed = m_Ecs.SetParent(child, parent);
        if(changed && !m_Running && !m_InCleanup)
        {
            ProcessPendingCleanup();
        }
        return changed;
    }

    bool WorldState::IsEntityEnabled(EntityId entity) const noexcept
    {
        return !m_Shutdown && m_Ecs.IsEnabled(entity);
    }

    bool WorldState::IsEntityActiveInHierarchy(EntityId entity) const noexcept
    {
        return !m_Shutdown && m_Ecs.IsActiveInHierarchy(entity);
    }

    BehaviourRegistrationResult WorldState::RegisterBehaviour(
        std::type_index runtimeType,
        std::function<std::unique_ptr<Behaviour>()> factory,
        std::string_view stableTypeName,
        BehaviourRegistrationOptions options)
    {
        if(m_Running || m_InCleanup || m_Shutdown)
        {
            return BehaviourRegistrationResult::WorldRunning;
        }
        return m_Gameplay.RegisterBehaviour(
            runtimeType,
            std::move(factory),
            stableTypeName,
            options);
    }

    BehaviourRegistrationResult WorldState::UnregisterBehaviour(
        std::string_view stableTypeName,
        std::string_view ownerModuleId)
    {
        if(m_Running || m_InCleanup || m_Shutdown)
        {
            return BehaviourRegistrationResult::WorldRunning;
        }
        return m_Gameplay.UnregisterBehaviour(stableTypeName, ownerModuleId);
    }

    bool WorldState::AddBehaviour(EntityId entity, std::type_index runtimeType)
    {
        if(m_Shutdown)
        {
            return false;
        }
        auto view = GetEcsView();
        return m_Gameplay.AddBehaviour(view, entity, runtimeType);
    }

    bool WorldState::AddBehaviourByName(
        EntityId entity,
        std::string_view stableTypeName)
    {
        if(m_Shutdown)
        {
            return false;
        }
        auto view = GetEcsView();
        return m_Gameplay.AddBehaviourByName(view, entity, stableTypeName);
    }

    bool WorldState::IsBehaviourRegistered(std::string_view stableTypeName) const noexcept
    {
        return !m_Shutdown && m_Gameplay.IsBehaviourRegistered(stableTypeName);
    }

    Behaviour* WorldState::TryGetBehaviour(
        EntityId entity,
        std::type_index runtimeType) noexcept
    {
        if(m_Shutdown)
        {
            return nullptr;
        }
        auto view = GetEcsView();
        return m_Gameplay.TryGetBehaviour(view, entity, runtimeType);
    }

    std::vector<BehaviourInfo> WorldState::GetBehaviours(EntityId entity) const
    {
        if(m_Shutdown)
        {
            return {};
        }
        EcsView view{m_Handle};
        return m_Gameplay.GetBehaviours(view, entity);
    }

    bool WorldState::SetBehaviourEnabled(
        EntityId entity,
        std::string_view stableTypeName,
        bool enabled)
    {
        if(m_Shutdown)
        {
            return false;
        }
        auto view = GetEcsView();
        const bool changed = m_Gameplay.SetBehaviourEnabled(
            view,
            entity,
            stableTypeName,
            enabled);
        if(changed && !m_Running && !m_InCleanup)
        {
            ProcessPendingCleanup();
        }
        return changed;
    }

    bool WorldState::RemoveBehaviour(EntityId entity, std::type_index runtimeType)
    {
        if(m_Shutdown)
        {
            return false;
        }
        auto view = GetEcsView();
        const bool changed = m_Gameplay.RemoveBehaviour(view, entity, runtimeType);
        if(changed && !m_Running && !m_InCleanup)
        {
            ProcessPendingCleanup();
        }
        return changed;
    }

    bool WorldState::SetBehaviourEnabled(Behaviour* instance, bool enabled)
    {
        if(m_Shutdown)
        {
            return false;
        }
        auto view = GetEcsView();
        const bool changed = m_Gameplay.SetBehaviourEnabled(view, instance, enabled);
        if(changed && !m_Running && !m_InCleanup)
        {
            ProcessPendingCleanup();
        }
        return changed;
    }

    bool WorldState::QueryBehaviourActiveAndEnabled(
        const Behaviour* instance) const noexcept
    {
        if(m_Shutdown)
        {
            return false;
        }
        EcsView view{m_Handle};
        return m_Gameplay.QueryBehaviourActiveAndEnabled(view, instance);
    }

    void* WorldState::TryGetBehaviourComponent(
        Behaviour* instance,
        std::type_index type) noexcept
    {
        auto view = GetEcsView();
        return m_Gameplay.TryGetBehaviourComponent(view, instance, type);
    }

    bool WorldState::RegisterDataSystem(SystemDescriptor descriptor)
    {
        return !m_Running && !m_InCleanup && !m_Shutdown &&
            m_Ecs.RegisterDataSystem(std::move(descriptor));
    }

    bool WorldState::RegisterStructuralSystem(StructuralSystemDescriptor descriptor)
    {
        return !m_Running && !m_InCleanup && !m_Shutdown &&
            m_Ecs.RegisterStructuralSystem(std::move(descriptor));
    }

    ModuleUnloadResult WorldState::UnloadModule(std::string_view ownerModuleId)
    {
        if(m_Shutdown)
        {
            return ModuleUnloadResult::Ready;
        }
        m_Ecs.Components().RequestOwnerUnload(ownerModuleId);
        auto view = GetEcsView();
        m_Gameplay.RequestModuleUnload(view, ownerModuleId);
        if(m_Running || m_InCleanup)
        {
            return ModuleUnloadResult::Pending;
        }
        ProcessPendingCleanup();
        return ModuleUnloadResult::Ready;
    }

    void WorldState::RunPhase(UpdatePhase phase, float deltaTime)
    {
        if(m_Shutdown || m_Running || m_InCleanup)
        {
            assert(!m_Running && !m_InCleanup);
            return;
        }
        FlagScope runningScope{m_Running};
        ProcessPendingCleanup();
        auto world = GetEcsView();
        m_Gameplay.PreparePhase(world);
        ProcessPendingCleanup();
        m_Ecs.RunDataSystems(phase, m_Handle, deltaTime);
        m_Ecs.RunStructuralSystems(phase, m_Handle, deltaTime);
        m_Gameplay.RunPhase(world, phase, deltaTime);
        m_Gameplay.FinalizePendingTransitions(world);
        ProcessPendingCleanup();
        m_Ecs.RunMaintenance();
    }

    void WorldState::ProcessPendingCleanup()
    {
        if(m_InCleanup || m_Shutdown)
        {
            return;
        }
        FlagScope cleanupScope{m_InCleanup};
        auto world = GetEcsView();
        // 用户回调可能继续 Destroy/SetEnabled/Unload，因此每个边界循环到状态不再变化。
        bool changed = true;
        size_t guard = 0;
        while(changed && guard++ < 1024)
        {
            changed = false;
            m_Gameplay.SettlePendingEnableStates(world);
            if(!m_PendingDestroy.Empty())
            {
                const std::vector<EntityId> pending(
                    m_PendingDestroy.Pending().begin(),
                    m_PendingDestroy.Pending().end());
                m_PendingDestroy.Clear();
                for(const EntityId entity : pending)
                {
                    if(m_Ecs.Registry().valid(ToEntt(entity)))
                    {
                        // 先让项目代码关闭 Behaviour，再删除 EnTT 实体及其全部组件。
                        m_Gameplay.OnEntityDestroying(world, entity);
                        m_Ecs.DestroyEntityNow(entity);
                        changed = true;
                    }
                }
            }
            changed |= m_Gameplay.ProcessPendingRemovals(world);
            changed |= m_Gameplay.CompletePendingModuleUnloads(world);
            changed |= m_Ecs.Components().CompletePendingOwnerUnloads(m_Ecs.Registry());
            m_Gameplay.SettlePendingEnableStates(world);
        }
        // 正常情况下用户回调最终会收敛；超限说明项目代码持续制造待清理项，调试期立即暴露。
        assert(!changed && "pending cleanup did not converge");
    }

    void WorldState::Shutdown()
    {
        if(m_Shutdown || m_Running || m_InCleanup)
        {
            assert(!m_Running && !m_InCleanup);
            return;
        }
        ProcessPendingCleanup();
        // 先封锁所有 World 重入入口，再执行项目回调；回调失败也必须继续清空 registry。
        m_Shutdown = true;
        auto world = GetEcsView();
        {
            FlagScope cleanupScope{m_InCleanup};
            m_Gameplay.Shutdown(world);
        }
        m_Ecs.Clear();
    }
}
