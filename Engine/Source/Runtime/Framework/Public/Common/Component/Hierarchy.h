#pragma once

#include <vector>
#include "FrameworkTypes.h"
#include "Component/ComponentTraits.h"

namespace DSM
{
    struct Hierarchy
    {
        EntityId parent{};
        std::vector<EntityId> children{};
    };

    template <>
    struct ComponentTraits<Hierarchy>
    {
        static constexpr std::string_view stableName{"DSM.Hierarchy"};
        static constexpr GameObjectComponentPolicy gameObject{true, false, false};
    };
}
