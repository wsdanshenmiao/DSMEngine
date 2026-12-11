#pragma once
#ifndef __RENDER_GRAPH_H__
#define __RENDER_GRAPH_H__

#include "RenderGraphBuilder.h"
#include "RenderGraphBlackboard.h"
#include "RenderGraphContext.h"
#include "RenderGraphPass.h"
#include "RenderGraphTypes.h"
#include "RGResourcePoolTraits.h"
#include "Runtime/Render/Renderer/FrameContext.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace DSM {
    class GraphicsRenderer;
    class IDevice;

    class RenderGraph
    {
    public:
        RenderGraph() = default;
        ~RenderGraph() = default;
        RenderGraph(const RenderGraph&) = delete;
        RenderGraph& operator=(const RenderGraph&) = delete;

        // 清理上一帧的节点和编译结果，但保留 Persistent 资源与物理资源池。
        void NewFrame(IDevice* device, const FrameContext& frame);
        // 彻底释放图内持久缓存；Resize 优先使用 ResetResourcePools。
        void Clear() noexcept;

        RenderGraphBlackboard& GetBlackboard() noexcept { return m_Blackboard; }
        RenderGraphBlackboard& GetBlackboard() const noexcept { return m_Blackboard; }

        // 以下 Create 只登记 CPU 侧描述，物理对象在 Execute 前统一分配。
        RGTextureHandle CreateTexture(const RGTextureResourceDesc& desc);
        RGTextureHandle ImportTexture(
            TextureHandle texture,
            const char* name,
            ResourceStates initialState = ResourceStates::Common,
            ResourceStates finalState = ResourceStates::Common);
        RGTextureHandle GetPersistentTexture(const char* name, const TextureDesc& desc);

        RGBufferHandle CreateBuffer(const RGBufferResourceDesc& desc);
        RGBufferHandle ImportBuffer(
            BufferHandle buffer,
            const char* name,
            ResourceStates initialState = ResourceStates::Common,
            ResourceStates finalState = ResourceStates::Common);
        RGBufferHandle GetPersistentBuffer(const char* name, const BufferDesc& desc);

        // Setup 立即执行并提交资源声明；Execute 延迟到 Execute 阶段。
        void AddPass(
            std::string name,
            RGPassSetupFunction setup,
            RGPassExecuteFunction execute = {});
        void AddPass(
            std::string name,
            CommandQueueType queue,
            RGPassFlags flags,
            RGPassSetupFunction setup,
            RGPassExecuteFunction execute = {});

        // Compile 只生成依赖、剔除、生命周期、Barrier 和批次计划，不提交 GPU 命令。
        void Compile();
        // Execute 统一分配资源、录制批次、处理跨队列 fence 并导出最终颜色。
        FrameGraphOutput Execute(GraphicsRenderer& renderer);

        void SetDumpCompileInfo(bool enable) noexcept { m_DumpCompileInfo = enable; }
        void SetSceneOutput(RGTextureHandle handle) noexcept { m_SceneOutput = handle; }
        RGTextureHandle GetSceneOutput() const noexcept { return m_SceneOutput; }
        void SetTemporalOutput(RGTextureHandle handle) noexcept { m_TemporalOutput = handle; }
        RGTextureHandle GetTemporalOutput() const noexcept { return m_TemporalOutput; }
        void SetFinalOutput(RGTextureHandle handle) noexcept { m_FinalOutput = handle; }
        RGTextureHandle GetFinalOutput() const noexcept { return m_FinalOutput; }

        TextureHandle GetPhysicalTexture(RGTextureHandle handle) const;
        BufferHandle GetPhysicalBuffer(RGBufferHandle handle) const;
        TextureDesc GetTextureDesc(RGTextureHandle handle) const;
        BufferDesc GetBufferDesc(RGBufferHandle handle) const;

        const RGCompiledGraph& GetCompiledGraph() const noexcept { return m_CompiledGraph; }
        const RGCompileStats& GetCompileStats() const noexcept { return m_CompileStats; }
        const RGTexturePool::Stats& GetTexturePoolStats() const noexcept
        {
            return m_TexturePool.GetStats();
        }
        const RGBufferPool::Stats& GetBufferPoolStats() const noexcept
        {
            return m_BufferPool.GetStats();
        }
        // Resize 或设备重建时同时丢弃 Texture/Buffer 物理池和 Framebuffer 缓存。
        void ResetResourcePools() noexcept
        {
            m_TexturePool.Reset();
            m_BufferPool.Reset();
            m_FramebufferCache.clear();
        }
        void ResetTexturePool() noexcept { ResetResourcePools(); }

        size_t GetPassCount() const noexcept { return m_Passes.size(); }
        size_t GetAlivePassCount() const noexcept;
        size_t GetLastCrossQueueWaitCount() const noexcept { return m_LastWaitCount; }
        std::vector<std::string> GetCulledPassNames() const;
        void DumpLifetimes() const;

    private:
        friend class RenderGraphBuilder;
        friend class RenderGraphContext;

        struct TextureNode
        {
            RGTextureResourceDesc resource{};
            TextureHandle physical{};
            // producer 始终指向当前版本的生产 Pass，用于反向剔除。
            int producer = -1;
            bool externalOutput = false;
            TextureHandle* extractionOutput = nullptr;
            ResourceStates extractionFinalState = ResourceStates::Unknown;
            ResourceStates firstState = ResourceStates::Unknown;
            ResourceStates currentState = ResourceStates::Unknown;
            uint32_t version = 0; // 当前帧内的写入版本计数
        };

        struct BufferNode
        {
            RGBufferResourceDesc resource{};
            BufferHandle physical{};
            // Buffer 共用同一套 Producer 语义，但尚未生成独立 Barrier Plan。
            int producer = -1;
            bool externalOutput = false;
            ResourceStates currentState = ResourceStates::Unknown;
        };

        struct PassNode
        {
            std::string name{};
            CommandQueueType queue = CommandQueueType::Graphics;
            RGPassDeclaration declaration{};
            RGPassExecuteFunction execute{};
            std::vector<uint32_t> producers{}; // 当前 Pass 依赖的上游 Pass
            bool culled = false;
            // Culling 的派生根状态，不能覆盖 Builder 提交的原始声明。
            bool externalOutput = false;
        };

        struct PersistentEntry
        {
            RGTextureResourceDesc resource{};
            TextureHandle physical{};
        };

        struct PersistentBufferEntry
        {
            RGBufferResourceDesc resource{};
            BufferHandle physical{};
        };

        struct FramebufferCacheEntry
        {
            // 描述中直接包含物理附件，因此同一个逻辑 RT 的不同帧槽会分开缓存。
            FramebufferDesc desc{};
            FramebufferHandle framebuffer{};
        };

        void CommitPassDeclaration(uint32_t passIndex, RGPassDeclaration declaration);
        void AddPassImpl(
            std::string name,
            CommandQueueType queue,
            RGPassFlags flags,
            RGPassSetupFunction setup,
            RGPassExecuteFunction execute);
        bool IsTextureDeclaredByPass(uint32_t passIndex, RGTextureHandle handle) const;
        bool IsBufferDeclaredByPass(uint32_t passIndex, RGBufferHandle handle) const;

        void AddProducer(PassNode& pass, int producer) const;
        void BuildDependenciesAndCull();
        void BuildBatchPlan();
        void BuildBarrierPlan();
        void AllocateResources(GraphicsRenderer& renderer);
        FramebufferHandle GetOrCreateFramebuffer(
            GraphicsRenderer& renderer,
            const RGRenderTargetInfo& targets);
        uint32_t AddTextureNode(RGTextureResourceDesc resource, TextureHandle physical = nullptr);
        uint32_t AddBufferNode(RGBufferResourceDesc resource, BufferHandle physical = nullptr);

        FrameContext m_Frame{};
        mutable RenderGraphBlackboard m_Blackboard{};
        IDevice* m_Device = nullptr;
        std::vector<PassNode> m_Passes{};
        std::vector<TextureNode> m_Textures{};
        std::vector<BufferNode> m_Buffers{};
        std::unordered_map<std::string, uint32_t> m_NamedTextures{};
        std::unordered_map<std::string, PersistentEntry> m_Persistent{};
        std::unordered_map<std::string, PersistentBufferEntry> m_PersistentBuffers{};
        std::vector<FramebufferCacheEntry> m_FramebufferCache{};
        // 两类池都按 frames-in-flight 分槽，避免复用 GPU 尚未完成的物理对象。
        RGTexturePool m_TexturePool{};
        RGBufferPool m_BufferPool{};
        RGCompiledGraph m_CompiledGraph{};
        RGCompileStats m_CompileStats{};
        std::vector<RGTextureExtraction> m_Extractions{};
        RGTextureHandle m_SceneOutput{};
        RGTextureHandle m_TemporalOutput{};
        RGTextureHandle m_FinalOutput{};
        size_t m_LastWaitCount = 0;
        bool m_DumpCompileInfo = false;
        bool m_Compiled = false;
        std::string m_LastCulledSummary{};
    };
}

#endif // !__RENDER_GRAPH_H__
