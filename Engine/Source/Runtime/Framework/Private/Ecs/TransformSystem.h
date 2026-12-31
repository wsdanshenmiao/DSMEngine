#pragma once

#include <entt/entt.hpp>

namespace DSM {

class TransformSystem
{
public:
    void UpdateWorldTransforms(entt::registry& registry);
};

} // namespace DSM
