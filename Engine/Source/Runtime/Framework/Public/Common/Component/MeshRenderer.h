#pragma once

#include <cstdint>
#include <string_view>
#include <vector>
#include "FrameworkTypes.h"
#include "Component/ComponentTraits.h"

namespace DSM
{
    struct MeshRendererData
    {
        AssetId mesh{};
        AssetId model{};
        std::vector<AssetId> materials{};
        std::vector<uint32_t> materialIndices{};
        uint32_t renderLayer{};
        bool castShadow{true};
        bool receiveShadow{true};
        bool enabled{true};
    };

    template <>
    struct ComponentTraits<MeshRendererData>
    {
        static constexpr std::string_view stableName{"DSM.MeshRenderer"};
        static constexpr GameObjectComponentPolicy gameObject{};
    };
}
