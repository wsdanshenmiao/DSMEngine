#include "RenderGraph.h"

#include "Runtime/Core/Macro.h"
#include "Runtime/Graphics/Device.h"
#include "Runtime/Graphics/CommandList.h"
#include "Runtime/Render/Renderer/CommonPass/RenderResource.h"

#include <algorithm>
#include <typeinfo>

namespace DSM {

    namespace {
        // MSVC 下 typeid(T).name() 形如 "class DSM::SkyboxPass"，截取最后一段
        std::string ShortTypeName(const IRenderPass& pass)
        {
            std::string name = typeid(pass).name();
            const auto pos = name.find_last_of(':');
            return pos == std::string::npos ? name : name.substr(pos + 1);
        }

        // compute 队列的 command list 无法表达 graphics-only 状态位
        // （PIXEL_SHADER_RESOURCE / RENDER_TARGET / DEPTH_* 等）：D3D12 会在提交时把它们
        // 掩成 COMMON / NON_PIXEL_SHADER_RESOURCE（见 CommandList::CommitBarriers 的
        // filterComputeQueueStates）。一旦真的发出这种 barrier，GPU 实际状态就与
        // ResourceStateTracker 的记录分叉，下一次 graphics 侧的转换会以错误的前置状态
        // 生成 barrier。因此 compute pass 的退出转换若落在这些状态上，就不做转换——让下一个
        // graphics pass 用正确的「前置状态」完成转换（tracker 记录始终是真实的）。
        bool IsGraphicsOnlyState(ResourceStates state) noexcept
        {
            constexpr ResourceStates graphicsOnly =
                ResourceStates::ShaderResource
                | ResourceStates::RenderTarget
                | ResourceStates::DepthWrite
                | ResourceStates::DepthRead
                | ResourceStates::StreamOut
                | ResourceStates::ResolveDest
                | ResourceStates::ResolveSource
                | ResourceStates::Present
                | ResourceStates::VertexBuffer
                | ResourceStates::IndexBuffer
                | ResourceStates::IndirectArgument
                | ResourceStates::ShadingRateSurface;
            return HasFlags(state, graphicsOnly);
        }

        // persistent 资源重建判断：只比较决定内存布局的字段，
        // debugName / initialState / clearValue 不影响兼容性
        bool TextureLayoutEquals(const TextureDesc& a, const TextureDesc& b) noexcept
        {
            return a.width == b.width && a.height == b.height && a.depth == b.depth
                && a.arraySize == b.arraySize && a.mipLevels == b.mipLevels
                && a.sampleCount == b.sampleCount && a.sampleQuality == b.sampleQuality
                && a.format == b.format && a.dimension == b.dimension
                && a.isRenderTarget == b.isRenderTarget && a.isUAV == b.isUAV
                && a.isTypeless == b.isTypeless;
        }
    }

    // ------------------------------------------------------------------
    // 帧循环
    // ------------------------------------------------------------------

    void RenderGraph::NewFrame(IDevice* device, const FrameContext& frame)
    {
        m_Device = device;
        m_Frame = frame;
        m_Passes.clear();
        m_Textures.clear();
        m_NamedTextures.clear();
        m_LastWaitCount = 0;
        // transient 池按帧号奇偶交替归还，保证一个纹理至少隔一帧才会被复用
        m_TexturePool.BeginFrame(frame.frameIndex);
        // m_Persistent 跨帧保留
    }

    void RenderGraph::Clear() noexcept
    {
        m_Passes.clear();
        m_Textures.clear();
        m_NamedTextures.clear();
        m_Persistent.clear();
        m_TexturePool.Reset();
    }

    RGTextureHandle RenderGraph::DeclareNamedTexture(const char* name, TextureHandle physical)
    {
        if (auto it = m_NamedTextures.find(name); it != m_NamedTextures.end()) {
            return { it->second };
        }
        TextureDesc desc = physical != nullptr ? physical->GetDesc() : TextureDesc{};
        const uint32_t id = AddTextureNode(name, desc, physical, RGResourceKind::Imported);
        m_NamedTextures.emplace(name, id);
        return { id };
    }

    RGTextureHandle RenderGraph::CreateNamedTexture(const char* name, const TextureDesc& desc)
    {
        if (auto it = m_NamedTextures.find(name); it != m_NamedTextures.end()) {
            return { it->second };
        }
        auto physical = m_TexturePool.Acquire(m_Device, desc);
        const uint32_t id = AddTextureNode(name, desc, physical, RGResourceKind::Transient);
        m_NamedTextures.emplace(name, id);
        return { id };
    }

    void RenderGraph::AddPass(IRenderPass& pass)
    {
        PassNode node{};
        node.pass = &pass;
        node.name = ShortTypeName(pass);
        node.queue = pass.GetQueueType();
        m_Passes.push_back(std::move(node));

        const uint32_t index = static_cast<uint32_t>(m_Passes.size() - 1);
        RenderGraphBuilder builder{ *this, index };
        // 默认空 Setup 不触碰 builder，hasDeclaration 保持 false → 不透明节点
        pass.Setup(builder);
    }

    // ------------------------------------------------------------------
    // Compile：culling + 生命周期
    // ------------------------------------------------------------------

    void RenderGraph::Compile()
    {
        // 1. 引用计数与生产者
        for (size_t i = 0; i < m_Passes.size(); ++i) {
            const auto& pass = m_Passes[i];
            if (!pass.hasDeclaration) continue;
            for (const auto& access : pass.accesses) {
                auto& node = m_Textures[access.handle.id];
                if (access.isWrite) {
                    if (node.producer < 0) node.producer = static_cast<int>(i);
                }
                else {
                    ++node.readCount;
                }
            }
        }
        // imported / persistent 由帧外消费，视为无穷引用
        for (auto& node : m_Textures) {
            if (node.kind != RGResourceKind::Transient) {
                node.readCount = UINT32_MAX;
            }
        }

        // 2. culling：逆序遍历，写集非空且全部无人读 → 剔除，级联递减读引用
        for (int i = static_cast<int>(m_Passes.size()) - 1; i >= 0; --i) {
            auto& pass = m_Passes[i];
            if (!pass.hasDeclaration || pass.neverCull) continue;

            bool hasWrite = false;
            bool allWritesDead = true;
            for (const auto& access : pass.accesses) {
                if (!access.isWrite) continue;
                hasWrite = true;
                if (m_Textures[access.handle.id].readCount != 0) {
                    allWritesDead = false;
                    break;
                }
            }
            if (hasWrite && allWritesDead) {
                pass.culled = true;
                for (const auto& access : pass.accesses) {
                    if (access.isWrite) continue;
                    auto& node = m_Textures[access.handle.id];
                    if (node.readCount != UINT32_MAX && node.readCount > 0) {
                        --node.readCount;
                    }
                }
            }
        }

        // 3. 生命周期：执行序（注册序剔除 culled）上的 firstUse/lastUse
        int execIndex = 0;
        for (const auto& pass : m_Passes) {
            if (pass.culled) continue;
            if (pass.hasDeclaration) {
                for (const auto& access : pass.accesses) {
                    auto& node = m_Textures[access.handle.id];
                    node.firstUse = std::min(node.firstUse, execIndex);
                    node.lastUse = std::max(node.lastUse, execIndex);
                }
            }
            ++execIndex;
        }

        // 4. 退出状态推导：pass 退出时该把资源留在什么状态。
        //    取「之后最近一个访问该资源的存活 pass 的期望状态」——这样转换发生在生产者的
        //    队列上（GBuffer 的 RT -> SRV 由 graphics 列表完成），而不是发生在消费者的
        //    compute 列表上（那样会被 compute 队列的状态掩码剥成 COMMON 而失效）。
        //    没有后续访问时退回自身声明的状态。
        for (auto& pass : m_Passes) {
            for (auto& access : pass.accesses) {
                if (!access.explicitExit) access.exitState = access.state;
            }
        }
        {
            std::unordered_map<uint32_t, ResourceStates> nextState{};
            for (int i = static_cast<int>(m_Passes.size()) - 1; i >= 0; --i) {
                auto& pass = m_Passes[i];
                if (pass.culled || !pass.hasDeclaration) continue;
                for (auto& access : pass.accesses) {
                    if (access.explicitExit) continue;
                    if (auto it = nextState.find(access.handle.id); it != nextState.end()) {
                        access.exitState = it->second;
                    }
                }
                for (const auto& access : pass.accesses) {
                    nextState[access.handle.id] = access.state;
                }
            }
        }

        const auto culled = GetCulledPassNames();
        std::string summary;
        for (const auto& name : culled) {
            if (!summary.empty()) summary += ", ";
            summary += name;
        }
        // 只在剔除集变化时打印一次，避免逐帧刷屏
        if (summary != m_LastCulledSummary) {
            if (culled.empty()) {
                DSM_CORE_INFO("RenderGraph: 无 pass 被剔除（存活 {} 个）", GetAlivePassCount());
            }
            else {
                DSM_CORE_INFO("RenderGraph 剔除 {} 个 pass（存活 {} 个）: {}",
                    culled.size(), GetAlivePassCount(), summary);
            }
            m_LastCulledSummary = summary;
        }
        if (m_DumpCompileInfo) {
            DSM_CORE_INFO("RenderGraph 资源生命周期表（{} 个资源）:", m_Textures.size());
            DumpLifetimes();
            const auto& pool = m_TexturePool.GetStats();
            DSM_CORE_INFO("transient 池：本帧 Acquire {} 次，命中 {} / 未命中 {}（累计命中率 {:.1f}%），"
                "常驻 {} 张 / {} KB",
                pool.frameAcquires, pool.hits, pool.misses, pool.HitRate() * 100.0,
                pool.residentTextures, pool.residentBytes / 1024);
        }
    }

    // ------------------------------------------------------------------
    // Execute：队列分段 + 声明屏障 + 双路径
    // ------------------------------------------------------------------

    uint64_t RenderGraph::Execute(GraphicsRenderer& renderer)
    {
        auto device = renderer.GetDevice();
        uint64_t lastFence = 0;
        bool hasPrev = false;
        CommandQueueType prevQueue = CommandQueueType::Graphics;

        for (uint32_t i = 0; i < m_Passes.size(); ++i) {
            auto& node = m_Passes[i];
            if (node.culled) continue;

            // 队列切换：新队列等待上一段最后一次提交
            if (hasPrev && node.queue != prevQueue && lastFence != 0) {
                device->QueueWaitForCommandList(node.queue, prevQueue, lastFence);
                ++m_LastWaitCount;
            }

            uint64_t fence = 0;
            if (node.hasDeclaration) {
                auto cmdList = device->CreateCommandList(CommandListParameters()
                    .SetQueueType(node.queue)
                    .SetDebugName(node.name));
                cmdList->Open();
                // 应用声明的期望状态。ResourceStateTracker 是 Device 级持久跟踪器，
                // 重复要求同状态是幂等空操作，转换按需生成。
                for (const auto& access : node.accesses) {
                    auto physical = GetPhysicalTexture(access.handle);
                    if (physical != nullptr) {
                        cmdList->SetTextureState(physical, AllSubresources, access.state);
                    }
                }
                RenderGraphContext ctx{ renderer, *cmdList, m_Frame, *this, i };
                node.pass->ExecutePass(ctx);
                // 退出状态归一化：把每个声明资源拉回 Compile 推导出的退出状态。
                // pass 内部可能把资源临时用于别的状态（如把 Read 的 Depth 当 DSV 写），
                // 若不归一化，tracker 记录会停在内部状态，后续队列交接时 compute 侧的
                // barrier 无法表达 graphics-only 状态（会被剥成 COMMON），触发验证错误。
                // ResourceStateTracker 对相同状态是幂等空操作，无额外 barrier 开销。
                for (const auto& access : node.accesses) {
                    auto physical = GetPhysicalTexture(access.handle);
                    if (physical == nullptr) continue;
                    const ResourceStates exitState = access.exitState != ResourceStates::Unknown
                        ? access.exitState : access.state;
                    // compute 侧无法表达的转换留给下游 graphics pass（见 IsGraphicsOnlyState）
                    if (node.queue == CommandQueueType::Compute && IsGraphicsOnlyState(exitState)) continue;
                    cmdList->SetTextureState(physical, AllSubresources, exitState);
                }
                cmdList->Close();
                fence = device->ExecuteCommandList(cmdList);
            }
            else {
                // 不透明节点：旧的独立提交路径
                fence = node.pass->Render(renderer, m_Frame.deltaTime);
            }
            if (fence != 0) {
                lastFence = fence;
            }
            prevQueue = node.queue;
            hasPrev = true;
        }
        return lastFence;
    }

    // ------------------------------------------------------------------
    // builder 回调
    // ------------------------------------------------------------------

    RGTextureHandle RenderGraph::FindTexture(uint32_t, const char* name) const
    {
        auto it = m_NamedTextures.find(name);
        return it != m_NamedTextures.end() ? RGTextureHandle{ it->second } : RGInvalidTextureHandle;
    }

    RGTextureHandle RenderGraph::CreateTexture(uint32_t passIndex, const TextureDesc& desc, const char* name)
    {
        m_Passes[passIndex].hasDeclaration = true;
        // 帧内 transient：从池中按 desc 精确匹配复用（未命中才真正分配）
        auto physical = m_TexturePool.Acquire(m_Device, desc);
        return { AddTextureNode(name, desc, physical, RGResourceKind::Transient) };
    }

    RGTextureHandle RenderGraph::GetPersistentTexture(uint32_t passIndex, const char* name, const TextureDesc& desc)
    {
        m_Passes[passIndex].hasDeclaration = true;
        auto& entry = m_Persistent[name];
        if (entry.physical == nullptr || !TextureLayoutEquals(entry.desc, desc)) {
            entry.physical = m_Device->CreateTexture(desc);
            entry.desc = desc;
        }
        if (auto it = m_NamedTextures.find(name); it != m_NamedTextures.end()) {
            return { it->second };
        }
        const uint32_t id = AddTextureNode(name, desc, entry.physical, RGResourceKind::Persistent);
        m_NamedTextures.emplace(name, id);
        return { id };
    }

    RGTextureHandle RenderGraph::ImportTexture(uint32_t passIndex, TextureHandle texture, const char* name)
    {
        m_Passes[passIndex].hasDeclaration = true;
        TextureDesc desc = texture != nullptr ? texture->GetDesc() : TextureDesc{};
        return { AddTextureNode(name, desc, texture, RGResourceKind::Imported) };
    }

    void RenderGraph::AddAccess(uint32_t passIndex, RGTextureHandle handle, ResourceStates state, bool isWrite)
    {
        if (!handle.Valid() || handle.id >= m_Textures.size()) {
            DSM_CORE_ASSERT(false, "RenderGraph: pass 声明了无效纹理句柄");
            return;
        }
        auto& pass = m_Passes[passIndex];
        pass.hasDeclaration = true;
        pass.accesses.push_back({ handle, state, isWrite });
    }

    void RenderGraph::SetPassExitState(uint32_t passIndex, RGTextureHandle handle, ResourceStates state)
    {
        auto& accesses = m_Passes[passIndex].accesses;
        bool found = false;
        for (auto& access : accesses) {
            if (access.handle == handle) {
                access.exitState = state;
                access.explicitExit = true;
                found = true;
            }
        }
        DSM_CORE_ASSERT(found, "SetExitState 只能用于本 pass 已在 Setup 中声明的句柄");
    }

    void RenderGraph::MarkNeverCull(uint32_t passIndex) noexcept
    {
        auto& pass = m_Passes[passIndex];
        pass.hasDeclaration = true;
        pass.neverCull = true;
    }

    uint32_t RenderGraph::AddTextureNode(std::string name, TextureDesc desc,
        TextureHandle physical, RGResourceKind kind)
    {
        TextureNode node{};
        node.name = std::move(name);
        node.desc = desc;
        node.physical = std::move(physical);
        node.kind = kind;
        m_Textures.push_back(std::move(node));
        return static_cast<uint32_t>(m_Textures.size() - 1);
    }

    // ------------------------------------------------------------------
    // 解析与校验
    // ------------------------------------------------------------------

    TextureHandle RenderGraph::GetPhysicalTexture(RGTextureHandle handle) const
    {
        if (!handle.Valid() || handle.id >= m_Textures.size()) {
            return nullptr;
        }
        return m_Textures[handle.id].physical;
    }

    bool RenderGraph::IsDeclaredByPass(uint32_t passIndex, RGTextureHandle handle) const
    {
        const auto& accesses = m_Passes[passIndex].accesses;
        return std::any_of(accesses.begin(), accesses.end(),
            [handle](const RGTextureAccess& a) { return a.handle == handle; });
    }

    // ------------------------------------------------------------------
    // 统计
    // ------------------------------------------------------------------

    size_t RenderGraph::GetAlivePassCount() const noexcept
    {
        return static_cast<size_t>(std::count_if(m_Passes.begin(), m_Passes.end(),
            [](const PassNode& p) { return !p.culled; }));
    }

    std::vector<std::string> RenderGraph::GetCulledPassNames() const
    {
        std::vector<std::string> names;
        for (const auto& pass : m_Passes) {
            if (pass.culled) names.push_back(pass.name);
        }
        return names;
    }

    void RenderGraph::DumpLifetimes() const
    {
        for (size_t i = 0; i < m_Textures.size(); ++i) {
            const auto& node = m_Textures[i];
            const char* kind = node.kind == RGResourceKind::Transient ? "transient"
                : node.kind == RGResourceKind::Persistent ? "persistent" : "imported";
            DSM_CORE_INFO("  [{}] {} ({}) producer={} life=[{},{}] reads={}",
                i, node.name, kind, node.producer, node.firstUse, node.lastUse,
                node.readCount == UINT32_MAX ? -1 : static_cast<int>(node.readCount));
        }
    }

    // ------------------------------------------------------------------
    // RenderGraphBuilder 方法转发
    // ------------------------------------------------------------------

    RGTextureHandle RenderGraphBuilder::FindTexture(const char* name) const
    {
        return m_Graph.FindTexture(m_PassIndex, name);
    }

    RGTextureHandle RenderGraphBuilder::CreateTexture(const TextureDesc& desc, const char* name)
    {
        return m_Graph.CreateTexture(m_PassIndex, desc, name);
    }

    RGTextureHandle RenderGraphBuilder::CreateNamedTexture(const char* name, const TextureDesc& desc)
    {
        m_Graph.MarkHasDeclaration(m_PassIndex);
        return m_Graph.CreateNamedTexture(name, desc);
    }

    RGTextureHandle RenderGraphBuilder::GetPersistentTexture(const char* name, const TextureDesc& desc)
    {
        return m_Graph.GetPersistentTexture(m_PassIndex, name, desc);
    }

    RGTextureHandle RenderGraphBuilder::ImportTexture(TextureHandle texture, const char* name)
    {
        return m_Graph.ImportTexture(m_PassIndex, texture, name);
    }

    void RenderGraphBuilder::Read(RGTextureHandle handle, ResourceStates state)
    {
        m_Graph.AddAccess(m_PassIndex, handle, state, false);
    }

    void RenderGraphBuilder::Write(RGTextureHandle handle, ResourceStates state)
    {
        m_Graph.AddAccess(m_PassIndex, handle, state, true);
    }

    void RenderGraphBuilder::NeverCull() noexcept
    {
        m_Graph.MarkNeverCull(m_PassIndex);
    }

    void RenderGraphBuilder::SetExitState(RGTextureHandle handle, ResourceStates state)
    {
        m_Graph.SetPassExitState(m_PassIndex, handle, state);
    }

    void RenderGraphBuilder::UseGraphPath() noexcept
    {
        m_Graph.MarkHasDeclaration(m_PassIndex);
    }

    // ------------------------------------------------------------------
    // RenderGraphContext
    // ------------------------------------------------------------------

    TextureHandle RenderGraphContext::GetTexture(RGTextureHandle handle) const
    {
        DSM_CORE_ASSERT(m_Graph.IsDeclaredByPass(m_PassIndex, handle),
            "RenderGraph: ExecutePass 解析了 Setup 未声明的句柄，声明与使用必须一致");
        return m_Graph.GetPhysicalTexture(handle);
    }
}
