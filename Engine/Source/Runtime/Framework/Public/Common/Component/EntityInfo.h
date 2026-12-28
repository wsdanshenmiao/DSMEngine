#pragma once

#include <string>

namespace DSM
{
    struct EntityInfo
    {
        std::string name{"GameObject"};
        std::string tag{"Untagged"};
        bool enabled{true};
    };
}
