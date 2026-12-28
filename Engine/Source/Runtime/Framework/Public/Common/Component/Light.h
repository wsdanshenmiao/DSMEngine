#pragma once

#include <cstdint>
#include <string_view>
#include "MathCommon.h"
#include "Component/ComponentTraits.h"

namespace DSM
{
    enum class LightKind : uint8_t
    {
        Directional,
        Point,
        Spot
    };

    struct LightData
    {
        LightKind kind{LightKind::Directional};
        Math::Vector4 color{};
        Math::Vector3 direction{};
        Math::Vector3 position{};
        float range{};
        float innerAngle{};
        float outerAngle{};
    };

    template <>
    struct ComponentTraits<LightData>
    {
        static constexpr std::string_view stableName{"DSM.Light"};
        static constexpr GameObjectComponentPolicy gameObject{};
    };
}
