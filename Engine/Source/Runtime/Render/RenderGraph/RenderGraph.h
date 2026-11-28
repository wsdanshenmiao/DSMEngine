#pragma once
#ifndef __RENDER_GRAPH_H__
#define __RENDER_GRAPH_H__

#include "RenderGraphTypes.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphContext.h"
#include "RGTexturePool.h"
#include "Runtime/Render/Renderer/FrameContext.h"
#include "Runtime/Graphics/Texture.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace DSM {
    class GraphicsRenderer;
    class IDevice;
    struct IRenderPass;

    // RenderGraph：一帧内 pass 与纹理资源的声明、编译与执行。
    //
    // 三阶段：
    //   1. Setup   —— NewFrame 声明帧级命名纹理；AddPass 调 pass->Setup(builder)，
    //               pass 声明读写。未覆写 Setup 的 pass 是「不透明节点」，
    //               走旧的独立提交路径（迁移期回退）。
    //   2. Compile —— 引用计数 culling（写集全无人读且无 NeverCull 的 pass 被剔除，
    //               级联递减上游引用）+ 资源生命周期 [firstUse, lastUse] 计算。
    //   3. Execute —— 按队列分段执行：录制前把 pass 声明的期望状态喂给
    //               ResourceStateTracker（Device 级持久，幂等去重），段间按 fence 等待。
    //
    // 不拓扑排序：注册顺序即执行顺序（与 FrameGraph/RDG 一致）。
    class RenderGraph
    {
    public:
        RenderGraph() = default;
        ~RenderGraph() = default;
        RenderGraph(const RenderGraph&) = delete;
        RenderGraph& operator=(const RenderGraph&) = delete;

        // ---- 帧循环 ----
        void NewFrame(IDevice* device, const FrameContext& frame);
        // 声明帧级命名纹理（公共纹理），物理资源为外部已建纹理。
        // 同名重复声明返回同一节点。
        RGTextureHandle DeclareNamedTexture(const char* name, TextureHandle physical);
        // 创建帧级命名 transient 纹理（graph 持有物理资源），同名返回同一节点
        RGTextureHandle CreateNamedTexture(const char* name, const TextureDesc& desc);
        // 注册 pass 并调用其 Setup（若覆写）
        void AddPass(IRenderPass& pass);
        void Compile();
        uint64_t Execute(GraphicsRenderer& renderer);
        void Clear() noexcept;

        // 打开后 Compile 时打印剔除名单与资源生命周期表（验证用，会刷屏，仅供 smoke）
        void SetDumpCompileInfo(bool enable) noexcept { m_DumpCompileInfo = enable; }

        // ---- 资源解析（builder/context 用）----
        TextureHandle GetPhysicalTexture(RGTextureHandle handle) const;

        // ---- transient 池统计 ----
        const RGTexturePool::Stats& GetTexturePoolStats() const noexcept { return m_TexturePool.GetStats(); }
        void ResetTexturePool() noexcept { m_TexturePool.Reset(); }

        // ---- 验证与统计 ----
        size_t GetPassCount() const noexcept { return m_Passes.size(); }
        size_t GetAlivePassCount() const noexcept;
        size_t GetLastCrossQueueWaitCount() const noexcept { return m_LastWaitCount; }
        std::vector<std::string> GetCulledPassNames() const;
        // 打印资源生命周期表，供与读写矩阵人工核对
        void DumpLifetimes() const;

    private:
        friend class RenderGraphBuilder;
        friend class RenderGraphContext;

        struct PassNode
        {
            IRenderPass* pass = nullptr;          // 不持有所有权，管线持有 pass
            std::string name;
            CommandQueueType queue = CommandQueueType::Graphics;
            std::vector<RGTextureAccess> accesses{};
            bool neverCull = false;
            bool culled = false;
            bool hasDeclaration = false;          // false = 不透明节点（旧路径回退）
        };

        struct TextureNode
        {
            std::string name;
            TextureDesc desc{};
            TextureHandle physical{};
            RGResourceKind kind = RGResourceKind::Imported;
            int producer = -1;                    // 写它的 pass 序（-1 = 外部）
            int firstUse = INT32_MAX;
            int lastUse = -1;
            uint32_t readCount = 0;
        };

        struct PersistentEntry
        {
            TextureDesc desc{};
            TextureHandle physical{};
        };

        // builder 的回调实现
        RGTextureHandle FindTexture(uint32_t passIndex, const char* name) const;
        RGTextureHandle CreateTexture(uint32_t passIndex, const TextureDesc& desc, const char* name);
        RGTextureHandle GetPersistentTexture(uint32_t passIndex, const char* name, const TextureDesc& desc);
        RGTextureHandle ImportTexture(uint32_t passIndex, TextureHandle texture, const char* name);
        void AddAccess(uint32_t passIndex, RGTextureHandle handle, ResourceStates state, bool isWrite);
        void MarkNeverCull(uint32_t passIndex) noexcept;
        void SetPassExitState(uint32_t passIndex, RGTextureHandle handle, ResourceStates state);
        void MarkHasDeclaration(uint32_t passIndex) noexcept { m_Passes[passIndex].hasDeclaration = true; }
        // context 的句柄校验
        bool IsDeclaredByPass(uint32_t passIndex, RGTextureHandle handle) const;

        uint32_t AddTextureNode(std::string name, TextureDesc desc,
            TextureHandle physical, RGResourceKind kind);

        FrameContext m_Frame{};
        IDevice* m_Device = nullptr;
        std::vector<PassNode> m_Passes{};
        std::vector<TextureNode> m_Textures{};
        std::unordered_map<std::string, uint32_t> m_NamedTextures{};          // 帧内
        std::unordered_map<std::string, PersistentEntry> m_Persistent{};      // 跨帧
        RGTexturePool m_TexturePool{};
        size_t m_LastWaitCount = 0;
        bool m_DumpCompileInfo = false;
        std::string m_LastCulledSummary{};   // 剔除名单变化时才打印，避免逐帧刷屏
    };
}

#endif // !__RENDER_GRAPH_H__
