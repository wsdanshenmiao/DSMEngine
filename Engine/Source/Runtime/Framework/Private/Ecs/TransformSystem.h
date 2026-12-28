#pragma once

#include <entt/entt.hpp>
#include <cstdint>

namespace DSM
{
    class TransformSystem
    {
    public:
        void UpdateWorldTransforms(entt::registry& registry, uint64_t structureVersion);
    };
}
