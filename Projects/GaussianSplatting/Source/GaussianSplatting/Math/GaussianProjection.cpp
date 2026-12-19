#include "Math/GaussianProjection.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace DSM::GaussianSplatting {
namespace {

    using Mat3 = std::array<float, 9>;

    Mat3 Multiply(const Mat3& left, const Mat3& right)
    {
        Mat3 result{};
        for (size_t row = 0; row < 3; ++row) {
            for (size_t column = 0; column < 3; ++column) {
                for (size_t inner = 0; inner < 3; ++inner) {
                    result[row * 3 + column] +=
                        left[row * 3 + inner] * right[inner * 3 + column];
                }
            }
        }
        return result;
    }

    Mat3 Transpose(const Mat3& value)
    {
        Mat3 result{};
        for (size_t row = 0; row < 3; ++row) {
            for (size_t column = 0; column < 3; ++column) {
                result[row * 3 + column] = value[column * 3 + row];
            }
        }
        return result;
    }

    Mat3 QuaternionToRotation(const Math::Vector4& rotation)
    {
        const float x = float(rotation.Get(0));
        const float y = float(rotation.Get(1));
        const float z = float(rotation.Get(2));
        const float w = float(rotation.Get(3));
        const float xx = x * x;
        const float yy = y * y;
        const float zz = z * z;
        const float xy = x * y;
        const float xz = x * z;
        const float yz = y * z;
        const float wx = w * x;
        const float wy = w * y;
        const float wz = w * z;
        return {
            1.0f - 2.0f * (yy + zz), 2.0f * (xy - wz), 2.0f * (xz + wy),
            2.0f * (xy + wz), 1.0f - 2.0f * (xx + zz), 2.0f * (yz - wx),
            2.0f * (xz - wy), 2.0f * (yz + wx), 1.0f - 2.0f * (xx + yy)};
    }

    float ShC0()
    {
        return 0.28209479177387814f;
    }

    float ShC1()
    {
        return 0.4886025119029199f;
    }

    const std::array<float, 5>& ShC2()
    {
        static const std::array<float, 5> constants = {
            1.0925484305920792f,
            -1.0925484305920792f,
            0.31539156525252005f,
            -1.0925484305920792f,
            0.5462742152960396f};
        return constants;
    }

    const std::array<float, 7>& ShC3()
    {
        static const std::array<float, 7> constants = {
            -0.5900435899266435f,
            2.890611442640554f,
            -0.4570457994644658f,
            0.3731763325901154f,
            -0.4570457994644658f,
            1.445305721320277f,
            -0.5900435899266435f};
        return constants;
    }

}

    GaussianCamera MakeGaussianCamera(
        const Math::Matrix4& view,
        Math::Vector3 position,
        float fovY,
        float aspect,
        float nearZ,
        float farZ,
        uint32_t width,
        uint32_t height)
    {
        GaussianCamera camera{};
        camera.view = view;
        camera.position = position;
        camera.fovY = fovY;
        camera.aspect = aspect;
        camera.nearZ = nearZ;
        camera.farZ = farZ;
        camera.width = std::max(width, 1u);
        camera.height = std::max(height, 1u);
        return camera;
    }

    std::array<float, 3> EvaluateGaussianSh(
        const GaussianShGpu& sh,
        uint32_t shDegree,
        Math::Vector3 direction)
    {
        const float x = float(direction.Get(0));
        const float y = float(direction.Get(1));
        const float z = float(direction.Get(2));
        std::array<float, 3> result{};
        for (size_t channel = 0; channel < 3; ++channel) {
            result[channel] = ShC0() *
                float(sh.coefficients[0].Get(channel));
        }

        if (shDegree > 0) {
            for (size_t channel = 0; channel < 3; ++channel) {
                result[channel] +=
                    -ShC1() * y * float(sh.coefficients[1].Get(channel)) +
                    ShC1() * z * float(sh.coefficients[2].Get(channel)) -
                    ShC1() * x * float(sh.coefficients[3].Get(channel));
            }
        }

        if (shDegree > 1) {
            const float xx = x * x;
            const float yy = y * y;
            const float zz = z * z;
            const float xy = x * y;
            const float yz = y * z;
            const float xz = x * z;
            const auto& constants = ShC2();
            for (size_t channel = 0; channel < 3; ++channel) {
                result[channel] +=
                    constants[0] * xy * float(sh.coefficients[4].Get(channel)) +
                    constants[1] * yz * float(sh.coefficients[5].Get(channel)) +
                    constants[2] * (2.0f * zz - xx - yy) *
                        float(sh.coefficients[6].Get(channel)) +
                    constants[3] * xz * float(sh.coefficients[7].Get(channel)) +
                    constants[4] * (xx - yy) *
                        float(sh.coefficients[8].Get(channel));
            }
        }

        if (shDegree > 2) {
            const float xx = x * x;
            const float yy = y * y;
            const float zz = z * z;
            const float xy = x * y;
            const auto& constants = ShC3();
            for (size_t channel = 0; channel < 3; ++channel) {
                result[channel] +=
                    constants[0] * y * (3.0f * xx - yy) *
                        float(sh.coefficients[9].Get(channel)) +
                    constants[1] * xy * z *
                        float(sh.coefficients[10].Get(channel)) +
                    constants[2] * y * (4.0f * zz - xx - yy) *
                        float(sh.coefficients[11].Get(channel)) +
                    constants[3] * z * (2.0f * zz - 3.0f * xx - 3.0f * yy) *
                        float(sh.coefficients[12].Get(channel)) +
                    constants[4] * x * (4.0f * zz - xx - yy) *
                        float(sh.coefficients[13].Get(channel)) +
                    constants[5] * z * (xx - yy) *
                        float(sh.coefficients[14].Get(channel)) +
                    constants[6] * x * (xx - 3.0f * yy) *
                        float(sh.coefficients[15].Get(channel));
            }
        }

        for (float& value : result) {
            value = std::max(value + 0.5f, 0.0f);
        }
        return result;
    }

    GaussianProjectedCpu ProjectGaussianCpu(
        const GaussianCpu& gaussian,
        const GaussianCamera& camera,
        uint32_t shDegree,
        float lowPass,
        float minimumRadius,
        float maximumRadius)
    {
        GaussianProjectedCpu result{};
        const Math::Vector4 center{
            gaussian.base.center.Get(0),
            gaussian.base.center.Get(1),
            gaussian.base.center.Get(2),
            1.0f};
        const Math::Vector4 cameraPosition = center * camera.view;
        const float cameraX = float(cameraPosition.Get(0));
        const float cameraY = float(cameraPosition.Get(1));
        const float depth = float(cameraPosition.Get(2));
        if (!std::isfinite(depth) || depth <= camera.nearZ || depth >= camera.farZ) {
            return result;
        }

        const float tangentY = std::tan(camera.fovY * 0.5f);
        const float tangentX = tangentY * camera.aspect;
        if (std::abs(cameraX) > 1.3f * tangentX * depth ||
            std::abs(cameraY) > 1.3f * tangentY * depth) {
            return result;
        }

        const float focalY = 0.5f * float(camera.height) / tangentY;
        result.centerX =
            float(camera.width) * 0.5f + cameraX / depth * focalY;
        result.centerY =
            float(camera.height) * 0.5f - cameraY / depth * focalY;
        result.depth = depth;

        const Mat3 rotation = QuaternionToRotation(gaussian.base.rotation);
        const float sx = float(gaussian.base.scaleOpacity.Get(0));
        const float sy = float(gaussian.base.scaleOpacity.Get(1));
        const float sz = float(gaussian.base.scaleOpacity.Get(2));
        Mat3 scaledRotation{};
        for (size_t row = 0; row < 3; ++row) {
            scaledRotation[row * 3 + 0] = rotation[row * 3 + 0] * sx;
            scaledRotation[row * 3 + 1] = rotation[row * 3 + 1] * sy;
            scaledRotation[row * 3 + 2] = rotation[row * 3 + 2] * sz;
        }
        const Mat3 covarianceWorld = Multiply(
            scaledRotation,
            Transpose(scaledRotation));

        Mat3 viewRotation{};
        for (size_t row = 0; row < 3; ++row) {
            for (size_t column = 0; column < 3; ++column) {
                viewRotation[row * 3 + column] =
                    float(camera.view.Get(column, row));
            }
        }
        const Mat3 covarianceCamera = Multiply(
            Multiply(viewRotation, covarianceWorld),
            Transpose(viewRotation));

        const float inverseDepth = 1.0f / depth;
        const std::array<float, 6> jacobian = {
            focalY * inverseDepth,
            0.0f,
            -focalY * cameraX * inverseDepth * inverseDepth,
            0.0f,
            -focalY * inverseDepth,
            focalY * cameraY * inverseDepth * inverseDepth};
        std::array<float, 6> covariance2D{};
        for (size_t row = 0; row < 2; ++row) {
            for (size_t column = 0; column < 2; ++column) {
                float value = 0.0f;
                for (size_t inner = 0; inner < 3; ++inner) {
                    for (size_t other = 0; other < 3; ++other) {
                        value += jacobian[row * 3 + inner] *
                            covarianceCamera[inner * 3 + other] *
                            jacobian[column * 3 + other];
                    }
                }
                covariance2D[row * 2 + column] = value;
            }
        }
        covariance2D[0] += lowPass;
        covariance2D[3] += lowPass;
        const float determinant =
            covariance2D[0] * covariance2D[3] -
            covariance2D[1] * covariance2D[2];
        if (!std::isfinite(determinant) || determinant <= 1e-12f) {
            return result;
        }

        result.conic = {
            covariance2D[3] / determinant,
            -covariance2D[1] / determinant,
            covariance2D[0] / determinant};
        const float middle =
            0.5f * (covariance2D[0] + covariance2D[3]);
        const float delta =
            0.5f * (covariance2D[0] - covariance2D[3]);
        const float lambdaMaximum =
            middle + std::sqrt(delta * delta + covariance2D[1] * covariance2D[2]);
        result.radius = std::clamp(
            3.0f * std::sqrt(std::max(lambdaMaximum, 0.0f)),
            minimumRadius,
            maximumRadius);
        result.minX = std::max(result.centerX - result.radius, 0.0f);
        result.minY = std::max(result.centerY - result.radius, 0.0f);
        result.maxX = std::min(result.centerX + result.radius, float(camera.width));
        result.maxY = std::min(result.centerY + result.radius, float(camera.height));
        if (result.maxX <= result.minX || result.maxY <= result.minY) {
            return result;
        }

        result.minTileX = uint32_t(result.minX) / c_GaussianTileSize;
        result.minTileY = uint32_t(result.minY) / c_GaussianTileSize;
        result.maxTileX =
            std::min(
                uint32_t(std::ceil(result.maxX / c_GaussianTileSize)) - 1u,
                (camera.width - 1u) / c_GaussianTileSize);
        result.maxTileY =
            std::min(
                uint32_t(std::ceil(result.maxY / c_GaussianTileSize)) - 1u,
                (camera.height - 1u) / c_GaussianTileSize);

        const float depthNormalized = std::clamp(
            1.0f - camera.nearZ / depth,
            0.0f,
            1.0f);
        result.depthBucket = std::min(
            uint32_t(depthNormalized * float(c_GaussianDepthBuckets - 1u)),
            c_GaussianDepthBuckets - 1u);
        const Math::Vector3 worldCenter{
            float(gaussian.base.center.Get(0)),
            float(gaussian.base.center.Get(1)),
            float(gaussian.base.center.Get(2))};
        const Math::Vector3 direction =
            (worldCenter - camera.position).Normalized();
        result.color = EvaluateGaussianSh(gaussian.sh, shDegree, direction);
        result.opacity = std::clamp(
            float(gaussian.base.scaleOpacity.Get(3)),
            0.0f,
            1.0f);
        result.visible = result.opacity > 1e-5f;
        return result;
    }

}

