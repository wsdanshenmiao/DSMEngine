#include "AssetRegistry.h"

#include "Material.h"
#include "Mesh.h"
#include "Model.h"

#include <utility>

namespace DSM
{
    namespace
    {
        constexpr std::string_view KindPrefix(AssetKind kind) noexcept
        {
            switch(kind)
            {
            case AssetKind::Mesh: return "mesh/";
            case AssetKind::Material: return "material/";
            case AssetKind::Model: return "model/";
            }
            return {};
        }

        void AppendHash(std::string_view text, uint64_t& hash) noexcept
        {
            for(const unsigned char character : text)
            {
                hash ^= character;
                hash *= 1099511628211ull;
            }
            hash ^= 0xffu;
            hash *= 1099511628211ull;
        }
    }

    AssetRegistry& AssetRegistry::Get()
    {
        static AssetRegistry registry{};
        return registry;
    }

    uint64_t AssetRegistry::MakeId(
        AssetKind kind,
        std::string_view sourceKey,
        std::string_view localKey) noexcept
    {
        uint64_t hash = 14695981039346656037ull;
        AppendHash(KindPrefix(kind), hash);
        AppendHash(sourceKey, hash);
        AppendHash(localKey, hash);
        return hash != 0 ? hash : 1;
    }

    std::string AssetRegistry::MakeLookupKey(
        AssetKind kind,
        std::string_view sourceKey,
        std::string_view localKey)
    {
        std::string key{KindPrefix(kind)};
        key += sourceKey;
        key.push_back('\x1f');
        key += localKey;
        return key;
    }

    AssetId AssetRegistry::Register(
        AssetKind kind,
        std::string_view sourceKey,
        std::string_view localKey,
        std::shared_ptr<void> resource)
    {
        if(sourceKey.empty() || localKey.empty() || resource == nullptr)
        {
            return {};
        }
        const uint64_t id = MakeId(kind, sourceKey, localKey);
        const std::string lookup = MakeLookupKey(kind, sourceKey, localKey);
        std::lock_guard lock{m_Mutex};
        m_StableIds[lookup] = id;
        m_Entries[id] = Entry{
            kind,
            std::string{sourceKey},
            std::string{localKey},
            std::move(resource)};
        return AssetId{id};
    }

    AssetId AssetRegistry::RegisterMesh(
        std::string_view sourceKey,
        std::string_view localKey,
        const std::shared_ptr<Mesh>& mesh)
    {
        return Register(AssetKind::Mesh, sourceKey, localKey, mesh);
    }

    AssetId AssetRegistry::RegisterMaterial(
        std::string_view sourceKey,
        std::string_view localKey,
        const std::shared_ptr<Material>& material)
    {
        return Register(AssetKind::Material, sourceKey, localKey, material);
    }

    AssetId AssetRegistry::RegisterModel(
        std::string_view sourceKey,
        std::string_view localKey,
        const std::shared_ptr<Model>& model)
    {
        return Register(AssetKind::Model, sourceKey, localKey, model);
    }

    ModelAssetIds AssetRegistry::RegisterModelAssets(
        const std::shared_ptr<Model>& model,
        std::string_view modelKey)
    {
        ModelAssetIds ids{};
        if(model == nullptr)
        {
            return ids;
        }
        const std::string source = !modelKey.empty()
            ? std::string{modelKey}
            : model->filePath;
        if(source.empty())
        {
            return ids;
        }

        ids.model = RegisterModel(source, "model", model);
        ids.meshes.reserve(model->meshes.size());
        for(size_t index = 0; index < model->meshes.size(); ++index)
        {
            const std::string local = index < model->meshNodeKeys.size() &&
                    !model->meshNodeKeys[index].empty()
                ? model->meshNodeKeys[index]
                : "/" + std::to_string(index);
            ids.meshes.push_back(RegisterMesh(
                source,
                "mesh:" + local,
                model->meshes[index]));
        }

        ids.materials.reserve(model->materials.size());
        for(size_t index = 0; index < model->materials.size(); ++index)
        {
            ids.materials.push_back(RegisterMaterial(
                source,
                "material:" + std::to_string(index),
                model->materials[index]));
        }
        return ids;
    }

    AssetId AssetRegistry::Find(
        AssetKind kind,
        std::string_view sourceKey,
        std::string_view localKey) const
    {
        const std::string lookup = MakeLookupKey(kind, sourceKey, localKey);
        std::lock_guard lock{m_Mutex};
        const auto found = m_StableIds.find(lookup);
        return found != m_StableIds.end() ? AssetId{found->second} : AssetId{};
    }

    std::shared_ptr<Mesh> AssetRegistry::ResolveMesh(AssetId id) const
    {
        std::lock_guard lock{m_Mutex};
        const auto found = m_Entries.find(id.value);
        return found != m_Entries.end() && found->second.kind == AssetKind::Mesh
            ? std::static_pointer_cast<Mesh>(found->second.resource)
            : nullptr;
    }

    std::shared_ptr<Material> AssetRegistry::ResolveMaterial(AssetId id) const
    {
        std::lock_guard lock{m_Mutex};
        const auto found = m_Entries.find(id.value);
        return found != m_Entries.end() && found->second.kind == AssetKind::Material
            ? std::static_pointer_cast<Material>(found->second.resource)
            : nullptr;
    }

    std::shared_ptr<Model> AssetRegistry::ResolveModel(AssetId id) const
    {
        std::lock_guard lock{m_Mutex};
        const auto found = m_Entries.find(id.value);
        return found != m_Entries.end() && found->second.kind == AssetKind::Model
            ? std::static_pointer_cast<Model>(found->second.resource)
            : nullptr;
    }

    Mesh* AssetRegistry::TryGetMesh(AssetId id) const noexcept
    {
        std::lock_guard lock{m_Mutex};
        const auto found = m_Entries.find(id.value);
        return found != m_Entries.end() && found->second.kind == AssetKind::Mesh
            ? static_cast<Mesh*>(found->second.resource.get())
            : nullptr;
    }

    Material* AssetRegistry::TryGetMaterial(AssetId id) const noexcept
    {
        std::lock_guard lock{m_Mutex};
        const auto found = m_Entries.find(id.value);
        return found != m_Entries.end() && found->second.kind == AssetKind::Material
            ? static_cast<Material*>(found->second.resource.get())
            : nullptr;
    }

    Model* AssetRegistry::TryGetModel(AssetId id) const noexcept
    {
        std::lock_guard lock{m_Mutex};
        const auto found = m_Entries.find(id.value);
        return found != m_Entries.end() && found->second.kind == AssetKind::Model
            ? static_cast<Model*>(found->second.resource.get())
            : nullptr;
    }

    std::string AssetRegistry::GetSourceKey(AssetId id) const
    {
        std::lock_guard lock{m_Mutex};
        const auto found = m_Entries.find(id.value);
        return found != m_Entries.end()
            ? found->second.sourceKey
            : std::string{};
    }

    std::string AssetRegistry::GetLocalKey(AssetId id) const
    {
        std::lock_guard lock{m_Mutex};
        const auto found = m_Entries.find(id.value);
        return found != m_Entries.end()
            ? found->second.localKey
            : std::string{};
    }

    void AssetRegistry::Clear() noexcept
    {
        std::lock_guard lock{m_Mutex};
        m_Entries.clear();
        m_StableIds.clear();
    }
}
