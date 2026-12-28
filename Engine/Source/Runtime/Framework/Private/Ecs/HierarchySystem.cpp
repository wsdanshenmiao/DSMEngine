#include "HierarchySystem.h"
#include "Component/Hierarchy.h"
#include "EntityLifecycle.h"
#include <algorithm>

namespace DSM
{
    bool HierarchySystem::SetParent(
        entt::registry& registry,
        entt::entity child,
        entt::entity parent)
    {
        if(!registry.valid(child))
        {
            return false;
        }
        auto* childHierarchy = registry.try_get<Hierarchy>(child);
        if(childHierarchy == nullptr)
        {
            return false;
        }

        const auto oldParent = childHierarchy->parent;
        if(oldParent.IsValid())
        {
            if(auto* old = registry.try_get<Hierarchy>(ToEntt(oldParent)))
            {
                std::erase(old->children, FromEntt(child));
            }
        }

        if(parent == entt::null)
        {
            childHierarchy->parent = {};
            return true;
        }

        if(!registry.valid(parent) ||
            registry.all_of<EntityLifecycleState>(parent) &&
                registry.get<EntityLifecycleState>(parent).pendingDestroy)
        {
            return false;
        }

        auto* parentHierarchy = registry.try_get<Hierarchy>(parent);
        if(parentHierarchy == nullptr || WouldCreateCycle(registry, child, parent))
        {
            if(oldParent.IsValid())
            {
                if(auto* old = registry.try_get<Hierarchy>(ToEntt(oldParent)))
                {
                    old->children.push_back(FromEntt(child));
                }
            }
            return false;
        }

        childHierarchy->parent = FromEntt(parent);
        if(std::find(
               parentHierarchy->children.begin(),
               parentHierarchy->children.end(),
               FromEntt(child)) == parentHierarchy->children.end())
        {
            parentHierarchy->children.push_back(FromEntt(child));
        }
        return true;
    }

    void HierarchySystem::Detach(entt::registry& registry, entt::entity child)
    {
        SetParent(registry, child, entt::null);
    }

    std::vector<entt::entity> HierarchySystem::CollectDestroyOrder(
        const entt::registry& registry,
        entt::entity root) const
    {
        std::vector<entt::entity> result;
        if(!registry.valid(root))
        {
            return result;
        }

        const auto* hierarchy = registry.try_get<Hierarchy>(root);
        if(hierarchy != nullptr)
        {
            for(const EntityId childId : hierarchy->children)
            {
                const auto child = ToEntt(childId);
                if(registry.valid(child))
                {
                    result.push_back(child);
                    auto descendants = CollectDestroyOrder(registry, child);
                    result.insert(result.end(), descendants.begin(), descendants.end());
                }
            }
        }
        result.push_back(root);
        return result;
    }

    bool HierarchySystem::WouldCreateCycle(
        const entt::registry& registry,
        entt::entity child,
        entt::entity parent) const noexcept
    {
        auto current = parent;
        size_t guard = 0;
        while(current != entt::null && registry.valid(current) && guard++ < 65536)
        {
            if(current == child)
            {
                return true;
            }
            const auto* hierarchy = registry.try_get<Hierarchy>(current);
            if(hierarchy == nullptr || !hierarchy->parent.IsValid())
            {
                break;
            }
            current = ToEntt(hierarchy->parent);
        }
        return false;
    }
}
