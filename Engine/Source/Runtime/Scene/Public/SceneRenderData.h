#pragma once
#ifndef __SCENE_RENDER_DATA_H__
#define __SCENE_RENDER_DATA_H__

#include "DSM/Engine/ModuleExport.h"
#include "Collision/BoundingBox.h"
#include "Component/Light.h"
#include "Scene.h"
#include "Transform.h"

#include <memory>
#include <vector>

namespace DSM
{
    class Material;
    struct Mesh;

    struct SceneMeshInstanceData
    {
        GameObject object{};
        std::shared_ptr<Mesh> mesh{};
        std::vector<std::shared_ptr<Material>> materials{};
        std::vector<size_t> materialIndices{};
        Math::Matrix4 worldMatrix{};
        Math::AxisAlignedBox worldBounds{};
        bool castShadow = true;
    };

    struct SceneLightInstanceData
    {
        GameObject object{};
        LightType type = LightType::Directional;
        Math::Vector4 color{};
        Math::Vector3 direction{};
        Math::Vector3 position{};
        float range = 0.0f;
        float innerAngle = 0.0f;
        float outerAngle = 0.0f;
        Math::AxisAlignedBox bounds{};
    };

    struct SceneRenderSnapshot
    {
        std::vector<SceneMeshInstanceData> meshes{};
        std::vector<SceneLightInstanceData> lights{};
    };

    DSM_SCENE_API void BuildSceneRenderSnapshot(
        Scene scene,
        SceneRenderSnapshot& output);
}

#endif
