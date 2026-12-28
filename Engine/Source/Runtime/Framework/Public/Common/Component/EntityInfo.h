#pragma once

#include <string>
#include "Component/ComponentTraits.h"

namespace DSM
{
    struct EntityInfo
    {
        std::string name{"GameObject"};
        std::string tag{"Untagged"};
        bool enabled{true};
    };

    template <>
    struct ComponentTraits<EntityInfo>
    {
        static constexpr std::string_view stableName{"DSM.EntityInfo"};
        static constexpr GameObjectComponentPolicy gameObject{true, false, false};
    };
}
