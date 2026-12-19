#pragma once

#include "Runtime/Math/MathCommon.h"

#include <array>
#include <cstdint>

namespace DSM::GaussianSplatting {

    inline constexpr uint32_t c_MaxShCoefficients = 16;
    inline constexpr uint32_t c_MaxShBlocks = 16;

    struct alignas(16) UInt4
    {
        uint32_t x = 0;
        uint32_t y = 0;
        uint32_t z = 0;
        uint32_t w = 0;
    };

    // center.xyz，rotation 为 x/y/z/w，scaleOpacity 为激活后的线性尺度和峰值不透明度。
    struct alignas(16) GaussianBaseGpu
    {
        Math::Vector4 center{};
        Math::Vector4 rotation{};
        Math::Vector4 scaleOpacity{};
    };

    // 每个 float4 保存一个 SH 系数的 RGB，最多 16 阶系数。
    struct alignas(16) GaussianShGpu
    {
        std::array<Math::Vector4, c_MaxShBlocks> coefficients{};
    };

    struct alignas(16) GaussianProjectedGpu
    {
        // center.xy、depth、conic.x
        Math::Vector4 centerDepthConicA{};
        // conic.y、conic.z、bounds.minX、bounds.minY
        Math::Vector4 conicBConicCBoundsMin{};
        // bounds.maxX、bounds.maxY、radius、depthBucket
        Math::Vector4 boundsMaxRadiusDepth{};
        // color.rgb、峰值不透明度
        Math::Vector4 colorOpacity{};
        // minTileX、minTileY、maxTileX、maxTileY
        UInt4 tileBounds{};
        // visible、tileCount、保留、保留
        UInt4 stats{};
    };

    struct alignas(16) GaussianSortEntry
    {
        uint32_t keyLow = 0xffffffffu;
        uint32_t keyHigh = 0xffffffffu;
        uint32_t value = 0xffffffffu;
        uint32_t reserved = 0xffffffffu;
    };

    struct alignas(16) GaussianStatsGpu
    {
        uint32_t totalHits = 0;
        uint32_t overflowHits = 0;
        uint32_t maxTileCount = 0;
        uint32_t activeGaussians = 0;
    };

    struct alignas(16) GaussianFrameConstants
    {
        Math::Matrix4 view{};
        Math::Vector4 viewport{};
        Math::Vector4 cameraPositionNear{};
        Math::Vector4 projection{};
        Math::Vector4 radius{};
        UInt4 grid{};
        UInt4 control{};
        Math::Vector4 background{};
    };

    struct alignas(16) GaussianSortConstants
    {
        uint32_t shift = 0;
        uint32_t entryCount = 0;
        uint32_t groupCount = 0;
        uint32_t reserved = 0;
    };

    static_assert(sizeof(GaussianBaseGpu) == 48);
    static_assert(sizeof(GaussianShGpu) == c_MaxShBlocks * 16);
    static_assert(sizeof(GaussianProjectedGpu) == 96);
    static_assert(sizeof(GaussianSortEntry) == 16);
    static_assert(sizeof(GaussianStatsGpu) == 16);
    static_assert(sizeof(GaussianFrameConstants) == 176);
    static_assert(sizeof(GaussianSortConstants) == 16);

}
