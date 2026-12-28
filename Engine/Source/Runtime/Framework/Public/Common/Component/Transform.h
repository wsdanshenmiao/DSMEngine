#pragma once

#include <cstdint>
#include "MathCommon.h"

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
}
