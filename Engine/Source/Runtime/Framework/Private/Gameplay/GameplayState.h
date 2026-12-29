#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <unordered_set>
#include "BehaviourInvocation.h"
#include "BehaviourRegistry.h"
#include "BehaviourSystem.h"
#include "Diagnostics.h"
#include "EcsView.h"

namespace DSM
{
    class EcsState;

    class GameplayState final
    {
    public:
        explicit GameplayState(BehaviourFailureSink failureSink = {});

        BehaviourRegistrationResult RegisterBehaviour(
            std::type_index runtimeType,
            std::function<std::unique_ptr<Behaviour>()> factory,
            std::string_view stableTypeName,
            BehaviourRegistrationOptions options);
        BehaviourRegistrationResult UnregisterBehaviour(
            std::string_view stableTypeName,
            std::string_view ownerModuleId);
        bool AddBehaviour(EcsView& world, EntityId entity, std::type_index runtimeType);
        bool AddBehaviourByName(
            EcsView& world,
            EntityId entity,
            std::string_view stableTypeName);
        bool IsBehaviourRegistered(std::string_view stableTypeName) const noexcept;
        Behaviour* TryGetBehaviour(
            EcsView& world,
            EntityId entity,
            std::type_index runtimeType) noexcept;
        std::vector<BehaviourInfo> GetBehaviours(
            EcsView& world,
            EntityId entity) const;
        bool SetBehaviourEnabled(
            EcsView& world,
            EntityId entity,
            std::string_view stableTypeName,
            bool enabled);
        bool RemoveBehaviour(EcsView& world, EntityId entity, std::type_index runtimeType);
        bool SetBehaviourEnabled(EcsView& world, Behaviour* instance, bool enabled);
        bool QueryBehaviourActiveAndEnabled(EcsView& world, const Behaviour* instance) const noexcept;
        void* TryGetBehaviourComponent(
            EcsView& world,
            Behaviour* instance,
            std::type_index type) noexcept;

        void RequestModuleUnload(EcsView& world, std::string_view ownerModuleId);
        bool CompletePendingModuleUnloads(EcsView& world);
        void SettlePendingEnableStates(EcsView& world);
        bool ProcessPendingRemovals(EcsView& world);
        void RunPhase(EcsView& world, UpdatePhase phase, float deltaTime);
        void PreparePhase(EcsView& world);
        void FinalizePendingTransitions(EcsView& world);
        void OnEntityDestroying(EcsView& world, EntityId entity);
        void Shutdown(EcsView& world);

    private:
        friend class BehaviourSystem;

        BehaviourSet::Entry* ResolveEntry(
            EcsView& world,
            EntityId entity,
            Behaviour* instance,
            uint64_t generation) noexcept;
        EntityId FindEntityFor(const Behaviour* instance) const noexcept;

        template <typename Invoke>
        void InvokeNoexcept(
            BehaviourInvocationKey key,
            BehaviourCallback callback,
            Invoke&& invoke) noexcept
        {
            try
            {
                std::forward<Invoke>(invoke)();
            }
            catch(const std::exception& exception)
            {
                MarkBehaviourFailed(key, callback, exception.what());
            }
            catch(...)
            {
                MarkBehaviourFailed(key, callback, "未知异常");
            }
        }

        void MarkBehaviourFailed(
            BehaviourInvocationKey key,
            BehaviourCallback callback,
            std::string_view message) noexcept;
        void ReportFailure(
            const BehaviourSet::Entry& entry,
            EntityId entity,
            BehaviourCallback callback,
            std::string_view message) noexcept;
        void InvokePhase(
            EcsView& world,
            BehaviourInvocationKey key,
            UpdatePhase phase,
            float deltaTime) noexcept;

        BehaviourRegistry m_Types{};
        BehaviourSystem m_System;
        std::unordered_map<std::string, uint32_t> m_LiveByOwner{};
        std::unordered_map<uint64_t, uint32_t> m_LiveByType{};
        std::unordered_set<std::string> m_UnloadingOwners{};
        BehaviourInvocationList m_Invocations{};
        BehaviourFailureSink m_FailureSink{};
        uint64_t m_NextAttachSequence{1};
        uint64_t m_NextGeneration{1};
        uint64_t m_NextRegistrationSequence{1};
        uint64_t m_PhaseIndex{};
        bool m_PhaseActive{};
    };
}
