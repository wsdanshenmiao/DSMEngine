#pragma once

#include "ComponentAccess.h"
#include "World.h"

#include <cstdint>
#include <string_view>

namespace DSM::PbrValidation
{
    // 完全定义在项目模块中的普通 ECS 组件；Framework 不包含它的头文件或类型。
    struct DlssValidationMotionData
    {
        float motionSpeed{1.0f};
        uint32_t fixtureId{};
    };

    bool RegisterValidationComponent(World world);
    bool ValidateValidationComponent(World world);
}

namespace DSM
{
    template <>
    struct ComponentTraits<PbrValidation::DlssValidationMotionData>
    {
        static constexpr std::string_view stableName{"PBR.DlssValidation.Motion"};
        static constexpr GameObjectComponentPolicy gameObject{ true, true, true };
    };
}
