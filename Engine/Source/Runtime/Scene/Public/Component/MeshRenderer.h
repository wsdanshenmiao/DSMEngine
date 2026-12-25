#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "Collision/BoundingBox.h"
#include "ComponentTypeIds.h"

#include <memory>
#include <vector>

namespace DSM
{
    class Material;
    struct Mesh;
    struct Model;

    class DSM_SCENE_API MeshRenderer
    {
    public:
        static constexpr ComponentTypeId TypeId = ComponentTypeIds::MeshRenderer;

        MeshRenderer() = default;

        bool IsValid() const noexcept;
        bool IsEnabled() const noexcept;
        bool CastShadow() const noexcept;
        bool ReceiveShadow() const noexcept;
        uint32_t GetRenderLayer() const noexcept;
        Math::AxisAlignedBox GetLocalBounds() const noexcept;
        Math::AxisAlignedBox GetWorldBounds() const noexcept;
        std::shared_ptr<Mesh> GetMesh() const noexcept;
        std::shared_ptr<Model> GetModel() const noexcept;
        size_t GetMaterialCount() const noexcept;
        std::shared_ptr<Material> GetMaterial(size_t index) const noexcept;
        size_t GetMaterialIndex(size_t subMeshIndex) const noexcept;
        size_t GetMaterialIndexOrDefault(size_t subMeshIndex) const noexcept;

        void SetEnabled(bool enabled) noexcept;
        void SetCastShadow(bool castShadow) noexcept;
        void SetReceiveShadow(bool receiveShadow) noexcept;
        void SetRenderLayer(uint32_t layer) noexcept;
        void SetLocalBounds(Math::AxisAlignedBox bounds) noexcept;
        void SetMesh(std::shared_ptr<Mesh> mesh) noexcept;
        void SetModel(std::shared_ptr<Model> model) noexcept;
        void SetMaterials(std::vector<std::shared_ptr<Material>> materials) noexcept;
        void SetMaterial(size_t index, std::shared_ptr<Material> material) noexcept;
        void SetMaterialIndex(size_t subMeshIndex, size_t materialIndex) noexcept;

    private:
        friend class GameObject;
        explicit MeshRenderer(ComponentHandle handle) noexcept
            : m_Handle(handle) {}

        ComponentHandle m_Handle{};
    };
}
