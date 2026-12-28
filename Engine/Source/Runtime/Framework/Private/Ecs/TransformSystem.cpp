#include "TransformSystem.h"
#include "Component/Hierarchy.h"
#include "Component/Transform.h"
#include "EntityLifecycle.h"
#include <unordered_set>

namespace DSM
{
    namespace
    {
        void UpdateEntity(
            entt::registry& registry,
            entt::entity entity,
            const Math::Matrix4& parentWorld,
            bool hasParent,
            uint64_t revision)
        {
            const auto* local = registry.try_get<LocalTransformData>(entity);
            auto* world = registry.try_get<WorldTransformData>(entity);
            if(local == nullptr || world == nullptr)
            {
                return;
            }
            const Math::Matrix4 localMatrix =
                Math::GetLocalMatrix(local->position, local->scale, local->rotation);
            world->matrix = hasParent ? localMatrix * parentWorld : localMatrix;
            world->sourceRevision = revision;

            if(const auto* hierarchy = registry.try_get<Hierarchy>(entity))
            {
                for(const EntityId childId : hierarchy->children)
                {
                    const auto child = ToEntt(childId);
                    if(registry.valid(child) &&
                        (!registry.all_of<EntityLifecycleState>(child) ||
                            !registry.get<EntityLifecycleState>(child).pendingDestroy))
                    {
                        UpdateEntity(registry, child, world->matrix, true, revision);
                    }
                }
            }
        }
    }

    void TransformSystem::UpdateWorldTransforms(
        entt::registry& registry,
        uint64_t structureVersion)
    {
        // 从根向叶写入，子节点直接复用父节点本次已更新的矩阵。
        std::vector<entt::entity> roots;
        for(const auto [entity, hierarchy] : registry.view<Hierarchy>().each())
        {
            if(!hierarchy.parent.IsValid())
            {
                roots.push_back(entity);
            }
        }
        for(const auto root : roots)
        {
            UpdateEntity(registry, root, Math::Matrix4::Identity, false, structureVersion);
        }
    }
}
