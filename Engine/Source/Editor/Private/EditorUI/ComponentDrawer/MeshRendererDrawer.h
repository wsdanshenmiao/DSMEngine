#pragma once
#ifndef __MESH_RENDERER_DRAWER_H__
#define __MESH_RENDERER_DRAWER_H__

#include "ComponentDrawer.h"
#include "EditorRuntimeApi.h"

namespace DSM {
    struct MeshRendererDrawer : public IComponentDrawer
    {
        bool CanDraw(const GameObject& object) override
        {
            return object.HasComponent<MeshRenderer>();
        }

        const char* GetName() override { return "Mesh Renderer"; }

        bool HasEnableToggle(const GameObject& object) override
        {
            return object.HasComponent<MeshRenderer>();
        }

        bool GetEnabled(const GameObject& object) override
        {
            return object.HasComponent<MeshRenderer>()
                ? object.GetComponent<MeshRenderer>().IsEnabled()
                : true;
        }

        void SetEnabled(const GameObject& object, bool enabled) override
        {
            if (object.HasComponent<MeshRenderer>()) {
                object.GetComponent<MeshRenderer>().SetEnabled(enabled);
            }
        }

        void DrawUI(const GameObject& object) override
        {
            if (!object.HasComponent<MeshRenderer>()) {
                return;
            }

            MeshRenderer meshRenderer = object.GetComponent<MeshRenderer>();
            ImGui::PushItemWidth(-FLT_MIN);
            uint32_t renderLayer = meshRenderer.GetRenderLayer();
            DrawPropertyRow("Render Layer", [&]() {
                if (ImGui::InputScalar("##Value", ImGuiDataType_U32, &renderLayer)) {
                    meshRenderer.SetRenderLayer(renderLayer);
                }
            });

            bool castShadow = meshRenderer.CastShadow();
            bool editedCastShadow = DrawBoolControl("Cast Shadow", castShadow);
            if (editedCastShadow != castShadow) {
                meshRenderer.SetCastShadow(editedCastShadow);
            }

            bool receiveShadow = meshRenderer.ReceiveShadow();
            bool editedReceiveShadow = DrawBoolControl("Receive Shadow", receiveShadow);
            if (editedReceiveShadow != receiveShadow) {
                meshRenderer.SetReceiveShadow(editedReceiveShadow);
            }

            auto drawBoundsEditor = [](const char* label, const Math::AxisAlignedBox& box, auto&& setBox) {
                ImGui::PushID(label);
                ImGui::Separator();
                bool opened = ImGui::TreeNodeEx("##BoundsFoldout", ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen, "%s", label);

                float minVal[3] = {
                    float(box.GetMin().Get(0)),
                    float(box.GetMin().Get(1)),
                    float(box.GetMin().Get(2))
                };
                float maxVal[3] = {
                    float(box.GetMax().Get(0)),
                    float(box.GetMax().Get(1)),
                    float(box.GetMax().Get(2))
                };

                bool changed = false;

                if (opened) {
                    ImGui::Indent();
                    ImGui::Columns(2, nullptr, false);
                    ImGui::SetColumnWidth(0, 120.0f);
                    ImGui::Text("Min");
                    ImGui::NextColumn();
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    changed |= ImGui::DragFloat3("##Min", minVal, 0.01f);
                    ImGui::NextColumn();

                    ImGui::Text("Max");
                    ImGui::NextColumn();
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    changed |= ImGui::DragFloat3("##Max", maxVal, 0.01f);

                    ImGui::Columns(1);
                    ImGui::Unindent();
                    ImGui::TreePop();
                }

                if (changed) {
                    setBox(Math::AxisAlignedBox{
                        Math::Vector3{minVal[0], minVal[1], minVal[2]},
                        Math::Vector3{maxVal[0], maxVal[1], maxVal[2]}
                    });
                }
                ImGui::PopID();
            };

            const auto worldBounds = meshRenderer.GetWorldBounds();
            ImGui::Separator();
            ImGui::TextUnformatted("World Bounds (read only)");
            if (worldBounds.IsValid()) {
                const auto& min = worldBounds.GetMin();
                const auto& max = worldBounds.GetMax();
                ImGui::Text("Min: %.3f, %.3f, %.3f", float(min.Get(0)), float(min.Get(1)), float(min.Get(2)));
                ImGui::Text("Max: %.3f, %.3f, %.3f", float(max.Get(0)), float(max.Get(1)), float(max.Get(2)));
            }
            else ImGui::TextUnformatted("Invalid bounds");
            const auto editableLocalBounds = meshRenderer.GetLocalBounds().IsValid()
                ? meshRenderer.GetLocalBounds()
                : Math::AxisAlignedBox{Math::Vector3{0, 0, 0}, Math::Vector3{1, 1, 1}};
            drawBoundsEditor("Local Bounds", editableLocalBounds, [&meshRenderer](const Math::AxisAlignedBox& bounds) {
                meshRenderer.SetLocalBounds(bounds);
            });

            if (auto* material = static_cast<Material*>(
                    Runtime::EditorGetMeshRendererFirstMaterial(object)); material != nullptr)
                DrawMaterialUI(material);
            else ImGui::TextUnformatted("Material: None");
            ImGui::PopItemWidth();
        }

        void AddComponent(const GameObject& object) override
        {
            (void)object.AddComponent<MeshRenderer>();
        }

        void RemoveComponent(const GameObject& object) override
        {
            (void)object.RemoveComponent<MeshRenderer>();
        }
    };
}

#endif // __MESH_RENDERER_DRAWER_H__
