#include "Render/GaussianRenderResources.h"

#include "Math/GaussianProjection.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <limits>
#include <stdexcept>

namespace DSM::GaussianSplatting {
namespace {

    uint64_t AlignBufferSize(uint64_t byteSize)
    {
        return std::max<uint64_t>(byteSize, 4);
    }

    BufferHandle CreateStructuredBuffer(
        IDevice* device,
        uint64_t byteSize,
        uint32_t stride,
        const char* name)
    {
        return device->CreateBuffer(BufferDesc()
            .SetByteSize(AlignBufferSize(byteSize))
            .SetStructStride(stride)
            .SetCanHaveUAVs(true)
            .SetInitialState(ResourceStates::Common)
            .SetDebugName(name));
    }

}

    void GaussianRenderResources::SetScene(
        IDevice* device,
        const GaussianScene& scene)
    {
        if (device == nullptr || scene.GetGaussianCount() == 0) {
            throw std::runtime_error("Gaussian scene 为空或 Device 无效。");
        }

        m_GaussianCount = static_cast<uint32_t>(scene.GetGaussianCount());
        m_ShDegree = scene.GetShDegree();
        m_BaseUpload.resize(scene.GetGaussianCount());
        m_ShUpload.resize(scene.GetGaussianCount());
        for (size_t index = 0; index < scene.GetGaussianCount(); ++index) {
            m_BaseUpload[index] = scene.GetGaussians()[index].base;
            m_ShUpload[index] = scene.GetGaussians()[index].sh;
        }

        baseBuffer = CreateStructuredBuffer(
            device,
            uint64_t(m_GaussianCount) * sizeof(GaussianBaseGpu),
            sizeof(GaussianBaseGpu),
            "Gaussian.Base");
        shBuffer = CreateStructuredBuffer(
            device,
            uint64_t(m_GaussianCount) * sizeof(GaussianShGpu),
            sizeof(GaussianShGpu),
            "Gaussian.SH");
        projectedBuffer = CreateStructuredBuffer(
            device,
            uint64_t(m_GaussianCount) * sizeof(GaussianProjectedGpu),
            sizeof(GaussianProjectedGpu),
            "Gaussian.Projected");
        m_AssetUploadPending = true;
        ++m_SceneRevision;
    }

    void GaussianRenderResources::EnsureFrameResources(
        IDevice* device,
        uint32_t width,
        uint32_t height,
        const GaussianRenderSettings& settings)
    {
        if (device == nullptr || m_GaussianCount == 0) {
            return;
        }

        width = std::max(width, 1u);
        height = std::max(height, 1u);
        const uint32_t tileCountX =
            (width + c_GaussianTileSize - 1u) / c_GaussianTileSize;
        const uint32_t tileCountY =
            (height + c_GaussianTileSize - 1u) / c_GaussianTileSize;
        const uint64_t tileCount = uint64_t(tileCountX) * tileCountY;
        if (tileCount > (1ull << 18ull)) {
            throw std::runtime_error(
                "Gaussian splatting tile count 超过 2^18，当前排序键布局不支持。");
        }

        uint64_t estimatedRecords =
            std::max<uint64_t>(4096, uint64_t(m_GaussianCount) * 16ull);
        estimatedRecords = std::bit_ceil(estimatedRecords);
        const uint32_t recordCapacity = static_cast<uint32_t>(std::min<uint64_t>(
            estimatedRecords,
            std::max(settings.maximumRecordCapacity, 4096u)));
        const uint32_t sortGroupCount =
            std::max(1u, (recordCapacity + 255u) / 256u);

        if (width == m_Width && height == m_Height &&
            recordCapacity == m_RecordCapacity &&
            tileCountsBuffer != nullptr) {
            return;
        }

        device->WaitForIdle();
        m_Width = width;
        m_Height = height;
        m_TileCountX = tileCountX;
        m_TileCountY = tileCountY;
        m_RecordCapacity = recordCapacity;
        m_SortGroupCount = sortGroupCount;

        tileCountsBuffer = CreateStructuredBuffer(
            device,
            tileCount * sizeof(uint32_t),
            sizeof(uint32_t),
            "Gaussian.TileCounts");
        tileOffsetsBuffer = CreateStructuredBuffer(
            device,
            (tileCount + 1) * sizeof(uint32_t),
            sizeof(uint32_t),
            "Gaussian.TileOffsets");
        tileCursorsBuffer = CreateStructuredBuffer(
            device,
            tileCount * sizeof(uint32_t),
            sizeof(uint32_t),
            "Gaussian.TileCursors");
        statsBuffer = CreateStructuredBuffer(
            device,
            4u * sizeof(uint32_t),
            sizeof(uint32_t),
            "Gaussian.Stats");
        sortBufferA = CreateStructuredBuffer(
            device,
            uint64_t(recordCapacity) * sizeof(GaussianSortEntry),
            sizeof(GaussianSortEntry),
            "Gaussian.SortA");
        sortBufferB = CreateStructuredBuffer(
            device,
            uint64_t(recordCapacity) * sizeof(GaussianSortEntry),
            sizeof(GaussianSortEntry),
            "Gaussian.SortB");
        sortHistogramBuffer = CreateStructuredBuffer(
            device,
            uint64_t(sortGroupCount) * 16ull * sizeof(uint32_t),
            sizeof(uint32_t),
            "Gaussian.SortHistogram");
        sortGroupBasesBuffer = CreateStructuredBuffer(
            device,
            uint64_t(sortGroupCount) * 16ull * sizeof(uint32_t),
            sizeof(uint32_t),
            "Gaussian.SortGroupBases");
    }

    void GaussianRenderResources::RecordAssetUpload(ICommandList& commandList)
    {
        if (!m_AssetUploadPending || baseBuffer == nullptr || shBuffer == nullptr) {
            return;
        }
        commandList.WriteBuffer(
            baseBuffer,
            m_BaseUpload.data(),
            m_BaseUpload.size() * sizeof(GaussianBaseGpu));
        commandList.WriteBuffer(
            shBuffer,
            m_ShUpload.data(),
            m_ShUpload.size() * sizeof(GaussianShGpu));
    }

    void GaussianRenderResources::MarkAssetUploadRecorded()
    {
        m_AssetUploadPending = false;
    }

}

