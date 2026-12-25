#include "SceneRenderData.h"

#include "SceneImpl.h"
#include "SceneFacadeInternal.h"
#include "Object/GameObjectImpl.h"
#include "Component/MeshRendererImpl.h"
#include "Component/LightImpl.h"
#include "Component/TransformComponentImpl.h"

#include <utility>

namespace DSM
{
    namespace
    {
        GameObject MakeObject(Scene scene, const GameObjectImpl& object) noexcept
        {
            return GameObject(
                scene.GetHandle(),
                ObjectHandle{object.GetPublicHandle()});
        }
    }

    void BuildSceneRenderSnapshot(
        Scene scene,
        SceneRenderSnapshot& output)
    {
        output.meshes.clear();
        output.lights.clear();
        const auto sceneImpl = ResolveSceneHandle(scene.GetHandle());
        if (sceneImpl == nullptr) {
            return;
        }

        auto meshView =
            sceneImpl->GetObjectsWithComponents<MeshRendererImpl, TransformComponentImpl>();
        output.meshes.reserve(meshView.size_hint());
        for (const auto [id, renderer, transform] : meshView.each()) {
            const auto object = sceneImpl->GetObjectByID(id).lock();
            const auto mesh = renderer.GetMesh();
            if (object == nullptr) {
                continue;
            }

            SceneMeshInstanceData instance{};
            instance.object = MakeObject(scene, *object);
            instance.mesh = mesh;
            instance.materials = renderer.GetMaterials();
            if (mesh != nullptr) {
                instance.materialIndices.reserve(mesh->GetSubMeshCount());
                for (size_t index = 0; index < mesh->GetSubMeshCount(); ++index) {
                    instance.materialIndices.push_back(
                        renderer.GetMaterialIndexOrDefault(index));
                }
            }
            instance.worldMatrix = transform.GetWorldMatrix();
            instance.worldBounds = renderer.GetBounds();
            instance.castShadow = renderer.CastShadow();
            output.meshes.push_back(std::move(instance));
        }

        auto lightView = sceneImpl->GetObjectsWithComponents<LightImpl>();
        output.lights.reserve(sceneImpl->GetAllObjects().size());
        for (const auto [id, light] : lightView.each()) {
            const auto object = sceneImpl->GetObjectByID(id).lock();
            if (object == nullptr) {
                continue;
            }

            SceneLightInstanceData instance{};
            instance.object = MakeObject(scene, *object);
            instance.type = light.GetType();
            instance.color = light.GetColor();
            instance.direction = light.GetDirection();
            instance.position = light.GetPosition();
            instance.range = light.GetRange();
            instance.innerAngle = light.GetInnerAngle();
            instance.outerAngle = light.GetOuterAngle();
            instance.bounds = light.GetBounds();
            output.lights.push_back(std::move(instance));
        }
    }
}
