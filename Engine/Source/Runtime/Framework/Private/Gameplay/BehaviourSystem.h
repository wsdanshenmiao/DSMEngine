#pragma once

#include "BehaviourInvocation.h"
#include "BehaviourRegistry.h"
#include "EcsView.h"

namespace DSM
{
    class GameplayState;

    class BehaviourSystem
    {
    public:
        BehaviourSystem(const BehaviourRegistry& types, GameplayState* owner = nullptr) noexcept
            : m_Types(types), m_Owner(owner) {}

        void RunPhase(
            EcsView& world,
            UpdatePhase phase,
            float deltaTime,
            const BehaviourInvocationList& invocations);
        void FinalizePendingTransitions(EcsView& world);

    private:
        const BehaviourRegistry& m_Types;
        GameplayState* m_Owner{};
    };
}
