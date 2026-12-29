#include "EditorRuntimeApi.h"

#include "AssetRegistry.h"
#include "Component/MeshRenderer.h"
#include "Material.h"
#include "Mesh.h"
#include "Model.h"

#include <map>
#include <string>
#include <vector>

namespace DSM::Runtime
{
    void EditorBeginPlay()
    {
    }

    void EditorEndPlay()
    {
    }

    void EditorDispatchGui()
    {
    }

    bool EditorImportModel(World world, const char* modelPath)
    {
        if(!world.IsValid() || modelPath == nullptr || modelPath[0] == '\0')
        {
            return false;
        }
        const auto model = Model::LoadModel(modelPath);
        if(model == nullptr)
        {
            return false;
        }
        auto& assets = AssetRegistry::Get();
        const ModelAssetIds ids =
            assets.RegisterModelAssets(model, model->filePath);
        const GameObject root = world.CreateGameObject(model->name);
        if(!root.IsValid())
        {
            return false;
        }

        for(size_t meshIndex = 0; meshIndex < model->meshes.size(); ++meshIndex)
        {
            const auto& mesh = model->meshes[meshIndex];
            if(mesh == nullptr || meshIndex >= ids.meshes.size())
            {
                continue;
            }
            const GameObject child =
                world.CreateGameObject(mesh->GetName());
            if(!child.IsValid())
            {
                continue;
            }

            MeshRendererData renderer{};
            renderer.mesh = ids.meshes[meshIndex];
            renderer.model = ids.model;
            if(meshIndex < model->meshMaterialIndices.size())
            {
                std::map<uint64_t, uint32_t> localMaterialIndices{};
                for(const uint32_t modelMaterialIndex :
                    model->meshMaterialIndices[meshIndex])
                {
                    if(modelMaterialIndex >= ids.materials.size())
                    {
                        continue;
                    }
                    const AssetId materialId = ids.materials[modelMaterialIndex];
                    auto found =
                        localMaterialIndices.find(materialId.value);
                    uint32_t localIndex = 0;
                    if(found != localMaterialIndices.end())
                    {
                        localIndex = found->second;
                    }
                    else
                    {
                        localIndex = static_cast<uint32_t>(
                            renderer.materials.size());
                        localMaterialIndices.emplace(
                            materialId.value,
                            localIndex);
                        renderer.materials.push_back(materialId);
                    }
                    renderer.materialIndices.push_back(localIndex);
                }
            }
            (void)child.SetComponent<MeshRendererData>(renderer);
            child.SetParent(root);
        }
        return true;
    }

    void* EditorGetMeshRendererFirstMaterial(GameObject object)
    {
        if(!object.IsValid())
        {
            return nullptr;
        }
        const MeshRendererData* renderer = object.TryGet<MeshRendererData>();
        if(renderer == nullptr || renderer->materials.empty())
        {
            return nullptr;
        }
        const size_t index = renderer->materialIndices.empty()
            ? 0
            : renderer->materialIndices.front();
        if(index >= renderer->materials.size())
        {
            return nullptr;
        }
        auto material =
            AssetRegistry::Get().ResolveMaterial(renderer->materials[index]);
        return material.get();
    }
}
