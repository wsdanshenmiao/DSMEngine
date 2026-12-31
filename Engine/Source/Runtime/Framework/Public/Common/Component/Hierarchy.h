#pragma once

#include <vector>
#include "FrameworkTypes.h"
#include "Component/ComponentTraits.h"

namespace DSM {

// 用于表示 GameObject 的父子层级关系
struct Hierarchy
{
    EntityId parent{};
    std::vector<EntityId> children{};
};

template <>
struct ComponentTraits<Hierarchy>
{
    static constexpr GameObjectComponentPolicy gameObject{true, false, false};
};

} // namespace DSM
