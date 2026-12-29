#include "GameplayState.h"
#include "BehaviourSystem.h"
#include "Component/Camera.h"
#include "Component/Light.h"
#include "Component/MeshRenderer.h"
#include "Component/EntityInfo.h"
#include "Component/Hierarchy.h"
#include "Component/Transform.h"
#include "Ecs/EntityLifecycle.h"
#include "World/WorldState.h"
#include "World/WorldTable.h"
#include <algorithm>
#include <stdexcept>
#include <vector>

namespace DSM
{
    namespace
    {
        struct Transition
        {
            EntityId entity{};
            Behaviour* instance{};
            uint64_t generation{};
            uint64_t attachSequence{};
            int updateOrder{};
            int depth{};
        };

    }

    GameplayState::GameplayState(BehaviourFailureSink failureSink)
        : m_System{m_Types, this}
        , m_FailureSink{std::move(failureSink)}
    {
    }

    BehaviourRegistrationResult GameplayState::RegisterBehaviour(
        std::type_index runtimeType,
        std::function<std::unique_ptr<Behaviour>()> factory,
        std::string_view stableTypeName,
        BehaviourRegistrationOptions options)
    {
        if(stableTypeName.empty())
        {
            return BehaviourRegistrationResult::InvalidName;
        }
        if(options.ownerModuleId.empty())
        {
            return BehaviourRegistrationResult::InvalidOwner;
        }
        if(!factory)
        {
            return BehaviourRegistrationResult::FactoryFailed;
        }
        if(m_Types.FindByName(stableTypeName) != nullptr)
        {
            return BehaviourRegistrationResult::DuplicateStableName;
        }
        if(m_Types.HasRuntimeType(runtimeType))
        {
            return BehaviourRegistrationResult::DuplicateRuntimeType;
        }
        try
        {
            // 提前执行一次工厂以把构造异常转换为可返回的注册结果。
            std::unique_ptr<Behaviour> probe = factory();
            if(!probe)
            {
                return BehaviourRegistrationResult::FactoryFailed;
            }
        }
        catch(...)
        {
            return BehaviourRegistrationResult::FactoryFailed;
        }

        const BehaviourTypeId id{
            HashBehaviourTypeName(stableTypeName),
            std::string{stableTypeName}};
        BehaviourTypeDescriptor descriptor{
            id,
            std::string{options.ownerModuleId},
            options.updateOrder,
            options.allowMultiplePerEntity,
            m_NextRegistrationSequence++,
            true,
            std::move(factory),
            runtimeType};
        if(!m_Types.Register(std::move(descriptor)))
        {
            return BehaviourRegistrationResult::DuplicateStableName;
        }
        return BehaviourRegistrationResult::Ok;
    }

    BehaviourRegistrationResult GameplayState::UnregisterBehaviour(
        std::string_view stableTypeName,
        std::string_view ownerModuleId)
    {
        const auto* descriptor = m_Types.FindByName(stableTypeName);
        if(descriptor == nullptr)
        {
            return BehaviourRegistrationResult::InvalidName;
        }
        if(descriptor->ownerModuleId != ownerModuleId)
        {
            return BehaviourRegistrationResult::InvalidOwner;
        }
        const auto live = m_LiveByType.find(descriptor->id.hash);
        if(live != m_LiveByType.end() && live->second != 0)
        {
            return BehaviourRegistrationResult::HasLiveInstances;
        }
        if(m_UnloadingOwners.contains(descriptor->ownerModuleId))
        {
            return BehaviourRegistrationResult::ModuleUnloading;
        }
        return m_Types.Unregister(descriptor->id)
            ? BehaviourRegistrationResult::Ok
            : BehaviourRegistrationResult::InvalidName;
    }

    bool GameplayState::AddBehaviour(
        EcsView& world,
        EntityId entity,
        std::type_index runtimeType)
    {
        const auto* descriptor = m_Types.Find(runtimeType);
        if(descriptor == nullptr ||
            !descriptor->acceptingInstances ||
            m_UnloadingOwners.contains(descriptor->ownerModuleId) ||
            !world.Contains(entity))
        {
            return false;
        }

        auto& registry = const_cast<entt::registry&>(world.Registry());
        const auto raw = ToEntt(entity);
        auto* set = registry.try_get<BehaviourSet>(raw);
        if(set != nullptr && !descriptor->allowMultiplePerEntity)
        {
            for(const auto& entry : set->entries)
            {
                if(entry.type == descriptor->id)
                {
                    return false;
                }
            }
        }
        if(set == nullptr)
        {
            set = &registry.emplace<BehaviourSet>(raw);
        }

        std::unique_ptr<Behaviour> instance;
        try
        {
            instance = descriptor->factory();
        }
        catch(...)
        {
            return false;
        }
        if(!instance)
        {
            return false;
        }

        const uint64_t generation = m_NextGeneration++;
        const uint64_t attachSequence = m_NextAttachSequence++;
        instance->Bind(world.GetWorldHandle(), entity, generation);
        set->entries.emplace_back();
        auto& entry = set->entries.back();
        entry.type = descriptor->id;
        entry.instance = std::move(instance);
        entry.attachSequence = attachSequence;
        entry.started = false;
        entry.pendingAttach = true;
        entry.pendingRemove = false;
        entry.attachStarted = false;
        entry.disableRequired = false;
        entry.detachStarted = false;
        entry.failed = false;
        entry.generation = generation;
        ++m_LiveByOwner[descriptor->ownerModuleId];
        ++m_LiveByType[descriptor->id.hash];
        m_Invocations.AppendNext(BehaviourInvocation{
            entity,
            descriptor->id,
            set->entries.back().instance.get(),
            generation,
            descriptor->updateOrder,
            attachSequence});
        return true;
    }

    bool GameplayState::AddBehaviourByName(
        EcsView& world,
        EntityId entity,
        std::string_view stableTypeName)
    {
        const auto* descriptor = m_Types.FindByName(stableTypeName);
        return descriptor != nullptr &&
            AddBehaviour(world, entity, descriptor->runtimeType);
    }

    bool GameplayState::IsBehaviourRegistered(
        std::string_view stableTypeName) const noexcept
    {
        return m_Types.FindByName(stableTypeName) != nullptr;
    }

    Behaviour* GameplayState::TryGetBehaviour(
        EcsView& world,
        EntityId entity,
        std::type_index runtimeType) noexcept
    {
        if(!world.Contains(entity))
        {
            return nullptr;
        }
        const auto* descriptor = m_Types.Find(runtimeType);
        if(descriptor == nullptr)
        {
            return nullptr;
        }
        const auto& registry = world.Registry();
        const auto* set = registry.try_get<BehaviourSet>(ToEntt(entity));
        if(set == nullptr)
        {
            return nullptr;
        }
        for(const auto& entry : set->entries)
        {
            if(entry.type == descriptor->id && !entry.pendingRemove && !entry.failed)
            {
                return entry.instance.get();
            }
        }
        return nullptr;
    }

    std::vector<BehaviourInfo> GameplayState::GetBehaviours(
        EcsView& world,
        EntityId entity) const
    {
        std::vector<BehaviourInfo> result{};
        if(!world.Contains(entity))
        {
            return result;
        }
        const auto& registry = world.Registry();
        const auto raw = ToEntt(entity);
        const auto* set = registry.try_get<BehaviourSet>(raw);
        if(set == nullptr)
        {
            return result;
        }
        const auto* lifecycle = registry.try_get<EntityLifecycleState>(raw);
        const bool active = lifecycle != nullptr &&
            lifecycle->activeInHierarchy &&
            !lifecycle->pendingDestroy;
        for(const auto& entry : set->entries)
        {
            if(entry.instance == nullptr ||
                entry.pendingRemove ||
                entry.failed)
            {
                continue;
            }
            result.push_back(BehaviourInfo{
                entry.type.name,
                entry.instance->IsEnabled(),
                active &&
                    entry.disableRequired &&
                    entry.instance->IsEnabled()});
        }
        return result;
    }

    bool GameplayState::SetBehaviourEnabled(
        EcsView& world,
        EntityId entity,
        std::string_view stableTypeName,
        bool enabled)
    {
        if(!world.Contains(entity))
        {
            return false;
        }
        auto& registry = const_cast<entt::registry&>(world.Registry());
        auto* set = registry.try_get<BehaviourSet>(ToEntt(entity));
        if(set == nullptr)
        {
            return false;
        }
        bool changed = false;
        for(auto& entry : set->entries)
        {
            if(entry.type.name != stableTypeName ||
                entry.instance == nullptr ||
                entry.pendingRemove ||
                entry.failed)
            {
                continue;
            }
            if(entry.instance->IsEnabled() != enabled)
            {
                entry.instance->m_Enabled = enabled;
                changed = true;
            }
        }
        return changed;
    }

    bool GameplayState::RemoveBehaviour(
        EcsView& world,
        EntityId entity,
        std::type_index runtimeType)
    {
        const auto* descriptor = m_Types.Find(runtimeType);
        if(descriptor == nullptr)
        {
            return false;
        }
        auto& registry = const_cast<entt::registry&>(world.Registry());
        auto* set = registry.try_get<BehaviourSet>(ToEntt(entity));
        if(set == nullptr)
        {
            return false;
        }
        bool changed = false;
        for(auto& entry : set->entries)
        {
            if(entry.type == descriptor->id && !entry.pendingRemove)
            {
                entry.pendingRemove = true;
                changed = true;
            }
        }
        return changed;
    }

    bool GameplayState::SetBehaviourEnabled(
        EcsView& world,
        Behaviour* instance,
        bool enabled)
    {
        if(instance == nullptr)
        {
            return false;
        }
        const EntityId entity = FindEntityFor(instance);
        if(!entity.IsValid())
        {
            return false;
        }
        auto& registry = const_cast<entt::registry&>(world.Registry());
        auto* set = registry.try_get<BehaviourSet>(ToEntt(entity));
        if(set == nullptr)
        {
            return false;
        }
        for(auto& entry : set->entries)
        {
            if(entry.instance.get() == instance)
            {
                if(entry.failed || entry.detachStarted || entry.pendingRemove)
                {
                    return false;
                }
                instance->m_Enabled = enabled;
                return true;
            }
        }
        return false;
    }

    bool GameplayState::QueryBehaviourActiveAndEnabled(
        EcsView& world,
        const Behaviour* instance) const noexcept
    {
        if(instance == nullptr)
        {
            return false;
        }
        const EntityId entity = FindEntityFor(instance);
        if(!entity.IsValid())
        {
            return false;
        }
        const auto& registry = world.Registry();
        const auto* set = registry.try_get<BehaviourSet>(ToEntt(entity));
        if(set == nullptr)
        {
            return false;
        }
        for(const auto& entry : set->entries)
        {
            if(entry.instance.get() == instance)
            {
                const auto* lifecycle =
                    registry.try_get<EntityLifecycleState>(ToEntt(entity));
                return entry.disableRequired &&
                    !entry.failed &&
                    !entry.pendingRemove &&
                    instance->m_Enabled &&
                    lifecycle != nullptr &&
                    lifecycle->activeInHierarchy;
            }
        }
        return false;
    }

    void* GameplayState::TryGetBehaviourComponent(
        EcsView& world,
        Behaviour* instance,
        std::type_index type) noexcept
    {
        if(instance == nullptr)
        {
            return nullptr;
        }
        EntityId entity = instance->m_Entity;
        if(!world.Registry().valid(ToEntt(entity)))
        {
            entity = FindEntityFor(instance);
        }
        if(!entity.IsValid())
        {
            return nullptr;
        }
        WorldState* state = GetWorldTable().Resolve(world.GetWorldHandle());
        if(state == nullptr)
        {
            return nullptr;
        }
        return state->GetEcsState().Components().TryGet(
            state->GetEcsState().Registry(),
            entity,
            type);
    }

    void GameplayState::RequestModuleUnload(
        EcsView& world,
        std::string_view ownerModuleId)
    {
        m_UnloadingOwners.emplace(ownerModuleId);
        auto& registry = const_cast<entt::registry&>(world.Registry());
        for(const auto [entity, set] : registry.view<BehaviourSet>().each())
        {
            (void)entity;
            for(auto& entry : set.entries)
            {
                if(const auto* descriptor = m_Types.Find(entry.type);
                    descriptor != nullptr &&
                    descriptor->ownerModuleId == ownerModuleId)
                {
                    entry.pendingRemove = true;
                }
            }
        }
    }

    bool GameplayState::CompletePendingModuleUnloads(EcsView& world)
    {
        bool changed = ProcessPendingRemovals(world);
        for(auto it = m_UnloadingOwners.begin(); it != m_UnloadingOwners.end();)
        {
            const auto live = m_LiveByOwner.find(*it);
            if(live == m_LiveByOwner.end() || live->second == 0)
            {
                m_Types.UnregisterOwner(*it);
                if(live != m_LiveByOwner.end())
                {
                    m_LiveByOwner.erase(live);
                }
                it = m_UnloadingOwners.erase(it);
                changed = true;
            }
            else
            {
                ++it;
            }
        }
        return changed;
    }

    void GameplayState::SettlePendingEnableStates(EcsView& world)
    {
        // 先快照目标状态，再关闭“子先父后”、开启“父先子后”，避免回调改容器时迭代失效。
        auto& registry = const_cast<entt::registry&>(world.Registry());
        std::vector<Transition> disable;
        std::vector<Transition> enable;

        for(const auto [raw, set] : registry.view<BehaviourSet>().each())
        {
            const EntityId entity = FromEntt(raw);
            const auto* lifecycle = registry.try_get<EntityLifecycleState>(raw);
            const bool entityActive = lifecycle != nullptr &&
                lifecycle->activeInHierarchy &&
                !lifecycle->pendingDestroy;
            for(const auto& entry : set.entries)
            {
                const bool desired = entityActive &&
                    entry.attachStarted &&
                    !entry.failed &&
                    !entry.pendingRemove &&
                    entry.instance->m_Enabled;
                if(desired == entry.disableRequired)
                {
                    continue;
                }
                const auto* descriptor = m_Types.Find(entry.type);
                Transition transition{
                    entity,
                    entry.instance.get(),
                    entry.generation,
                    entry.attachSequence,
                    descriptor != nullptr ? descriptor->updateOrder : 0,
                    0};
                if(desired)
                {
                    enable.push_back(transition);
                }
                else
                {
                    disable.push_back(transition);
                }
            }
        }

        for(auto& t : disable)
        {
            t.depth = GetWorldTable()
                          .Resolve(world.GetWorldHandle())
                ? GetWorldTable()
                      .Resolve(world.GetWorldHandle())
                      ->GetEcsState()
                      .GetDepth(t.entity)
                : 0;
        }
        for(auto& t : enable)
        {
            t.depth = GetWorldTable()
                          .Resolve(world.GetWorldHandle())
                ? GetWorldTable()
                      .Resolve(world.GetWorldHandle())
                      ->GetEcsState()
                      .GetDepth(t.entity)
                : 0;
        }
        std::sort(disable.begin(), disable.end(), [](const Transition& lhs, const Transition& rhs)
        {
            if(lhs.depth != rhs.depth) return lhs.depth > rhs.depth;
            if(lhs.updateOrder != rhs.updateOrder) return lhs.updateOrder > rhs.updateOrder;
            return lhs.attachSequence > rhs.attachSequence;
        });
        std::sort(enable.begin(), enable.end(), [](const Transition& lhs, const Transition& rhs)
        {
            if(lhs.depth != rhs.depth) return lhs.depth < rhs.depth;
            if(lhs.updateOrder != rhs.updateOrder) return lhs.updateOrder < rhs.updateOrder;
            return lhs.attachSequence < rhs.attachSequence;
        });

        for(const auto& t : disable)
        {
            auto* entry = ResolveEntry(world, t.entity, t.instance, t.generation);
            if(entry == nullptr || !entry->disableRequired)
            {
                continue;
            }
            const auto* lifecycle = registry.try_get<EntityLifecycleState>(
                ToEntt(t.entity));
            const bool desired = lifecycle != nullptr &&
                lifecycle->activeInHierarchy &&
                !lifecycle->pendingDestroy &&
                !entry->failed &&
                !entry->pendingRemove &&
                entry->instance->m_Enabled;
            if(desired)
            {
                continue;
            }
            Behaviour* instance = entry->instance.get();
            // 调用前清除标记，回调抛异常时也不会在清理阶段重复执行 OnDisable。
            entry->disableRequired = false;
            InvokeNoexcept(
                BehaviourInvocationKey{t.entity, instance, t.generation},
                BehaviourCallback::Disable,
                [instance] { instance->OnDisable(); });
        }
        for(const auto& t : enable)
        {
            auto* entry = ResolveEntry(world, t.entity, t.instance, t.generation);
            if(entry == nullptr ||
                entry->disableRequired ||
                entry->failed ||
                entry->pendingRemove ||
                !entry->instance->m_Enabled)
            {
                continue;
            }
            const auto* lifecycle = registry.try_get<EntityLifecycleState>(
                ToEntt(t.entity));
            const bool desired = lifecycle != nullptr &&
                lifecycle->activeInHierarchy &&
                !lifecycle->pendingDestroy &&
                !entry->failed &&
                !entry->pendingRemove &&
                entry->instance->m_Enabled;
            if(!desired)
            {
                continue;
            }
            Behaviour* instance = entry->instance.get();
            // 先置位再调用；若 OnEnable 失败，清理流程会据此补做一次 OnDisable。
            entry->disableRequired = true;
            entry->enabledAtPhase =
                m_PhaseActive && !entry->attachedInCurrentPhase
                ? m_PhaseIndex
                : 0;
            InvokeNoexcept(
                BehaviourInvocationKey{t.entity, instance, t.generation},
                BehaviourCallback::Enable,
                [instance] { instance->OnEnable(); });
        }
    }

    bool GameplayState::ProcessPendingRemovals(EcsView& world)
    {
        // 与销毁、卸载共用；每个阶段都可失败，但删除 Entry 和 owner 扣减必须走到末尾。
        bool changed = false;
        auto& registry = const_cast<entt::registry&>(world.Registry());
        std::vector<BehaviourInvocationKey> removeKeys;
        for(const auto [raw, set] : registry.view<BehaviourSet>().each())
        {
            for(const auto& entry : set.entries)
            {
                if(entry.pendingRemove)
                {
                    removeKeys.push_back(
                        {FromEntt(raw), entry.instance.get(), entry.generation});
                }
            }
        }
        for(const auto key : removeKeys)
        {
            auto* entry = ResolveEntry(world, key.entity, key.instance, key.generation);
            if(entry == nullptr)
            {
                continue;
            }
            Behaviour* instance = entry->instance.get();
            if(entry->disableRequired)
            {
                // OnDisable/OnDetach 都经过 InvokeNoexcept，失败只会标记，不会中断后续清理。
                entry->disableRequired = false;
                InvokeNoexcept(
                    key,
                    BehaviourCallback::Disable,
                    [instance] { instance->OnDisable(); });
                entry = ResolveEntry(world, key.entity, key.instance, key.generation);
                if(entry == nullptr)
                {
                    continue;
                }
            }
            if(entry->attachStarted && !entry->detachStarted)
            {
                entry->detachStarted = true;
                InvokeNoexcept(
                    key,
                    BehaviourCallback::Detach,
                    [instance] { instance->OnDetach(); });
            }

            auto* set = registry.try_get<BehaviourSet>(ToEntt(key.entity));
            if(set == nullptr)
            {
                continue;
            }
            auto it = std::find_if(
                set->entries.begin(),
                set->entries.end(),
                [&](const auto& e)
                {
                    return e.instance.get() == key.instance &&
                        e.generation == key.generation;
                });
            if(it != set->entries.end())
            {
                const BehaviourTypeId type = it->type;
                if(const auto* descriptor = m_Types.Find(type))
                {
                    auto live = m_LiveByOwner.find(descriptor->ownerModuleId);
                    if(live != m_LiveByOwner.end() && live->second > 0)
                    {
                        if(--live->second == 0)
                        {
                            m_LiveByOwner.erase(live);
                        }
                    }
                    auto liveType = m_LiveByType.find(type.hash);
                    if(liveType != m_LiveByType.end() && liveType->second > 0)
                    {
                        if(--liveType->second == 0)
                        {
                            m_LiveByType.erase(liveType);
                        }
                    }
                }
                it->instance->Unbind();
                set->entries.erase(it);
                changed = true;
            }
            if(set->entries.empty())
            {
                registry.remove<BehaviourSet>(ToEntt(key.entity));
            }
        }
        return changed;
    }

    void GameplayState::RunPhase(
        EcsView& world,
        UpdatePhase phase,
        float deltaTime)
    {
        m_System.RunPhase(world, phase, deltaTime, m_Invocations);
        m_PhaseActive = false;
        m_Invocations.Compact(
            [&](const BehaviourInvocation& invocation)
            {
                const auto* entry = ResolveEntry(
                    world,
                    invocation.entity,
                    invocation.instance,
                    invocation.generation);
                return entry != nullptr &&
                    !entry->pendingRemove &&
                    !entry->failed;
            });
    }

    void GameplayState::PreparePhase(EcsView& world)
    {
        // 先固定本阶段调用列表；随后回调中新增的 Behaviour 只能进入下一阶段。
        ++m_PhaseIndex;
        m_PhaseActive = true;
        m_Invocations.CommitNextPhase();
        SettlePendingEnableStates(world);

        auto& registry = const_cast<entt::registry&>(world.Registry());
        struct PendingAttach
        {
            BehaviourInvocationKey key{};
            uint64_t sequence{};
        };
        std::vector<PendingAttach> attaching;
        for(const auto [raw, set] : registry.view<BehaviourSet>().each())
        {
            for(auto& entry : set.entries)
            {
                entry.attachedInCurrentPhase = false;
                if(entry.pendingAttach && !entry.failed && !entry.pendingRemove)
                {
                    attaching.push_back(PendingAttach{
                        {FromEntt(raw), entry.instance.get(), entry.generation},
                        entry.attachSequence});
                }
            }
        }
        std::sort(
            attaching.begin(),
            attaching.end(),
            [](const PendingAttach& lhs, const PendingAttach& rhs)
            {
                return lhs.sequence < rhs.sequence;
            });
        for(const auto pending : attaching)
        {
            const auto key = pending.key;
            auto* entry = ResolveEntry(world, key.entity, key.instance, key.generation);
            if(entry == nullptr)
            {
                continue;
            }
            entry->pendingAttach = false;
            entry->attachStarted = true;
            entry->attachedInCurrentPhase = true;
            Behaviour* instance = entry->instance.get();
            InvokeNoexcept(
                key,
                BehaviourCallback::Attach,
                [instance] { instance->OnAttach(); });
        }
        SettlePendingEnableStates(world);
    }

    void GameplayState::FinalizePendingTransitions(EcsView& world)
    {
        SettlePendingEnableStates(world);
        ProcessPendingRemovals(world);
        m_Invocations.Compact(
            [&](const BehaviourInvocation& invocation)
            {
                const auto* entry = ResolveEntry(
                    world,
                    invocation.entity,
                    invocation.instance,
                    invocation.generation);
                return entry != nullptr &&
                    !entry->pendingRemove &&
                    !entry->failed;
            });
    }

    void GameplayState::OnEntityDestroying(EcsView& world, EntityId entity)
    {
        auto& registry = const_cast<entt::registry&>(world.Registry());
        auto* set = registry.try_get<BehaviourSet>(ToEntt(entity));
        if(set == nullptr)
        {
            return;
        }
        for(auto& entry : set->entries)
        {
            entry.pendingRemove = true;
        }
        ProcessPendingRemovals(world);
    }

    void GameplayState::Shutdown(EcsView& world)
    {
        auto& registry = const_cast<entt::registry&>(world.Registry());
        for(const auto raw : registry.view<BehaviourSet>())
        {
            auto& set = registry.get<BehaviourSet>(raw);
            for(auto& entry : set.entries)
            {
                entry.pendingRemove = true;
            }
        }
        ProcessPendingRemovals(world);
        m_Invocations.Clear();
        m_Types.Clear();
        m_LiveByOwner.clear();
        m_LiveByType.clear();
        m_UnloadingOwners.clear();
    }

    void GameplayState::MarkBehaviourFailed(
        BehaviourInvocationKey key,
        BehaviourCallback callback,
        std::string_view message) noexcept
    {
        try
        {
            if(key.instance == nullptr)
            {
                return;
            }
            WorldState* state = GetWorldTable().Resolve(key.instance->m_World);
            if(state == nullptr)
            {
                return;
            }
            EcsView world{key.instance->m_World};
            auto* entry = ResolveEntry(world, key.entity, key.instance, key.generation);
            if(entry == nullptr)
            {
                return;
            }
            // 先使调用项失效并安排移除，再报告错误；日志失败不会污染清理状态。
            entry->failed = true;
            entry->pendingRemove = true;
            ReportFailure(*entry, key.entity, callback, message);
        }
        catch(...)
        {
        }
    }

    void GameplayState::ReportFailure(
        const BehaviourSet::Entry& entry,
        EntityId entity,
        BehaviourCallback callback,
        std::string_view message) noexcept
    {
        try
        {
            if(!m_FailureSink)
            {
                return;
            }
            const auto* descriptor = m_Types.Find(entry.type);
            BehaviourFailure failure{
                entry.instance != nullptr ? entry.instance->m_World : WorldHandle{},
                entity,
                entry.generation,
                descriptor != nullptr ? descriptor->ownerModuleId : std::string{},
                entry.type.name,
                callback,
                std::string{message}};
            // 接收器属于外部日志入口，额外捕获一次，禁止日志异常逃回 World 清理。
            try
            {
                m_FailureSink(failure);
            }
            catch(...)
            {
            }
        }
        catch(...)
        {
        }
    }

    void GameplayState::InvokePhase(
        EcsView& world,
        BehaviourInvocationKey key,
        UpdatePhase phase,
        float deltaTime) noexcept
    {
        auto* entry = ResolveEntry(world, key.entity, key.instance, key.generation);
        if(entry == nullptr ||
            entry->failed ||
            entry->pendingRemove ||
            !entry->disableRequired ||
            !entry->instance->m_Enabled ||
            entry->enabledAtPhase == m_PhaseIndex)
        {
            return;
        }
        const auto* lifecycle =
            world.Registry().try_get<EntityLifecycleState>(ToEntt(key.entity));
        if(lifecycle == nullptr ||
            lifecycle->pendingDestroy ||
            !lifecycle->activeInHierarchy)
        {
            return;
        }

        Behaviour* instance = entry->instance.get();
        if(!entry->started)
        {
            entry->started = true;
            InvokeNoexcept(
                key,
                BehaviourCallback::Start,
                [instance] { instance->OnStart(); });
            entry = ResolveEntry(world, key.entity, key.instance, key.generation);
            if(entry == nullptr || entry->failed || entry->pendingRemove)
            {
                return;
            }
        }

        switch(phase)
        {
        case UpdatePhase::FixedUpdate:
            InvokeNoexcept(key, BehaviourCallback::FixedUpdate, [&] { instance->OnFixedUpdate(deltaTime); });
            break;
        case UpdatePhase::Update:
            InvokeNoexcept(key, BehaviourCallback::Update, [&] { instance->OnUpdate(deltaTime); });
            break;
        case UpdatePhase::LateUpdate:
            InvokeNoexcept(key, BehaviourCallback::LateUpdate, [&] { instance->OnLateUpdate(deltaTime); });
            break;
        }
    }

    BehaviourSet::Entry* GameplayState::ResolveEntry(
        EcsView& world,
        EntityId entity,
        Behaviour* instance,
        uint64_t generation) noexcept
    {
        auto& registry = const_cast<entt::registry&>(world.Registry());
        const auto raw = ToEntt(entity);
        if(!registry.valid(raw))
        {
            return nullptr;
        }
        auto* set = registry.try_get<BehaviourSet>(raw);
        if(set == nullptr)
        {
            return nullptr;
        }
        for(auto& entry : set->entries)
        {
            if(entry.instance.get() == instance &&
                entry.generation == generation)
            {
                return &entry;
            }
        }
        return nullptr;
    }

    EntityId GameplayState::FindEntityFor(const Behaviour* instance) const noexcept
    {
        if(instance == nullptr || !instance->m_World.IsValid())
        {
            return {};
        }
        WorldState* state = GetWorldTable().Resolve(instance->m_World);
        if(state == nullptr)
        {
            return {};
        }
        auto& registry = state->GetEcsState().Registry();
        for(const auto [raw, set] : registry.view<BehaviourSet>().each())
        {
            for(const auto& entry : set.entries)
            {
                if(entry.instance.get() == instance)
                {
                    return FromEntt(raw);
                }
            }
        }
        return {};
    }

    void BehaviourSystem::RunPhase(
        EcsView& world,
        UpdatePhase phase,
        float deltaTime,
        const BehaviourInvocationList& invocations)
    {
        if(m_Owner == nullptr)
        {
            return;
        }
        for(const auto& invocation : invocations.Current())
        {
            m_Owner->InvokePhase(
                world,
                {invocation.entity, invocation.instance, invocation.generation},
                phase,
                deltaTime);
        }
    }

    void BehaviourSystem::FinalizePendingTransitions(EcsView& world)
    {
        if(m_Owner != nullptr)
        {
            m_Owner->FinalizePendingTransitions(world);
        }
    }

    namespace Detail
    {
        bool AddBehaviourByName(
            WorldHandle world,
            EntityId entity,
            std::string_view stableTypeName)
        {
            WorldState* state = GetWorldTable().Resolve(world);
            return state != nullptr &&
                state->AddBehaviourByName(entity, stableTypeName);
        }

        bool IsBehaviourRegistered(
            WorldHandle world,
            std::string_view stableTypeName) noexcept
        {
            WorldState* state = GetWorldTable().Resolve(world);
            return state != nullptr &&
                state->IsBehaviourRegistered(stableTypeName);
        }

        std::vector<BehaviourInfo> GetBehaviours(
            WorldHandle world,
            EntityId entity)
        {
            WorldState* state = GetWorldTable().Resolve(world);
            return state != nullptr
                ? state->GetBehaviours(entity)
                : std::vector<BehaviourInfo>{};
        }

        bool SetBehaviourEnabled(
            WorldHandle world,
            EntityId entity,
            std::string_view stableTypeName,
            bool enabled)
        {
            WorldState* state = GetWorldTable().Resolve(world);
            return state != nullptr &&
                state->SetBehaviourEnabled(
                    entity,
                    stableTypeName,
                    enabled);
        }
    }
}
