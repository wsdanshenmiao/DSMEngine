#pragma once

#include "Asset/GaussianScene.h"

#include "Runtime/Math/MathCommon.h"

#include <array>
#include <cstdint>

namespace DSM::GaussianSplatting {

    struct GaussianCamera
    {
        Math::Matrix4 view{};
        Math::Vector3 position{};
        float fovY = 1.0f;
        float aspect = 1.0f;
        float nearZ = 0.1f;
        float farZ = 1000.0f;
        uint32_t width = 1;
        uint32_t height = 1;
    };

    struct GaussianProjectedCpu
    {
        bool visible = false;
        float centerX = 0.0f;
        float centerY = 0.0f;
        float depth = 0.0f;
        std::array<float, 3> conic{};
        float minX = 0.0f;
        float minY = 0.0f;
        float maxX = 0.0f;
        float maxY = 0.0f;
        float radius = 0.0f;
        uint32_t depthBucket = 0;
        std::array<float, 3> color{};
        float opacity = 0.0f;
        uint32_t minTileX = 0;
        uint32_t minTileY = 0;
        uint32_t maxTileX = 0;
        uint32_t maxTileY = 0;
    };

    inline constexpr uint32_t c_GaussianTileSize = 16;
    inline constexpr uint32_t c_GaussianDepthBits = 14;
    inline constexpr uint32_t c_GaussianDepthBuckets = 1u << c_GaussianDepthBits;

    [[nodiscard]] GaussianCamera MakeGaussianCamera(
        const Math::Matrix4& view,
        Math::Vector3 position,
        float fovY,
        float aspect,
        float nearZ,
        float farZ,
        uint32_t width,
        uint32_t height);

    [[nodiscard]] std::array<float, 3> EvaluateGaussianSh(
        const GaussianShGpu& sh,
        uint32_t shDegree,
        Math::Vector3 direction);

    [[nodiscard]] GaussianProjectedCpu ProjectGaussianCpu(
        const GaussianCpu& gaussian,
        const GaussianCamera& camera,
        uint32_t shDegree,
        float lowPass = 0.3f,
        float minimumRadius = 0.0f,
        float maximumRadius = 4096.0f);

}
