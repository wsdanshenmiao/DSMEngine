#pragma once
#ifndef __RENDERER_H__
#define __RENDERER_H__

#include "Component/Component.h"
#include "Collision/BoundingBox.h"
#include "Material.h"

namespace DSM {
    class Renderer : public IComponent
    {
    public:
        Renderer(std::shared_ptr<GameObjectImpl> gameObject)
            : IComponent(gameObject) {}
        Renderer(const Renderer&) = delete;
        Renderer& operator=(const Renderer&) = delete;
        Renderer(Renderer&&) noexcept = default;
        Renderer& operator=(Renderer&&) noexcept = default;
        virtual ~Renderer() = default;

        const Math::AxisAlignedBox& GetLocalBounds() const noexcept { return m_LocalBounds; }
        void SetLocalBounds(const Math::AxisAlignedBox& localBounds) noexcept { m_LocalBounds = localBounds; SetDirty(true); }

        std::shared_ptr<Material> GetMaterial(size_t index) const noexcept
        { return index < m_Materials.size() ? m_Materials[index] : nullptr; }
        const std::vector<std::shared_ptr<Material>>& GetMaterials() const noexcept { return m_Materials; }
        void SetMaterial(size_t index, const std::shared_ptr<Material>& material)
        {
            if(index >= m_Materials.size()) {
                m_Materials.resize(index + 1);
            }
            m_Materials[index] = material;
            SetDirty(true);
        }
        void SetMaterials(std::vector<std::shared_ptr<Material>> materials)
        {
            m_Materials = std::move(materials);
            SetDirty(true);
        }

        inline uint32_t GetRenderLayer() const noexcept { return m_RenderLayer; }
        inline void SetRenderLayer(uint32_t layer) noexcept { m_RenderLayer = layer; SetDirty(true); }

        inline bool CastShadow() const noexcept { return m_CastShadow; }
        inline void SetCastShadow(bool castShadow) noexcept { m_CastShadow = castShadow; SetDirty(true); }
        inline bool ReceiveShadow() const noexcept { return m_ReceiveShadow; }
        inline void SetReceiveShadow(bool receiveShadow) noexcept { m_ReceiveShadow = receiveShadow; SetDirty(true); }

        inline bool IsEnabled() const noexcept { return m_Enabled; }
        inline void SetEnabled(bool enabled) noexcept { m_Enabled = enabled; SetDirty(true); }

    protected:
        // 局部空间的包围盒（世界包围盒由当前变换派生）
        Math::AxisAlignedBox m_LocalBounds{};
        std::vector<std::shared_ptr<Material>> m_Materials{};
        uint32_t m_RenderLayer = 0;
        bool m_CastShadow = true;
        bool m_ReceiveShadow = true;
        bool m_Enabled = true;
    };
}
#endif // !__RENDERER_H__
