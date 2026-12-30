#pragma once

#include <cstdint>
#include <string_view>

namespace DSM::RenderLabValidation {
// 完全定义在项目模块中的普通 ECS 组件；Framework 不包含它的头文件或类型。
struct DlssValidationMotionData
{
    float motionSpeed{1.0f};
    uint32_t fixtureId{};
};

} // namespace DSM::RenderLabValidation
