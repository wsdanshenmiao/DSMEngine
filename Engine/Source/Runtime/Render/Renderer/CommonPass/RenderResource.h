#pragma once
#ifndef __RENDERRESOURCE_H__
#define __RENDERRESOURCE_H__

#include "Runtime/Framework/Component/Light.h"
#include "Runtime/Render/Renderer/GraphicsRenderer.h"
#include "Runtime/Render/Shader/ShaderCache.h"
#include "Shaders/Common/ResourceData.h"
#include "Runtime/Framework/Scene.h"
#include "Runtime/Math/Collision/BVH.h"
#include "Runtime/Utils/Singleton.h"
#include "Runtime/Utils/LinearAllocator.h"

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

        inline TextureHandle& GetNoiseTexture() noexcept { return m_NoiseTexture; }

        inline BindingLayoutHandle& GetTextureBindlessLayout() noexcept { return m_TextureBindlessLayout; }
        inline DescriptorTableHandle& GetTextureBindlessTable() noexcept { return m_TextureBindlessTable; }

        inline const auto& GetNoBoundsObjects() noexcept { return m_NoBoundsObjects; }
        inline const auto& GetObjectInFrustum() noexcept { return m_ObjInFrustum; }
        inline const auto& GetOpaqueObjects() noexcept { return m_OpaqueObjects; }
        inline const auto& GetTransparentObjects() noexcept { return m_TransparentObjects; }
        inline const auto& GetObjectIndex() noexcept { return m_ObjectIndex; }
        inline const auto& GetLastFrameObjectIndex() noexcept { return m_LastFrameObjectIndex; }
        inline const auto& GetObjectMaterialIndex() noexcept { return m_ObjectMaterialIndex; }

        inline Math::BVHTree& GetBVH() noexcept { return m_BVH; }

        inline void SetCommonSampler(SamplerSlot slot, SamplerHandle sampler)
        {
            m_CommonSamplers[(size_t)slot] = sampler;
        }
        void UpdateRenderResource(const Camera& camera);


    private:
        void CreateSamplers(IDevice* device);
        void CreateNoiseTexture(IDevice* device);

    private:
        IDevice* m_Device = nullptr;

        TextureHandle m_NoiseTexture{};
        std::array<SamplerHandle, (size_t)SamplerSlot::Count> m_CommonSamplers;

        // BVH 树，包含场景中所有的 MeshRenderer 组件对应的物体
        Math::BVHTree m_BVH;
        // 没有包围盒的物体列表
        std::vector<std::shared_ptr<GameObject>> m_NoBoundsObjects{};
        // 不透明的物体列表
        std::vector<std::shared_ptr<GameObject>> m_OpaqueObjects{};
        // 透明的物体列表
        std::vector<std::shared_ptr<GameObject>> m_TransparentObjects{};
        // 当前帧在相机视锥内的物体列表
        std::vector<std::shared_ptr<GameObject>> m_ObjInFrustum{};
        // 物体的全局索引
        std::unordered_map<std::shared_ptr<GameObject>, size_t> m_ObjectIndex{};
        // 物体上一帧的全局索引
        std::unordered_map<std::shared_ptr<GameObject>, size_t> m_LastFrameObjectIndex{};
        // 物体对应的材质索引列表
        std::unordered_map<std::shared_ptr<GameObject>, std::vector<size_t>> m_ObjectMaterialIndex{};
        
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
        std::unordered_map<std::shared_ptr<Material>, size_t> m_MaterialMap{};
        // BVH 差集用的存活集合与待删节点列表，避免每帧按值复制整张叶子表
        std::unordered_set<std::shared_ptr<GameObject>> m_AliveObjects{};
        std::vector<std::shared_ptr<Math::BVHTree::BVHNode>> m_NodesToErase{};
    };


} // namespace DSM

#endif
