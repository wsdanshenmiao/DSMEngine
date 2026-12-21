#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __RENDER_GRAPH_CONTEXT_H__
#define __RENDER_GRAPH_CONTEXT_H__

#include "RenderGraphTypes.h"
#include "RenderGraphBlackboard.h"
#include "Runtime/Render/Renderer/FrameContext.h"
#include "Runtime/Graphics/Texture.h"

namespace DSM {
    class GraphicsRenderer;
    class RenderGraph;
    struct ICommandList;

    // ExecutePass 的执行上下文：命令列表、帧数据与物理资源解析。
    class DSM_RUNTIME_API RenderGraphContext
    {
    public:
        ICommandList& GetCommandList() const noexcept { return m_CmdList; }
        GraphicsRenderer& GetRenderer() const noexcept { return m_Renderer; }
        const FrameContext& GetFrame() const noexcept { return m_Frame; }
        // 与 Setup 阶段使用同一个帧级共享上下文。
        RenderGraphBlackboard& GetBlackboard() const noexcept;
        RGPassHandle GetPassHandle() const noexcept;

        // 解析物理资源。只能解析本 pass 在 Setup 声明过的句柄；
        // 解析未声明句柄会触发断言——「声明与使用一致」是可检查的不变量。
        TextureHandle GetTexture(RGTextureHandle handle) const;
        BufferHandle GetBuffer(RGBufferHandle handle) const;
        IFramebuffer* GetFramebuffer() const noexcept { return m_Framebuffer; }

    private:
        friend class RenderGraph;
        RenderGraphContext(GraphicsRenderer& renderer, ICommandList& cmdList,
            const FrameContext& frame, const RenderGraph& graph, uint32_t passIndex,
            IFramebuffer* framebuffer = nullptr) noexcept
            : m_Renderer(renderer), m_CmdList(cmdList), m_Frame(frame),
              m_Graph(graph), m_PassIndex(passIndex), m_Framebuffer(framebuffer) {}

        GraphicsRenderer& m_Renderer;
        ICommandList& m_CmdList;
        const FrameContext& m_Frame;
        const RenderGraph& m_Graph;
        uint32_t m_PassIndex;
        IFramebuffer* m_Framebuffer = nullptr;
    };
}

#endif // !__RENDER_GRAPH_CONTEXT_H__
