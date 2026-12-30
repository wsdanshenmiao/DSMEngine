#pragma once

#include <string_view>
#include "FrameworkTypes.h"

namespace DSM
{
    struct GameObjectComponentPolicy
    {
        bool readable{true};
        bool writable{true};
        bool allowAddRemove{true};
    };

    template <typename T>
    struct ComponentTraits
    {
        static constexpr GameObjectComponentPolicy gameObject{};
    };

    inline uint64_t HashComponentTypeName(
        std::string_view ownerModuleId,
        std::string_view localName) noexcept
    {
        uint64_t hash = 14695981039346656037ull;
        const auto append = [&](std::string_view text)
        {
            for(const unsigned char c : text)
            {
                hash ^= c;
                hash *= 1099511628211ull;
            }
            hash ^= 0xffu;
            hash *= 1099511628211ull;
        };
        append(ownerModuleId);
        append(localName);
        return hash != 0 ? hash : 1;
    }

    inline ComponentTypeId MakeComponentTypeId(
        std::string_view ownerModuleId,
        std::string_view localName) noexcept
    {
        return ComponentTypeId{HashComponentTypeName(ownerModuleId, localName)};
    }
}
