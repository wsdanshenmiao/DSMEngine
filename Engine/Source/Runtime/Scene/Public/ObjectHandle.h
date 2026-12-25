#pragma once

#include <cstdint>

namespace DSM
{
    struct SceneHandle
    {
        uint64_t value = 0;

        constexpr bool IsValid() const noexcept { return value != 0; }
        constexpr bool operator==(const SceneHandle&) const noexcept = default;
    };

    struct ObjectHandle
    {
        uint64_t value = 0;

        constexpr bool IsValid() const noexcept { return value != 0; }
        constexpr bool operator==(const ObjectHandle&) const noexcept = default;
    };
}
