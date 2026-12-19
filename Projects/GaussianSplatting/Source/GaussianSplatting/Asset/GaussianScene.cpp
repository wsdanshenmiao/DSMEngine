#include "Asset/GaussianScene.h"

#include <algorithm>
#include <limits>

namespace DSM::GaussianSplatting {

    void GaussianScene::RecomputeBounds()
    {
        if (m_Gaussians.empty()) {
            m_BoundsMin = {};
            m_BoundsMax = {};
            return;
        }

        m_BoundsMin = Math::Vector3{
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max()};
        m_BoundsMax = Math::Vector3{
            std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest()};

        for (const auto& gaussian : m_Gaussians) {
            const auto center = Math::Vector3(gaussian.base.center);
            const float maxScale = std::max({
                float(gaussian.base.scaleOpacity.Get(0)),
                float(gaussian.base.scaleOpacity.Get(1)),
                float(gaussian.base.scaleOpacity.Get(2))});
            const float radius = std::max(maxScale * 3.0f, 1e-5f);
            const Math::Vector3 minimum = center - Math::Vector3(radius);
            const Math::Vector3 maximum = center + Math::Vector3(radius);
            m_BoundsMin = Math::Vector3::Min(m_BoundsMin, minimum);
            m_BoundsMax = Math::Vector3::Max(m_BoundsMax, maximum);
        }
    }

}

