#include "RenderGraph.h"

#include "Runtime/Core/Macro.h"
#include "Runtime/Graphics/CommandList.h"
#include "Runtime/Graphics/Device.h"

#include <algorithm>
#include <format>
#include <functional>
#include <iterator>
#include <unordered_map>
#include <unordered_set>

namespace DSM {

    namespace {
        bool AttachmentEquals(
            const FramebufferAttachment& a,
            const FramebufferAttachment& b)
        {
            return a.texture == b.texture
                && a.subresources == b.subresources
                && a.format == b.format
                && a.isReadOnly == b.isReadOnly;
        }

        bool FramebufferDescEquals(const FramebufferDesc& a, const FramebufferDesc& b)
        {
            if (a.colorAttachments.size() != b.colorAttachments.size()) {
                return false;
            }
            for (size_t i = 0; i < a.colorAttachments.size(); ++i) {
                if (!AttachmentEquals(a.colorAttachments[i], b.colorAttachments[i])) {
                    return false;
                }
            }
            if (a.depthAttachment.Valid() != b.depthAttachment.Valid()) {
                return false;
            }
            if (a.depthAttachment.Valid() && !AttachmentEquals(a.depthAttachment, b.depthAttachment)) {
                return false;
            }
            if (a.shadingRateAttachment.Valid() != b.shadingRateAttachment.Valid()) {
                return false;
            }
            if (a.shadingRateAttachment.Valid()
                && !AttachmentEquals(a.shadingRateAttachment, b.shadingRateAttachment)) {
                return false;
            }
            return true;
        }

        std::string DefaultName(const char* name, const char* fallback)
        {
            return name != nullptr && name[0] != '\0' ? std::string{name} : std::string{fallback};
        }

        // 用 clear 保留容器容量，避免每帧释放并重新分配编译结果 buffer。
        void ClearCompiledGraph(RGCompiledGraph& graph) noexcept
        {
            graph.passes.clear();
            graph.batches.clear();
            graph.textures.clear();
            graph.extractions.clear();
        }

    }

    void RenderGraph::NewFrame(IDevice* device, const FrameContext& frame)
    {
        // 只重建本帧节点和访问图；物理 Texture/Buffer 仍留在各自池中。
        m_Device = device;
        m_Frame = frame;
        m_Blackboard.Clear();
        m_Passes.clear();
        m_Textures.clear();
        m_Buffers.clear();
        m_NamedTextures.clear();
        ClearCompiledGraph(m_CompiledGraph);
        m_CompileStats = {};
        m_Extractions.clear();
        m_FinalOutput = {};
        m_LastWaitCount = 0;
        m_Compiled = false;
        m_TexturePool.BeginFrame(frame.frameIndex, frame.framesInFlight);
        m_BufferPool.BeginFrame(frame.frameIndex, frame.framesInFlight);
    }

    void RenderGraph::Clear() noexcept
    {
        m_Passes.clear();
        m_Textures.clear();
        m_Buffers.clear();
        m_NamedTextures.clear();
        m_Persistent.clear();
        m_PersistentBuffers.clear();
        m_FramebufferCache.clear();
        m_TexturePool.Reset();
        m_BufferPool.Reset();
        ClearCompiledGraph(m_CompiledGraph);
        m_CompileStats = {};
        m_Extractions.clear();
        m_Compiled = false;
    }

    uint32_t RenderGraph::AddTextureNode(RGTextureResourceDesc resource, TextureHandle physical)
    {
        TextureNode node{};
        node.resource = std::move(resource);
        node.physical = std::move(physical);
        if (node.resource.kind == RGResourceKind::Imported) {
            node.currentState = node.resource.initialState;
        }
        m_Textures.emplace_back(std::move(node));
        return static_cast<uint32_t>(m_Textures.size() - 1);
    }

    uint32_t RenderGraph::AddBufferNode(RGBufferResourceDesc resource, BufferHandle physical)
    {
        BufferNode node{};
        node.resource = std::move(resource);
        node.physical = std::move(physical);
        if (node.resource.kind == RGResourceKind::Imported) {
            node.currentState = node.resource.initialState;
        }
        m_Buffers.emplace_back(std::move(node));
        return static_cast<uint32_t>(m_Buffers.size() - 1);
    }

    RGTextureHandle RenderGraph::CreateTexture(const RGTextureResourceDesc& desc)
    {
        RGTextureResourceDesc resource = desc;
        if (resource.name.empty()) {
            resource.name = std::format("Texture{}", m_Textures.size());
        }
        return { AddTextureNode(std::move(resource)) };
    }

    RGTextureHandle RenderGraph::ImportTexture(
        TextureHandle texture,
        const char* name,
        ResourceStates initialState,
        ResourceStates finalState)
    {
        RGTextureResourceDesc resource{};
        resource.desc = texture != nullptr ? texture->GetDesc() : TextureDesc{};
        resource.name = DefaultName(name, "ImportedTexture");
        resource.kind = RGResourceKind::Imported;
        resource.initialState = initialState == ResourceStates::Unknown
            ? resource.desc.initialState
            : initialState;
        resource.finalState = finalState;
        return { AddTextureNode(std::move(resource), std::move(texture)) };
    }

    RGTextureHandle RenderGraph::GetPersistentTexture(const char* name, const TextureDesc& desc)
    {
        const std::string key = DefaultName(name, "PersistentTexture");
        if (auto it = m_NamedTextures.find(key); it != m_NamedTextures.end()) {
            return { it->second };
        }

        auto& entry = m_Persistent[key];
        if (entry.physical == nullptr || !RGTexturePool::LayoutEquals(entry.resource.desc, desc)) {
            entry.resource.desc = desc;
            entry.resource.name = key;
            entry.resource.kind = RGResourceKind::Persistent;
            entry.resource.initialState = desc.initialState;
            entry.physical = m_Device != nullptr ? m_Device->CreateTexture(desc) : TextureHandle{};
        }

        const uint32_t id = AddTextureNode(entry.resource, entry.physical);
        m_NamedTextures.emplace(key, id);
        return { id };
    }

    RGBufferHandle RenderGraph::CreateBuffer(const RGBufferResourceDesc& desc)
    {
        RGBufferResourceDesc resource = desc;
        if (resource.name.empty()) {
            resource.name = std::format("Buffer{}", m_Buffers.size());
        }
        return { AddBufferNode(std::move(resource)) };
    }

    RGBufferHandle RenderGraph::ImportBuffer(
        BufferHandle buffer,
        const char* name,
        ResourceStates initialState,
        ResourceStates finalState)
    {
        RGBufferResourceDesc resource{};
        resource.desc = buffer != nullptr ? buffer->GetDesc() : BufferDesc{};
        resource.name = DefaultName(name, "ImportedBuffer");
        resource.kind = RGResourceKind::Imported;
        resource.initialState = initialState == ResourceStates::Unknown
            ? resource.desc.initialState
            : initialState;
        resource.finalState = finalState;
        return { AddBufferNode(std::move(resource), std::move(buffer)) };
    }

    RGBufferHandle RenderGraph::GetPersistentBuffer(const char* name, const BufferDesc& desc)
    {
        const std::string key = DefaultName(name, "PersistentBuffer");
        auto& entry = m_PersistentBuffers[key];
        if (entry.physical == nullptr || !RGBufferPool::LayoutEquals(entry.resource.desc, desc)) {
            entry.resource.desc = desc;
            entry.resource.name = key;
            entry.resource.kind = RGResourceKind::Persistent;
            entry.resource.initialState = desc.initialState;
            entry.physical = m_Device != nullptr ? m_Device->CreateBuffer(desc) : BufferHandle{};
        }
        
        return { AddBufferNode(entry.resource, entry.physical) };
    }

    void RenderGraph::AddPass(
        std::string name,
        RGPassSetupFunction setup,
        RGPassExecuteFunction execute)
    {
        AddPassImpl(
            std::move(name),
            CommandQueueType::Graphics,
            RGPassFlags::None,
            std::move(setup),
            std::move(execute));
    }

    void RenderGraph::AddPass(
        std::string name,
        CommandQueueType queue,
        RGPassFlags flags,
        RGPassSetupFunction setup,
        RGPassExecuteFunction execute)
    {
        AddPassImpl(
            std::move(name),
            queue,
            flags,
            std::move(setup),
            std::move(execute));
    }

    void RenderGraph::AddPassImpl(
        std::string name,
        CommandQueueType queue,
        RGPassFlags flags,
        RGPassSetupFunction setup,
        RGPassExecuteFunction execute)
    {
        PassNode node{};
        node.name = name.empty() ? "RenderPass" : std::move(name);
        node.queue = queue;
        node.declaration.flags = flags;
        node.culled = false;
        m_Passes.emplace_back(std::move(node));

        const uint32_t index = static_cast<uint32_t>(m_Passes.size() - 1);
        RenderGraphBuilder builder{ *this, index, flags };
        if (setup) {
            setup(builder);
        }

        RGPassDeclaration declaration = builder.Finalize();
        DSM_CORE_ASSERT(
            declaration.hasDeclaration,
            "RenderGraph: Pass Setup 必须通过 Builder 声明至少一个资源或副作用");
        CommitPassDeclaration(index, std::move(declaration));
        m_Passes[index].execute = std::move(execute);
    }

    void RenderGraph::CommitPassDeclaration(
        uint32_t passIndex,
        RGPassDeclaration declaration)
    {
        DSM_CORE_ASSERT(passIndex < m_Passes.size(), "RenderGraph: Pass 索引越界");
        m_Passes[passIndex].declaration = std::move(declaration);

        auto& extractionList = m_Passes[passIndex].declaration.extractions;
        m_Extractions.insert(
            m_Extractions.end(),
            std::make_move_iterator(extractionList.begin()),
            std::make_move_iterator(extractionList.end()));
        extractionList.clear();
    }

    void RenderGraph::AddProducer(PassNode& pass, int producer) const
    {
        if (producer < 0 || static_cast<size_t>(producer) >= m_Passes.size()) {
            return;
        }
        const uint32_t value = static_cast<uint32_t>(producer);
        if (std::find(pass.producers.begin(), pass.producers.end(), value) == pass.producers.end()) {
            pass.producers.push_back(value);
        }
    }

    void RenderGraph::BuildDependenciesAndCull()
    {
        // producer 表示资源当前版本的最后写入者。读取建立 RAW 依赖，
        // 后续写入覆盖 producer，未被任何根消费的旧版本会被剔除。
        for (uint32_t textureIndex = 0; textureIndex < static_cast<uint32_t>(m_Textures.size()); ++textureIndex) {
            auto& texture = m_Textures[textureIndex];
            texture.producer = -1;
            texture.externalOutput = false;
            texture.extractionOutput = nullptr;
            texture.extractionFinalState = ResourceStates::Unknown;
            texture.currentState = texture.resource.kind == RGResourceKind::Imported
                ? texture.resource.initialState
                : ResourceStates::Unknown;
            // 最终输出是剔除根，即使调用方误传 Transient 也不会被优化掉。
            if (m_FinalOutput.Valid() && m_FinalOutput.id == textureIndex) {
                texture.externalOutput = true;
            }
            for (const auto& extraction : m_Extractions) {
                if (extraction.handle.id == textureIndex) {
                    texture.externalOutput = true;
                    texture.extractionOutput = extraction.output;
                    texture.extractionFinalState = extraction.finalState;
                    break;
                }
            }
        }
        // MarkExternalOutput 是 Setup 阶段的输入，必须在重新计算派生根状态后恢复。
        for (const auto& pass : m_Passes) {
            for (const RGTextureHandle handle : pass.declaration.externalOutputTextures) {
                if (handle.Valid() && handle.id < m_Textures.size()) {
                    m_Textures[handle.id].externalOutput = true;
                }
            }
        }

        for (auto& buffer : m_Buffers) {
            buffer.producer = -1;
            buffer.externalOutput = false;
            buffer.currentState = buffer.resource.kind == RGResourceKind::Imported
                ? buffer.resource.initialState
                : ResourceStates::Unknown;
        }

        for (auto& pass : m_Passes) {
            pass.culled = false;
            pass.producers.clear();
            pass.externalOutput = false;
        }

        for (uint32_t passIndex = 0; passIndex < static_cast<uint32_t>(m_Passes.size()); ++passIndex) {
            auto& pass = m_Passes[passIndex];
            // 直接添加显式的依赖
            for (const uint32_t dependency : pass.declaration.explicitDependencies) {
                AddProducer(pass, static_cast<int>(dependency));
            }

            for (const auto& access : pass.declaration.textureAccesses) {
                if (!access.handle.Valid() || access.handle.id >= m_Textures.size()) {
                    continue;
                }
                
                auto& texture = m_Textures[access.handle.id];
                if (IsRGAccessRead(access.type) && !IsRGAccessWrite(access.type)
                    && texture.producer < 0
                    && texture.resource.kind != RGResourceKind::Imported
                    && texture.resource.kind != RGResourceKind::Persistent) {
                    if (DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
                        DSM_CORE_ERROR(
                            "RenderGraph: Pass {} 首次访问 transient texture {} 时没有生产者",
                            pass.name, texture.resource.name);
                    }
                }
                if (IsRGAccessRead(access.type)) {
                    AddProducer(pass, texture.producer);
                }
                if (IsRGAccessWrite(access.type)) {
                    texture.producer = static_cast<int>(passIndex);
                }
            }

            for (const auto& access : pass.declaration.bufferAccesses) {
                if (!access.handle.Valid() || access.handle.id >= m_Buffers.size()) {
                    continue;
                }
                auto& buffer = m_Buffers[access.handle.id];
                if (IsRGAccessRead(access.type) && !IsRGAccessWrite(access.type)
                    && buffer.producer < 0
                    && buffer.resource.kind != RGResourceKind::Imported
                    && buffer.resource.kind != RGResourceKind::Persistent) {
                    if (DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
                        DSM_CORE_ERROR(
                            "RenderGraph: Pass {} 首次访问 transient buffer {} 时没有生产者",
                            pass.name, buffer.resource.name);
                    }
                }
                if (IsRGAccessRead(access.type)) {
                    AddProducer(pass, buffer.producer);
                }
                if (IsRGAccessWrite(access.type)) {
                    buffer.producer = static_cast<int>(passIndex);
                }
            }
        }

        std::vector<bool> roots(m_Passes.size(), false);
        for (uint32_t passIndex = 0; passIndex < static_cast<uint32_t>(m_Passes.size()); ++passIndex) {
            const auto& pass = m_Passes[passIndex];
            bool root = HasFlags(pass.declaration.flags, RGPassFlags::NeverCull)
                || HasFlags(pass.declaration.flags, RGPassFlags::SideEffect)
                || HasFlags(pass.declaration.flags, RGPassFlags::ExternalOutput)
                || pass.declaration.externalOutput
                || pass.externalOutput;

            if(!root){
                for (const auto& access : pass.declaration.textureAccesses) {
                    if (!IsRGAccessWrite(access.type) || !access.handle.Valid()
                        || access.handle.id >= m_Textures.size()) {
                        continue;
                    }
                    const auto& texture = m_Textures[access.handle.id];
                    if (texture.resource.kind == RGResourceKind::Imported
                        || texture.resource.kind == RGResourceKind::Extracted
                        || texture.externalOutput) {
                        root = true;
                    }
                }
                for (const auto& access : pass.declaration.bufferAccesses) {
                    if (!IsRGAccessWrite(access.type) || !access.handle.Valid()
                        || access.handle.id >= m_Buffers.size()) {
                        continue;
                    }
                    const auto kind = m_Buffers[access.handle.id].resource.kind;
                    if (kind == RGResourceKind::Imported || kind == RGResourceKind::Extracted) {
                        root = true;
                    }
                }
            }

            roots[passIndex] = root;
        }

        for (const auto& extraction : m_Extractions) {
            if (!extraction.handle.Valid() || extraction.handle.id >= m_Textures.size()) {
                continue;
            }
            const int producer = m_Textures[extraction.handle.id].producer;
            if (producer >= 0 && static_cast<size_t>(producer) < roots.size()) {
                roots[producer] = true;
            }
        }

        // 剔除无用的 pass
        std::vector<bool> alive(m_Passes.size(), false);
        std::vector<uint32_t> stack{};
        for (uint32_t i = 0; i < static_cast<uint32_t>(roots.size()); ++i) {
            if (roots[i]) {
                alive[i] = true;
                stack.push_back(i);
            }
        }
        while (!stack.empty()) {
            const uint32_t index = stack.back();
            stack.pop_back();
            for (const uint32_t producer : m_Passes[index].producers) {
                if (producer < alive.size() && !alive[producer]) {
                    alive[producer] = true;
                    stack.push_back(producer);
                }
            }
        }

        for (uint32_t i = 0; i < static_cast<uint32_t>(m_Passes.size()); ++i) {
            m_Passes[i].culled = !alive[i];
            m_Passes[i].externalOutput = roots[i];
        }

        for (auto& texture : m_Textures) {
            texture.resource.desc.debugName = texture.resource.name;
            texture.resource.desc.initialState = texture.resource.initialState;
        }
    }

    void RenderGraph::BuildBatchPlan()
    {
        m_CompiledGraph.batches.clear();
        // 注册顺序不变，只把连续同队列 Pass 合并为一个提交批次。
        for (uint32_t passIndex = 0; passIndex < static_cast<uint32_t>(m_Passes.size()); ++passIndex) {
            const auto& pass = m_Passes[passIndex];
            if (pass.culled) {
                continue;
            }
            if (!m_CompiledGraph.batches.empty()) {
                auto& last = m_CompiledGraph.batches.back();
                if (last.queue == pass.queue) {
                    last.passes.push_back(passIndex);
                    continue;
                }
            }
            RGCommandBatch batch{};
            batch.queue = pass.queue;
            batch.passes.push_back(passIndex);
            m_CompiledGraph.batches.push_back(std::move(batch));
        }
    }

    void RenderGraph::BuildBarrierPlan()
    {
        m_CompiledGraph.passes.assign(m_Passes.size(), {});
        for (uint32_t i = 0; i < static_cast<uint32_t>(m_Passes.size()); ++i) {
            auto& compiled = m_CompiledGraph.passes[i];
            const auto& pass = m_Passes[i];
            compiled.name = pass.name;
            compiled.queue = pass.queue;
            compiled.producers = pass.producers;
            compiled.culled = pass.culled;
            compiled.externalOutput = pass.externalOutput;
        }

        std::vector<int> passBatch(m_Passes.size(), -1);
        for (uint32_t batchIndex = 0; batchIndex < static_cast<uint32_t>(m_CompiledGraph.batches.size()); ++batchIndex) {
            for (const uint32_t passIndex : m_CompiledGraph.batches[batchIndex].passes) {
                if (passIndex < passBatch.size()) {
                    passBatch[passIndex] = static_cast<int>(batchIndex);
                }
            }
        }

        m_CompileStats = {};
        m_CompileStats.passCount = static_cast<uint32_t>(m_Passes.size());
        m_CompileStats.commandBatchCount = static_cast<uint32_t>(m_CompiledGraph.batches.size());
        std::vector<ResourceStates> state(m_Textures.size(), ResourceStates::Unknown);
        for (uint32_t i = 0; i < static_cast<uint32_t>(m_Textures.size()); ++i) {
            const auto& resource = m_Textures[i].resource;
            // Persistent 继承声明状态；Transient 每次从池中以 Common 开始。
            const bool hasPersistentState = resource.kind == RGResourceKind::Imported
                || resource.kind == RGResourceKind::Persistent;
            state[i] = hasPersistentState && resource.initialState != ResourceStates::Unknown
                ? resource.initialState
                : ResourceStates::Common;
        }

        for (uint32_t passIndex = 0; passIndex < static_cast<uint32_t>(m_Passes.size()); ++passIndex) {
            const auto& pass = m_Passes[passIndex];
            if (pass.culled) {
                continue;
            }
            ++m_CompileStats.alivePassCount;
            auto& compiled = m_CompiledGraph.passes[passIndex];

            struct PassTextureState
            {
                ResourceStates state = ResourceStates::Unknown;
                ResourceStates writeState = ResourceStates::Unknown;
                bool hasWrite = false;
            };
            // 同一 Pass 的多个只读状态按位合并；一旦存在写，以写状态作为边界状态，
            // Pass 内部更细的读写顺序仍由 CommandList 状态跟踪器处理。
            std::unordered_map<uint32_t, PassTextureState> passStates{};
            for (const auto& access : pass.declaration.textureAccesses) {
                if (!access.handle.Valid() || access.handle.id >= m_Textures.size()) {
                    continue;
                }
                if (!IsValidResourceState(access.state)) {
                    if (DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
                        DSM_CORE_ERROR(
                            "RenderGraph: Pass {} Texture {} 使用了非法资源状态",
                            pass.name,
                            m_Textures[access.handle.id].resource.name);
                    }
                    DSM_CORE_ASSERT(false, "RenderGraph: 非法资源状态");
                    continue;
                }
                const bool isWrite = IsRGAccessWrite(access.type);
                auto [it, inserted] = passStates.try_emplace(access.handle.id);
                if (inserted) {
                    it->second.state = access.state;
                    it->second.hasWrite = isWrite;
                    if (isWrite) {
                        it->second.writeState = access.state;
                    }
                }
                else if (isWrite) {
                    if (it->second.hasWrite && it->second.writeState != access.state) {
                        if (DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
                            DSM_CORE_ERROR(
                                "RenderGraph: Pass {} Texture {} 写状态冲突",
                                pass.name,
                                m_Textures[access.handle.id].resource.name);
                        }
                        DSM_CORE_ASSERT(false, "RenderGraph: 同一 Pass 的 Texture 写状态冲突");
                        continue;
                    }
                    // 同一 Pass 内的读写顺序由 Pass 内部录制，图状态以写状态作为边界状态。
                    it->second.state = access.state;
                    it->second.writeState = access.state;
                    it->second.hasWrite = true;
                }
                else if (!it->second.hasWrite) {
                    if (!CanCombineResourceStates(it->second.state, access.state)) {
                        if (DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
                            DSM_CORE_ERROR(
                                "RenderGraph: Pass {} Texture {} 只读状态无法组合",
                                pass.name,
                                m_Textures[access.handle.id].resource.name);
                        }
                        DSM_CORE_ASSERT(false, "RenderGraph: 同一 Pass 的 Texture 只读状态无法组合");
                        continue;
                    }
                    it->second.state |= access.state;
                }
                auto& texture = m_Textures[access.handle.id];
                texture.currentState = access.state;
            }

            for (const auto& [textureId, passState] : passStates) {
                auto& texture = m_Textures[textureId];
                const ResourceStates previous = state[textureId];
                const ResourceStates targetState = passState.state;
                if (previous != ResourceStates::Unknown && previous != targetState) {
                    compiled.prologueTransitions.push_back({
                        textureId, AllSubresources, previous, targetState });
                    ++m_CompileStats.textureTransitionCount;
                }
                state[textureId] = targetState;
            }

            for (const auto& [textureId, passState] : passStates) {
                const ResourceStates targetState = passState.state;
                bool foundNext = false;
                CommandQueueType nextQueue = pass.queue;
                for (uint32_t next = passIndex + 1; next < m_Passes.size(); ++next) {
                    if (m_Passes[next].culled) {
                        continue;
                    }
                    const auto it = std::find_if(
                        m_Passes[next].declaration.textureAccesses.begin(),
                        m_Passes[next].declaration.textureAccesses.end(),
                        [textureId](const RGTextureAccess& access) {
                            return access.handle.id == textureId;
                        });
                    if (it != m_Passes[next].declaration.textureAccesses.end()) {
                        foundNext = true;
                        nextQueue = m_Passes[next].queue;
                        break;
                    }
                }

                auto& texture = m_Textures[textureId];
                if (foundNext && nextQueue != pass.queue
                    && targetState != ResourceStates::Common) {
                    compiled.epilogueTransitions.push_back({
                        textureId, AllSubresources, targetState, ResourceStates::Common });
                    ++m_CompileStats.textureTransitionCount;
                    state[textureId] = ResourceStates::Common;
                }

                if (!foundNext) {
                    const ResourceStates finalState = texture.extractionOutput != nullptr
                        ? (texture.extractionFinalState != ResourceStates::Unknown
                            ? texture.extractionFinalState
                            : ResourceStates::Common)
                        : texture.resource.finalState != ResourceStates::Unknown
                            ? texture.resource.finalState
                            : texture.resource.kind != RGResourceKind::Imported
                                ? ResourceStates::Common
                                : ResourceStates::Unknown;
                    if (finalState != ResourceStates::Unknown && state[textureId] != finalState) {
                        compiled.epilogueTransitions.push_back({
                            textureId, AllSubresources, state[textureId], finalState });
                        ++m_CompileStats.textureTransitionCount;
                        state[textureId] = finalState;
                    }
                }
            }
        }

        m_CompiledGraph.textures.clear();
        for (uint32_t i = 0; i < static_cast<uint32_t>(m_Textures.size()); ++i) {
            auto& texture = m_Textures[i];
            RGCompiledTexture compiled{};
            compiled.handle = { i };
            compiled.physical = texture.physical;
            compiled.kind = texture.resource.kind;
            compiled.firstPass = UINT32_MAX;
            compiled.lastPass = 0;
            compiled.firstBatch = UINT32_MAX;
            compiled.lastBatch = 0;
            compiled.name = texture.resource.name;

            for (uint32_t passIndex = 0; passIndex < static_cast<uint32_t>(m_Passes.size()); ++passIndex) {
                if (m_Passes[passIndex].culled) {
                    continue;
                }
                const bool used = std::any_of(
                    m_Passes[passIndex].declaration.textureAccesses.begin(),
                    m_Passes[passIndex].declaration.textureAccesses.end(),
                    [i](const RGTextureAccess& access) { return access.handle.id == i; });
                if (!used) {
                    continue;
                }
                compiled.firstPass = std::min(compiled.firstPass, passIndex);
                compiled.lastPass = std::max(compiled.lastPass, passIndex);
                if (passIndex < passBatch.size() && passBatch[passIndex] >= 0) {
                    compiled.firstBatch = std::min(compiled.firstBatch, static_cast<uint32_t>(passBatch[passIndex]));
                    compiled.lastBatch = std::max(compiled.lastBatch, static_cast<uint32_t>(passBatch[passIndex]));
                }
            }
            m_CompiledGraph.textures.push_back(std::move(compiled));
        }
        m_CompiledGraph.extractions = m_Extractions;
    }

    void RenderGraph::Compile()
    {
        BuildDependenciesAndCull();
        BuildBatchPlan();
        BuildBarrierPlan();
        m_Compiled = true;

        const auto culled = GetCulledPassNames();
        std::string summary;
        for (const auto& name : culled) {
            if (!summary.empty()) {
                summary += ", ";
            }
            summary += name;
        }
        if (summary != m_LastCulledSummary) {
            if (DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
                if (culled.empty()) {
                    DSM_CORE_INFO("RenderGraph: 无 pass 被剔除（存活 {} 个）", GetAlivePassCount());
                }
                else {
                    DSM_CORE_INFO("RenderGraph 剔除 {} 个 pass（存活 {} 个）: {}",
                        culled.size(), GetAlivePassCount(), summary);
                }
            }
            m_LastCulledSummary = summary;
        }

        if (m_DumpCompileInfo) {
            DumpLifetimes();
            if (DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
                DSM_CORE_INFO(
                    "RenderGraph compile: passes={}, alive={}, batches={}, transitions={}",
                    m_CompileStats.passCount,
                    m_CompileStats.alivePassCount,
                    m_CompileStats.commandBatchCount,
                    m_CompileStats.textureTransitionCount);
                for (const auto& pass : m_CompiledGraph.passes) {
                    if (pass.culled) {
                        continue;
                    }
                    for (const auto& transition : pass.prologueTransitions) {
                        DSM_CORE_INFO(
                            "  prologue {}: texture[{}] 0x{:x} -> 0x{:x}",
                            pass.name,
                            transition.handle.id,
                            static_cast<uint32_t>(transition.before),
                            static_cast<uint32_t>(transition.after));
                    }
                    for (const auto& transition : pass.epilogueTransitions) {
                        DSM_CORE_INFO(
                            "  epilogue {}: texture[{}] 0x{:x} -> 0x{:x}",
                            pass.name,
                            transition.handle.id,
                            static_cast<uint32_t>(transition.before),
                            static_cast<uint32_t>(transition.after));
                    }
                }
            }
        }
    }

    void RenderGraph::AllocateResources(GraphicsRenderer& renderer)
    {
        for (uint32_t i = 0; i < static_cast<uint32_t>(m_Textures.size()); ++i) {
            auto& texture = m_Textures[i];
            if (m_CompiledGraph.textures.size() <= i) {
                continue;
            }
            auto& compiled = m_CompiledGraph.textures[i];
            if (compiled.firstPass == UINT32_MAX) {
                continue;
            }
            if (texture.physical != nullptr) {
                compiled.physical = texture.physical;
                continue;
            }

            if (texture.resource.kind == RGResourceKind::Persistent) {
                const std::string key = texture.resource.name;
                auto& entry = m_Persistent[key];
                if (entry.physical == nullptr
                    || !RGTexturePool::LayoutEquals(entry.resource.desc, texture.resource.desc)) {
                    entry.resource = texture.resource;
                    entry.physical = m_Device->CreateTexture(texture.resource.desc);
                }
                texture.physical = entry.physical;
            }
            else if (texture.resource.kind == RGResourceKind::Transient
                || texture.resource.kind == RGResourceKind::Extracted) {
                TextureDesc desc = texture.resource.desc;
                desc.SetInitialState(ResourceStates::Common);
                texture.physical = m_TexturePool.Acquire(m_Device, desc);
            }
            compiled.physical = texture.physical;
        }

        for (uint32_t i = 0; i < static_cast<uint32_t>(m_Buffers.size()); ++i) {
            auto& buffer = m_Buffers[i];
            // 只分配被存活 Pass 实际访问的 Buffer，避免 Culled Pass 仍产生分配。
            const bool used = std::any_of(
                m_Passes.begin(),
                m_Passes.end(),
                [i](const PassNode& pass) {
                    return !pass.culled
                        && std::any_of(
                            pass.declaration.bufferAccesses.begin(),
                            pass.declaration.bufferAccesses.end(),
                            [i](const RGBufferAccess& access) {
                                return access.handle.id == i;
                            });
                });
            if (!used) {
                continue;
            }
            if (buffer.physical != nullptr) {
                continue;
            }
            if (buffer.resource.kind == RGResourceKind::Persistent) {
                const std::string key = buffer.resource.name;
                auto& entry = m_PersistentBuffers[key];
                if (entry.physical == nullptr
                    || !RGBufferPool::LayoutEquals(entry.resource.desc, buffer.resource.desc)) {
                    entry.resource = buffer.resource;
                    entry.physical = m_Device->CreateBuffer(buffer.resource.desc);
                }
                buffer.physical = entry.physical;
            }
            else if (buffer.resource.kind == RGResourceKind::Transient) {
                BufferDesc desc = buffer.resource.desc;
                desc.SetInitialState(ResourceStates::Common);
                buffer.physical = m_BufferPool.Acquire(m_Device, desc);
            }
            else if (buffer.resource.kind == RGResourceKind::Extracted) {
                // Extracted Buffer 可能越过当前帧生命周期，暂不进入普通 Transient 池。
                buffer.physical = m_Device->CreateBuffer(buffer.resource.desc);
            }
        }
    }

    FramebufferHandle RenderGraph::GetOrCreateFramebuffer(
        GraphicsRenderer& renderer,
        const RGRenderTargetInfo& targets)
    {
        if (!targets.HasRenderTargets()) {
            return nullptr;
        }

        FramebufferDesc desc{};
        for (uint32_t i = 0; i < targets.colorCount; ++i) {
            const auto& binding = targets.color[i];
            if (!binding.texture.Valid() || binding.texture.id >= m_Textures.size()) {
                continue;
            }
            auto& texture = m_Textures[binding.texture.id];
            if (texture.physical == nullptr) {
                continue;
            }
            FramebufferAttachment attachment{};
            attachment.SetTexture(texture.physical)
                .SetSubresources(binding.subresources)
                .SetFormat(binding.format)
                .SetReadOnly(binding.readOnly);
            desc.AddColorAttachment(attachment);
        }
        if (targets.hasDepth && targets.depth.Valid() && targets.depth.id < m_Textures.size()) {
            auto& depth = m_Textures[targets.depth.id];
            if (depth.physical != nullptr) {
                FramebufferAttachment attachment{};
                attachment.SetTexture(depth.physical)
                    .SetSubresources(targets.depthSubresources)
                    .SetFormat(targets.depthFormat)
                    .SetReadOnly(targets.depthReadOnly);
                desc.SetDepthAttachment(attachment);
            }
        }
        if (desc.colorAttachments.empty() && !desc.depthAttachment.Valid()) {
            return nullptr;
        }

        for (auto& entry : m_FramebufferCache) {
            if (FramebufferDescEquals(entry.desc, desc)) {
                return entry.framebuffer;
            }
        }
        // Framebuffer 键包含物理附件，资源池切换帧槽后会自然命中不同缓存项。
        auto framebuffer = m_Device->CreateFramebuffer(desc);
        m_FramebufferCache.push_back({ desc, framebuffer });
        return framebuffer;
    }

    FrameGraphOutput RenderGraph::Execute(GraphicsRenderer& renderer)
    {
        DSM_CORE_ASSERT(m_Device != nullptr);
        if (!m_Compiled) {
            Compile();
        }
        AllocateResources(renderer);

        IDevice* device = m_Device;
        uint64_t lastFence = 0;
        bool hasPrevious = false;
        CommandQueueType previousQueue = CommandQueueType::Graphics;

        for (uint32_t batchIndex = 0; batchIndex < static_cast<uint32_t>(m_CompiledGraph.batches.size()); ++batchIndex) {
            const auto& batch = m_CompiledGraph.batches[batchIndex];
            if (batch.passes.empty()) {
                continue;
            }
            if (hasPrevious && batch.queue != previousQueue && lastFence != 0) {
                // 相邻批次跨队列时，新队列等待上一批次的提交 fence。
                device->QueueWaitForCommandList(batch.queue, previousQueue, lastFence);
                ++m_LastWaitCount;
            }

            auto commandList = device->CreateCommandList(CommandListParameters()
                .SetQueueType(batch.queue)
                .SetDebugName(std::format("RenderGraph Batch {}", batchIndex)));
            // 连续同队列 Pass 共用一条 CommandList，减少提交和 allocator 切换成本。
            commandList->Open();
            for (const uint32_t passIndex : batch.passes) {
                auto& pass = m_Passes[passIndex];
                auto& compiled = m_CompiledGraph.passes[passIndex];
                for (const auto& transition : compiled.prologueTransitions) {
                    if (auto texture = GetPhysicalTexture(transition.handle); texture != nullptr) {
                        commandList->SetTextureState(texture, transition.subresources, transition.after);
                    }
                }

                auto framebuffer = GetOrCreateFramebuffer(renderer, pass.declaration.renderTargets);
                RenderGraphContext context{ renderer, *commandList, m_Frame, *this, passIndex, framebuffer };
                if (pass.execute) {
                    pass.execute(context);
                }

                for (const auto& transition : compiled.epilogueTransitions) {
                    if (auto texture = GetPhysicalTexture(transition.handle); texture != nullptr) {
                        commandList->SetTextureState(texture, transition.subresources, transition.after);
                    }
                }
            }
            commandList->Close();
            lastFence = device->ExecuteCommandList(commandList);

            hasPrevious = true;
            previousQueue = batch.queue;
        }

        // 图输出和 ImGui 都会回到 Graphics 队列；若最后一个批处理是 Compute，
        // 必须显式等待其 fence，不能让显示路径依赖未定义的队列调度顺序。
        if (hasPrevious && previousQueue != CommandQueueType::Graphics && lastFence != 0) {
            device->QueueWaitForCommandList(
                CommandQueueType::Graphics,
                previousQueue,
                lastFence);
            ++m_LastWaitCount;
        }

        for (const auto& extraction : m_Extractions) {
            // 只有图执行完成后才把物理句柄写回图外。
            TextureHandle physical = GetPhysicalTexture(extraction.handle);
            if (extraction.output != nullptr) {
                *extraction.output = physical;
            }
        }

        FrameGraphOutput output{};
        output.viewportWidth = m_Frame.outputWidth;
        output.viewportHeight = m_Frame.outputHeight;
        if (m_FinalOutput.Valid()) {
            output.finalColor = m_FinalOutput;
            output.finalColorPhysical = GetPhysicalTexture(m_FinalOutput);
        }
        else if (!m_Extractions.empty()) {
            output.finalColor = m_Extractions.back().handle;
            output.finalColorPhysical = GetPhysicalTexture(output.finalColor);
        }
        // 提交完成后回收达到 fence 的资源，真正在用的对象仍被池和输出引用保活。
        device->RunGarbageCollection();
        if (m_DumpCompileInfo && DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
            const auto& texturePool = m_TexturePool.GetStats();
            const auto& bufferPool = m_BufferPool.GetStats();
            DSM_CORE_INFO(
                "RenderGraph pools: texture(hits={}, misses={}, acquires={}, resident={}, bytes={}) "
                "buffer(hits={}, misses={}, acquires={}, resident={}, bytes={})",
                texturePool.hits,
                texturePool.misses,
                texturePool.frameAcquires,
                texturePool.residentResources,
                texturePool.residentBytes,
                bufferPool.hits,
                bufferPool.misses,
                bufferPool.frameAcquires,
                bufferPool.residentResources,
                bufferPool.residentBytes);
        }
        return output;
    }

    TextureHandle RenderGraph::GetPhysicalTexture(RGTextureHandle handle) const
    {
        if (!handle.Valid() || handle.id >= m_Textures.size()) {
            return nullptr;
        }
        return m_Textures[handle.id].physical;
    }

    BufferHandle RenderGraph::GetPhysicalBuffer(RGBufferHandle handle) const
    {
        if (!handle.Valid() || handle.id >= m_Buffers.size()) {
            return nullptr;
        }
        return m_Buffers[handle.id].physical;
    }

    TextureDesc RenderGraph::GetTextureDesc(RGTextureHandle handle) const
    {
        DSM_CORE_ASSERT(handle.Valid() && handle.id < m_Textures.size(), "RenderGraph: 无效纹理句柄");
        return m_Textures[handle.id].resource.desc;
    }

    BufferDesc RenderGraph::GetBufferDesc(RGBufferHandle handle) const
    {
        DSM_CORE_ASSERT(handle.Valid() && handle.id < m_Buffers.size(), "RenderGraph: 无效 Buffer 句柄");
        return m_Buffers[handle.id].resource.desc;
    }

    size_t RenderGraph::GetAlivePassCount() const noexcept
    {
        return static_cast<size_t>(std::count_if(
            m_Passes.begin(), m_Passes.end(),
            [](const PassNode& pass) { return !pass.culled; }));
    }

    std::vector<std::string> RenderGraph::GetCulledPassNames() const
    {
        std::vector<std::string> names{};
        for (const auto& pass : m_Passes) {
            if (pass.culled) {
                names.push_back(pass.name);
            }
        }
        return names;
    }

    void RenderGraph::DumpLifetimes() const
    {
        for (const auto& texture : m_CompiledGraph.textures) {
            if (texture.firstPass == UINT32_MAX) {
                continue;
            }
            const char* kind = texture.kind == RGResourceKind::Transient ? "transient"
                : texture.kind == RGResourceKind::Persistent ? "persistent"
                : texture.kind == RGResourceKind::Extracted ? "extracted" : "imported";
            if (DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
                DSM_CORE_INFO(
                    "  [{}] {} ({}) life=[{},{}] batch=[{},{}]",
                    texture.handle.id,
                    texture.name,
                    kind,
                    texture.firstPass,
                    texture.lastPass,
                    texture.firstBatch,
                    texture.lastBatch);
            }
        }
    }

    bool RenderGraph::IsTextureDeclaredByPass(uint32_t passIndex, RGTextureHandle handle) const
    {
        const auto& accesses = m_Passes[passIndex].declaration.textureAccesses;
        return std::any_of(accesses.begin(), accesses.end(),
            [handle](const RGTextureAccess& access) { return access.handle == handle; });
    }

    bool RenderGraph::IsBufferDeclaredByPass(uint32_t passIndex, RGBufferHandle handle) const
    {
        const auto& accesses = m_Passes[passIndex].declaration.bufferAccesses;
        return std::any_of(accesses.begin(), accesses.end(),
            [handle](const RGBufferAccess& access) { return access.handle == handle; });
    }

    // ------------------------------------------------------------------
    // RenderGraphBuilder 实现
    // ------------------------------------------------------------------

    RenderGraphBlackboard& RenderGraphBuilder::GetBlackboard() const noexcept
    {
        return m_Graph.GetBlackboard();
    }

    const FrameContext& RenderGraphBuilder::GetFrame() const noexcept
    {
        return m_Graph.m_Frame;
    }

    RGPassHandle RenderGraphBuilder::GetPassHandle() const noexcept
    {
        return { m_PassIndex };
    }

    RGTextureHandle RenderGraphBuilder::GetFinalOutput() const noexcept
    {
        return m_Graph.m_FinalOutput;
    }

    RGTextureHandle RenderGraphBuilder::GetSceneOutput() const noexcept
    {
        return m_Graph.m_SceneOutput;
    }

    RGTextureHandle RenderGraphBuilder::GetTemporalOutput() const noexcept
    {
        return m_Graph.m_TemporalOutput;
    }

    TextureDesc RenderGraphBuilder::GetTextureDesc(RGTextureHandle handle) const
    {
        return m_Graph.GetTextureDesc(handle);
    }

    RGTextureHandle RenderGraphBuilder::CreateTexture(const RGTextureResourceDesc& desc)
    {
        MarkHasDeclaration();
        return m_Graph.CreateTexture(desc);
    }

    RGTextureHandle RenderGraphBuilder::GetPersistentTexture(const char* name, const TextureDesc& desc)
    {
        MarkHasDeclaration();
        return m_Graph.GetPersistentTexture(name, desc);
    }

    RGTextureHandle RenderGraphBuilder::ImportTexture(
        TextureHandle texture,
        const char* name,
        ResourceStates initialState,
        ResourceStates finalState)
    {
        MarkHasDeclaration();
        return m_Graph.ImportTexture(
            std::move(texture),
            name,
            initialState,
            finalState);
    }

    RGBufferHandle RenderGraphBuilder::CreateBuffer(const RGBufferResourceDesc& desc)
    {
        MarkHasDeclaration();
        return m_Graph.CreateBuffer(desc);
    }

    RGBufferHandle RenderGraphBuilder::GetPersistentBuffer(const char* name, const BufferDesc& desc)
    {
        MarkHasDeclaration();
        return m_Graph.GetPersistentBuffer(name, desc);
    }

    RGBufferHandle RenderGraphBuilder::ImportBuffer(
        BufferHandle buffer,
        const char* name,
        ResourceStates initialState,
        ResourceStates finalState)
    {
        MarkHasDeclaration();
        return m_Graph.ImportBuffer(
            std::move(buffer),
            name,
            initialState,
            finalState);
    }

    void RenderGraphBuilder::AddTextureAccess(
        RGTextureHandle handle,
        ResourceStates state,
        RGAccessType type,
        TextureSubresourceSet subresources)
    {
        DSM_CORE_ASSERT(
            handle.Valid() && handle.id < m_Graph.m_Textures.size(),
            "RenderGraphBuilder: 无效纹理句柄");
        DSM_CORE_ASSERT(IsValidResourceState(state), "RenderGraphBuilder: 非法纹理状态");
        MarkHasDeclaration();
        m_Declaration.textureAccesses.push_back({
            handle,
            state,
            type,
            subresources });
    }

    void RenderGraphBuilder::AddBufferAccess(
        RGBufferHandle handle,
        ResourceStates state,
        RGAccessType type)
    {
        DSM_CORE_ASSERT(
            handle.Valid() && handle.id < m_Graph.m_Buffers.size(),
            "RenderGraphBuilder: 无效 Buffer 句柄");
        DSM_CORE_ASSERT(IsValidResourceState(state), "RenderGraphBuilder: 非法 Buffer 状态");
        MarkHasDeclaration();
        m_Declaration.bufferAccesses.push_back({ handle, state, type });
    }

    void RenderGraphBuilder::Read(
        RGTextureHandle handle,
        ResourceStates state,
        TextureSubresourceSet subresources)
    {
        AddTextureAccess(handle, state, RGAccessType::Read, subresources);
    }

    void RenderGraphBuilder::Write(
        RGTextureHandle handle,
        ResourceStates state,
        TextureSubresourceSet subresources)
    {
        AddTextureAccess(handle, state, RGAccessType::Write, subresources);
    }

    void RenderGraphBuilder::ReadWrite(
        RGTextureHandle handle,
        ResourceStates state,
        TextureSubresourceSet subresources)
    {
        AddTextureAccess(handle, state, RGAccessType::ReadWrite, subresources);
    }

    void RenderGraphBuilder::Copy(RGTextureHandle source, RGTextureHandle destination)
    {
        AddTextureAccess(source, ResourceStates::CopySource, RGAccessType::CopySource, AllSubresources);
        AddTextureAccess(destination, ResourceStates::CopyDest, RGAccessType::CopyDestination, AllSubresources);
    }

    void RenderGraphBuilder::Resolve(RGTextureHandle source, RGTextureHandle destination)
    {
        AddTextureAccess(source, ResourceStates::ResolveSource, RGAccessType::ResolveSource, AllSubresources);
        AddTextureAccess(destination, ResourceStates::ResolveDest, RGAccessType::ResolveDestination, AllSubresources);
    }

    void RenderGraphBuilder::Read(RGBufferHandle handle, ResourceStates state)
    {
        AddBufferAccess(handle, state, RGAccessType::Read);
    }

    void RenderGraphBuilder::Write(RGBufferHandle handle, ResourceStates state)
    {
        AddBufferAccess(handle, state, RGAccessType::Write);
    }

    void RenderGraphBuilder::ReadWrite(RGBufferHandle handle, ResourceStates state)
    {
        AddBufferAccess(handle, state, RGAccessType::ReadWrite);
    }

    void RenderGraphBuilder::Copy(RGBufferHandle source, RGBufferHandle destination)
    {
        AddBufferAccess(source, ResourceStates::CopySource, RGAccessType::CopySource);
        AddBufferAccess(destination, ResourceStates::CopyDest, RGAccessType::CopyDestination);
    }

    void RenderGraphBuilder::SetRenderTargets(const RGRenderTargetInfo& targets)
    {
        MarkHasDeclaration();
        m_Declaration.renderTargets = targets;
        for (uint32_t i = 0; i < targets.colorCount; ++i) {
            if (targets.color[i].texture.Valid()) {
                // load=true 的 RT 需要读取旧内容，必须建立 ReadWrite 依赖；
                // 纯 Write 会允许上游颜色生产者在剔除阶段被错误移除。
                const auto accessType = targets.color[i].readOnly
                    ? RGAccessType::Read
                    : targets.color[i].load
                        ? RGAccessType::ReadWrite
                        : RGAccessType::Write;
                AddTextureAccess(
                    targets.color[i].texture,
                    ResourceStates::RenderTarget,
                    accessType,
                    targets.color[i].subresources);
            }
        }
        if (targets.hasDepth && targets.depth.Valid()) {
            AddTextureAccess(
                targets.depth,
                targets.depthReadOnly ? ResourceStates::DepthRead : ResourceStates::DepthWrite,
                targets.depthReadOnly ? RGAccessType::Read : RGAccessType::Write,
                targets.depthSubresources);
        }
    }

    void RenderGraphBuilder::AddDependency(RGPassHandle producer)
    {
        if (!producer.Valid()
            || producer.id >= m_Graph.m_Passes.size()
            || producer.id == m_PassIndex) {
            return;
        }
        auto& dependencies = m_Declaration.explicitDependencies;
        if (std::find(dependencies.begin(), dependencies.end(), producer.id) == dependencies.end()) {
            dependencies.push_back(producer.id);
        }
    }

    void RenderGraphBuilder::MarkExternalOutput(RGTextureHandle handle)
    {
        if (!handle.Valid() || handle.id >= m_Graph.m_Textures.size()) {
            return;
        }
        MarkHasDeclaration();
        m_Declaration.externalOutput = true;
        auto& outputs = m_Declaration.externalOutputTextures;
        if (std::find(outputs.begin(), outputs.end(), handle) == outputs.end()) {
            outputs.push_back(handle);
        }
    }

    void RenderGraphBuilder::QueueTextureExtraction(
        RGTextureHandle handle,
        TextureHandle* output,
        ResourceStates finalState)
    {
        if (!handle.Valid() || handle.id >= m_Graph.m_Textures.size()) {
            return;
        }
        MarkHasDeclaration();
        m_Declaration.extractions.push_back({ handle, output, finalState });
    }

    void RenderGraphBuilder::NeverCull() noexcept
    {
        MarkHasDeclaration();
        m_Declaration.flags |= RGPassFlags::NeverCull;
    }

    void RenderGraphBuilder::MarkHasDeclaration() noexcept
    {
        m_Declaration.hasDeclaration = true;
    }

    RGPassDeclaration RenderGraphBuilder::Finalize()
    {
        DSM_CORE_ASSERT(!m_Finalized, "RenderGraphBuilder: 同一个 Builder 不能重复提交");
        m_Finalized = true;
        return std::move(m_Declaration);
    }

    // ------------------------------------------------------------------
    // RenderGraphContext 实现
    // ------------------------------------------------------------------

    RenderGraphBlackboard& RenderGraphContext::GetBlackboard() const noexcept
    {
        return m_Graph.GetBlackboard();
    }

    RGPassHandle RenderGraphContext::GetPassHandle() const noexcept
    {
        return { m_PassIndex };
    }

    TextureHandle RenderGraphContext::GetTexture(RGTextureHandle handle) const
    {
        DSM_CORE_ASSERT(m_Graph.IsTextureDeclaredByPass(m_PassIndex, handle),
            "RenderGraph: Execute 解析了 Setup 未声明的纹理句柄");
        return m_Graph.GetPhysicalTexture(handle);
    }

    BufferHandle RenderGraphContext::GetBuffer(RGBufferHandle handle) const
    {
        DSM_CORE_ASSERT(m_Graph.IsBufferDeclaredByPass(m_PassIndex, handle),
            "RenderGraph: Execute 解析了 Setup 未声明的 Buffer 句柄");
        return m_Graph.GetPhysicalBuffer(handle);
    }
}
