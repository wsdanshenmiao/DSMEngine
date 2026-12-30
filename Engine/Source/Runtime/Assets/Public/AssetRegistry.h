#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "FrameworkTypes.h"

#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace DSM
{
    class Material;
    struct Mesh;
    struct Model;

    enum class AssetKind : uint8_t
    {
        Mesh,
        Material,
        Model
    };

    struct ModelAssetIds
    {
        AssetId model{};
        std::vector<AssetId> meshes{};
        std::vector<AssetId> materials{};
    };

    struct AssetRecord
    {
        AssetKind kind{AssetKind::Mesh};
        std::string sourceKey{};
        std::string localKey{};
    };

    // 热组件只保存稳定 AssetId；资源所有权和从磁盘加载的结果集中在这里。
    class DSM_ASSETS_API AssetRegistry final
    {
    public:
        static AssetRegistry& Get();

        AssetId RegisterMesh(
            std::string_view sourceKey,
            std::string_view localKey,
            const std::shared_ptr<Mesh>& mesh);
        AssetId RegisterMaterial(
            std::string_view sourceKey,
            std::string_view localKey,
            const std::shared_ptr<Material>& material);
        AssetId RegisterModel(
            std::string_view sourceKey,
            std::string_view localKey,
            const std::shared_ptr<Model>& model);

        ModelAssetIds RegisterModelAssets(
            const std::shared_ptr<Model>& model,
            std::string_view modelKey = {});

        AssetId Find(
            AssetKind kind,
            std::string_view sourceKey,
            std::string_view localKey) const;
        bool TryGetRecord(AssetId id, AssetRecord& output) const;
        AssetId ResolveOrLoad(
            AssetKind kind,
            std::string_view sourceKey,
            std::string_view localKey);

        std::shared_ptr<Mesh> ResolveMesh(AssetId id) const;
        std::shared_ptr<Material> ResolveMaterial(AssetId id) const;
        std::shared_ptr<Model> ResolveModel(AssetId id) const;

        Mesh* TryGetMesh(AssetId id) const noexcept;
        Material* TryGetMaterial(AssetId id) const noexcept;
        Model* TryGetModel(AssetId id) const noexcept;

        std::string GetSourceKey(AssetId id) const;
        std::string GetLocalKey(AssetId id) const;

        void Clear() noexcept;

    private:
        struct Entry
        {
            AssetKind kind{AssetKind::Mesh};
            std::string sourceKey{};
            std::string localKey{};
            std::shared_ptr<void> resource{};
        };

        static uint64_t MakeId(
            AssetKind kind,
            std::string_view sourceKey,
            std::string_view localKey) noexcept;
        static std::string MakeLookupKey(
            AssetKind kind,
            std::string_view sourceKey,
            std::string_view localKey);

        AssetId Register(
            AssetKind kind,
            std::string_view sourceKey,
            std::string_view localKey,
            std::shared_ptr<void> resource);

        mutable std::mutex m_Mutex{};
        std::unordered_map<uint64_t, Entry> m_Entries{};
        std::unordered_map<std::string, uint64_t> m_StableIds{};
    };
}
