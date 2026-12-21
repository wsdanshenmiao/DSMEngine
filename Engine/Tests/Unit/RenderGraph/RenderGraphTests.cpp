#include "Runtime/EngineRuntime/DSMEngine.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraph.h"
#include "Runtime/Render/Renderer/GraphicsRenderer.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace DSM;

namespace {
    using Microsoft::WRL::ComPtr;

    void Require(bool condition, const char* message)
    {
        if (!condition) {
            throw std::runtime_error(message);
        }
    }

    class Messages final : public IMessageCallback
    {
    public:
        void Message(MessageSeverity severity, const char* text) const override
        {
            if (severity == MessageSeverity::Warning
                || severity == MessageSeverity::Error
                || severity == MessageSeverity::Fatal) {
                failed = true;
                std::fprintf(stderr, "GPU: %s\n", text);
            }
        }

        mutable bool failed = false;
    };

    class ClearPass final
    {
    public:
        ClearPass(
            RGTextureHandle color,
            RGTextureHandle depth,
            Color clearColor,
            TextureHandle* extractionOutput)
            : m_Color(color)
            , m_Depth(depth)
            , m_ClearColor(clearColor)
            , m_ExtractionOutput(extractionOutput)
        {
        }

        const char* GetName() const noexcept { return "CoreGraphClearPass"; }

        void Setup(RenderGraphBuilder& builder)
        {
            RGRenderTargetInfo targets{};
            targets.AddColor(RGRenderTargetBinding{}.SetTexture(m_Color));
            targets.SetDepth(m_Depth);
            builder.SetRenderTargets(targets);
            builder.QueueTextureExtraction(m_Color, m_ExtractionOutput);
        }

        void Execute(RenderGraphContext& context)
        {
            Require(context.GetFramebuffer() != nullptr, "图执行没有解析 Framebuffer");
            auto& commandList = context.GetCommandList();
            commandList.ClearTextureFloat(m_ColorPhysical(context), AllSubresources, m_ClearColor);
            commandList.ClearDepthStencilTexture(
                context.GetTexture(m_Depth),
                AllSubresources,
                true,
                1.0f,
                false,
                0);
        }

    private:
        ITexture* m_ColorPhysical(RenderGraphContext& context) const
        {
            auto texture = context.GetTexture(m_Color);
            Require(texture != nullptr, "图执行没有解析 Color");
            return texture.Get();
        }

        RGTextureHandle m_Color{};
        RGTextureHandle m_Depth{};
        Color m_ClearColor{};
        TextureHandle* m_ExtractionOutput = nullptr;
    };

    // 只读 Pass 用于验证 Graphics→Compute 和 Compute→Graphics 的收尾等待。
    class ComputeReadPass final
    {
    public:
        explicit ComputeReadPass(RGTextureHandle source)
            : m_Source(source)
        {
        }

        const char* GetName() const noexcept { return "CoreGraphComputeReadPass"; }
        CommandQueueType GetQueueType() const noexcept
        {
            return CommandQueueType::Compute;
        }
        RGPassFlags GetPassFlags() const noexcept
        {
            return RGPassFlags::NeverCull;
        }

        void Setup(RenderGraphBuilder& builder)
        {
            builder.Read(m_Source, ResourceStates::ShaderResource);
        }

        void Execute(RenderGraphContext&) {}

    private:
        RGTextureHandle m_Source{};
    };

    // 不录制实际命令，只让 Transient Buffer 进入存活图并触发生命周期分配。
    class BufferWritePass final
    {
    public:
        explicit BufferWritePass(RGBufferHandle buffer)
            : m_Buffer(buffer)
        {
        }

        const char* GetName() const noexcept { return "CoreGraphBufferWritePass"; }
        RGPassFlags GetPassFlags() const noexcept
        {
            return RGPassFlags::NeverCull;
        }

        void Setup(RenderGraphBuilder& builder)
        {
            builder.Write(m_Buffer, ResourceStates::UnorderedAccess);
        }

        void Execute(RenderGraphContext&) {}

    private:
        RGBufferHandle m_Buffer{};
    };

    template <typename PassType>
    void AddTestPass(RenderGraph& graph, PassType& pass)
    {
        CommandQueueType queue = CommandQueueType::Graphics;
        if constexpr (requires { pass.GetQueueType(); }) {
            queue = pass.GetQueueType();
        }

        RGPassFlags flags = RGPassFlags::None;
        if constexpr (requires { pass.GetPassFlags(); }) {
            flags = pass.GetPassFlags();
        }

        graph.AddPass(
            pass.GetName(),
            queue,
            flags,
            [&pass](RenderGraphBuilder& builder) { pass.Setup(builder); },
            [&pass](RenderGraphContext& context) { pass.Execute(context); });
    }

    std::vector<uint8_t> ReadTexture(IDevice* device, ITexture* texture)
    {
        ID3D12Device* nativeDevice = device->GetNativeObject(ObjectTypes::D3D12_Device);
        ID3D12Resource* resource = texture->GetNativeObject(ObjectTypes::D3D12_Resource);
        Require(nativeDevice != nullptr && resource != nullptr, "无法取得原生 D3D12 资源");

        const D3D12_RESOURCE_DESC desc = resource->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT64 totalBytes = 0;
        nativeDevice->GetCopyableFootprints(
            &desc,
            0,
            1,
            0,
            &footprint,
            nullptr,
            nullptr,
            &totalBytes);

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC bufferDesc{};
        bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bufferDesc.Width = totalBytes;
        bufferDesc.Height = 1;
        bufferDesc.DepthOrArraySize = 1;
        bufferDesc.MipLevels = 1;
        bufferDesc.SampleDesc.Count = 1;
        bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        ComPtr<ID3D12Resource> readback{};
        Require(SUCCEEDED(nativeDevice->CreateCommittedResource(
            &heap,
            D3D12_HEAP_FLAG_NONE,
            &bufferDesc,
            D3D12_RESOURCE_STATE_COPY_DEST,
            nullptr,
            IID_PPV_ARGS(&readback))), "创建读回资源失败");

        auto commandList = device->CreateCommandList();
        commandList->Open();
        commandList->SetTextureState(texture, AllSubresources, ResourceStates::CopySource);
        commandList->CommitBarriers();
        ID3D12GraphicsCommandList* nativeList =
            commandList->GetNativeObject(ObjectTypes::D3D12_GraphicsCommandList);
        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = resource;
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = readback.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint = footprint;
        nativeList->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
        commandList->Close();
        device->ExecuteCommandList(commandList);
        Require(device->WaitForIdle(), "等待资源读回失败");

        void* mapped = nullptr;
        const D3D12_RANGE readRange{0, static_cast<SIZE_T>(totalBytes)};
        Require(SUCCEEDED(readback->Map(0, &readRange, &mapped)), "映射读回资源失败");

        std::vector<uint8_t> pixels(desc.Width * desc.Height * 4);
        for (uint32_t row = 0; row < desc.Height; ++row) {
            const auto* sourceRow = static_cast<const uint8_t*>(mapped)
                + footprint.Offset
                + uint64_t(row) * footprint.Footprint.RowPitch;
            std::memcpy(
                pixels.data() + size_t(row) * desc.Width * 4,
                sourceRow,
                size_t(desc.Width) * 4);
        }
        const D3D12_RANGE writtenRange{0, 0};
        readback->Unmap(0, &writtenRange);
        return pixels;
    }
}

int main()
{
    Messages messages{};
    DSMEngine engine{};
    EngineParameters parameters{};
    parameters.enableDebugLayer = true;
    parameters.graphicsMessageCallback = &messages;
    if (!engine.StartEngine(parameters)) {
        return 2;
    }

    bool passed = true;
    try {
        auto& renderer = *DSMEngine::sm_GlobalContext.renderer;
        auto* device = renderer.GetDevice();

        RenderGraph graph{};
        FrameContext frame{};
        frame.camera = &renderer.GetCamera();
        frame.deltaTime = 1.0f / 60.0f;
        frame.frameIndex = 1;
        frame.renderWidth = 64;
        frame.renderHeight = 64;
        frame.outputWidth = 64;
        frame.outputHeight = 64;
        graph.NewFrame(device, frame);

        const auto color = graph.CreateTexture({
            TextureDesc()
                .SetWidth(64)
                .SetHeight(64)
                .SetFormat(Format::RGBA8_UNORM)
                .SetIsRenderTarget(true)
                .SetClearValue(Color{0.25f, 0.5f, 0.75f, 1.0f})
                .SetDebugName("RenderGraphTest.Color"),
            "Color",
            RGResourceKind::Extracted,
            ResourceStates::RenderTarget,
            ResourceStates::Common });
        const auto depth = graph.CreateTexture({
            TextureDesc()
                .SetWidth(64)
                .SetHeight(64)
                .SetFormat(Format::D32)
                .SetIsRenderTarget(true)
                .SetClearValue(Color{1.0f, 0.0f, 0.0f, 0.0f})
                .SetDebugName("RenderGraphTest.Depth"),
            "Depth",
            RGResourceKind::Transient,
            ResourceStates::DepthWrite,
            ResourceStates::Unknown });

        TextureHandle extractedColor{};
        ClearPass clearPass{
            color,
            depth,
            Color{0.25f, 0.5f, 0.75f, 1.0f},
            std::addressof(extractedColor) };
        AddTestPass(graph, clearPass);
        graph.SetFinalOutput(color);
        graph.Compile();
        const FrameGraphOutput output = graph.Execute(renderer);
        Require(output.Valid(), "图没有返回最终颜色");
        Require(extractedColor != nullptr, "QueueTextureExtraction 没有写回物理纹理");
        Require(graph.GetCompiledGraph().batches.size() == 1, "单 Pass 图应只有一个批次");
        Require(graph.GetCompileStats().textureTransitionCount >= 1, "图应生成输出状态转换");
        Require(graph.GetTexturePoolStats().residentBytes > 0,
            "TexturePool 必须通过 MemoryRequirements 记录实际分配大小");

        const auto pixels = ReadTexture(device, output.finalColorPhysical);
        Require(pixels.size() == 64 * 64 * 4, "颜色读回尺寸错误");
        const auto ColorNear = [](uint8_t actual, uint8_t expected) {
            return actual + 2 >= expected && actual <= expected + 2;
        };
        Require(
            ColorNear(pixels[0], 64) && ColorNear(pixels[1], 128)
                && ColorNear(pixels[2], 191) && ColorNear(pixels[3], 255),
            "图输出颜色不正确");
        Require(device->GetDebugLayerErrorCount() == 0, "图执行产生了 D3D12 ERROR");

        // 第二张图单独验证跨队列等待数，避免影响上面的输出像素测试。
        RenderGraph crossQueueGraph{};
        crossQueueGraph.NewFrame(device, frame);
        const auto crossQueueColor = crossQueueGraph.CreateTexture({
            TextureDesc()
                .SetWidth(16)
                .SetHeight(16)
                .SetFormat(Format::RGBA8_UNORM)
                .SetClearValue(Color{0.0f, 0.0f, 0.0f, 1.0f})
                .SetIsRenderTarget(true),
            "CrossQueueColor",
            RGResourceKind::Extracted,
            ResourceStates::RenderTarget,
            ResourceStates::Common });
        const auto crossQueueDepth = crossQueueGraph.CreateTexture({
            TextureDesc()
                .SetWidth(16)
                .SetHeight(16)
                .SetFormat(Format::D32)
                .SetClearValue(Color{1.0f, 0.0f, 0.0f, 0.0f})
                .SetIsRenderTarget(true),
            "CrossQueueDepth",
            RGResourceKind::Transient,
            ResourceStates::DepthWrite,
            ResourceStates::Unknown });
        ClearPass crossQueueClear{
            crossQueueColor,
            crossQueueDepth,
            Color{0.0f, 0.0f, 0.0f, 1.0f},
            nullptr };
        ComputeReadPass computeRead{ crossQueueColor };
        AddTestPass(crossQueueGraph, crossQueueClear);
        AddTestPass(crossQueueGraph, computeRead);
        crossQueueGraph.SetFinalOutput(crossQueueColor);
        crossQueueGraph.Compile();
        const auto crossQueueOutput = crossQueueGraph.Execute(renderer);
        Require(crossQueueOutput.Valid(), "跨队列图没有返回最终颜色");
        Require(
            crossQueueGraph.GetLastCrossQueueWaitCount() == 2,
            "Graphics->Compute 与 Compute->Graphics 收尾各需要一次队列等待");
        Require(
            device->GetDebugLayerErrorCount() == 0,
            "跨队列收尾产生了 D3D12 ERROR");

        // 同一描述连续两帧由图持有句柄；第二帧必须命中物理 Buffer 池。
        RenderGraph bufferPoolGraph{};
        FrameContext poolFrame = frame;
        poolFrame.framesInFlight = 1;
        poolFrame.frameIndex = 1;
        for (uint32_t index = 0; index < 2; ++index) {
            bufferPoolGraph.NewFrame(device, poolFrame);
            const auto buffer = bufferPoolGraph.CreateBuffer({
                BufferDesc()
                    .SetByteSize(256)
                    .SetCanHaveUAVs(true)
                    .SetDebugName("RenderGraphTest.PooledBuffer"),
                "PooledBuffer",
                RGResourceKind::Transient,
                ResourceStates::Common,
                ResourceStates::Unknown });
            BufferWritePass bufferPass{ buffer };
            AddTestPass(bufferPoolGraph, bufferPass);
            bufferPoolGraph.Compile();
            bufferPoolGraph.Execute(renderer);
            ++poolFrame.frameIndex;
        }
        const auto& bufferPoolStats = bufferPoolGraph.GetBufferPoolStats();
        Require(bufferPoolStats.misses == 1, "Transient Buffer 首帧应创建一次");
        Require(bufferPoolStats.hits == 1, "Transient Buffer 第二帧应命中池");
        Require(bufferPoolStats.residentResources == 1, "Transient Buffer 池应保留一个物理对象");
        Require(bufferPoolStats.residentBytes >= 256, "池统计必须记录实际 MemoryRequirements");

        std::printf(
            "RenderGraphTests: pass=%u batch=%u transitions=%u debugErrors=%llu\n",
            graph.GetCompileStats().passCount,
            graph.GetCompileStats().commandBatchCount,
            graph.GetCompileStats().textureTransitionCount,
            static_cast<unsigned long long>(device->GetDebugLayerErrorCount()));
    }
    catch (const std::exception& error) {
        std::fprintf(stderr, "RenderGraphTests: %s\n", error.what());
        passed = false;
    }

    passed &= !messages.failed;
    engine.ShutDownEngine();
    std::printf("RenderGraphTests: %s\n", passed ? "PASS" : "FAIL");
    return passed ? 0 : 1;
}
