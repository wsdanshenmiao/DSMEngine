#pragma once
#ifndef __MESH_RENDERER_DRAWER_H__
#define __MESH_RENDERER_DRAWER_H__

#include "ComponentDrawer.h"
#include "AssetRegistry.h"
#include "Component/MeshRenderer.h"
#include "Component/Transform.h"
#include "EditorRuntimeApi.h"
#include "Mesh.h"

namespace DSM
{
    struct MeshRendererDrawer : public IComponentDrawer
    {
        bool CanDraw(const GameObject& object) override
        {
            return object.Has<MeshRendererData>();
        }

        const char* GetName() override { return "Mesh Renderer"; }

        bool HasEnableToggle(const GameObject& object) override
        {
            return object.Has<MeshRendererData>();
        }

        bool GetEnabled(const GameObject& object) override
        {
            const MeshRendererData* renderer =
                object.TryGet<MeshRendererData>();
            return renderer != nullptr ? renderer->enabled : true;
        }

        void SetEnabled(const GameObject& object, bool enabled) override
        {
            if(MeshRendererData* renderer =
                   object.TryGet<MeshRendererData>())
            {
                renderer->enabled = enabled;
            }
        }

        void DrawUI(const GameObject& object) override
        {
            MeshRendererData* renderer =
                object.TryGet<MeshRendererData>();
            if(renderer == nullptr)
            {
                return;
            }
            ImGui::PushItemWidth(-FLT_MIN);

            uint32_t renderLayer = renderer->renderLayer;
            DrawPropertyRow("Render Layer", [&]()
            {
                if(ImGui::InputScalar(
                       "##Value",
                       ImGuiDataType_U32,
                       &renderLayer))
                {
                    renderer->renderLayer = renderLayer;
                }
            });

            bool castShadow = renderer->castShadow;
            bool editedCastShadow =
                DrawBoolControl("Cast Shadow", castShadow);
            if(editedCastShadow != castShadow)
            {
                renderer->castShadow = editedCastShadow;
            }

            bool receiveShadow = renderer->receiveShadow;
            bool editedReceiveShadow =
                DrawBoolControl("Receive Shadow", receiveShadow);
            if(editedReceiveShadow != receiveShadow)
            {
                renderer->receiveShadow = editedReceiveShadow;
            }

            auto mesh = AssetRegistry::Get().ResolveMesh(renderer->mesh);
            ImGui::Separator();
            ImGui::TextUnformatted("World Bounds (read only)");
            if(mesh != nullptr)
            {
                if(const WorldTransformData* transform =
                       object.TryGet<WorldTransformData>())
                {
                    const auto bounds = mesh->bounds * transform->matrix;
                    if(bounds.IsValid())
                    {
                        const auto& min = bounds.GetMin();
                        const auto& max = bounds.GetMax();
                        ImGui::Text(
                            "Min: %.3f, %.3f, %.3f",
                            float(min.Get(0)),
                            float(min.Get(1)),
                            float(min.Get(2)));
                        ImGui::Text(
                            "Max: %.3f, %.3f, %.3f",
                            float(max.Get(0)),
                            float(max.Get(1)),
                            float(max.Get(2)));
                    }
                    else
                    {
                        ImGui::TextUnformatted("Invalid bounds");
                    }
                }
            }
            else
            {
                ImGui::TextUnformatted("Mesh: None");
            }

            if(auto* material = static_cast<Material*>(
                   Runtime::EditorGetMeshRendererFirstMaterial(object)))
            {
                DrawMaterialUI(material);
            }
            else
            {
                ImGui::TextUnformatted("Material: None");
            }
            ImGui::PopItemWidth();
        }

        void AddComponent(const GameObject& object) override
        {
            if(!object.Has<MeshRendererData>())
            {
                (void)object.AddComponent<MeshRendererData>();
            }
        }

        void RemoveComponent(const GameObject& object) override
        {
            object.RemoveComponent<MeshRendererData>();
        }
    };
}

#endif
