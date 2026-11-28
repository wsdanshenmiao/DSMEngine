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

struct IRenderPass
{
    virtual ~IRenderPass() = default;

    // pass 自行创建并录制 command list，返回本次提交的 fence（0 表示未提交）。
    // 旧路径：未迁移到 RenderGraph 的 pass 走这里（不透明节点）。
    virtual uint64_t Render(DSM::GraphicsRenderer& renderer, float deltaTime) = 0;

    // RenderGraph 声明阶段：通过 builder 声明本 pass 读写的纹理与期望状态。
    // 默认空实现 = 不透明节点：不参与 culling 与自动屏障，走旧 Render 路径。
    // 覆写本方法的 pass 必须同时覆写 ExecutePass。
    virtual void Setup(RenderGraphBuilder&) {}

    // RenderGraph 执行阶段：在 graph 提供的 cmdlist 上录制命令。
    // 资源一律经 ctx.GetTexture() 解析，只能使用 Setup 声明过的句柄。
    virtual void ExecutePass(RenderGraphContext&) {}

    // 声明本 pass 提交所用的命令队列。帧图据此按「连续同队列」分段，
    // 在队列切换处自动插入跨队列等待，取代原先各 pass 内手写的 fence 同步。
    virtual CommandQueueType GetQueueType() const noexcept { return CommandQueueType::Graphics; }

    virtual void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height) = 0;
};

enum class CommonTextureSlot : uint32_t
{
	Color = 0,
	Depth,
	Normal,             // 视图空间下的法线，octahedral 编码 (RG16_SNORM)
	Noise,
	SSAO,
	DirectionalShadowMap,
	OtherShadowMap,
	MotionVector,
	AlbedoMetallic,     // Deferred GBuffer: albedo.rgb (R11G11B10_FLOAT)
	MaterialAttributes, // Deferred GBuffer: roughness.r, occlusion.g, emissiveLuma.b, metallic.a (RGBA8_UNORM)
	Count
};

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
        inline TextureHandle& GetCommonTexture(CommonTextureSlot slot)
        {
            return m_CommonTextures[static_cast<size_t>(slot)];
        }
        inline TextureHandle& GetCommonTexture(size_t slot)
        {
            assert(slot < (size_t)CommonTextureSlot::Count);
            return m_CommonTextures[slot];
        }

        inline BufferHandle& GetMeshBuffer() noexcept { return m_MeshBuffer; }
        inline BufferHandle& GetLastFrameMeshBuffer() noexcept { return m_LastFrameMeshBuffer; }
        inline BufferHandle& GetMaterialBuffer() noexcept { return m_MaterialBuffer; }

        inline FramebufferHandle& GetFramebuffer() noexcept { return m_Framebuffer; }
        inline FramebufferHandle& GetGBufferFramebuffer() noexcept { return m_GBufferFramebuffer; }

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
        inline void SetCommonTexture(CommonTextureSlot slot, TextureHandle texture)
        {
            m_CommonTextures[(size_t)slot] = texture;
        }

        void UpdateRenderResource(const Camera& camera);

        void OnResize(DSM::GraphicsRenderer& renderer, uint32_t width, uint32_t height);


    private:
        void CreateSamplers(IDevice* device);
        void CreateNoiseTexture(IDevice* device);

    private:
        IDevice* m_Device = nullptr;

	FramebufferHandle m_Framebuffer{};
	FramebufferHandle m_GBufferFramebuffer{};

	std::array<TextureHandle, (size_t)CommonTextureSlot::Count> m_CommonTextures;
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
