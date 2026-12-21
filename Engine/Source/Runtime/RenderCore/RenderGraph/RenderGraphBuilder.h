#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __RENDER_GRAPH_BUILDER_H__
#define __RENDER_GRAPH_BUILDER_H__

#include "RenderGraphTypes.h"
#include "RenderGraphBlackboard.h"

namespace DSM {
    class RenderGraph;
    struct FrameContext;

    // Builder 只在 Pass::Setup 期间有效，并拥有当前 Pass 的临时声明。
    // Setup 结束后由 RenderGraph 一次性接管声明；它不暴露可直接长期持有的物理 RHI 资源。
    class DSM_RUNTIME_API RenderGraphBuilder
    {
    public:
        // 仅用于帧级共享上下文，不应承载整帧资源句柄表。
        RenderGraphBlackboard& GetBlackboard() const noexcept;
        // Setup 阶段读取的帧参数与 Graph::NewFrame 捕获值一致。
        const FrameContext& GetFrame() const noexcept;
        // 用于建立显式 Pass 依赖。
        RGPassHandle GetPassHandle() const noexcept;
        // 取得管线预先声明的最终颜色句柄。
        RGTextureHandle GetFinalOutput() const noexcept;
        RGTextureHandle GetSceneOutput() const noexcept;
        RGTextureHandle GetTemporalOutput() const noexcept;
        TextureDesc GetTextureDesc(RGTextureHandle handle) const;

        RGTextureHandle CreateTexture(const RGTextureResourceDesc& desc);
        // 按名称取得跨帧持久资源；描述变化时由图重建物理对象。
        RGTextureHandle GetPersistentTexture(const char* name, const TextureDesc& desc);
        RGTextureHandle ImportTexture(
            TextureHandle texture,
            const char* name,
            ResourceStates initialState = ResourceStates::Common,
            ResourceStates finalState = ResourceStates::Common);

        RGBufferHandle CreateBuffer(const RGBufferResourceDesc& desc);
        // 持久 Buffer 与持久 Texture 一样由图的持久表跨帧持有。
        RGBufferHandle GetPersistentBuffer(const char* name, const BufferDesc& desc);
        RGBufferHandle ImportBuffer(
            BufferHandle buffer,
            const char* name,
            ResourceStates initialState = ResourceStates::Common,
            ResourceStates finalState = ResourceStates::Common);

        // 访问声明既驱动 Producer/Consumer 依赖，也参与剔除和 Barrier 推导。
        void Read(
            RGTextureHandle handle,
            ResourceStates state,
            TextureSubresourceSet subresources = AllSubresources);
        void Write(
            RGTextureHandle handle,
            ResourceStates state,
            TextureSubresourceSet subresources = AllSubresources);
        void ReadWrite(
            RGTextureHandle handle,
            ResourceStates state,
            TextureSubresourceSet subresources = AllSubresources);
        void Copy(
            RGTextureHandle source,
            RGTextureHandle destination);
        void Resolve(
            RGTextureHandle source,
            RGTextureHandle destination);

        void Read(RGBufferHandle handle, ResourceStates state);
        void Write(RGBufferHandle handle, ResourceStates state);
        void ReadWrite(RGBufferHandle handle, ResourceStates state);
        void Copy(RGBufferHandle source, RGBufferHandle destination);

        // 除记录 Framebuffer 布局外，还会自动登记颜色/深度附件的访问。
        void SetRenderTargets(const RGRenderTargetInfo& targets);
        void AddDependency(RGPassHandle producer);
        // 显式把资源标记为图外输出根；普通图输出优先使用 SetFinalOutput。
        void MarkExternalOutput(RGTextureHandle handle);
        void QueueTextureExtraction(
            RGTextureHandle handle,
            TextureHandle* output,
            ResourceStates finalState = ResourceStates::Common);

        // 有图外副作用但没有普通资源读写时使用。
        void NeverCull() noexcept;

    private:
        friend class RenderGraph;
        RenderGraphBuilder(
            RenderGraph& graph,
            uint32_t passIndex,
            RGPassFlags flags) noexcept
            : m_Graph(graph)
            , m_PassIndex(passIndex)
        {
            m_Declaration.flags = flags;
        }

        RenderGraphBuilder(const RenderGraphBuilder&) = delete;
        RenderGraphBuilder& operator=(const RenderGraphBuilder&) = delete;

        void AddTextureAccess(
            RGTextureHandle handle,
            ResourceStates state,
            RGAccessType type,
            TextureSubresourceSet subresources);
        void AddBufferAccess(
            RGBufferHandle handle,
            ResourceStates state,
            RGAccessType type);
        void MarkHasDeclaration() noexcept;
        RGPassDeclaration Finalize();

        RenderGraph& m_Graph;
        uint32_t m_PassIndex;
        RGPassDeclaration m_Declaration{};
        bool m_Finalized = false;
    };
}

#endif // !__RENDER_GRAPH_BUILDER_H__
