#pragma once

#include <vector>
#include "FrameworkTypes.h"

namespace DSM
{
    struct Hierarchy
    {
        EntityId parent{};
        std::vector<EntityId> children{};
    };
}
