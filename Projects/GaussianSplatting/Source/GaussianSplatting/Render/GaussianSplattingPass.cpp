#include "Render/GaussianSplattingPass.h"

#include "Math/GaussianProjection.h"

#include "Runtime/EngineRuntime/DSMEngine.h"
#include "Runtime/Render/Renderer/GraphicsRenderer.h"
#include "Runtime/RenderCore/Shader/ShaderCache.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace DSM::GaussianSplatting {
namespace {

    constexpr uint32_t c_ThreadGroupSize = 256;
    constexpr uint32_t c_SortRadixPasses = 16;
    constexpr const char* c_ShaderVersion = "5";

    BufferHandle CreateConstantBuffer(
        IDevice* device,
        size_t byteSize,
        const char* name)
    {
        return device->CreateBuffer(BufferDesc()
            .SetByteSize(byteSize)
            .SetIsConstantBuffer(true)
            .SetIsVolatile(true)
            .SetDebugName(name));
    }

}

    GaussianSplattingPass::GaussianSplattingPass(
        GraphicsRenderer& renderer,
        std::shared_ptr<GaussianScene> scene)
        : m_Scene(std::move(scene))
    {
        if (m_Scene == nullptr) {
            throw std::runtime_error("GaussianSplattingPass 需要有效场景。");
        }

        auto device = renderer.GetDevice();
        m_Resources.SetScene(device, *m_Scene);
        m_FrameConstants = CreateConstantBuffer(
            device,
            sizeof(GaussianFrameConstants),
            "Gaussian.FrameConstants");
        m_SortConstants = CreateConstantBuffer(
            device,
            sizeof(GaussianSortConstants),
            "Gaussian.SortConstants");
        CreatePipelines(renderer);
    }

    void GaussianSplattingPass::CreatePipelines(GraphicsRenderer& renderer)
    {
        auto device = renderer.GetDevice();
        auto& shaderCache = renderer.GetShaderCache();

        m_ProjectionLayout = device->CreateBindingLayout(BindingLayoutDesc()
            .SetVisibility(ShaderType::Compute)
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(1))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(0))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)));
        m_TileCountLayout = device->CreateBindingLayout(BindingLayoutDesc()
            .SetVisibility(ShaderType::Compute)
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(1))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)));
        m_TilePrefixLayout = device->CreateBindingLayout(BindingLayoutDesc()
            .SetVisibility(ShaderType::Compute)
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(1))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)));
        m_TileScatterLayout = device->CreateBindingLayout(BindingLayoutDesc()
            .SetVisibility(ShaderType::Compute)
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(1))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(2))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)));
        m_SortHistogramLayout = device->CreateBindingLayout(BindingLayoutDesc()
            .SetVisibility(ShaderType::Compute)
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(0))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)));
        m_SortPrefixLayout = device->CreateBindingLayout(BindingLayoutDesc()
            .SetVisibility(ShaderType::Compute)
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(0))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)));
        m_SortScatterLayout = device->CreateBindingLayout(BindingLayoutDesc()
            .SetVisibility(ShaderType::Compute)
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_UAV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(1))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)));
        m_RasterLayout = device->CreateBindingLayout(BindingLayoutDesc()
            .SetVisibility(ShaderType::Compute)
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(1))
            .AddItem(BindingLayoutItem::StructuredBuffer_SRV(2))
            .AddItem(BindingLayoutItem::Texture_UAV(0))
            .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)));

        const auto projectionShader = shaderCache.GetOrThrow(ShaderCompileDesc()
            .SetType(ShaderType::Compute)
            .SetMode(ShaderMode::SM_6_6)
            .SetFilename("/GameShaders/GaussianSplatting/GaussianProjectionPass.hlsl")
            .SetEnterPoint("ProjectionCS")
            .AddDefine("GAUSSIAN_SHADER_VERSION", c_ShaderVersion));
        const auto tileCountShader = shaderCache.GetOrThrow(ShaderCompileDesc()
            .SetType(ShaderType::Compute)
            .SetMode(ShaderMode::SM_6_6)
            .SetFilename("/GameShaders/GaussianSplatting/GaussianTileCountPass.hlsl")
            .SetEnterPoint("TileCountCS")
            .AddDefine("GAUSSIAN_SHADER_VERSION", c_ShaderVersion));
        const auto tilePrefixShader = shaderCache.GetOrThrow(ShaderCompileDesc()
            .SetType(ShaderType::Compute)
            .SetMode(ShaderMode::SM_6_6)
            .SetFilename("/GameShaders/GaussianSplatting/GaussianTilePrefixPass.hlsl")
            .SetEnterPoint("TilePrefixCS")
            .AddDefine("GAUSSIAN_SHADER_VERSION", c_ShaderVersion));
        const auto tileScatterShader = shaderCache.GetOrThrow(ShaderCompileDesc()
            .SetType(ShaderType::Compute)
            .SetMode(ShaderMode::SM_6_6)
            .SetFilename("/GameShaders/GaussianSplatting/GaussianTileScatterPass.hlsl")
            .SetEnterPoint("TileScatterCS")
            .AddDefine("GAUSSIAN_SHADER_VERSION", c_ShaderVersion));
        const auto sortHistogramShader = shaderCache.GetOrThrow(ShaderCompileDesc()
            .SetType(ShaderType::Compute)
            .SetMode(ShaderMode::SM_6_6)
            .SetFilename("/GameShaders/GaussianSplatting/GaussianSortPass.hlsl")
            .SetEnterPoint("SortHistogramCS")
            .AddDefine("GAUSSIAN_SHADER_VERSION", c_ShaderVersion));
        const auto sortPrefixShader = shaderCache.GetOrThrow(ShaderCompileDesc()
            .SetType(ShaderType::Compute)
            .SetMode(ShaderMode::SM_6_6)
            .SetFilename("/GameShaders/GaussianSplatting/GaussianSortPass.hlsl")
            .SetEnterPoint("SortPrefixCS")
            .AddDefine("GAUSSIAN_SHADER_VERSION", c_ShaderVersion));
        const auto sortScatterShader = shaderCache.GetOrThrow(ShaderCompileDesc()
            .SetType(ShaderType::Compute)
            .SetMode(ShaderMode::SM_6_6)
            .SetFilename("/GameShaders/GaussianSplatting/GaussianSortPass.hlsl")
            .SetEnterPoint("SortScatterCS")
            .AddDefine("GAUSSIAN_SHADER_VERSION", c_ShaderVersion));
        const auto rasterShader = shaderCache.GetOrThrow(ShaderCompileDesc()
            .SetType(ShaderType::Compute)
            .SetMode(ShaderMode::SM_6_6)
            .SetFilename("/GameShaders/GaussianSplatting/GaussianRasterPass.hlsl")
            .SetEnterPoint("RasterCS")
            .AddDefine("GAUSSIAN_SHADER_VERSION", c_ShaderVersion));

        m_ProjectionPipeline = device->CreateComputePipeline(ComputePipelineDesc()
            .SetComputeShader(projectionShader)
            .AddBindingLayout(m_ProjectionLayout, 0));
        m_TileCountPipeline = device->CreateComputePipeline(ComputePipelineDesc()
            .SetComputeShader(tileCountShader)
            .AddBindingLayout(m_TileCountLayout, 0));
        m_TilePrefixPipeline = device->CreateComputePipeline(ComputePipelineDesc()
            .SetComputeShader(tilePrefixShader)
            .AddBindingLayout(m_TilePrefixLayout, 0));
        m_TileScatterPipeline = device->CreateComputePipeline(ComputePipelineDesc()
            .SetComputeShader(tileScatterShader)
            .AddBindingLayout(m_TileScatterLayout, 0));
        m_SortHistogramPipeline = device->CreateComputePipeline(ComputePipelineDesc()
            .SetComputeShader(sortHistogramShader)
            .AddBindingLayout(m_SortHistogramLayout, 0));
        m_SortPrefixPipeline = device->CreateComputePipeline(ComputePipelineDesc()
            .SetComputeShader(sortPrefixShader)
            .AddBindingLayout(m_SortPrefixLayout, 0));
        m_SortScatterPipeline = device->CreateComputePipeline(ComputePipelineDesc()
            .SetComputeShader(sortScatterShader)
            .AddBindingLayout(m_SortScatterLayout, 0));
        m_RasterPipeline = device->CreateComputePipeline(ComputePipelineDesc()
            .SetComputeShader(rasterShader)
            .AddBindingLayout(m_RasterLayout, 0));
    }

    void GaussianSplattingPass::Setup(RenderGraphBuilder& builder)
    {
        auto renderer = DSMEngine::sm_GlobalContext.renderer.get();
        if (renderer == nullptr) {
            return;
        }

        const auto& frame = builder.GetFrame();
        m_Resources.EnsureFrameResources(
            renderer->GetDevice(),
            std::max(frame.outputWidth, 1u),
            std::max(frame.outputHeight, 1u),
            m_Settings);

        if (m_LastWidth != m_Resources.GetWidth() ||
            m_LastHeight != m_Resources.GetHeight() ||
            m_LastRecordCapacity != m_Resources.GetRecordCapacity()) {
            m_LastWidth = m_Resources.GetWidth();
            m_LastHeight = m_Resources.GetHeight();
            m_LastRecordCapacity = m_Resources.GetRecordCapacity();
            m_BindingsDirty = true;
        }

        m_Output = builder.GetFinalOutput();
        builder.Write(m_Output, ResourceStates::UnorderedAccess);
        builder.NeverCull();
    }

    void GaussianSplattingPass::RebuildBindings(IDevice* device)
    {
        m_ProjectionSet = device->CreateBindingSet(
            BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, m_Resources.baseBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(1, m_Resources.shBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, m_Resources.projectedBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_FrameConstants)),
            m_ProjectionLayout);

        m_TileCountSet = device->CreateBindingSet(
            BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, m_Resources.projectedBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, m_Resources.tileCountsBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(1, m_Resources.statsBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_FrameConstants)),
            m_TileCountLayout);

        m_TilePrefixSet = device->CreateBindingSet(
            BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, m_Resources.tileCountsBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, m_Resources.tileOffsetsBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(1, m_Resources.tileCursorsBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_FrameConstants)),
            m_TilePrefixLayout);

        m_TileScatterSet = device->CreateBindingSet(
            BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, m_Resources.projectedBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, m_Resources.tileCursorsBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(1, m_Resources.sortBufferA))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(2, m_Resources.statsBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_FrameConstants)),
            m_TileScatterLayout);

        m_SortHistogramFromA = device->CreateBindingSet(
            BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, m_Resources.sortBufferA))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, m_Resources.sortHistogramBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_SortConstants)),
            m_SortHistogramLayout);
        m_SortHistogramFromB = device->CreateBindingSet(
            BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, m_Resources.sortBufferB))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, m_Resources.sortHistogramBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_SortConstants)),
            m_SortHistogramLayout);
        m_SortPrefixSet = device->CreateBindingSet(
            BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, m_Resources.sortHistogramBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, m_Resources.sortGroupBasesBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_SortConstants)),
            m_SortPrefixLayout);
        m_SortScatterAToB = device->CreateBindingSet(
            BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, m_Resources.sortBufferA))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, m_Resources.sortBufferB))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(1, m_Resources.sortGroupBasesBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_SortConstants)),
            m_SortScatterLayout);
        m_SortScatterBToA = device->CreateBindingSet(
            BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, m_Resources.sortBufferB))
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, m_Resources.sortBufferA))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(1, m_Resources.sortGroupBasesBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_SortConstants)),
            m_SortScatterLayout);

        m_RasterBindings.clear();
        m_BindingsDirty = false;
    }

    void GaussianSplattingPass::UpdateFrameConstants(
        GraphicsRenderer& renderer,
        const FrameContext& frame,
        ICommandList& commandList)
    {
        const auto& camera = renderer.GetCamera();
        const uint32_t width = std::max(frame.outputWidth, 1u);
        const uint32_t height = std::max(frame.outputHeight, 1u);
        const float tangentY = std::tan(camera.GetFovY() * 0.5f);
        const float tangentX = tangentY * camera.GetAspectRatio();
        const float focalY = 0.5f * float(height) / tangentY;
        const float focalX = 0.5f * float(width) / tangentX;

        GaussianFrameConstants constants{};
        constants.view = camera.GetViewMatrix();
        constants.viewport = Math::Vector4{
            float(width),
            float(height),
            focalX,
            focalY};
        const auto cameraPosition = camera.GetPosition();
        constants.cameraPositionNear = Math::Vector4{
            float(cameraPosition.Get(0)),
            float(cameraPosition.Get(1)),
            float(cameraPosition.Get(2)),
            camera.GetNearZ()};
        constants.projection = Math::Vector4{
            tangentX,
            tangentY,
            camera.GetFarZ(),
            m_Settings.lowPassFilter};
        constants.radius = Math::Vector4{
            m_Settings.minimumRadiusPixels,
            m_Settings.maximumRadiusPixels,
            m_Settings.alphaCutoff,
            0.0f};
        constants.grid = UInt4{
            m_Resources.GetTileCountX(),
            m_Resources.GetTileCountY(),
            m_Resources.GetGaussianCount(),
            c_GaussianTileSize};
        constants.control = UInt4{
            m_Resources.GetRecordCapacity(),
            m_Resources.GetShDegree(),
            m_Settings.debugMode,
            m_Settings.maximumSplatsPerPixel};
        constants.background = Math::Vector4{0.018f, 0.024f, 0.032f, 1.0f};

        commandList.WriteBuffer(m_FrameConstants, &constants, sizeof(constants));
    }

    void GaussianSplattingPass::RecordSortPasses(ICommandList& commandList)
    {
        const uint32_t groupCount = m_Resources.GetSortGroupCount();
        const uint32_t entryCount = m_Resources.GetRecordCapacity();
        for (uint32_t pass = 0; pass < c_SortRadixPasses; ++pass) {
            GaussianSortConstants sortConstants{};
            sortConstants.shift = pass * 4u;
            sortConstants.entryCount = entryCount;
            sortConstants.groupCount = groupCount;
            commandList.WriteBuffer(m_SortConstants, &sortConstants, sizeof(sortConstants));

            const bool sourceIsA = (pass % 2u) == 0u;
            commandList.SetComputeState(ComputeState()
                .SetPipeline(m_SortHistogramPipeline)
                .AddBindingSet(sourceIsA ? m_SortHistogramFromA : m_SortHistogramFromB));
            commandList.Dispatch(groupCount, 1, 1);

            commandList.SetComputeState(ComputeState()
                .SetPipeline(m_SortPrefixPipeline)
                .AddBindingSet(m_SortPrefixSet));
            commandList.Dispatch(1, 1, 1);

            commandList.SetComputeState(ComputeState()
                .SetPipeline(m_SortScatterPipeline)
                .AddBindingSet(sourceIsA ? m_SortScatterAToB : m_SortScatterBToA));
            commandList.Dispatch(groupCount, 1, 1);
        }
    }

    void GaussianSplattingPass::ExecutePass(RenderGraphContext& context)
    {
        auto& renderer = context.GetRenderer();
        auto device = renderer.GetDevice();
        auto& commandList = context.GetCommandList();
        auto output = context.GetTexture(m_Output);
        if (output == nullptr || m_Resources.baseBuffer == nullptr) {
            return;
        }

        if (m_Resources.IsAssetUploadPending()) {
            m_Resources.RecordAssetUpload(commandList);
            m_Resources.MarkAssetUploadRecorded();
        }

        UpdateFrameConstants(renderer, context.GetFrame(), commandList);
        if (m_BindingsDirty) {
            RebuildBindings(device);
        }

        // 同一 Buffer 连续以 UAV 访问时，RHI 不会自动推断元素级依赖。
        // 排序、散射和统计都依赖前一个 Dispatch 的完整写入，必须逐次插入 UAV barrier。
        commandList.SetEnableUavBarriersForBuffer(m_Resources.projectedBuffer, true);
        commandList.SetEnableUavBarriersForBuffer(m_Resources.tileCountsBuffer, true);
        commandList.SetEnableUavBarriersForBuffer(m_Resources.tileCursorsBuffer, true);
        commandList.SetEnableUavBarriersForBuffer(m_Resources.statsBuffer, true);
        commandList.SetEnableUavBarriersForBuffer(m_Resources.sortBufferA, true);
        commandList.SetEnableUavBarriersForBuffer(m_Resources.sortBufferB, true);
        commandList.SetEnableUavBarriersForBuffer(m_Resources.sortHistogramBuffer, true);
        commandList.SetEnableUavBarriersForBuffer(m_Resources.sortGroupBasesBuffer, true);

        commandList.ClearBufferUInt(m_Resources.tileCountsBuffer, 0u);
        commandList.ClearBufferUInt(m_Resources.statsBuffer, 0u);
        commandList.ClearBufferUInt(m_Resources.sortBufferA, 0xffffffffu);

        const uint32_t gaussianGroups =
            (m_Resources.GetGaussianCount() + c_ThreadGroupSize - 1u) /
            c_ThreadGroupSize;
        commandList.SetComputeState(ComputeState()
            .SetPipeline(m_ProjectionPipeline)
            .AddBindingSet(m_ProjectionSet));
        commandList.Dispatch(gaussianGroups, 1, 1);

        commandList.SetComputeState(ComputeState()
            .SetPipeline(m_TileCountPipeline)
            .AddBindingSet(m_TileCountSet));
        commandList.Dispatch(gaussianGroups, 1, 1);

        commandList.SetComputeState(ComputeState()
            .SetPipeline(m_TilePrefixPipeline)
            .AddBindingSet(m_TilePrefixSet));
        commandList.Dispatch(1, 1, 1);

        // Prefix 与 Scatter 都通过 UAV 访问游标。显式做一次状态离返，
        // 避免部分驱动只依赖同一 UAV 状态而不插入执行依赖。
        commandList.SetBufferState(
            m_Resources.tileCursorsBuffer,
            ResourceStates::ShaderResource);
        commandList.CommitBarriers();
        commandList.SetBufferState(
            m_Resources.tileCursorsBuffer,
            ResourceStates::UnorderedAccess);
        commandList.CommitBarriers();

        commandList.SetComputeState(ComputeState()
            .SetPipeline(m_TileScatterPipeline)
            .AddBindingSet(m_TileScatterSet));
        commandList.Dispatch(gaussianGroups, 1, 1);

        RecordSortPasses(commandList);

        auto binding = std::find_if(
            m_RasterBindings.begin(),
            m_RasterBindings.end(),
            [output](const RasterBindingEntry& entry)
            {
                return entry.output == output;
            });
        if (binding == m_RasterBindings.end()) {
            auto bindingSet = device->CreateBindingSet(
                BindingSetDesc()
                    .AddItem(BindingSetItem::StructuredBuffer_SRV(
                        0, m_Resources.projectedBuffer))
                    .AddItem(BindingSetItem::StructuredBuffer_SRV(
                        1, m_Resources.sortBufferA))
                    .AddItem(BindingSetItem::StructuredBuffer_SRV(
                        2, m_Resources.tileOffsetsBuffer))
                    .AddItem(BindingSetItem::Texture_UAV(0, output))
                    .AddItem(BindingSetItem::ConstantBuffer(0, m_FrameConstants)),
                m_RasterLayout);
            m_RasterBindings.push_back({output, bindingSet});
            binding = m_RasterBindings.end() - 1;
        }

        commandList.SetComputeState(ComputeState()
            .SetPipeline(m_RasterPipeline)
            .AddBindingSet(binding->bindingSet));
        commandList.Dispatch(
            Math::DivideByMultiple(m_Resources.GetWidth(), 8),
            Math::DivideByMultiple(m_Resources.GetHeight(), 8),
            1);
    }

    void GaussianSplattingPass::OnResize(
        GraphicsRenderer& renderer,
        uint32_t,
        uint32_t)
    {
        renderer.GetDevice()->WaitForIdle();
        m_BindingsDirty = true;
        m_RasterBindings.clear();
        m_Output = {};
    }

    bool GaussianSplattingPass::CaptureDiagnostics(
        GraphicsRenderer& renderer,
        GaussianGpuDiagnostics& diagnostics,
        std::string& error) const
    {
        auto device = renderer.GetDevice();
        if (device == nullptr || m_Resources.projectedBuffer == nullptr) {
            error = "Gaussian 资源尚未初始化。";
            return false;
        }

        const size_t projectedBytes =
            size_t(m_Resources.GetGaussianCount()) * sizeof(GaussianProjectedGpu);
        const size_t tileCountBytes =
            size_t(m_Resources.GetTileCount()) * sizeof(uint32_t);
        const size_t tileOffsetBytes =
            size_t(m_Resources.GetTileCount() + 1u) * sizeof(uint32_t);
        const size_t sortBytes =
            size_t(m_Resources.GetRecordCapacity()) * sizeof(GaussianSortEntry);

        auto createReadback = [device](size_t byteSize, const char* name)
        {
            return device->CreateBuffer(BufferDesc()
                .SetByteSize(std::max<size_t>(byteSize, 4))
                .SetInitialState(ResourceStates::CopyDest)
                .SetCpuAccess(CpuAccessMode::Read)
                .SetDebugName(name));
        };
        auto projectedReadback = createReadback(projectedBytes, "Gaussian.Projected.Readback");
        auto tileCountReadback = createReadback(tileCountBytes, "Gaussian.TileCount.Readback");
        auto tileOffsetReadback = createReadback(tileOffsetBytes, "Gaussian.TileOffset.Readback");
        auto tileCursorReadback = createReadback(tileCountBytes, "Gaussian.TileCursor.Readback");
        auto sortReadback = createReadback(sortBytes, "Gaussian.Sort.Readback");
        auto statsReadback = createReadback(sizeof(GaussianStatsGpu), "Gaussian.Stats.Readback");
        if (!projectedReadback || !tileCountReadback || !tileOffsetReadback ||
            !tileCursorReadback ||
            !sortReadback || !statsReadback) {
            error = "创建 Gaussian 诊断 Readback Buffer 失败。";
            return false;
        }

        auto commandList = device->CreateCommandList(CommandListParameters()
            .SetQueueType(CommandQueueType::Graphics)
            .SetDebugName("Gaussian Diagnostics Readback"));
        commandList->Open();
        commandList->CopyBuffer(
            projectedReadback, 0, m_Resources.projectedBuffer, 0, projectedBytes);
        commandList->CopyBuffer(
            tileCountReadback, 0, m_Resources.tileCountsBuffer, 0, tileCountBytes);
        commandList->CopyBuffer(
            tileOffsetReadback, 0, m_Resources.tileOffsetsBuffer, 0, tileOffsetBytes);
        commandList->CopyBuffer(
            tileCursorReadback, 0, m_Resources.tileCursorsBuffer, 0, tileCountBytes);
        commandList->CopyBuffer(
            sortReadback, 0, m_Resources.sortBufferA, 0, sortBytes);
        commandList->CopyBuffer(
            statsReadback, 0, m_Resources.statsBuffer, 0, sizeof(GaussianStatsGpu));
        commandList->Close();
        device->ExecuteCommandList(commandList);
        if (!device->WaitForIdle()) {
            error = "等待 Gaussian 诊断读回失败。";
            return false;
        }

        diagnostics.projected.resize(m_Resources.GetGaussianCount());
        diagnostics.tileCounts.resize(m_Resources.GetTileCount());
        diagnostics.tileOffsets.resize(m_Resources.GetTileCount() + 1u);
        diagnostics.tileCursors.resize(m_Resources.GetTileCount());
        diagnostics.sortEntries.resize(m_Resources.GetRecordCapacity());
        auto read = [device](IBuffer* buffer, void* destination, size_t byteSize)
        {
            const void* source = device->MapBuffer(buffer, CpuAccessMode::Read);
            if (source == nullptr) {
                return false;
            }
            std::memcpy(destination, source, byteSize);
            device->UnmapBuffer(buffer);
            return true;
        };
        const bool readSucceeded =
            read(projectedReadback, diagnostics.projected.data(), projectedBytes) &&
            read(tileCountReadback, diagnostics.tileCounts.data(), tileCountBytes) &&
            read(tileOffsetReadback, diagnostics.tileOffsets.data(), tileOffsetBytes) &&
            read(tileCursorReadback, diagnostics.tileCursors.data(), tileCountBytes) &&
            read(sortReadback, diagnostics.sortEntries.data(), sortBytes) &&
            read(statsReadback, &diagnostics.stats, sizeof(diagnostics.stats));
        if (!readSucceeded) {
            error = "映射 Gaussian 诊断 Readback Buffer 失败。";
            return false;
        }
        error.clear();
        return true;
    }

}

