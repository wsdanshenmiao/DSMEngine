#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __MODEL_H__
#define __MODEL_H__

#include "Runtime/Graphics/Device.h"
#include "Runtime/Math/Collision/BoundingBox.h"
#include "Runtime/Assets/Material.h"
#include <filesystem>
#include <mutex>
#include "Shaders/Common/ResourceData.h"

struct aiScene;
struct aiNode;

namespace DSM {
    class MeshRenderer;
    class Material;
    class Mesh;

    namespace Geometry {
        struct GeometryMesh;
    }

    struct DSM_RUNTIME_API Model
    {
        std::string name{};
        std::string filePath{};
        std::vector<std::shared_ptr<Mesh>> meshes{};
        std::vector<std::vector<uint32_t>> meshMaterialIndices{};
        std::vector<std::string> meshNodeKeys{};
        std::vector<std::shared_ptr<Material>> materials{};
        Math::AxisAlignedBox boundingBox{};

        static std::shared_ptr<Model> LoadModel(const std::string& filename);
        static std::shared_ptr<Model> LoadModelFromGeometry(
            const std::string& name, 
            Geometry::GeometryMesh geometryMesh,
            std::shared_ptr<Material> material = nullptr);

        static void Create(IDevice* device);
        static void Destroy();

    private:
		static void ProcessMaterial(Model& model, const std::filesystem::path& filename, const std::string& virtualFilename, const aiScene* scene);
		static void ProcessNode(Model& model, const aiScene* scene);
        static std::pair<std::shared_ptr<Mesh>, std::vector<uint32_t>> GetMeshFromNode(const aiNode* node, const aiScene* scene);

    private:
        inline static IDevice* sm_Device{};
    	inline static std::array<TextureHandle, ShaderResource::kNumTextures> sm_CommonTextures{};
        // 模型可能被多个场景对象并发加载，缓存读写需要保护。
        inline static std::mutex sm_ModelCacheMutex{};
        inline static std::unordered_map<std::string, std::shared_ptr<Model>> sm_ModelCache{};
    };

}

#endif
