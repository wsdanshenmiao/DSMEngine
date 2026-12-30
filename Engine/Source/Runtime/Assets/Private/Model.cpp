#include "Model.h"
#include "Mesh.h"
#include "Geometry.h"
#include "Macro.h"
#include "ContentPaths.h"
#include "TextureManager.h"
#include "InstrumentorTimer.h"

#include <algorithm>
#include <cstring>
#include <cctype>
#include <filesystem>
#include <list>
#include <map>
#include <thread>
#include <future>
#include <stack>
#include <string_view>
#include <execution>
#include <ranges>

#include "assimp/Importer.hpp"
#include "assimp/GltfMaterial.h"
#include "assimp/postprocess.h"
#include "assimp/scene.h"

namespace DSM {
void Model::ProcessMaterial(
    Model& model,
    const std::filesystem::path& filename,
    const std::string& virtualFilename,
    const aiScene* scene)
{
    if (scene->mNumMaterials == 0) {
        return;
    }

    auto processMaterialFunc = [&filename, &virtualFilename, &scene](const aiMaterial* material) {
        auto modelMat = std::make_shared<Material>(
            Shader::Find("/EngineShaders/ForwardShader/LitPass.hlsl"));

        Math::Vector3 vector{};
        uint32_t num = 3;
        float value{};
        aiString materialName{};
        material->Get(AI_MATKEY_NAME, materialName);
        std::string normalizedMaterialName = materialName.C_Str();
        std::transform(
            normalizedMaterialName.begin(),
            normalizedMaterialName.end(),
            normalizedMaterialName.begin(),
            [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        const auto materialNameContains = [&](std::string_view token) {
            return normalizedMaterialName.find(token) != std::string::npos;
        };
        const bool nameHasVegetationAlpha =
            materialNameContains("doublesided") || materialNameContains("foliage") ||
            materialNameContains("grass") || materialNameContains("leaf") ||
            materialNameContains("leaves") || materialNameContains("fern") ||
            materialNameContains("hedge") || materialNameContains("flower") ||
            materialNameContains("azalea") || materialNameContains("maple") ||
            materialNameContains("ivy") || materialNameContains("masked");
        const bool nameIsOpaqueSurface = materialNameContains("pavement") ||
                                         materialNameContains("road") ||
                                         materialNameContains("trunk") ||
                                         materialNameContains("bark") ||
                                         materialNameContains("stem") ||
                                         materialNameContains("branch") ||
                                         materialNameContains("ground_cover") ||
                                         materialNameContains("patterned");
        const bool nameSuggestsAlphaCard = nameHasVegetationAlpha && !nameIsOpaqueSurface;

        aiColor4D baseColor{1.0f, 1.0f, 1.0f, 1.0f};
        if (aiReturn_SUCCESS != material->Get(AI_MATKEY_BASE_COLOR, baseColor)) {
            material->Get(AI_MATKEY_COLOR_DIFFUSE, baseColor);
        }
        float materialOpacity = 1.0f;
        if (aiReturn_SUCCESS == material->Get(AI_MATKEY_OPACITY, materialOpacity)) {
            baseColor.a *= materialOpacity;
        }
        modelMat->SetBaseColor(
            Math::Vector4{
                baseColor.r,
                baseColor.g,
                baseColor.b,
                std::clamp(baseColor.a, 0.0f, 1.0f)});
        if (aiReturn_SUCCESS == material->Get(AI_MATKEY_COLOR_EMISSIVE, (float*)&vector, &num)) {
            modelMat->SetEmissiveColor(Math::Vector4{vector, 1});
        }
        if (aiReturn_SUCCESS == material->Get(AI_MATKEY_METALLIC_FACTOR, value)) {
            modelMat->SetMetallicFactor(value);
        }
        if (aiReturn_SUCCESS == material->Get(AI_MATKEY_ROUGHNESS_FACTOR, value)) {
            modelMat->SetRoughnessFactor(value);
        }
        if (aiReturn_SUCCESS == material->Get(AI_MATKEY_TWOSIDED, value)) {
            modelMat->SetBothSide(value != 0);
        }
        if (materialNameContains("doublesided")) {
            modelMat->SetBothSide(true);
        }

        Material::AlphaMode alphaMode = Material::AlphaMode::Opaque;
        aiString gltfAlphaMode{};
        bool hasExplicitAlphaMode = false;
        if (aiReturn_SUCCESS == material->Get(AI_MATKEY_GLTF_ALPHAMODE, gltfAlphaMode)) {
            const std::string_view mode = gltfAlphaMode.C_Str();
            if (mode == "MASK") {
                alphaMode = Material::AlphaMode::Mask;
                hasExplicitAlphaMode = true;
            }
            else if (mode == "BLEND") {
                alphaMode = Material::AlphaMode::Blend;
                hasExplicitAlphaMode = true;
            }
            else if (mode == "OPAQUE") {
                alphaMode = Material::AlphaMode::Opaque;
                hasExplicitAlphaMode = true;
            }
        }

        float alphaCutoff = 0.5f;
        if (aiReturn_SUCCESS == material->Get(AI_MATKEY_GLTF_ALPHACUTOFF, alphaCutoff)) {
            modelMat->SetAlphaCutoff(std::clamp(alphaCutoff, 0.0f, 1.0f));
        }

        if (!hasExplicitAlphaMode) {
            float opacity = 1.0f;
            const bool hasOpacityFactor = aiReturn_SUCCESS ==
                                          material->Get(AI_MATKEY_OPACITY, opacity);
            const bool hasOpacityTexture = material->GetTextureCount(aiTextureType_OPACITY) > 0;
            const bool hasBaseColorTexture = material->GetTextureCount(aiTextureType_BASE_COLOR) >
                                                 0 ||
                                             material->GetTextureCount(aiTextureType_DIFFUSE) > 0;

            if (hasOpacityTexture || nameSuggestsAlphaCard) {
                alphaMode = Material::AlphaMode::Mask;
            }
            else if (hasOpacityFactor && opacity < 0.999f) {
                alphaMode = Material::AlphaMode::Blend;
            }
            else if (modelMat->IsBothSide() && hasBaseColorTexture) {
                // FBX 植被常用双面贴片加 BaseColor alpha 表达叶片。
                alphaMode = Material::AlphaMode::Mask;
            }
        }
        modelMat->SetAlphaMode(alphaMode);

        std::array<TextureHandle, ShaderResource::kNumTextures> textures = sm_CommonTextures;
        auto tryCreateTexture = [&](aiTextureType type) {
            ShaderResource::MaterialTex materialTex;
            switch (type) {
            case aiTextureType_DIFFUSE:
            case aiTextureType_BASE_COLOR:
                materialTex = ShaderResource::kBaseColor;
                break;
            case aiTextureType_DIFFUSE_ROUGHNESS:
                materialTex = ShaderResource::kDiffuseRoughness;
                break;
            case aiTextureType_METALNESS:
                materialTex = ShaderResource::kMetalness;
                break;
            case aiTextureType_AMBIENT_OCCLUSION:
                materialTex = ShaderResource::kOcclusion;
                break;
            case aiTextureType_EMISSIVE:
                materialTex = ShaderResource::kEmissive;
                break;
            case aiTextureType_NORMALS:
                materialTex = ShaderResource::kNormal;
                break;
            default:
                materialTex = ShaderResource::kBaseColor;
                break;
            }

            if (material->GetTextureCount(type) == 0) {
                textures[materialTex] = sm_CommonTextures[materialTex];
                return false;
            }

            aiString aiPath{};
            material->GetTexture(type, 0, &aiPath);
            TextureHandle texHandle = nullptr;
            if (aiPath.data[0] == '*') {
                auto texName = virtualFilename + "#embedded/";
                texName += aiPath.C_Str();
                char* pEndStr = nullptr;
                aiTexture* pTex = scene->mTextures[strtol(aiPath.data + 1, &pEndStr, 10)];
                if (pTex->mHeight == 0) {
                    // glTF 内嵌 PNG/JPEG 以压缩字节流保存，mWidth 表示字节数。
                    texHandle =
                        TextureManager::LoadTextureFromMemory(texName, pTex->pcData, pTex->mWidth);
                }
                else {
                    TextureDesc texDesc{};
                    texDesc.format = Format::RGBA8_UNORM;
                    texDesc.width = pTex->mWidth;
                    texDesc.height = pTex->mHeight;
                    texHandle =
                        TextureManager::LoadTextureFromMemory(texName, texDesc, pTex->pcData);
                }
            }
            else {
                auto texFilename = filename.parent_path() / aiPath.C_Str();
                const auto texKey = texFilename.string();
                texHandle = TextureManager::LoadTextureFromFile(texKey);
            }

            textures[materialTex] = texHandle;
            return true;
        };

        if (!tryCreateTexture(aiTextureType_BASE_COLOR)) {
            tryCreateTexture(aiTextureType_DIFFUSE);
        }
        tryCreateTexture(aiTextureType_DIFFUSE_ROUGHNESS);
        tryCreateTexture(aiTextureType_METALNESS);
        tryCreateTexture(aiTextureType_AMBIENT_OCCLUSION);
        tryCreateTexture(aiTextureType_EMISSIVE);
        tryCreateTexture(aiTextureType_NORMALS);
        modelMat->SetTextures(std::move(textures));

        return modelMat;
    };

    // 并行处理所有材质，避免处理复杂材质时阻塞主线程过久
    const auto maxThreadCount = std::max(std::thread::hardware_concurrency(), 1u);
    std::list<std::pair<size_t, std::future<std::shared_ptr<Material>>>> materialFutures{};
    // 需要保持顺序，因为mesh中material索引是有序的
    model.materials.resize(scene->mNumMaterials);
    for (size_t i = 0; i < scene->mNumMaterials; ++i) {
        // 回收已经完成的任务，保持任务队列长度不超过maxThreadCount
        if (materialFutures.size() >= maxThreadCount) {
            bool collected = false;
            for (auto it = materialFutures.begin(); it != materialFutures.end();) {
                auto& [index, future] = *it;
                if (future.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                    model.materials[index] = future.get();
                    it = materialFutures.erase(it);
                    collected = true;
                }
                else {
                    ++it;
                }
            }
            // 若没有任务完成，则等待最早的一个任务完成并回收
            if (!collected) {
                auto& [index, future] = materialFutures.front();
                model.materials[index] = future.get();
                materialFutures.pop_front();
            }
        }
        materialFutures.emplace_back(
            i,
            std::async(std::launch::async, processMaterialFunc, scene->mMaterials[i]));
    }

    // 等待剩余的任务完成
    for (auto& future : materialFutures) {
        auto& [index, matFuture] = future;
        model.materials[index] = matFuture.get();
    }
}

void Model::ProcessNode(Model& model, const aiScene* scene)
{
    using MeshResult = std::pair<std::shared_ptr<Mesh>, std::vector<uint32_t>>;
    const size_t maxThreadCount = std::max(std::thread::hardware_concurrency(), 1u);
    std::list<std::pair<size_t, std::future<MeshResult>>> meshFutures{};
    std::vector<MeshResult> meshResults{};
    std::vector<std::string> meshKeys{};

    std::stack<std::pair<const aiNode*, std::string>> nodeStack{};
    nodeStack.emplace(scene->mRootNode, "/");
    while (!nodeStack.empty()) {
        auto [node, meshKey] = std::move(nodeStack.top());
        nodeStack.pop();
        if (node == nullptr) {
            continue;
        }

        if (node->mNumMeshes > 0) {
            // 按节点遍历的提交顺序占位，完成顺序不影响模型数据顺序
            if (meshFutures.size() >= maxThreadCount) {
                bool collected = false;
                for (auto it = meshFutures.begin(); it != meshFutures.end();) {
                    if (it->second.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                        meshResults[it->first] = it->second.get();
                        it = meshFutures.erase(it);
                        collected = true;
                    }
                    else {
                        ++it;
                    }
                }
                if (!collected) {
                    auto& [index, future] = meshFutures.front();
                    meshResults[index] = future.get();
                    meshFutures.pop_front();
                }
            }
            const auto index = meshResults.size();
            meshResults.emplace_back();
            meshKeys.emplace_back(meshKey);
            meshFutures.emplace_back(
                index,
                std::async(std::launch::async, GetMeshFromNode, node, scene));
        }

        // 逆序压栈，保证兄弟节点按子索引从小到大遍历
        for (size_t i = node->mNumChildren; i > 0; --i) {
            nodeStack.emplace(
                node->mChildren[i - 1],
                meshKey + (meshKey == "/" ? "" : "/") + std::to_string(i - 1));
        }
    }

    // 所有任务结束后才离开 ProcessNode，确保 importer 管理的 scene 仍然有效
    for (auto& [index, future] : meshFutures) {
        meshResults[index] = future.get();
    }
    for (size_t i = 0; i < meshResults.size(); ++i) {
        auto& [mesh, materialIndices] = meshResults[i];
        if (mesh != nullptr) {
            model.boundingBox = Math::AxisAlignedBox::Union(model.boundingBox, mesh->bounds);
            model.meshes.emplace_back(std::move(mesh));
            model.meshMaterialIndices.emplace_back(std::move(materialIndices));
            model.meshNodeKeys.emplace_back(std::move(meshKeys[i]));
        }
    }
}

std::pair<std::shared_ptr<Mesh>, std::vector<uint32_t>>
    Model::GetMeshFromNode(const aiNode* node, const aiScene* scene)
{
    using MeshResult = std::pair<std::shared_ptr<Mesh>, std::vector<uint32_t>>;
    if (node == nullptr || scene == nullptr || node->mNumMeshes <= 0) {
        return MeshResult{nullptr, std::vector<uint32_t>{}};
    }

    std::vector<Math::Vector3> positions{};
    std::vector<Math::Vector3> normals{};
    std::vector<Math::Vector2> uvs{};
    std::vector<Math::Vector4> tangents{};
    std::vector<uint32_t> indices{};
    auto mesh = std::make_shared<Mesh>();
    std::vector<uint32_t> materialIndices{};
    mesh->SetName(std::string(node->mName.C_Str()));
    mesh->SetIndexFormat(Format::R32_UINT);

    bool nodeHasTangents = false;
    for (size_t meshIndex = 0; meshIndex < node->mNumMeshes; ++meshIndex) {
        const auto* aiMesh = scene->mMeshes[node->mMeshes[meshIndex]];
        if (aiMesh != nullptr && aiMesh->HasTangentsAndBitangents()) {
            nodeHasTangents = true;
            break;
        }
    }

    for (size_t meshIndex = 0; meshIndex < node->mNumMeshes; ++meshIndex) {
        auto aiMesh = scene->mMeshes[node->mMeshes[meshIndex]];
        if (aiMesh == nullptr || !aiMesh->HasPositions()) {
            continue;
        }
        indices.clear();

        const auto baseVertex = positions.size();
        const auto baseNormal = normals.size();
        const auto baseUV = uvs.size();
        const auto baseTangent = tangents.size();
        positions.resize(positions.size() + aiMesh->mNumVertices);
        // 同一节点可能合并多个属性不同的子网格，属性数组必须与顶点数组严格对齐。
        normals.resize(normals.size() + aiMesh->mNumVertices);
        uvs.resize(uvs.size() + aiMesh->mNumVertices);
        if (nodeHasTangents) {
            tangents.resize(tangents.size() + aiMesh->mNumVertices);
        }

        auto processVertexFunc = [&](size_t i) {
            positions[baseVertex + i] = Math::Vector3{
                aiMesh->mVertices[i].x,
                aiMesh->mVertices[i].y,
                aiMesh->mVertices[i].z};
            if (aiMesh->HasNormals()) {
                normals[baseNormal + i] = Math::Vector3{
                    aiMesh->mNormals[i].x,
                    aiMesh->mNormals[i].y,
                    aiMesh->mNormals[i].z};
            }
            else {
                normals[baseNormal + i] = Math::Vector3{0.0f, 1.0f, 0.0f};
            }
            if (aiMesh->HasTextureCoords(0)) {
                uvs[baseUV + i] = Math::Vector2{
                    aiMesh->mTextureCoords[0][i].x,
                    aiMesh->mTextureCoords[0][i].y};
            }
            else {
                uvs[baseUV + i] = Math::Vector2{};
            }
            if (nodeHasTangents) {
                if (aiMesh->HasTangentsAndBitangents()) {
                    tangents[baseTangent + i] = Math::Vector4{
                        aiMesh->mTangents[i].x,
                        aiMesh->mTangents[i].y,
                        aiMesh->mTangents[i].z,
                        1.0f};
                }
                else {
                    tangents[baseTangent + i] = Math::Vector4{1.0f, 0.0f, 0.0f, 1.0f};
                }
            }
        };
        auto indexView = std::views::iota(size_t{0}, static_cast<size_t>(aiMesh->mNumVertices));
        constexpr size_t parallelThreshold = 10000;
        if (aiMesh->mNumVertices >= parallelThreshold) {
            std::for_each(
                std::execution::par,
                indexView.begin(),
                indexView.end(),
                processVertexFunc);
        }
        else {
            std::for_each(indexView.begin(), indexView.end(), processVertexFunc);
        }

        const auto& aabb = aiMesh->mAABB;
        auto bounds = Math::AxisAlignedBox{
            Math::Vector3{aabb.mMin.x, aabb.mMin.y, aabb.mMin.z},
            Math::Vector3{aabb.mMax.x, aabb.mMax.y, aabb.mMax.z}};

        for (size_t i = 0; i < aiMesh->mNumFaces; ++i) {
            const auto& face = aiMesh->mFaces[i];
            for (size_t j = 0; j < face.mNumIndices; ++j) {
                indices.emplace_back(face.mIndices[j]);
            }
        }

        mesh->SetIndices<uint32_t>(
            indices,
            PrimitiveType::TriangleList,
            meshIndex,
            bounds,
            positions.size() - aiMesh->mNumVertices);

        materialIndices.emplace_back(aiMesh->mMaterialIndex);
    }

    mesh->SetVertices(std::move(positions))
        .SetNormals(std::move(normals))
        .SetUVs(std::move(uvs))
        .SetTangents(std::move(tangents));
    mesh->UploadBuffer();

    return MeshResult{mesh, materialIndices};
}

std::shared_ptr<Model> Model::LoadModel(const std::string& filename)
{
    const auto virtualPath = filename.starts_with("/") ? VirtualPath::Parse(filename)
                                                       : ContentPaths::ToVirtualPath(filename);
    if (!virtualPath) {
        DSM_CORE_ERROR("Model 路径不是有效的虚拟路径或已挂载物理路径: {}", filename);
        return nullptr;
    }

    const auto physicalPath = ContentPaths::ResolveContent(virtualPath->ToString());
    if (physicalPath.empty()) {
        DSM_CORE_ERROR("Model 虚拟路径无法解析: {}", virtualPath->ToString());
        return nullptr;
    }
    const auto modelKey = virtualPath->ToString();
    {
        std::lock_guard lock{sm_ModelCacheMutex};
        if (auto it = sm_ModelCache.find(modelKey); it != sm_ModelCache.end()) {
            return it->second;
        }
    }

    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(
        physicalPath.string(),
        aiProcess_ConvertToLeftHanded | aiProcess_GenBoundingBoxes | aiProcess_GenSmoothNormals |
            aiProcess_GenUVCoords | aiProcess_Triangulate | aiProcess_ImproveCacheLocality |
            aiProcess_SortByPType);

    if (scene == nullptr || !scene->HasMeshes()) {
        DSM_CORE_WARN("Failed to load model from virtual path: {}", modelKey);
        return nullptr;
    }

    auto model = std::make_shared<Model>();
    model->name = scene->mRootNode != nullptr ? scene->mRootNode->mName.C_Str() : "";
    model->filePath = modelKey;

    ProcessMaterial(*model, physicalPath, modelKey, scene);
    ProcessNode(*model, scene);

    {
        std::lock_guard lock{sm_ModelCacheMutex};
        // 并发加载同一路径时保留先完成者，返回缓存中实际生效的实例。
        return sm_ModelCache.emplace(modelKey, model).first->second;
    }
}
void Model::Create(IDevice* device)
{
    sm_Device = device;
    Mesh::Create(device);
    sm_CommonTextures = {
        TextureManager::GetDefaultTexture(TextureManager::kWhiteOpaque2D),
        TextureManager::GetDefaultTexture(TextureManager::kWhiteOpaque2D),
        TextureManager::GetDefaultTexture(TextureManager::kWhiteOpaque2D),
        TextureManager::GetDefaultTexture(TextureManager::kWhiteOpaque2D),
        TextureManager::GetDefaultTexture(TextureManager::kBlackTransparent2D),
        TextureManager::GetDefaultTexture(TextureManager::kDefaultNormalTex)};
}

void Model::Destroy()
{
    Mesh::Destroy();
    sm_Device = nullptr;
    sm_CommonTextures.fill(nullptr);
    std::lock_guard lock{sm_ModelCacheMutex};
    sm_ModelCache.clear();
}
} // namespace DSM
