#pragma once

#include <string_view>
#include "Component/ComponentTraits.h"

namespace DSM
{
    struct CameraData
    {
        float fovY{};
        float aspectRatio{};
        float nearZ{};
        float farZ{};
        bool reversedZ{};
    };

    template <>
    struct ComponentTraits<CameraData>
    {
        static constexpr std::string_view stableName{"DSM.Camera"};
        static constexpr GameObjectComponentPolicy gameObject{};
    };
}
