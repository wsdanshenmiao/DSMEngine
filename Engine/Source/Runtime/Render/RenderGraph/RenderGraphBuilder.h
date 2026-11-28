#pragma once
#ifndef __RENDER_GRAPH_BUILDER_H__
#define __RENDER_GRAPH_BUILDER_H__

#include "RenderGraphTypes.h"
#include "Runtime/Graphics/Texture.h"

namespace DSM {
    class RenderGraph;

    // pass 在 Setup 阶段通过它声明资源读写。
    // 声明即图的边：culling、生命周期、屏障应用全部由这些声明驱动。
    class RenderGraphBuilder
    {
    public:
        // 引用帧级命名纹理（公共纹理，由管线在每帧 NewFrame 后声明）。
        // 未声明时返回无效句柄，调用方应检查 Valid()。
        RGTextureHandle FindTexture(const char* name) const;

        // pass 私有 transient 纹理，帧内有效
        RGTextureHandle CreateTexture(const TextureDesc& desc, const char* name);

        // 命名 transient 纹理：同名可被其他 pass 用 FindTexture 引用
        RGTextureHandle CreateNamedTexture(const char* name, const TextureDesc& desc);

        // 跨帧 persistent 纹理（如 TAA history）。同名已存在且 desc 一致时复用，
        // desc 变化（如 resize）时重建。
        RGTextureHandle GetPersistentTexture(const char* name, const TextureDesc& desc);

        // 导入外部创建的纹理（backbuffer、pass 自行管理的纹理等）
        RGTextureHandle ImportTexture(TextureHandle texture, const char* name);

        // 声明读/写及期望的资源状态。ExecutePass 录制前 graph 会把这些状态
        // 喂给 ResourceStateTracker（幂等去重，跨 cmdlist 延续）。
        void Read(RGTextureHandle handle, ResourceStates state);
        void Write(RGTextureHandle handle, ResourceStates state);

        // 标记本 pass 有外部副作用（present、GC 等），culling 永不剔除
        void NeverCull() noexcept;

        // 显式指定某资源在本 pass 退出后的状态，覆盖 Compile 的自动推导。
        // 只在「本 pass 的消费者是不可声明的节点（未迁移的老 pass / pass 内部自提交）」
        // 时才需要——graph 看不到不透明节点的读写，推导会退回到本 pass 自己的状态，
        // 而消费者所在的队列可能无法从该状态出发做转换（如 compute 无法从 RENDER_TARGET 出发）。
        // 能用声明表达的关系一律用 Read/Write，不要用这个。
        void SetExitState(RGTextureHandle handle, ResourceStates state);

        // 声明本 pass 走 graph 执行路径（Setup/ExecutePass + graph 提供的 cmdlist），
        // 但本身不依赖任何纹理（例如只写常量缓冲的光照剔除 pass）。
        // 不调用它且没有任何 Read/Write 时，该 pass 会被当作「不透明节点」走旧的 Render() 路径。
        void UseGraphPath() noexcept;

    private:
        friend class RenderGraph;
        RenderGraphBuilder(RenderGraph& graph, uint32_t passIndex) noexcept
            : m_Graph(graph), m_PassIndex(passIndex) {}

        RenderGraph& m_Graph;
        uint32_t m_PassIndex;
    };
}

#endif // !__RENDER_GRAPH_BUILDER_H__
