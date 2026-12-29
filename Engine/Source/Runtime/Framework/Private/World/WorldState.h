#pragma once

#include <cstddef>
#include <cassert>
#include <memory>
#include <string_view>
#include <typeindex>
#include "Diagnostics.h"
#include "EcsView.h"
#include "Gameplay/GameplayState.h"
#include "Ecs/EcsState.h"
#include "PendingDestroyQueue.h"
#include "World.h"

namespace DSM
{
    class FlagScope
    {
    public:
        explicit FlagScope(bool& flag) noexcept : m_Flag(flag)
        {
            assert(!m_Flag);
            m_Flag = true;
        }

        ~FlagScope() noexcept
        {
            m_Flag = false;
        }

        FlagScope(const FlagScope&) = delete;
        FlagScope& operator=(const FlagScope&) = delete;

    private:
        bool& m_Flag;
    };

    class WorldState final
    {
    public:
        explicit WorldState(BehaviourFailureSink failureSink = {});
        ~WorldState();

        void SetWorldHandle(WorldHandle handle) noexcept { m_Handle = handle; }
        WorldHandle GetWorldHandle() const noexcept { return m_Handle; }
        bool IsShutdown() const noexcept { return m_Shutdown; }
        bool CanRegisterTypes() const noexcept;
        EcsView GetEcsView() noexcept { return EcsView(m_Handle); }

        EntityId CreateEntity(std::string_view name);
        void QueueDestroy(EntityId entity);
        bool IsEntityValid(EntityId entity) const noexcept;
        size_t GetEntityCount() const noexcept;
        size_t GetPendingDestroyCount() const noexcept;
        std::vector<EntityId> GetRootEntities() const;

        bool SetEntityEnabled(EntityId entity, bool enabled);
        bool SetParent(EntityId child, EntityId parent);
        bool IsEntityEnabled(EntityId entity) const noexcept;
        bool IsEntityActiveInHierarchy(EntityId entity) const noexcept;

        BehaviourRegistrationResult RegisterBehaviour(
            std::type_index runtimeType,
            std::function<std::unique_ptr<Behaviour>()> factory,
            std::string_view stableTypeName,
            BehaviourRegistrationOptions options);
        BehaviourRegistrationResult UnregisterBehaviour(
            std::string_view stableTypeName,
            std::string_view ownerModuleId);
        bool AddBehaviour(EntityId entity, std::type_index runtimeType);
        bool AddBehaviourByName(
            EntityId entity,
            std::string_view stableTypeName);
        bool IsBehaviourRegistered(std::string_view stableTypeName) const noexcept;
        Behaviour* TryGetBehaviour(EntityId entity, std::type_index runtimeType) noexcept;
        std::vector<BehaviourInfo> GetBehaviours(EntityId entity) const;
        bool SetBehaviourEnabled(
            EntityId entity,
            std::string_view stableTypeName,
            bool enabled);
        bool RemoveBehaviour(EntityId entity, std::type_index runtimeType);
        bool SetBehaviourEnabled(Behaviour* instance, bool enabled);
        bool QueryBehaviourActiveAndEnabled(const Behaviour* instance) const noexcept;
        void* TryGetBehaviourComponent(
            Behaviour* instance,
            std::type_index type) noexcept;
        bool RegisterDataSystem(SystemDescriptor descriptor);
        bool RegisterStructuralSystem(StructuralSystemDescriptor descriptor);

        ModuleUnloadResult UnloadModule(std::string_view ownerModuleId);
        void RunPhase(UpdatePhase phase, float deltaTime);
        void ProcessPendingCleanup();
        void Shutdown();

        EcsState& GetEcsState() noexcept { return m_Ecs; }
        GameplayState& GetGameplayState() noexcept { return m_Gameplay; }
        const GameplayState& GetGameplayState() const noexcept { return m_Gameplay; }

    private:
        WorldHandle m_Handle{};
        EcsState m_Ecs{};
        GameplayState m_Gameplay;
        PendingDestroyQueue m_PendingDestroy{};
        bool m_Running{};
        bool m_InCleanup{};
        bool m_Shutdown{};
    };
}
