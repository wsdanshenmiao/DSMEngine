#pragma once

#include <entt/entt.hpp>
#include <vector>

namespace DSM
{
    class HierarchySystem
    {
    public:
        bool SetParent(entt::registry& registry, entt::entity child, entt::entity parent);
        void Detach(entt::registry& registry, entt::entity child);
        std::vector<entt::entity> CollectDestroyOrder(
            const entt::registry& registry,
            entt::entity root) const;
        bool WouldCreateCycle(
            const entt::registry& registry,
            entt::entity child,
            entt::entity parent) const noexcept;
    };
}
