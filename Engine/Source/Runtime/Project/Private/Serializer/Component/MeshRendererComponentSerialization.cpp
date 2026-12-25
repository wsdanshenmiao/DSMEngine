#include "Serializer/Component/ComponentSerializationRegistry.h"

#include "Component/ComponentTypeIds.h"
#include "Component/MeshRenderer.h"
#include "GameObject.h"
#include "Serializer/Serializer.h"

#include <algorithm>
#include <array>
#include <map>
#include <ranges>
#include <stdexcept>
#include <string>
#include <vector>

namespace DSM::ComponentSerialization
{
    namespace
    {
        constexpr std::array<std::string_view, 1> kLegacyKeys{
            "class DSM::MeshRenderer"
        };

        bool SaveMeshRenderer(nlohmann::json& componentJson, GameObject object)
        {
            const MeshRenderer component = object.GetComponent<MeshRenderer>();
            if (!component.IsValid()) {
                return false;
            }

            componentJson = nlohmann::json::object();
            componentJson["renderLayer"] = component.GetRenderLayer();
            componentJson["castShadow"] = component.CastShadow();
            componentJson["receiveShadow"] = component.ReceiveShadow();
            componentJson["enabled"] = component.IsEnabled();
            componentJson["localBounds"] =
                SerializationDetail::SerializeBounds(component.GetLocalBounds());

            if (const auto model = component.GetModel(); model != nullptr) {
                const auto it = std::ranges::find(model->meshes, component.GetMesh());
                const auto index = static_cast<size_t>(std::distance(model->meshes.begin(), it));
                if (it == model->meshes.end() || index >= model->meshNodeKeys.size()) {
                    DSM_CORE_ERROR("场景保存失败：模型 {} 中找不到渲染器网格的稳定键", model->filePath);
                    throw std::runtime_error("模型网格缺少稳定标识");
                }
                componentJson["assetPath"] = model->filePath;
                componentJson["meshKey"] = model->meshNodeKeys[index];
            }
            else if (const auto mesh = component.GetMesh(); mesh != nullptr) {
                componentJson["mesh"] = SerializationDetail::SerializeMesh(*mesh);
                componentJson["materialIndices"] = nlohmann::json::array();
                for (size_t subMeshIndex = 0; subMeshIndex < mesh->GetSubMeshCount(); ++subMeshIndex) {
                    componentJson["materialIndices"].push_back(
                        component.GetMaterialIndexOrDefault(subMeshIndex));
                }
                componentJson["materials"] = nlohmann::json::array();
                for (size_t materialIndex = 0;
                     materialIndex < component.GetMaterialCount();
                     ++materialIndex) {
                    const auto material = component.GetMaterial(materialIndex);
                    componentJson["materials"].push_back(
                        material != nullptr
                            ? SerializationDetail::SerializeMaterial(*material)
                            : nlohmann::json(nullptr));
                }
            }
            return true;
        }

        void LoadMeshRenderer(const nlohmann::json& componentJson, GameObject object)
        {
            if (!componentJson.is_object()) {
                return;
            }
            MeshRenderer component = object.GetComponent<MeshRenderer>();
            if (!component.IsValid()) {
                component = object.AddComponent<MeshRenderer>();
            }
            if (!component.IsValid()) {
                return;
            }

            if (componentJson.contains("assetPath")) {
                const std::string assetPath =
                    componentJson.at("assetPath").get<std::string>();
                auto model = Model::LoadModel(assetPath);
                const std::string objectName{object.GetName()};
                const auto fail = [&](const std::string& reason) {
                    DSM_CORE_ERROR("场景网格恢复失败：对象 {}，模型 {}，旧索引 {}：{}",
                        objectName,
                        assetPath,
                        componentJson.value("meshIndex", size_t(-1)),
                        reason);
                    throw std::runtime_error(
                        "场景网格恢复失败：" + objectName + " / " + assetPath + " / " + reason);
                };
                if (model == nullptr) {
                    fail("模型资源不存在或加载失败");
                }
                if (model->meshNodeKeys.size() != model->meshes.size() ||
                    model->meshMaterialIndices.size() != model->meshes.size()) {
                    fail("模型网格标识或材质数组不完整");
                }
                std::vector<size_t> candidates{};
                if (componentJson.contains("meshKey")) {
                    const auto key = componentJson.at("meshKey").get<std::string>();
                    for (size_t index = 0; index < model->meshes.size(); ++index) {
                        if (model->meshNodeKeys[index] == key) {
                            candidates.push_back(index);
                        }
                    }
                    if (candidates.size() != 1) {
                        fail("meshKey 不存在或不唯一：" + key);
                    }
                }
                else {
                    try {
                        candidates.push_back(SerializationDetail::ResolveLegacyMeshIndex(
                            componentJson, *model, objectName));
                    }
                    catch (const std::runtime_error& error) {
                        fail(error.what());
                    }
                }
                const size_t meshIndex = candidates.front();
                component.SetMesh(model->meshes[meshIndex]);
                std::map<std::shared_ptr<Material>, size_t> materials{};
                std::vector<std::shared_ptr<Material>> meshMaterials{};
                for (const auto& [subMeshIndex, materialIndex] :
                     model->meshMaterialIndices[meshIndex] | std::views::enumerate) {
                    if (materialIndex >= model->materials.size()) {
                        fail("子网格材质索引越界");
                    }
                    size_t localIndex = 0;
                    if (const auto found = materials.find(model->materials[materialIndex]);
                        found != materials.end()) {
                        localIndex = found->second;
                    }
                    else {
                        localIndex = materials.size();
                        materials[model->materials[materialIndex]] = localIndex;
                        meshMaterials.push_back(model->materials[materialIndex]);
                    }
                    component.SetMaterialIndex(subMeshIndex, localIndex);
                }
                component.SetMaterials(std::move(meshMaterials));
                component.SetModel(model);
            }
            else if (componentJson.contains("mesh")) {
                if (auto mesh = SerializationDetail::DeserializeMesh(
                        componentJson.at("mesh"));
                    mesh != nullptr) {
                    component.SetMesh(mesh);
                    component.SetModel(nullptr);
                    if (componentJson.contains("materials") &&
                        componentJson.at("materials").is_array()) {
                        std::vector<std::shared_ptr<Material>> materials{};
                        materials.reserve(componentJson.at("materials").size());
                        for (const auto& materialValue : componentJson.at("materials")) {
                            materials.push_back(
                                SerializationDetail::DeserializeMaterial(materialValue));
                        }
                        component.SetMaterials(std::move(materials));
                    }
                    if (componentJson.contains("materialIndices") &&
                        componentJson.at("materialIndices").is_array()) {
                        for (size_t index = 0;
                             index < componentJson.at("materialIndices").size();
                             ++index) {
                            component.SetMaterialIndex(
                                index,
                                componentJson.at("materialIndices").at(index).get<size_t>());
                        }
                    }
                }
            }

            if (componentJson.contains("renderLayer")) {
                component.SetRenderLayer(
                    componentJson.at("renderLayer").get<std::uint32_t>());
            }
            if (componentJson.contains("castShadow")) {
                component.SetCastShadow(componentJson.at("castShadow").get<bool>());
            }
            if (componentJson.contains("receiveShadow")) {
                component.SetReceiveShadow(
                    componentJson.at("receiveShadow").get<bool>());
            }
            if (componentJson.contains("enabled")) {
                component.SetEnabled(componentJson.at("enabled").get<bool>());
            }
            if (componentJson.contains("localBounds")) {
                Math::AxisAlignedBox bounds{};
                if (componentJson.at("localBounds").is_null()) {
                    component.SetLocalBounds(bounds);
                }
                else if (SerializationDetail::DeserializeBounds(
                             componentJson.at("localBounds"), bounds)) {
                    component.SetLocalBounds(bounds);
                }
                else {
                    throw std::runtime_error("无效的局部包围盒数据");
                }
            }
        }
    }

    const ComponentSerializationOperations& GetMeshRendererSerializationOperations() noexcept
    {
        static constexpr ComponentSerializationOperations operations{
            ComponentTypeIds::MeshRendererKey,
            kLegacyKeys,
            &SaveMeshRenderer,
            &LoadMeshRenderer
        };
        return operations;
    }
}
