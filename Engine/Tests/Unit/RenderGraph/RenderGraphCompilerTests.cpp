#include "Runtime/RenderCore/RenderGraph/RenderGraph.h"

#include <cstdio>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

using namespace DSM;

namespace {
    void Require(bool condition, const char* message)
    {
        if (!condition) {
            throw std::runtime_error(message);
        }
    }

    class TestPass final
    {
    public:
        using SetupFn = std::function<void(RenderGraphBuilder&)>;
        using ExecuteFn = std::function<void(RenderGraphContext&)>;

        TestPass(
            std::string name,
            RGPassFlags flags,
            SetupFn setup,
            ExecuteFn execute = {})
            : m_Name(std::move(name))
            , m_Flags(flags)
            , m_Setup(std::move(setup))
            , m_Execute(std::move(execute))
        {
        }

        const char* GetName() const noexcept { return m_Name.c_str(); }
        RGPassFlags GetPassFlags() const noexcept { return m_Flags; }

        void Setup(RenderGraphBuilder& builder)
        {
            if (m_Setup) {
                m_Setup(builder);
            }
        }

        void Execute(RenderGraphContext& context)
        {
            if (m_Execute) {
                m_Execute(context);
            }
        }

    private:
        std::string m_Name{};
        RGPassFlags m_Flags = RGPassFlags::None;
        SetupFn m_Setup{};
        ExecuteFn m_Execute{};
    };

    void AddTestPass(RenderGraph& graph, TestPass& pass)
    {
        graph.AddPass(
            pass.GetName(),
            CommandQueueType::Graphics,
            pass.GetPassFlags(),
            [&pass](RenderGraphBuilder& builder) { pass.Setup(builder); },
            [&pass](RenderGraphContext& context) { pass.Execute(context); });
    }

    void TestDeadPassCulled()
    {
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto texture = graph.CreateTexture({
            TextureDesc().SetWidth(16).SetHeight(16).SetFormat(Format::RGBA8_UNORM),
            "DeadTexture",
            RGResourceKind::Transient,
            ResourceStates::RenderTarget,
            ResourceStates::Unknown });

        TestPass dead{
            "DeadPass",
            RGPassFlags::None,
            [texture](RenderGraphBuilder& builder) {
                builder.Write(texture, ResourceStates::RenderTarget);
            } };
        AddTestPass(graph, dead);
        graph.Compile();
        Require(graph.GetAlivePassCount() == 0, "无输出写 Pass 应被剔除");
    }

    void TestRawProducerKept()
    {
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto source = graph.CreateTexture({
            TextureDesc().SetWidth(16).SetHeight(16).SetFormat(Format::RGBA8_UNORM),
            "Source",
            RGResourceKind::Transient,
            ResourceStates::RenderTarget,
            ResourceStates::Unknown });
        const auto output = graph.CreateTexture({
            TextureDesc().SetWidth(16).SetHeight(16).SetFormat(Format::RGBA8_UNORM),
            "Output",
            RGResourceKind::Extracted,
            ResourceStates::RenderTarget,
            ResourceStates::Common });

        TestPass producer{
            "Producer",
            RGPassFlags::None,
            [source](RenderGraphBuilder& builder) {
                builder.Write(source, ResourceStates::RenderTarget);
            } };
        TestPass consumer{
            "Consumer",
            RGPassFlags::ExternalOutput,
            [source, output](RenderGraphBuilder& builder) {
                builder.Read(source, ResourceStates::ShaderResource);
                builder.Write(output, ResourceStates::RenderTarget);
            } };

        AddTestPass(graph, producer);
        AddTestPass(graph, consumer);
        graph.Compile();
        Require(graph.GetAlivePassCount() == 2, "RAW 生产者必须存活");
        Require(graph.GetCulledPassNames().empty(), "RAW 不应产生剔除");
        Require(graph.GetCompiledGraph().batches.size() == 1, "同队列 Pass 应合并批次");
    }

    void TestOverwriteCullsOldWriter()
    {
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto texture = graph.CreateTexture({
            TextureDesc().SetWidth(16).SetHeight(16).SetFormat(Format::RGBA8_UNORM),
            "Overwritten",
            RGResourceKind::Transient,
            ResourceStates::RenderTarget,
            ResourceStates::Unknown });
        const auto output = graph.CreateTexture({
            TextureDesc().SetWidth(16).SetHeight(16).SetFormat(Format::RGBA8_UNORM),
            "Final",
            RGResourceKind::Extracted,
            ResourceStates::RenderTarget,
            ResourceStates::Common });

        TestPass oldWriter{
            "OldWriter",
            RGPassFlags::None,
            [texture](RenderGraphBuilder& builder) {
                builder.Write(texture, ResourceStates::RenderTarget);
            } };
        TestPass overwrite{
            "Overwrite",
            RGPassFlags::None,
            [texture](RenderGraphBuilder& builder) {
                builder.Write(texture, ResourceStates::RenderTarget);
            } };
        TestPass consumer{
            "FinalConsumer",
            RGPassFlags::ExternalOutput,
            [texture, output](RenderGraphBuilder& builder) {
                builder.Read(texture, ResourceStates::ShaderResource);
                builder.Write(output, ResourceStates::RenderTarget);
            } };

        AddTestPass(graph, oldWriter);
        AddTestPass(graph, overwrite);
        AddTestPass(graph, consumer);
        graph.Compile();
        Require(graph.GetAlivePassCount() == 2, "被覆盖写且无人读取的旧生产者应剔除");
        const auto culled = graph.GetCulledPassNames();
        Require(culled.size() == 1 && culled.front() == "OldWriter", "应只剔除 OldWriter");
    }

    void TestRenderTargetsDeclareWrites()
    {
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto color = graph.CreateTexture({
            TextureDesc().SetWidth(32).SetHeight(32).SetFormat(Format::RGBA8_UNORM)
                .SetIsRenderTarget(true),
            "Color",
            RGResourceKind::Extracted,
            ResourceStates::RenderTarget,
            ResourceStates::Common });
        const auto depth = graph.CreateTexture({
            TextureDesc().SetWidth(32).SetHeight(32).SetFormat(Format::D32)
                .SetIsRenderTarget(true),
            "Depth",
            RGResourceKind::Transient,
            ResourceStates::DepthWrite,
            ResourceStates::Unknown });

        TestPass pass{
            "RenderTargetPass",
            RGPassFlags::ExternalOutput,
            [color, depth](RenderGraphBuilder& builder) {
                RGRenderTargetInfo targets{};
                targets.AddColor(RGRenderTargetBinding{}.SetTexture(color));
                targets.SetDepth(depth);
                builder.SetRenderTargets(targets);
            } };
        AddTestPass(graph, pass);
        graph.Compile();
        Require(graph.GetAlivePassCount() == 1, "RenderTarget Pass 应因自动写声明而存活");
        Require(graph.GetCompileStats().textureTransitionCount >= 1, "更新 RenderTarget 应产生状态转换");
    }

    void TestLoadedRenderTargetKeepsProducer()
    {
        // load=true 表示混合/叠加，必须保留前序颜色生产者。
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto color = graph.CreateTexture({
            TextureDesc().SetWidth(32).SetHeight(32).SetFormat(Format::RGBA8_UNORM)
                .SetIsRenderTarget(true),
            "LoadedColor",
            RGResourceKind::Transient,
            ResourceStates::RenderTarget,
            ResourceStates::Unknown });

        TestPass writer{
            "ColorWriter",
            RGPassFlags::None,
            [color](RenderGraphBuilder& builder) {
                builder.Write(color, ResourceStates::RenderTarget);
            } };
        TestPass blendReader{
            "ColorBlendReader",
            RGPassFlags::NeverCull,
            [color](RenderGraphBuilder& builder) {
                RGRenderTargetInfo targets{};
                targets.AddColor(RGRenderTargetBinding{}
                    .SetTexture(color)
                    .SetLoad(true));
                builder.SetRenderTargets(targets);
            } };

        AddTestPass(graph, writer);
        AddTestPass(graph, blendReader);
        graph.Compile();
        Require(graph.GetAlivePassCount() == 2, "load RenderTarget 必须依赖并保留前序颜色生产者");
        Require(graph.GetCulledPassNames().empty(), "load RenderTarget 不应剔除前序生产者");
    }

    void TestImportedBufferWriteIsRoot()
    {
        // 写 Imported Buffer 等价于图外副作用，不能因为没有纹理消费者而被剔除。
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto buffer = graph.ImportBuffer(
            BufferHandle{},
            "ImportedOutput",
            ResourceStates::Common,
            ResourceStates::Common);
        TestPass writer{
            "ImportedBufferWriter",
            RGPassFlags::None,
            [buffer](RenderGraphBuilder& builder) {
                builder.Write(buffer, ResourceStates::UnorderedAccess);
            } };

        AddTestPass(graph, writer);
        graph.Compile();
        Require(graph.GetAlivePassCount() == 1, "写 Imported Buffer 的 Pass 必须作为图外副作用根存活");
    }

    void TestMultipleReadStatesMerge()
    {
        // 同一 Pass 同时把 Depth 当 DSV 和 SRV 时，应生成组合只读状态。
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto depth = graph.CreateTexture({
            TextureDesc().SetWidth(16).SetHeight(16).SetFormat(Format::D32)
                .SetIsRenderTarget(true),
            "DepthReadCombined",
            RGResourceKind::Transient,
            ResourceStates::DepthWrite,
            ResourceStates::Unknown });
        TestPass reader{
            "DepthReadCombinedPass",
            RGPassFlags::NeverCull,
            [depth](RenderGraphBuilder& builder) {
                builder.Read(depth, ResourceStates::DepthRead);
                builder.Read(depth, ResourceStates::ShaderResource);
            } };

        AddTestPass(graph, reader);
        graph.Compile();
        const auto& transitions = graph.GetCompiledGraph().passes[0].prologueTransitions;
        Require(transitions.size() == 1, "同一 Pass 的多个只读状态应合并为一个过渡");
        Require(
            transitions[0].after == (ResourceStates::DepthRead | ResourceStates::ShaderResource),
            "同一 Pass 的多个只读状态必须按位合并");
    }

    void TestPassWriteStateBoundary()
    {
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto color = graph.CreateTexture({
            TextureDesc().SetWidth(16).SetHeight(16).SetFormat(Format::RGBA8_UNORM)
                .SetIsRenderTarget(true),
            "PassWriteBoundary",
            RGResourceKind::Persistent,
            ResourceStates::ShaderResource,
            ResourceStates::Unknown });
        TestPass pass{
            "ReadWriteBoundaryPass",
            RGPassFlags::NeverCull,
            [color](RenderGraphBuilder& builder) {
                builder.Read(color, ResourceStates::ShaderResource);
                builder.Write(color, ResourceStates::RenderTarget);
                builder.Write(color, ResourceStates::RenderTarget);
                builder.Read(color, ResourceStates::ShaderResource);
            } };

        AddTestPass(graph, pass);
        graph.Compile();
        const auto& transitions = graph.GetCompiledGraph().passes[0].prologueTransitions;
        Require(transitions.size() == 1, "读后写仍应只生成一个 Pass 边界过渡");
        Require(
            transitions[0].after == ResourceStates::RenderTarget,
            "同一 Pass 存在写时应以写状态作为边界状态");
    }

    void TestExplicitOutputRoot()
    {
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto texture = graph.CreateTexture({
            TextureDesc().SetWidth(8).SetHeight(8).SetFormat(Format::RGBA8_UNORM),
            "OutputRoot",
            RGResourceKind::Extracted,
            ResourceStates::RenderTarget,
            ResourceStates::Common });

        TextureHandle output{};
        TestPass pass{
            "ExtractPass",
            RGPassFlags::None,
            [texture, &output](RenderGraphBuilder& builder) {
                builder.Write(texture, ResourceStates::RenderTarget);
                builder.QueueTextureExtraction(texture, std::addressof(output));
            } };
        AddTestPass(graph, pass);
        graph.Compile();
        Require(graph.GetAlivePassCount() == 1, "Extracted 输出必须建立剔除根");
    }

    void TestBuilderNeverCullWithoutResources()
    {
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});

        TestPass pass{
            "BuilderSideEffect",
            RGPassFlags::None,
            [](RenderGraphBuilder& builder) {
                builder.NeverCull();
            } };
        AddTestPass(graph, pass);
        graph.Compile();

        Require(graph.GetAlivePassCount() == 1,
            "Builder::NeverCull 应同时建立声明和剔除根");
    }

    void TestBuilderMarkExternalOutputKeepsWriter()
    {
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto texture = graph.CreateTexture({
            TextureDesc().SetWidth(8).SetHeight(8).SetFormat(Format::RGBA8_UNORM),
            "BuilderExternalOutput",
            RGResourceKind::Transient,
            ResourceStates::RenderTarget,
            ResourceStates::Unknown });

        TestPass pass{
            "BuilderExternalOutputPass",
            RGPassFlags::None,
            [texture](RenderGraphBuilder& builder) {
                builder.Write(texture, ResourceStates::RenderTarget);
                builder.MarkExternalOutput(texture);
            } };
        AddTestPass(graph, pass);
        graph.Compile();

        Require(graph.GetAlivePassCount() == 1,
            "Builder::MarkExternalOutput 必须建立剔除根");
    }

    void TestFinalOutputMarksTransientRoot()
    {
        // 即使最终输出不是 Extracted，SetFinalOutput 也必须建立剔除根。
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto texture = graph.CreateTexture({
            TextureDesc().SetWidth(8).SetHeight(8).SetFormat(Format::RGBA8_UNORM)
                .SetIsRenderTarget(true),
            "TransientFinalOutput",
            RGResourceKind::Transient,
            ResourceStates::RenderTarget,
            ResourceStates::Unknown });
        TestPass pass{
            "TransientFinalWriter",
            RGPassFlags::None,
            [texture](RenderGraphBuilder& builder) {
                builder.Write(texture, ResourceStates::RenderTarget);
            } };
        AddTestPass(graph, pass);
        graph.SetFinalOutput(texture);
        graph.Compile();
        Require(graph.GetAlivePassCount() == 1, "SetFinalOutput 必须把非 Extracted 输出标记为剔除根");
    }

    void TestTextureFirstPassLifetime()
    {
        RenderGraph graph{};
        graph.NewFrame(nullptr, FrameContext{});
        const auto texture = graph.CreateTexture({
            TextureDesc().SetWidth(8).SetHeight(8).SetFormat(Format::RGBA8_UNORM),
            "LifetimeTexture",
            RGResourceKind::Transient,
            ResourceStates::RenderTarget,
            ResourceStates::Unknown });

        TestPass unrelated{
            "UnrelatedPass",
            RGPassFlags::NeverCull,
            [](RenderGraphBuilder& builder) {
                builder.NeverCull();
            } };
        TestPass writer{
            "LifetimeWriter",
            RGPassFlags::NeverCull,
            [texture](RenderGraphBuilder& builder) {
                builder.Write(texture, ResourceStates::RenderTarget);
            } };
        TestPass reader{
            "LifetimeReader",
            RGPassFlags::NeverCull,
            [texture](RenderGraphBuilder& builder) {
                builder.Read(texture, ResourceStates::ShaderResource);
            } };

        AddTestPass(graph, unrelated);
        AddTestPass(graph, writer);
        AddTestPass(graph, reader);
        graph.Compile();

        const auto& compiled = graph.GetCompiledGraph().textures[texture.id];
        Require(compiled.firstPass == 1, "Texture firstPass 必须记录首次实际访问的 Pass");
        Require(compiled.lastPass == 2, "Texture lastPass 必须记录最后一次实际访问的 Pass");
    }

    void TestResourcePoolTraits()
    {
        const TextureDesc textureA = TextureDesc()
            .SetWidth(32)
            .SetHeight(16)
            .SetFormat(Format::RGBA8_UNORM)
            .SetDebugName("TextureA");
        const TextureDesc textureB = TextureDesc()
            .SetWidth(32)
            .SetHeight(16)
            .SetFormat(Format::RGBA8_UNORM)
            .SetDebugName("TextureB");
        Require(RGTexturePool::LayoutEquals(textureA, textureB),
            "纹理池比较应忽略调试名等非布局字段");
        Require(!RGTexturePool::LayoutEquals(
            textureA,
            TextureDesc(textureB).SetFormat(Format::RGBA16_FLOAT)),
            "纹理池比较必须识别格式变化");
        TextureDesc textureWithoutSrv = textureA;
        textureWithoutSrv.isShaderResource = false;
        Require(!RGTexturePool::LayoutEquals(textureA, textureWithoutSrv),
            "纹理池比较必须识别 Shader Resource 标志变化");
        Require(!RGTexturePool::LayoutEquals(
            textureA,
            TextureDesc(textureA).SetSharedResourceFlags(SharedResourceFlags::Shared)),
            "纹理池比较必须识别共享资源标志变化");
        Require(!RGTexturePoolTraits::CanPool(
            TextureDesc(textureA).SetIsVirtual(true)),
            "Virtual Texture 不应进入帧槽池");
        TextureDesc tiledTexture = textureA;
        tiledTexture.isTiled = true;
        Require(!RGTexturePoolTraits::CanPool(tiledTexture),
            "Tiled Texture 不应进入帧槽池");
        Require(!RGTexturePoolTraits::CanPool(
            TextureDesc(textureA).SetSharedResourceFlags(SharedResourceFlags::Shared)),
            "共享 Texture 不应进入帧槽池");

        const BufferDesc bufferA = BufferDesc()
            .SetByteSize(256)
            .SetStructStride(16)
            .SetCanHaveUAVs(true)
            .SetDebugName("BufferA");
        const BufferDesc bufferB = BufferDesc()
            .SetByteSize(256)
            .SetStructStride(16)
            .SetCanHaveUAVs(true)
            .SetDebugName("BufferB");
        Require(RGBufferPool::LayoutEquals(bufferA, bufferB),
            "Buffer 池比较应忽略调试名等非布局字段");
        Require(!RGBufferPool::LayoutEquals(
            bufferA,
            BufferDesc(bufferB).SetStructStride(32)),
            "Buffer 池比较必须识别布局变化");
        Require(!RGBufferPoolTraits::CanPool(
            BufferDesc(bufferA).SetCpuAccess(CpuAccessMode::Write)),
            "CPU 可见 Buffer 不应进入帧槽池");
        Require(!RGBufferPoolTraits::CanPool(
            BufferDesc(bufferA).SetIsVirtual(true)),
            "Virtual Buffer 不应进入帧槽池");
        BufferDesc sharedBuffer = bufferA;
        sharedBuffer.sharedResourceFlags = SharedResourceFlags::Shared;
        Require(!RGBufferPoolTraits::CanPool(sharedBuffer),
            "共享 Buffer 不应进入帧槽池");
    }

    void TestResourceStateValidation()
    {
        Require(IsValidResourceState(ResourceStates::ShaderResource),
            "单一只读状态应合法");
        Require(IsValidResourceState(ResourceStates::DepthRead | ResourceStates::ShaderResource),
            "DepthRead 与 ShaderResource 应可组合");
        Require(IsValidResourceState(ResourceStates::CopySource | ResourceStates::ShaderResource),
            "D3D12 允许任意只读状态按位组合");
        Require(IsValidResourceState(ResourceStates::VertexBuffer | ResourceStates::IndexBuffer),
            "多个只读阶段状态应可组合");
        Require(IsValidResourceState(ResourceStates::Common),
            "Common 应作为独立状态合法");
        Require(IsValidResourceState(ResourceStates::Present),
            "Present 应作为独立状态合法");

        Require(!IsValidResourceState(ResourceStates::Unknown),
            "Unknown 不能作为 Pass 访问状态");
        Require(!IsValidResourceState(ResourceStates::Common | ResourceStates::ShaderResource),
            "Common 不能与其他状态组合");
        Require(!IsValidResourceState(ResourceStates::Present | ResourceStates::ShaderResource),
            "Present 不能与其他状态组合");
        Require(!IsValidResourceState(ResourceStates::DepthRead | ResourceStates::DepthWrite),
            "DepthRead 与 DepthWrite 不能组合");
        Require(!IsValidResourceState(ResourceStates::RenderTarget | ResourceStates::UnorderedAccess),
            "两个写状态不能组合");
        Require(!IsValidResourceState(
            ResourceStates::RenderTarget | ResourceStates::ShaderResource),
            "写状态不能与只读状态组合");
        Require(!IsValidResourceState(
            ResourceStates::AccelStructRead | ResourceStates::ShaderResource),
            "加速结构状态必须独占");
        Require(!CanCombineResourceStates(
            ResourceStates::ShaderResource,
            ResourceStates::UnorderedAccess),
            "只读写合并必须拒绝写状态");
    }
}

int main()
{
    try {
        TestDeadPassCulled();
        TestRawProducerKept();
        TestOverwriteCullsOldWriter();
        TestRenderTargetsDeclareWrites();
        TestLoadedRenderTargetKeepsProducer();
        TestImportedBufferWriteIsRoot();
        TestMultipleReadStatesMerge();
        TestPassWriteStateBoundary();
        TestExplicitOutputRoot();
        TestBuilderNeverCullWithoutResources();
        TestBuilderMarkExternalOutputKeepsWriter();
        TestFinalOutputMarksTransientRoot();
        TestTextureFirstPassLifetime();
        TestResourcePoolTraits();
        TestResourceStateValidation();
        std::puts("RenderGraphCompilerTests: PASS");
        return 0;
    }
    catch (const std::exception& error) {
        std::fprintf(stderr, "RenderGraphCompilerTests: FAIL: %s\n", error.what());
        return 1;
    }
}
