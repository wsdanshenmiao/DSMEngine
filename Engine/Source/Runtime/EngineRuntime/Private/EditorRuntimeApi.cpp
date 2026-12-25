#include "EditorRuntimeApi.h"

#include "Component/MeshRenderer.h"
#include "GameObject.h"
#include "Material.h"
#include "Mesh.h"
#include "Model.h"
#include "Scene.h"

#include <map>
#include <memory>
#include <ranges>
#include <string>
#include <vector>

namespace DSM::Runtime
{
    namespace
    {
        Scene g_EditorInactiveScene{};
    }

    void EditorBeginPlay()
    {
        const Scene activeScene = DSM::GetActiveScene();
        if (g_EditorInactiveScene.IsValid() || !activeScene.IsValid()) {
            return;
        }
        g_EditorInactiveScene = activeScene;
        SetActiveScene(CopyScene(activeScene));
    }

    void EditorEndPlay()
    {
        if (!g_EditorInactiveScene.IsValid()) {
            return;
        }
        SetActiveScene(g_EditorInactiveScene);
        g_EditorInactiveScene = {};
    }

    void EditorDispatchSceneGui()
    {
        DispatchActiveSceneGui();
    }

    bool EditorImportModel(Scene scene, const char* modelPath)
    {
        if (!scene.IsValid() || modelPath == nullptr || modelPath[0] == '\0') {
            return false;
        }
        const auto model = Model::LoadModel(modelPath);
        if (model == nullptr) {
            return false;
        }

        const GameObject root = scene.CreateObject(model->name);
        if (!root.IsValid()) {
            return false;
        }
        for (size_t meshIndex = 0; meshIndex < model->meshes.size(); ++meshIndex) {
            const auto& mesh = model->meshes[meshIndex];
            if (mesh == nullptr) {
                continue;
            }
            const GameObject child = scene.CreateObject(mesh->GetName());
            if (!child.IsValid()) {
                continue;
            }
            MeshRenderer renderer = child.AddComponent<MeshRenderer>();
            if (!renderer.IsValid()) {
                renderer = child.GetComponent<MeshRenderer>();
            }
            if (!renderer.IsValid()) {
                continue;
            }
            renderer.SetMesh(mesh);
            renderer.SetModel(model);

            std::map<std::shared_ptr<Material>, size_t> materialLookup{};
            std::vector<std::shared_ptr<Material>> meshMaterials{};
            if (meshIndex < model->meshMaterialIndices.size()) {
                const auto& indices = model->meshMaterialIndices[meshIndex];
                for (const auto& [subMeshIndex, materialIndex] : indices | std::views::enumerate) {
                    if (materialIndex >= model->materials.size()) {
                        continue;
                    }
                    const auto& material = model->materials[materialIndex];
                    auto found = materialLookup.find(material);
                    size_t localIndex = 0;
                    if (found != materialLookup.end()) {
                        localIndex = found->second;
                    }
                    else {
                        localIndex = materialLookup.size();
                        materialLookup.emplace(material, localIndex);
                        meshMaterials.push_back(material);
                    }
                    renderer.SetMaterialIndex(subMeshIndex, localIndex);
                }
            }
            renderer.SetMaterials(std::move(meshMaterials));
            child.SetParent(root);
        }
        return true;
    }

    void* EditorGetMeshRendererFirstMaterial(GameObject object)
    {
        if (!object.IsValid()) {
            return nullptr;
        }
        const MeshRenderer renderer = object.GetComponent<MeshRenderer>();
        if (!renderer.IsValid()) {
            return nullptr;
        }
        return renderer.GetMaterial(0).get();
    }

}
