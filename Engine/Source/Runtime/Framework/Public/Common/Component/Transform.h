#pragma once

#include <cstdint>
#include "MathCommon.h"
#include "Component/ComponentTraits.h"

namespace DSM
{
    struct LocalTransformData
    {
        Math::Vector3 position{};
        Math::Quaternion rotation{};
        Math::Vector3 scale{1.0f, 1.0f, 1.0f};
    };

    struct WorldTransformData
    {
        Math::Matrix4 matrix{Math::Matrix4::Identity};
        uint64_t sourceRevision{};
    };

    template <>
    struct ComponentTraits<LocalTransformData>
    {
        static constexpr std::string_view stableName{"DSM.Transform.Local"};
        static constexpr GameObjectComponentPolicy gameObject{true, true, false};
    };

    template <>
    struct ComponentTraits<WorldTransformData>
    {
        static constexpr std::string_view stableName{"DSM.Transform.World"};
        static constexpr GameObjectComponentPolicy gameObject{true, false, false};
    };
}
