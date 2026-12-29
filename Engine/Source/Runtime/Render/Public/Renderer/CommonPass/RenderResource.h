#pragma once
#ifndef __RENDERRESOURCE_H__
#define __RENDERRESOURCE_H__

#include "Material.h"
#include "Mesh.h"
#include "Renderer/GraphicsRenderer.h"
#include "Renderer/CommonPass/RenderWorldData.h"
#include "Shader/ShaderCache.h"
#include "Shaders/Common/ResourceData.h"
#include "Collision/BVH.h"
#include "Utils/Singleton.h"
#include "Utils/LinearAllocator.h"

#include <array>
#include <unordered_set>

namespace DSM {
    class RenderGraphBuilder;
    class RenderGraphContext;

    enum class SamplerSlot : uint8_t
    {
        PointWrap = 0,
        LinearWrap,
        AnisoWrap,
        PointClamp,
        LinearClamp,
        AnisoClamp,
        PointBorder,
        LinearBorder,
        Shadow,
        Count
    };

    // 场景级长期资源容器：Sampler、Bindless、BVH、Mesh/Material 上传等。
    // 帧内 Color/Depth/GBuffer 等资源必须由图创建和持有。
    class RenderResource : public Singleton<RenderResource>
    {
    public:
        struct RenderObject
        {
            EntityId entity{};
            Mesh* mesh{};
            std::vector<Material*> subMeshMaterials{};
            bool castShadow = true;
            bool transparent = false;
        };

        static RenderResource& GetInstance();
        static void Create(IDevice* device);
        static void Destroy();

        inline SamplerHandle& GetCommonSampler(SamplerSlot slot)
        {
            return m_CommonSamplers[static_cast<size_t>(slot)];
        }
        inline SamplerHandle& GetCommonSampler(size_t slot)
        {
            assert(slot < (size_t)SamplerSlot::Count);
            return m_CommonSamplers[slot];
        }
        inline BufferHandle& GetMeshBuffer() noexcept { return m_MeshBuffer; }
        inline BufferHandle& GetLastFrameMeshBuffer() noexcept { return m_LastFrameMeshBuffer; }
        inline BufferHandle& GetMaterialBuffer() noexcept { return m_MaterialBuffer; }

        inline BindingLayoutHandle& GetTextureBindlessLayout() noexcept { return m_TextureBindlessLayout; }
        inline DescriptorTableHandle& GetTextureBindlessTable() noexcept { return m_TextureBindlessTable; }

        inline const auto& GetNoBoundsObjects() const noexcept { return m_NoBoundsObjects; }
        inline const auto& GetObjectInFrustum() const noexcept { return m_ObjInFrustum; }
        inline const auto& GetOpaqueObjects() const noexcept { return m_OpaqueObjects; }
        inline const auto& GetTransparentObjects() const noexcept { return m_TransparentObjects; }
        inline const auto& GetObjectIndex() const noexcept { return m_ObjectIndex; }
        inline const auto& GetLastFrameObjectIndex() const noexcept { return m_LastFrameObjectIndex; }
        inline const auto& GetObjectMaterialIndex() const noexcept { return m_ObjectMaterialIndex; }
        inline const auto& GetRenderObjects() const noexcept { return m_RenderObjects; }
        inline const auto& GetRenderWorldData() const noexcept { return m_RenderWorldData; }
        const RenderObject* FindRenderObject(EntityId entity) const noexcept;

        inline Math::BVHTree& GetBVH() noexcept { return m_BVH; }

        inline void SetCommonSampler(SamplerSlot slot, SamplerHandle sampler)
        {
            m_CommonSamplers[(size_t)slot] = sampler;
        }
        void UpdateRenderResource(const Camera& camera, WorldHandle world);
        uint64_t GetExtractionEpoch() const noexcept { return m_ExtractionEpoch; }
        void InvalidateExtractionIdentity() noexcept { m_ActiveWorldValue = 0; }


    private:
        void CreateSamplers(IDevice* device);

    private:
        IDevice* m_Device = nullptr;

        std::array<SamplerHandle, (size_t)SamplerSlot::Count> m_CommonSamplers;

        // BVH 树，叶子键只保存 EntityId。
        Math::BVHTree m_BVH;
        // 没有包围盒的物体列表
        std::vector<EntityId> m_NoBoundsObjects{};
        // 不透明的物体列表
        std::vector<EntityId> m_OpaqueObjects{};
        // 透明的物体列表
        std::vector<EntityId> m_TransparentObjects{};
        // 当前帧在相机视锥内的物体列表
        std::vector<EntityId> m_ObjInFrustum{};
        // 物体的全局索引
        std::unordered_map<EntityId, size_t, EntityIdHash> m_ObjectIndex{};
        // 物体上一帧的全局索引
        std::unordered_map<EntityId, size_t, EntityIdHash> m_LastFrameObjectIndex{};
        // 物体对应的材质索引列表
        std::unordered_map<EntityId, std::vector<size_t>, EntityIdHash> m_ObjectMaterialIndex{};
        // 当前帧渲染对象快照，渲染 Pass 只读取这里的数据
        std::vector<RenderObject> m_RenderObjects{};
        std::unordered_map<EntityId, size_t, EntityIdHash> m_RenderObjectIndex{};

        BufferHandle m_MeshBuffer{};
        BufferHandle m_LastFrameMeshBuffer{};
        BufferHandle m_MaterialBuffer{};

        std::unordered_map<TextureHandle, size_t> m_Textures{};

        BindingLayoutHandle m_TextureBindlessLayout{};
        DescriptorTableHandle m_TextureBindlessTable{};

        // ---- 每帧复用的容器 ----
        // 原先 UpdateRenderResource 用函数内局部 vector/map，每帧重新分配；
        // 改为成员后 clear() 复用容量。
        std::vector<ShaderResource::MeshData> m_MeshData{};
        std::vector<ShaderResource::MaterialData> m_MaterialData{};
        RenderWorldData m_RenderWorldData{};
        std::unordered_map<Material*, size_t> m_MaterialMap{};
        std::shared_ptr<Material> m_DefaultMaterial{};
        // BVH 差集用的存活集合与待删节点列表，避免每帧按值复制整张叶子表
        std::unordered_set<EntityId, EntityIdHash> m_AliveObjects{};
        std::vector<std::shared_ptr<Math::BVHTree::BVHNode>> m_NodesToErase{};
        uint64_t m_ActiveWorldValue{};
        uint64_t m_ExtractionEpoch{};
    };


} // namespace DSM

#endif
