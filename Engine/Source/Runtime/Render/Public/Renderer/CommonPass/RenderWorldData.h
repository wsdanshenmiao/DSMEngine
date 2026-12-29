#pragma once

#include "Collision/BoundingBox.h"
#include "FrameworkTypes.h"
#include "MathCommon.h"
#include "Component/Camera.h"
#include "Component/Light.h"

#include <cstdint>
#include <vector>

namespace DSM
{
    // Render 独占的 CPU 快照；只记录稳定 ID 和值数据，不保存 World、GameObject 或组件引用。
    struct RenderMeshInstance
    {
        EntityId entity{};
        AssetId mesh{};
        std::vector<AssetId> materials{};
        std::vector<uint32_t> materialIndices{};
        Math::Matrix4 worldMatrix{Math::Matrix4::Identity};
        Math::AxisAlignedBox worldBounds{};
        uint32_t renderLayer{};
        bool castShadow{true};
        bool receiveShadow{true};
    };

    struct RenderLightInstance
    {
        EntityId entity{};
        LightKind type{LightKind::Directional};
        Math::Vector4 color{};
        Math::Vector3 direction{};
        Math::Vector3 position{};
        float range{};
        float innerAngle{};
        float outerAngle{};
        Math::AxisAlignedBox bounds{};
    };

    struct RenderCameraInstance
    {
        EntityId entity{};
        Math::Matrix4 worldMatrix{Math::Matrix4::Identity};
        CameraData camera{};
    };

    struct RenderWorldData
    {
        std::vector<RenderMeshInstance> meshes{};
        std::vector<RenderLightInstance> lights{};
        std::vector<RenderCameraInstance> cameras{};

        void Clear() noexcept
        {
            meshes.clear();
            lights.clear();
            cameras.clear();
        }
    };
}
