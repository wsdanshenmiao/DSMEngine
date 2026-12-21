#pragma once

#include "Asset/GaussianScene.h"
#include "Render/GaussianRenderResources.h"
#include "Render/GaussianRenderSettings.h"

#include "Runtime/RenderCore/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphContext.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace DSM::GaussianSplatting {

    struct GaussianGpuDiagnostics
    {
        std::vector<GaussianProjectedGpu> projected{};
        std::vector<uint32_t> tileCounts{};
        std::vector<uint32_t> tileOffsets{};
        std::vector<uint32_t> tileCursors{};
        std::vector<GaussianSortEntry> sortEntries{};
        GaussianStatsGpu stats{};
    };

    class GaussianSplattingPass
    {
    public:
        GaussianSplattingPass(
            GraphicsRenderer& renderer,
            std::shared_ptr<GaussianScene> scene);

        void Setup(RenderGraphBuilder& builder);
        void ExecutePass(RenderGraphContext& context);
        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height);

        [[nodiscard]] CommandQueueType GetQueueType() const noexcept
        {
            // 首版所有中间资源由项目自行持有，不经过 RenderGraph 的跨队列状态推导。
            // Graphics 队列会在绑定集合时自动插入完整资源状态和 UAV 依赖。
            return CommandQueueType::Graphics;
        }

        [[nodiscard]] bool CaptureDiagnostics(
            GraphicsRenderer& renderer,
            GaussianGpuDiagnostics& diagnostics,
            std::string& error) const;

        [[nodiscard]] GaussianRenderSettings& GetSettings() noexcept { return m_Settings; }
        [[nodiscard]] const GaussianRenderSettings& GetSettings() const noexcept
        {
            return m_Settings;
        }

        [[nodiscard]] uint32_t GetGaussianCount() const noexcept
        {
            return m_Resources.GetGaussianCount();
        }

        [[nodiscard]] uint32_t GetRecordCapacity() const noexcept
        {
            return m_Resources.GetRecordCapacity();
        }

    private:
        void CreatePipelines(GraphicsRenderer& renderer);
        void RebuildBindings(IDevice* device);
        void UpdateFrameConstants(
            GraphicsRenderer& renderer,
            const FrameContext& frame,
            ICommandList& commandList);
        void RecordSortPasses(ICommandList& commandList);

    private:
        std::shared_ptr<GaussianScene> m_Scene{};
        GaussianRenderResources m_Resources{};
        GaussianRenderSettings m_Settings{};
        RGTextureHandle m_Output{};
        uint32_t m_LastWidth = 0;
        uint32_t m_LastHeight = 0;
        uint32_t m_LastRecordCapacity = 0;
        bool m_BindingsDirty = true;

        BufferHandle m_FrameConstants{};
        BufferHandle m_SortConstants{};

        BindingLayoutHandle m_ProjectionLayout{};
        BindingLayoutHandle m_TileCountLayout{};
        BindingLayoutHandle m_TilePrefixLayout{};
        BindingLayoutHandle m_TileScatterLayout{};
        BindingLayoutHandle m_SortHistogramLayout{};
        BindingLayoutHandle m_SortPrefixLayout{};
        BindingLayoutHandle m_SortScatterLayout{};
        BindingLayoutHandle m_RasterLayout{};

        ComputePipelineHandle m_ProjectionPipeline{};
        ComputePipelineHandle m_TileCountPipeline{};
        ComputePipelineHandle m_TilePrefixPipeline{};
        ComputePipelineHandle m_TileScatterPipeline{};
        ComputePipelineHandle m_SortHistogramPipeline{};
        ComputePipelineHandle m_SortPrefixPipeline{};
        ComputePipelineHandle m_SortScatterPipeline{};
        ComputePipelineHandle m_RasterPipeline{};

        BindingSetHandle m_ProjectionSet{};
        BindingSetHandle m_TileCountSet{};
        BindingSetHandle m_TilePrefixSet{};
        BindingSetHandle m_TileScatterSet{};
        BindingSetHandle m_SortHistogramFromA{};
        BindingSetHandle m_SortHistogramFromB{};
        BindingSetHandle m_SortPrefixSet{};
        BindingSetHandle m_SortScatterAToB{};
        BindingSetHandle m_SortScatterBToA{};

        struct RasterBindingEntry
        {
            ITexture* output = nullptr;
            BindingSetHandle bindingSet{};
        };
        std::vector<RasterBindingEntry> m_RasterBindings{};
    };

}
