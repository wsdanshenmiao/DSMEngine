#pragma once

#include "Asset/GaussianScene.h"
#include "Render/GaussianRenderSettings.h"

#include "Runtime/Graphics/Device.h"

#include <cstdint>
#include <vector>

namespace DSM::GaussianSplatting {

    class GaussianRenderResources
    {
    public:
        void SetScene(IDevice* device, const GaussianScene& scene);
        void EnsureFrameResources(
            IDevice* device,
            uint32_t width,
            uint32_t height,
            const GaussianRenderSettings& settings);
        void RecordAssetUpload(ICommandList& commandList);
        void MarkAssetUploadRecorded();

        [[nodiscard]] bool IsAssetUploadPending() const noexcept
        {
            return m_AssetUploadPending;
        }

        [[nodiscard]] uint32_t GetGaussianCount() const noexcept { return m_GaussianCount; }
        [[nodiscard]] uint32_t GetShDegree() const noexcept { return m_ShDegree; }
        [[nodiscard]] uint32_t GetTileCountX() const noexcept { return m_TileCountX; }
        [[nodiscard]] uint32_t GetTileCountY() const noexcept { return m_TileCountY; }
        [[nodiscard]] uint32_t GetTileCount() const noexcept { return m_TileCountX * m_TileCountY; }
        [[nodiscard]] uint32_t GetRecordCapacity() const noexcept { return m_RecordCapacity; }
        [[nodiscard]] uint32_t GetSortGroupCount() const noexcept { return m_SortGroupCount; }
        [[nodiscard]] uint32_t GetWidth() const noexcept { return m_Width; }
        [[nodiscard]] uint32_t GetHeight() const noexcept { return m_Height; }
        [[nodiscard]] uint64_t GetSceneRevision() const noexcept { return m_SceneRevision; }

        BufferHandle baseBuffer{};
        BufferHandle shBuffer{};
        BufferHandle projectedBuffer{};
        BufferHandle tileCountsBuffer{};
        BufferHandle tileOffsetsBuffer{};
        BufferHandle tileCursorsBuffer{};
        BufferHandle statsBuffer{};
        BufferHandle sortBufferA{};
        BufferHandle sortBufferB{};
        BufferHandle sortHistogramBuffer{};
        BufferHandle sortGroupBasesBuffer{};

    private:
        std::vector<GaussianBaseGpu> m_BaseUpload{};
        std::vector<GaussianShGpu> m_ShUpload{};
        uint32_t m_GaussianCount = 0;
        uint32_t m_ShDegree = 0;
        uint32_t m_Width = 0;
        uint32_t m_Height = 0;
        uint32_t m_TileCountX = 0;
        uint32_t m_TileCountY = 0;
        uint32_t m_RecordCapacity = 0;
        uint32_t m_SortGroupCount = 0;
        uint64_t m_SceneRevision = 0;
        bool m_AssetUploadPending = false;
    };

}
