#pragma once

#include "GaussianTypes.h"

#include "Runtime/Math/MathCommon.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace DSM::GaussianSplatting {

    struct GaussianCpu
    {
        GaussianBaseGpu base{};
        GaussianShGpu sh{};
    };

    class GaussianScene
    {
    public:
        void RecomputeBounds();

        [[nodiscard]] size_t GetGaussianCount() const noexcept
        {
            return m_Gaussians.size();
        }

        [[nodiscard]] uint32_t GetShDegree() const noexcept
        {
            return m_ShDegree;
        }

        void SetShDegree(uint32_t value) noexcept { m_ShDegree = value; }

        [[nodiscard]] const Math::Vector3& GetBoundsMin() const noexcept
        {
            return m_BoundsMin;
        }

        [[nodiscard]] const Math::Vector3& GetBoundsMax() const noexcept
        {
            return m_BoundsMax;
        }

        [[nodiscard]] Math::Vector3 GetBoundsCenter() const noexcept
        {
            return (m_BoundsMin + m_BoundsMax) * 0.5f;
        }

        [[nodiscard]] float GetBoundsRadius() const noexcept
        {
            return (m_BoundsMax - m_BoundsMin).Magnitude() * 0.5f;
        }

        [[nodiscard]] std::vector<GaussianCpu>& GetGaussians() noexcept
        {
            return m_Gaussians;
        }

        [[nodiscard]] const std::vector<GaussianCpu>& GetGaussians() const noexcept
        {
            return m_Gaussians;
        }

    private:
        std::vector<GaussianCpu> m_Gaussians{};
        uint32_t m_ShDegree = 0;
        Math::Vector3 m_BoundsMin{};
        Math::Vector3 m_BoundsMax{};
    };

}
