#pragma once
#ifndef __SERIALIZER_H__
#define __SERIALIZER_H__


#include "Runtime/Scene/Scene.h"
#include "Runtime/Core/ContentPaths.h"
#include "Runtime/Assets/Model.h"
#include "Runtime/Scene/Component/Light.h"
#include "Runtime/Scene/Object/GameObject.h"
#include "Runtime/Scene/Component/MeshRenderer.h"
#include "Runtime/Scene/Component/NativeScript.h"
#include "Runtime/Scene/Component/CameraComponent.h"
#include "Runtime/Scene/Component/TransformComponent.h"
#include "Runtime/Project/Project.h"


#include <nlohmann/json.hpp>
#include <fstream>
#include <queue>
#include <cstdint>
#include <cstring>
#include <limits>
#include <cmath>
#include <algorithm>
#include <system_error>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif


namespace DSM {
    class Serializer
    {
    public:
        template <typename T>
        static nlohmann::json Serialize(const T& obj)
        {
            nlohmann::json j;
            j = obj;
            return j;
        }

        template <typename T>
        static void Deserialize(const nlohmann::json& j, T& obj)
        {
            j.get_to(obj);
        }

        template <typename T>
        static bool SerializeToFile(const std::string& filepath, const T& obj)
        {
            const std::filesystem::path path = filepath;
            if (path.empty()) {
                return false;
            }

            try {
                if (!path.parent_path().empty()) {
                    std::error_code directoryError;
                    std::filesystem::create_directories(path.parent_path(), directoryError);
                    if (directoryError) {
                        return false;
                    }
                }

                const auto temporary = path.string() + ".tmp";
                {
                    std::ofstream file{temporary, std::ios::binary | std::ios::trunc};
                    if (!file.is_open()) {
                        return false;
                    }
                    file << Serialize<T>(obj).dump(4) << '\n';
                    file.flush();
                    if (!file.good()) {
                        std::error_code cleanupError;
                        std::filesystem::remove(temporary, cleanupError);
                        return false;
                    }
                }

#ifdef _WIN32
                if (!MoveFileExW(
                        std::filesystem::path(temporary).c_str(), path.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                    std::error_code cleanupError;
                    std::filesystem::remove(temporary, cleanupError);
                    return false;
                }
#else
                std::error_code renameError;
                std::filesystem::rename(temporary, path, renameError);
                if (renameError) {
                    std::error_code cleanupError;
                    std::filesystem::remove(temporary, cleanupError);
                    return false;
                }
#endif
                return true;
            }
            catch (...) {
                std::error_code cleanupError;
                std::filesystem::remove(path.string() + ".tmp", cleanupError);
                return false;
            }
        }

        template <typename T>
        static bool DeserializeFromFile(const std::string& filepath, T& obj)
        {
            try {
                std::error_code error;
                if (!std::filesystem::is_regular_file(filepath, error) || error ||
                    std::filesystem::file_size(filepath, error) <= 0 || error) {
                    return false;
                }

                std::ifstream file{filepath, std::ios::binary};
                if (!file.is_open()) {
                    return false;
                }

                nlohmann::json j;
                file >> j;
                Deserialize<T>(j, obj);
                return true;
            }
            catch (...) {
                return false;
            }
        }
    };
}


namespace nlohmann {
    template<>
    struct adl_serializer<DSM::Math::Scalar> {
        static void to_json(json& j, const DSM::Math::Scalar& scalar) {
            j = static_cast<float>(scalar);
        }
        static void from_json(const json& j, DSM::Math::Scalar& scalar) {
            scalar = DSM::Math::Scalar(j.get<float>());
        }
    };

    template<>
    struct adl_serializer<DSM::Math::Vector2> {
        static void to_json(json& j, const DSM::Math::Vector2& vec) {
            j = json::array({vec.Get(0), vec.Get(1)});
        }
        static void from_json(const json& j, DSM::Math::Vector2& vec) {
            vec = DSM::Math::Vector2{j.at(0).get<float>(), j.at(1).get<float>()};
        }
    };

    template<>
    struct adl_serializer<DSM::Math::Vector3> {
        static void to_json(json& j, const DSM::Math::Vector3& vec) {
            j = json::array({vec.Get(0), vec.Get(1), vec.Get(2)});
        }
        static void from_json(const json& j, DSM::Math::Vector3& vec) {
            vec = DSM::Math::Vector3{j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>()};
        }
    };

    template<>
    struct adl_serializer<DSM::Math::Vector4> {
        static void to_json(json& j, const DSM::Math::Vector4& vec) {
            j = json::array({vec.Get(0), vec.Get(1), vec.Get(2), vec.Get(3)});
        }
        static void from_json(const json& j, DSM::Math::Vector4& vec) {
            vec = DSM::Math::Vector4{j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>(), j.at(3).get<float>()};
        }
    };

    template<>
    struct adl_serializer<DSM::Math::Quaternion> {
        static void to_json(json& j, const DSM::Math::Quaternion& quat) {
            j = json::array({quat.Get(0), quat.Get(1), quat.Get(2), quat.Get(3)});
        }

        static void from_json(const json& j, DSM::Math::Quaternion& quat) {
            quat = DSM::Math::Quaternion{j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>(), j.at(3).get<float>()};
        }
    };

    template<>
    struct adl_serializer<DSM::TransformComponent> {
        static void to_json(json& j, const DSM::TransformComponent& trans) {
            j = {{"position", trans.GetPosition()},
                {"scale", trans.GetScale()},
                {"rotation", trans.GetRotation()}};
        }

        static void from_json(const json& j, DSM::TransformComponent& trans) {
            auto getData = [&j] <typename T> (const std::string& name, T& data){
                data = j.contains(name) ? j.at(name).get<T>() : T{};
            };
            DSM::Math::Vector3 vec3;
            getData("position", vec3);
            trans.SetPosition(vec3);
            getData("scale", vec3);
            trans.SetScale(vec3);
            DSM::Math::Quaternion quat;
            getData("rotation", quat);
            trans.SetRotation(quat);
        }
    };

    template<>
    struct adl_serializer<DSM::CameraComponent> {
        static void to_json(json& j, const DSM::CameraComponent& camera) {
            j = { {"fovY", camera.GetFovY()},
                {"nearZ", camera.GetNearZ()},
                {"farZ", camera.GetFarZ()},
                {"reversedZ", camera.IsReversedZ()} };
        }
        static void from_json(const json& j, DSM::CameraComponent& camera) {
            auto getData = [&j] <typename T> (const std::string& name, T& data){
                data = j.contains(name) ? j.at(name).get<T>() : T{};
            };
            float fovY;
            getData("fovY", fovY);
            camera.SetFovY(fovY);
            float nearZ;
            getData("nearZ", nearZ);
            camera.SetNearZ(nearZ);
            float farZ;
            getData("farZ", farZ);
            camera.SetFarZ(farZ);
            bool reversedZ;
            getData("reversedZ", reversedZ);
            camera.ReverseZ(reversedZ);
        }
    };

    template<>
    struct adl_serializer<DSM::Light> {
        static void to_json(json& j, const DSM::Light& light) {
            j = { {"type", light.GetType()},
                {"color", light.GetColor()},
                {"direction", light.GetDirection()},
                {"position", light.GetPosition()},
                {"range", light.GetRange()},
                {"innerAngle", light.GetInnerAngle()},
                {"outerAngle", light.GetOuterAngle()} };
        }
        static void from_json(const json& j, DSM::Light& light) {
            auto getData = [&j] <typename T> (const std::string& name, T& data){
                data = j.contains(name) ? j.at(name).get<T>() : T{};
            };
            DSM::LightType type;
            getData("type", type);
            light.SetType(type);
            DSM::Math::Vector4 color;
            getData("color", color);
            light.SetColor(color);
            DSM::Math::Vector3 direction;
            getData("direction", direction);
            light.SetDirection(direction);
            DSM::Math::Vector3 position;
            getData("position", position);
            light.SetPosition(position);
            float range;
            getData("range", range);
            light.SetRange(range);
            float innerAngle;
            getData("innerAngle", innerAngle);
            light.SetInnerAngle(innerAngle);
            float outerAngle;
            getData("outerAngle", outerAngle);
            light.SetOuterAngle(outerAngle);
        }
    };

} // namespace nlohmann

namespace DSM::SerializationDetail {
    using json = nlohmann::json;

        inline json SerializeBounds(const DSM::Math::AxisAlignedBox& bounds)
        {
            if (!bounds.IsValid()) {
                return nullptr;
            }
            return {
                {"min", bounds.GetMin()},
                {"max", bounds.GetMax()}};
        }

        inline bool DeserializeBounds(const json& value, DSM::Math::AxisAlignedBox& bounds)
        {
            if (!value.is_object() || !value.contains("min") || !value.contains("max")) {
                return false;
            }
            bounds = DSM::Math::AxisAlignedBox{
                value.at("min").get<DSM::Math::Vector3>(),
                value.at("max").get<DSM::Math::Vector3>()};
            return bounds.IsValid();
        }

        inline json SerializeMesh(const DSM::Mesh& mesh)
        {
            json value = {
                {"name", mesh.name},
                {"indexFormat", static_cast<std::uint32_t>(mesh.indexFormat)},
                {"vertices", json::array()},
                {"normals", json::array()},
                {"tangents", json::array()},
                {"uv", json::array()},
                {"subMeshes", json::array()},
                {"bounds", SerializeBounds(mesh.bounds)}};

            for (const auto& vertex : mesh.vertices) {
                value["vertices"].push_back(vertex);
            }
            for (const auto& normal : mesh.normals) {
                value["normals"].push_back(normal);
            }
            for (const auto& tangent : mesh.tangents) {
                value["tangents"].push_back(tangent);
            }
            for (const auto& uv : mesh.uv) {
                value["uv"].push_back(uv);
            }

            for (size_t subMeshIndex = 0; subMeshIndex < mesh.GetSubMeshCount(); ++subMeshIndex) {
                const auto subMesh = mesh.GetSubMesh(subMeshIndex);
                json subMeshValue = {
                    {"primitiveType", static_cast<std::uint32_t>(subMesh.primitiveType)},
                    {"vertexOffset", subMesh.vertexOffset},
                    {"bounds", SerializeBounds(subMesh.bounds)},
                    {"indices", json::array()}};
                const size_t indexStride = mesh.indexFormat == DSM::Format::R16_UINT
                    ? sizeof(std::uint16_t)
                    : mesh.indexFormat == DSM::Format::R32_UINT ? sizeof(std::uint32_t) : 0;
                if (indexStride > 0 &&
                    subMesh.indexOffset + subMesh.indexCount <= mesh.indices.size() / indexStride) {
                    for (size_t index = 0; index < subMesh.indexCount; ++index) {
                        std::uint64_t value{};
                        std::memcpy(
                            &value,
                            mesh.indices.data() + (subMesh.indexOffset + index) * indexStride,
                            indexStride);
                        subMeshValue["indices"].push_back(value);
                    }
                }
                value["subMeshes"].push_back(std::move(subMeshValue));
            }
            return value;
        }

        inline std::shared_ptr<DSM::Mesh> DeserializeMesh(const json& value)
        {
            if (!value.is_object() || !value.contains("vertices") ||
                !value.at("vertices").is_array() || value.at("vertices").empty() ||
                !value.contains("subMeshes") || !value.at("subMeshes").is_array()) {
                return nullptr;
            }

            const auto indexFormatValue = value.value(
                "indexFormat", static_cast<std::uint32_t>(DSM::Format::R32_UINT));
            if (indexFormatValue != static_cast<std::uint32_t>(DSM::Format::R16_UINT) &&
                indexFormatValue != static_cast<std::uint32_t>(DSM::Format::R32_UINT)) {
                return nullptr;
            }

            auto mesh = std::make_shared<DSM::Mesh>();
            mesh->SetName(value.value("name", std::string{}))
                .SetIndexFormat(static_cast<DSM::Format>(indexFormatValue));

            auto readVectorArray = [&value](const char* name, auto convert) {
                using Element = std::invoke_result_t<decltype(convert), const json&>;
                std::vector<Element> result{};
                if (!value.contains(name) || !value.at(name).is_array()) {
                    return result;
                }
                result.reserve(value.at(name).size());
                for (const auto& element : value.at(name)) {
                    result.push_back(convert(element));
                }
                return result;
            };
            mesh->SetVertices(readVectorArray("vertices", [](const json& element) {
                return element.get<DSM::Math::Vector3>();
            }));
            mesh->SetNormals(readVectorArray("normals", [](const json& element) {
                return element.get<DSM::Math::Vector3>();
            }));
            mesh->SetTangents(readVectorArray("tangents", [](const json& element) {
                return element.get<DSM::Math::Vector4>();
            }));
            mesh->SetUVs(readVectorArray("uv", [](const json& element) {
                return element.get<DSM::Math::Vector2>();
            }));

            const auto primitiveTypeMax = static_cast<std::uint32_t>(DSM::PrimitiveType::PatchList);
            const auto indexMax = indexFormatValue == static_cast<std::uint32_t>(DSM::Format::R16_UINT)
                ? static_cast<std::uint64_t>(std::numeric_limits<std::uint16_t>::max())
                : static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max());
            const auto isValidVertexIndex = [vertexCount = mesh->vertices.size()](
                std::uint64_t index, size_t vertexOffset) {
                return vertexOffset <= vertexCount && index < vertexCount - vertexOffset;
            };
            for (const auto& subMeshValue : value.at("subMeshes")) {
                if (!subMeshValue.is_object() || !subMeshValue.contains("indices") ||
                    !subMeshValue.at("indices").is_array()) {
                    return nullptr;
                }
                const auto primitiveTypeValue = subMeshValue.value("primitiveType", 0u);
                if (primitiveTypeValue > primitiveTypeMax) {
                    return nullptr;
                }
                const auto vertexOffset = subMeshValue.value("vertexOffset", size_t{});
                const auto bounds = subMeshValue.contains("bounds")
                    ? [&]() {
                        DSM::Math::AxisAlignedBox result{};
                        DeserializeBounds(subMeshValue.at("bounds"), result);
                        return result;
                    }()
                    : DSM::Math::AxisAlignedBox{};
                if (indexFormatValue == static_cast<std::uint32_t>(DSM::Format::R16_UINT)) {
                    std::vector<std::uint16_t> indices{};
                    for (const auto& indexValue : subMeshValue.at("indices")) {
                        const auto index = indexValue.get<std::uint64_t>();
                        if (index > indexMax || !isValidVertexIndex(index, vertexOffset)) {
                            return nullptr;
                        }
                        indices.push_back(static_cast<std::uint16_t>(index));
                    }
                    if (indices.empty()) {
                        return nullptr;
                    }
                    mesh->SetIndices<std::uint16_t>(
                        std::span<const std::uint16_t>(indices.data(), indices.size()),
                        static_cast<DSM::PrimitiveType>(primitiveTypeValue),
                        mesh->GetSubMeshCount(), bounds, vertexOffset);
                }
                else {
                    std::vector<std::uint32_t> indices{};
                    for (const auto& indexValue : subMeshValue.at("indices")) {
                        const auto index = indexValue.get<std::uint64_t>();
                        if (index > indexMax || !isValidVertexIndex(index, vertexOffset)) {
                            return nullptr;
                        }
                        indices.push_back(static_cast<std::uint32_t>(index));
                    }
                    if (indices.empty()) {
                        return nullptr;
                    }
                    mesh->SetIndices<std::uint32_t>(
                        std::span<const std::uint32_t>(indices.data(), indices.size()),
                        static_cast<DSM::PrimitiveType>(primitiveTypeValue),
                        mesh->GetSubMeshCount(), bounds, vertexOffset);
                }
            }

            if (value.contains("bounds")) {
                DeserializeBounds(value.at("bounds"), mesh->bounds);
            }
            mesh->UploadBuffer();
            return mesh;
        }

        inline json SerializeMaterial(const DSM::Material& material)
        {
            return {
                {"baseColor", material.GetBaseColor()},
                {"emissiveColor", material.GetEmissiveColor()},
                {"normalTexScale", material.GetNormalTexScale()},
                {"metallicFactor", material.GetMetallicFactor()},
                {"roughnessFactor", material.GetRoughnessFactor()},
                {"bothSide", material.IsBothSide()},
                {"transparent", material.IsTransparent()},
                {"alphaMode", static_cast<int>(material.GetAlphaMode())},
                {"alphaCutoff", material.GetAlphaCutoff()}};
        }

        inline std::shared_ptr<DSM::Material> DeserializeMaterial(const json& value)
        {
            if (!value.is_object()) {
                return nullptr;
            }
            auto material = std::make_shared<DSM::Material>(
                DSM::Shader::Find("/EngineShaders/ForwardShader/LitPass.hlsl"));
            if (value.contains("baseColor")) material->SetBaseColor(value.at("baseColor").get<DSM::Math::Vector4>());
            if (value.contains("emissiveColor")) material->SetEmissiveColor(value.at("emissiveColor").get<DSM::Math::Vector4>());
            material->SetNormalTexScale(value.value("normalTexScale", 1.0f));
            material->SetMetallicFactor(value.value("metallicFactor", 0.0f));
            material->SetRoughnessFactor(value.value("roughnessFactor", 1.0f));
            material->SetBothSide(value.value("bothSide", false));
            const int alphaMode = value.value("alphaMode", -1);
            if (alphaMode >= static_cast<int>(DSM::Material::AlphaMode::Opaque) &&
                alphaMode <= static_cast<int>(DSM::Material::AlphaMode::Blend)) {
                material->SetAlphaMode(static_cast<DSM::Material::AlphaMode>(alphaMode));
            }
            else {
                material->SetTransparent(value.value("transparent", false));
            }
            material->SetAlphaCutoff(value.value("alphaCutoff", 0.5f));
            return material;
        }

        inline size_t ResolveLegacyMeshIndex(const json& value, const DSM::Model& model, std::string_view objectName)
        {
            std::vector<size_t> candidates{};
            for (size_t i = 0; i < model.meshes.size(); ++i) {
                if (model.meshes[i] != nullptr && model.meshes[i]->GetName() == objectName)
                    candidates.push_back(i);
            }
            DSM::Math::AxisAlignedBox savedBounds{};
            const bool hasBounds = value.contains("localBounds") &&
                DeserializeBounds(value.at("localBounds"), savedBounds);
            auto matchesBounds = [&](size_t index) {
                const auto& meshBounds = model.meshes[index]->bounds;
                if (!meshBounds.IsValid()) return false;
                for (size_t axis = 0; axis < 3; ++axis) {
                    const float minA = savedBounds.GetMin().Get(axis);
                    const float minB = meshBounds.GetMin().Get(axis);
                    const float maxA = savedBounds.GetMax().Get(axis);
                    const float maxB = meshBounds.GetMax().Get(axis);
                    const auto boundsClose = [](float a, float b) {
                        return std::isfinite(a) && std::isfinite(b) &&
                            std::abs(a - b) <= 0.0002f + 0.000001f * std::max(std::abs(a), std::abs(b));
                    };
                    if (!boundsClose(minA, minB) || !boundsClose(maxA, maxB)) return false;
                }
                return true;
            };
            if (candidates.size() == 1 && hasBounds && !matchesBounds(candidates.front())) {
                // 名称与另一块几何的盒冲突时，不能将用户改名误判为手工修改局部盒。
                for (size_t i = 0; i < model.meshes.size(); ++i) {
                    if (i != candidates.front() && model.meshes[i] != nullptr && matchesBounds(i))
                        throw std::runtime_error("对象名称与局部包围盒指向不同网格");
                }
            }
            if (candidates.size() > 1 && hasBounds) {
                std::erase_if(candidates, [&](size_t index) { return !matchesBounds(index); });
            }
            if (candidates.empty() && hasBounds) {
                for (size_t i = 0; i < model.meshes.size(); ++i) {
                    if (model.meshes[i] != nullptr && matchesBounds(i)) candidates.push_back(i);
                }
            }
            if (candidates.size() != 1)
                throw std::runtime_error("旧场景无法凭唯一名称或局部包围盒确认网格身份");
            return candidates.front();
        }
}

namespace nlohmann {

    template<>
    struct adl_serializer<DSM::MeshRenderer> {
        static void to_json(json& j, const DSM::MeshRenderer& renderer) {
            j = json::object();
            j["renderLayer"] = renderer.GetRenderLayer();
            j["castShadow"] = renderer.CastShadow();
            j["receiveShadow"] = renderer.ReceiveShadow();
            j["enabled"] = renderer.IsEnabled();
            j["localBounds"] = DSM::SerializationDetail::SerializeBounds(renderer.GetLocalBounds());

            if(auto model = renderer.GetModel(); model != nullptr){
                const auto it = std::ranges::find(model->meshes, renderer.GetMesh());
                const auto index = static_cast<size_t>(std::distance(model->meshes.begin(), it));
                if (it == model->meshes.end() || index >= model->meshNodeKeys.size()) {
                    if (DSM::DSMEngine::sm_GlobalContext.loggerSystem != nullptr)
                        DSM_CORE_ERROR("场景保存失败：模型 {} 中找不到渲染器网格的稳定键", model->filePath);
                    throw std::runtime_error("模型网格缺少稳定标识");
                }
                j["assetPath"] = model->filePath;
                j["meshKey"] = model->meshNodeKeys[index];
            }
            else if (auto mesh = renderer.GetMesh(); mesh != nullptr) {
                j["mesh"] = DSM::SerializationDetail::SerializeMesh(*mesh);
                j["materialIndices"] = json::array();
                for (size_t subMeshIndex = 0; subMeshIndex < mesh->GetSubMeshCount(); ++subMeshIndex) {
                    j["materialIndices"].push_back(renderer.GetMaterialIndexOrDefault(subMeshIndex));
                }
                j["materials"] = json::array();
                for (const auto& material : renderer.GetMaterials()) {
                    j["materials"].push_back(
                        material != nullptr ? DSM::SerializationDetail::SerializeMaterial(*material) : json(nullptr));
                }
            }
        }
        static void from_json(const json& j, DSM::MeshRenderer& renderer) {
            if (!j.is_object()) {
                return;
            }

            if (j.contains("assetPath")) {
                const std::string assetPath = j.at("assetPath").get<std::string>();
                auto model = DSM::Model::LoadModel(assetPath);
                const auto object = renderer.GetGameObject();
                const std::string objectName = object != nullptr ? object->GetName() : "<unknown>";
                auto fail = [&](const std::string& reason) -> void {
                    if (DSM::DSMEngine::sm_GlobalContext.loggerSystem != nullptr)
                        DSM_CORE_ERROR("场景网格恢复失败：对象 {}，模型 {}，旧索引 {}：{}",
                            objectName, assetPath, j.value("meshIndex", size_t(-1)), reason);
                    throw std::runtime_error("场景网格恢复失败：" + objectName + " / " + assetPath + " / " + reason);
                };
                if (model == nullptr) fail("模型资源不存在或加载失败");
                if (model->meshNodeKeys.size() != model->meshes.size() ||
                    model->meshMaterialIndices.size() != model->meshes.size()) {
                    fail("模型网格标识或材质数组不完整");
                }
                std::vector<size_t> candidates{};
                if (j.contains("meshKey")) {
                    const auto key = j.at("meshKey").get<std::string>();
                    for (size_t i = 0; i < model->meshes.size(); ++i) {
                        if (model->meshNodeKeys[i] == key) candidates.push_back(i);
                    }
                    if (candidates.size() != 1) fail("meshKey 不存在或不唯一：" + key);
                }
                else {
                    // 旧格式的 meshIndex 由异步完成顺序决定，不能再用作网格身份。
                    try {
                        candidates.push_back(DSM::SerializationDetail::ResolveLegacyMeshIndex(j, *model, objectName));
                    }
                    catch (const std::runtime_error& error) {
                        fail(error.what());
                    }
                }
                const size_t meshIndex = candidates.front();
                renderer.SetMesh(model->meshes[meshIndex]);
                std::map<std::shared_ptr<DSM::Material>, size_t> materials{};
                std::vector<std::shared_ptr<DSM::Material>> meshMaterials{};
                for (const auto& [i, matIndex] : model->meshMaterialIndices[meshIndex] | std::views::enumerate) {
                    if (matIndex >= model->materials.size()) fail("子网格材质索引越界");
                    size_t index = 0;
                    if (auto it = materials.find(model->materials[matIndex]); it != materials.end()) index = it->second;
                    else {
                        index = materials.size();
                        materials[model->materials[matIndex]] = index;
                        meshMaterials.push_back(model->materials[matIndex]);
                    }
                    renderer.SetMaterialIndex(i, index);
                }
                renderer.SetMaterials(std::move(meshMaterials));
                renderer.SetModel(model);
            }
            else if (j.contains("mesh")) {
                if (auto mesh = DSM::SerializationDetail::DeserializeMesh(j.at("mesh")); mesh != nullptr) {
                    renderer.SetMesh(mesh);
                    renderer.SetModel(nullptr);
                    if (j.contains("materials") && j.at("materials").is_array()) {
                        std::vector<std::shared_ptr<DSM::Material>> materials{};
                        materials.reserve(j.at("materials").size());
                        for (const auto& materialValue : j.at("materials")) {
                            materials.push_back(DSM::SerializationDetail::DeserializeMaterial(materialValue));
                        }
                        renderer.SetMaterials(std::move(materials));
                    }
                    if (j.contains("materialIndices") && j.at("materialIndices").is_array()) {
                        for (size_t index = 0; index < j.at("materialIndices").size(); ++index) {
                            renderer.SetMaterialIndex(index, j.at("materialIndices").at(index).get<size_t>());
                        }
                    }
                }
            }

            if (j.contains("renderLayer")) renderer.SetRenderLayer(j.at("renderLayer").get<std::uint32_t>());
            if (j.contains("castShadow")) renderer.SetCastShadow(j.at("castShadow").get<bool>());
            if (j.contains("receiveShadow")) renderer.SetReceiveShadow(j.at("receiveShadow").get<bool>());
            if (j.contains("enabled")) renderer.SetEnabled(j.at("enabled").get<bool>());
            if (j.contains("localBounds")) {
                DSM::Math::AxisAlignedBox bounds{};
                if (j.at("localBounds").is_null()) renderer.SetLocalBounds(bounds);
                else if (DSM::SerializationDetail::DeserializeBounds(j.at("localBounds"), bounds)) renderer.SetLocalBounds(bounds);
                else throw std::runtime_error("无效的局部包围盒数据");
            }
        }
    };
    template<>
    struct adl_serializer<DSM::NativeScript> {
        static void to_json(json& j, const DSM::NativeScript& script) {
            j = { {"enabled", script.IsEnabled()} };
        }
        static void from_json(const json& j, DSM::NativeScript& script) {
            if(j.contains("enabled")){
                script.SetEnabled(j.at("enabled").get<bool>());
            }
        }
    };

    template<>
    struct adl_serializer<DSM::Scene> {
        static void to_json(json& sceneJson, const DSM::Scene& scene) {
            auto travalAllComponents = [&]<typename... Components>(DSM::type_list<Components...>, auto obj, json& objJson){
                auto saveComponentForObject = [&objJson] <typename T> (auto objectPtr){
                    if(objectPtr != nullptr && objectPtr->HasComponent<T>()){
                        objJson[typeid(T).name()] = *objectPtr->GetComponent<T>();
                    }
                };
                (saveComponentForObject.template operator()<Components>(obj), ...);
            };

            auto& objects = sceneJson["objects"] = json::array();
            // 需要先遍历父物体，以保存物体的层级关系，否则在反序列化时无法正确设置父子关系
            for(const auto& objPtr : scene.GetRootObjects()){
                // 广度优先遍历物体层级
                std::queue<std::pair<std::shared_ptr<DSM::GameObject>, ptrdiff_t>> objQueue{};
                objQueue.push({objPtr, -1});
                while(!objQueue.empty()){
                    auto [obj, parentIndex] = objQueue.front();
                    objQueue.pop();

                    for(const auto& child : obj->GetChildren()){
                        objQueue.emplace(child, objects.size());
                    }

                    json objJson{};
                    objJson["enabled"] = obj->IsEnabled();
                    objJson["tag"] = obj->GetTag();
                    objJson["name"] = obj->GetName();
                    objJson["parent"] = parentIndex;
                    travalAllComponents(DSM::AllComponents{}, obj, objJson);
                    objects.push_back(objJson);
                }
            }

            sceneJson["scenePath"] = scene.GetSceneFilePath();
            sceneJson["isDirty"] = false;
        }

        static void from_json(const json& sceneJson, DSM::Scene& scene) {
            auto travalAllComponents = [] <typename... Component>
                (DSM::type_list<Component...>, const auto& objJson, auto obj){
                auto getData = [&objJson, &obj] <typename T> (){
                    if(objJson.contains(typeid(T).name())){
                        auto component = obj->AddOrReplaceComponent<T>();
                        objJson.at(typeid(T).name()).get_to(*component);
                    }
                };
                (getData.operator()<Component>(), ...);
            };
            const auto sceneFilePath = sceneJson.value("scenePath", std::string{});
            scene.SetSceneFilePath(sceneFilePath);
            scene.SetDirty(sceneJson.value("isDirty", false));
            if(!sceneJson.contains("objects") || !sceneJson.at("objects").is_array()){
                return;
            }

            std::vector<DSM::ObjectID> parentIndices{};
            auto& objects = sceneJson.at("objects");
            for (const auto& objJson : objects) {
                auto objID = scene.CreateObject();
                auto objPtr = scene.GetObjectByID(objID).lock();
                ptrdiff_t parentIndex = objJson.value("parent", -1);
                if(0 <= parentIndex && parentIndex < parentIndices.size()){
                    objPtr->SetParent(scene.GetObjectByID(parentIndices[parentIndex]).lock());
                }
                objPtr->SetEnabled(objJson.at("enabled").get<bool>());
                if(objJson.contains("tag")){
                    objPtr->SetTag(objJson.at("tag").get<std::string>());
                }
                if(objJson.contains("name")){
                    objPtr->SetName(objJson.at("name").get<std::string>());
                }
				travalAllComponents(DSM::AllComponents{}, objJson, objPtr);
                parentIndices.push_back(objID);
            }
            // CreateObject 会标脏；加载完磁盘数据后恢复未修改状态。
            scene.SetDirty(false);
        }
    };

    template<>
    struct adl_serializer<DSM::Project> {
        static void to_json(json& j, const DSM::Project& project) {
            json editorPlugins = json::array();
            for (const auto& pluginId : project.GetEditorPluginIds()) {
                editorPlugins.push_back({{"id", pluginId}});
            }
            j = {
                {"schemaVersion", 1},
                {"projectId", project.GetProjectId().empty()
                    ? project.GetStartupTarget()
                    : project.GetProjectId()},
                {"displayName", project.GetProjectName().empty()
                    ? project.GetStartupTarget()
                    : project.GetProjectName()},
                {"runtime", {
                    {"contentRoot", DSM::Project::s_ContentFolderName},
                    {"startupScene", project.GetSceneFilePath()},
                    {"modules", {{
                        {"id", project.GetRuntimeModuleId()},
                        {"target", project.GetRuntimeModuleTarget()}
                    }}}
                }},
                {"editor", {{"plugins", editorPlugins}}},
                {"build", {{"tools", json::array()}, {"tests", json::array()}}}
            };
        }

        static void from_json(const json& j, DSM::Project& project) {
            if (j.value("schemaVersion", 0) != 1 ||
                !j.contains("projectId") ||
                !j.contains("runtime")) {
                throw std::runtime_error("不支持的项目描述版本或结构");
            }
            project.SetProjectId(j.value("projectId", std::string{}));
            project.SetProjectName(j.value("displayName", project.GetProjectId()));
            project.SetFilePath(j.value("filePath", std::string{}));
            const auto& runtime = j.at("runtime");
            project.SetSceneFilePath(runtime.value("startupScene", std::string{}));
            if (runtime.contains("modules") && runtime.at("modules").is_array() &&
                !runtime.at("modules").empty()) {
                const auto& module = runtime.at("modules").front();
                project.SetRuntimeModuleId(module.value("id", std::string{}));
                project.SetRuntimeModuleTarget(module.value("target", std::string{}));
                project.SetStartupTarget(module.value("target", std::string{"PBR"}));
            }
            std::vector<std::string> editorPlugins;
            if (j.contains("editor") && j.at("editor").contains("plugins") &&
                j.at("editor").at("plugins").is_array()) {
                for (const auto& plugin : j.at("editor").at("plugins")) {
                    if (plugin.is_object()) {
                        editorPlugins.push_back(plugin.value("id", std::string{}));
                    }
                }
            }
            project.SetEditorPluginIds(std::move(editorPlugins));
        }
    };
}

#endif
