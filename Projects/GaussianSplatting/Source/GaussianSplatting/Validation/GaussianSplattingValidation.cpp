#include "Validation/GaussianSplattingValidation.h"

#include "Asset/GaussianPlyLoader.h"
#include "Runtime/Render/Renderer/GraphicsRenderer.h"

#include <nlohmann/json.hpp>

#include <d3d12.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <format>
#include <limits>
#include <unordered_set>
#include <vector>

namespace DSM::GaussianSplatting {
namespace {

    void WriteJson(const std::filesystem::path& filename, const nlohmann::json& value)
    {
        std::ofstream output{filename};
        if (output) {
            output << value.dump(2) << '\n';
        }
    }

}

    int RunAssetValidation(
        const std::filesystem::path& plyFile,
        const ValidationOptions& options)
    {
        auto result = LoadGaussianPly(
            plyFile,
            GaussianPlyLoadOptions{.flipY = options.flipY});
        nlohmann::json status{
            {"mode", "asset"},
            {"asset", plyFile.string()},
            {"passed", result.has_value()}};

        if (!result) {
            status["error"] = result.error();
        }
        else {
            const auto& scene = *result;
            float minOpacity = std::numeric_limits<float>::max();
            float maxOpacity = std::numeric_limits<float>::lowest();
            float maximumScale = 0.0f;
            for (const auto& gaussian : scene.GetGaussians()) {
                minOpacity = std::min(
                    minOpacity,
                    float(gaussian.base.scaleOpacity.Get(3)));
                maxOpacity = std::max(
                    maxOpacity,
                    float(gaussian.base.scaleOpacity.Get(3)));
                maximumScale = std::max({
                    maximumScale,
                    float(gaussian.base.scaleOpacity.Get(0)),
                    float(gaussian.base.scaleOpacity.Get(1)),
                    float(gaussian.base.scaleOpacity.Get(2))});
            }

            const auto& boundsMin = scene.GetBoundsMin();
            const auto& boundsMax = scene.GetBoundsMax();
            status["gaussian_count"] = scene.GetGaussianCount();
            status["sh_degree"] = scene.GetShDegree();
            status["minimum_opacity"] = minOpacity;
            status["maximum_opacity"] = maxOpacity;
            status["maximum_scale"] = maximumScale;
            status["bounds_min"] = {
                float(boundsMin.Get(0)),
                float(boundsMin.Get(1)),
                float(boundsMin.Get(2))};
            status["bounds_max"] = {
                float(boundsMax.Get(0)),
                float(boundsMax.Get(1)),
                float(boundsMax.Get(2))};
            status["bounds_radius"] = scene.GetBoundsRadius();
        }

        if (!options.outputDirectory.empty()) {
            std::error_code error{};
            std::filesystem::create_directories(options.outputDirectory, error);
            if (!error) {
                WriteJson(options.outputDirectory / "asset-status.json", status);
            }
        }

        std::printf(
            "GaussianSplatting 资产验证：%s，项目=%s\n",
            result ? "通过" : "失败",
            plyFile.string().c_str());
        if (!result) {
            std::fprintf(stderr, "%s\n", result.error().c_str());
            return 1;
        }
        return 0;
    }

    GpuValidationResult ValidateGpuFrame(
        const GaussianScene& scene,
        const GaussianCamera& camera,
        const GaussianGpuDiagnostics& diagnostics,
        const std::filesystem::path& outputDirectory)
    {
        GpuValidationResult result{};
        const uint32_t tileCountX =
            (camera.width + c_GaussianTileSize - 1u) / c_GaussianTileSize;
        const uint32_t tileCountY =
            (camera.height + c_GaussianTileSize - 1u) / c_GaussianTileSize;
        const uint32_t tileCount = tileCountX * tileCountY;

        std::vector<uint32_t> cpuTileCounts(tileCount, 0u);
        uint32_t cpuActiveGaussians = 0u;
        uint32_t cpuTotalHits = 0u;
        uint32_t cpuMaximumTileCount = 0u;
        std::vector<GaussianProjectedCpu> cpuProjected(scene.GetGaussianCount());
        for (size_t index = 0; index < scene.GetGaussianCount(); ++index) {
            auto& projection = cpuProjected[index];
            projection = ProjectGaussianCpu(
                scene.GetGaussians()[index],
                camera,
                scene.GetShDegree());
            if (!projection.visible) {
                continue;
            }
            ++cpuActiveGaussians;
            for (uint32_t tileY = projection.minTileY;
                 tileY <= projection.maxTileY;
                 ++tileY) {
                for (uint32_t tileX = projection.minTileX;
                     tileX <= projection.maxTileX;
                     ++tileX) {
                    const uint32_t tileIndex = tileY * tileCountX + tileX;
                    const uint32_t newCount = ++cpuTileCounts[tileIndex];
                    cpuMaximumTileCount = std::max(cpuMaximumTileCount, newCount);
                    ++cpuTotalHits;
                }
            }
        }

        for (size_t index = 0; index < cpuProjected.size(); ++index) {
            const auto& cpu = cpuProjected[index];
            const auto& gpu = diagnostics.projected[index];
            const bool gpuVisible = gpu.stats.x != 0u;
            if (cpu.visible != gpuVisible) {
                ++result.visibilityMismatches;
                continue;
            }
            if (!cpu.visible) {
                continue;
            }

            result.maximumCenterError = std::max({
                result.maximumCenterError,
                std::abs(float(gpu.centerDepthConicA.Get(0)) - cpu.centerX),
                std::abs(float(gpu.centerDepthConicA.Get(1)) - cpu.centerY)});
            result.maximumDepthError = std::max(
                result.maximumDepthError,
                std::abs(float(gpu.centerDepthConicA.Get(2)) - cpu.depth));
            const std::array<float, 3> gpuConic = {
                float(gpu.centerDepthConicA.Get(3)),
                float(gpu.conicBConicCBoundsMin.Get(0)),
                float(gpu.conicBConicCBoundsMin.Get(1))};
            for (size_t component = 0; component < 3; ++component) {
                const float denominator =
                    std::max(std::abs(cpu.conic[component]), 1.0f);
                result.maximumConicRelativeError = std::max(
                    result.maximumConicRelativeError,
                    std::abs(gpuConic[component] - cpu.conic[component]) /
                        denominator);
            }
            for (size_t channel = 0; channel < 3; ++channel) {
                result.maximumColorError = std::max(
                    result.maximumColorError,
                    std::abs(float(gpu.colorOpacity.Get(channel)) -
                        cpu.color[channel]));
            }

            const bool tileBoundsMatch =
                gpu.tileBounds.x == cpu.minTileX &&
                gpu.tileBounds.y == cpu.minTileY &&
                gpu.tileBounds.z == cpu.maxTileX &&
                gpu.tileBounds.w == cpu.maxTileY;
            if (!tileBoundsMatch) {
                ++result.tileCountMismatches;
            }
        }

        if (diagnostics.tileCounts.size() == cpuTileCounts.size()) {
            for (size_t index = 0; index < cpuTileCounts.size(); ++index) {
                if (diagnostics.tileCounts[index] != cpuTileCounts[index]) {
                    ++result.tileCountMismatches;
                }
            }
        }
        else {
            ++result.tileCountMismatches;
        }

        if (diagnostics.tileCursors.size() == cpuTileCounts.size() &&
            diagnostics.tileOffsets.size() == size_t(tileCount) + 1u) {
            for (size_t index = 0; index < cpuTileCounts.size(); ++index) {
                if (diagnostics.tileCursors[index] !=
                    diagnostics.tileOffsets[index] + cpuTileCounts[index]) {
                    ++result.tileCursorMismatches;
                }
            }
        }
        else {
            ++result.tileCursorMismatches;
        }

        bool sortPassed =
            diagnostics.tileOffsets.size() == size_t(tileCount) + 1u &&
            diagnostics.sortEntries.size() >=
                (diagnostics.tileOffsets.empty()
                    ? 0u
                    : diagnostics.tileOffsets.back());
        result.firstSortedReserved = diagnostics.sortEntries.empty()
            ? 0u
            : diagnostics.sortEntries.front().reserved;
        result.firstSortedKey = diagnostics.sortEntries.empty()
            ? 0u
            : (uint64_t(diagnostics.sortEntries.front().keyHigh) << 32u) |
                diagnostics.sortEntries.front().keyLow;
        std::unordered_set<uint64_t> sortKeys{};
        for (const auto& entry : diagnostics.sortEntries) {
            if (entry.keyHigh == 0xffffffffu) {
                continue;
            }
            ++result.validSortedRecords;
            const uint64_t key =
                (uint64_t(entry.keyHigh) << 32u) | entry.keyLow;
            if (!sortKeys.insert(key).second) {
                ++result.duplicateSortKeys;
            }
        }
        if (!sortPassed) {
            result.sortFailure = "tile offset 或排序记录容量无效";
        }
        for (uint32_t tile = 0;
             sortPassed && tile < tileCount;
             ++tile) {
            const uint32_t begin = diagnostics.tileOffsets[tile];
            const uint32_t end = diagnostics.tileOffsets[tile + 1u];
            if (begin > end || end > diagnostics.sortEntries.size()) {
                sortPassed = false;
                result.sortFailure =
                    std::format("tile {} 范围无效 [{}, {})", tile, begin, end);
                break;
            }
            for (uint32_t index = begin; index < end; ++index) {
                const auto& entry = diagnostics.sortEntries[index];
                if (entry.value >= scene.GetGaussianCount() ||
                    entry.reserved != tile) {
                    sortPassed = false;
                    ++result.invalidSortRecords;
                    if (result.sortFailure.empty()) {
                        result.sortFailure = std::format(
                            "tile {} 记录 {} 引用无效: value={}, reserved={}",
                            tile,
                            index,
                            entry.value,
                            entry.reserved);
                    }
                }
                if (index > begin) {
                    const auto& previous = diagnostics.sortEntries[index - 1u];
                    if (previous.keyHigh > entry.keyHigh ||
                        (previous.keyHigh == entry.keyHigh &&
                            previous.keyLow > entry.keyLow)) {
                        sortPassed = false;
                        ++result.sortOrderMismatches;
                        if (result.sortFailure.empty()) {
                            result.sortFailure = std::format(
                                "tile {} 深度乱序: [{}]={:08x}:{:08x}, [{}]={:08x}:{:08x}",
                                tile,
                                index - 1u,
                                previous.keyHigh,
                                previous.keyLow,
                                index,
                                entry.keyHigh,
                                entry.keyLow);
                        }
                    }
                }
            }
        }
        result.sortPassed = sortPassed;

        const bool statsPassed =
            diagnostics.stats.activeGaussians == cpuActiveGaussians &&
            diagnostics.stats.totalHits == cpuTotalHits &&
            diagnostics.stats.maxTileCount == cpuMaximumTileCount &&
            diagnostics.stats.overflowHits == 0u;
        result.passed =
            result.visibilityMismatches == 0u &&
            result.tileCountMismatches == 0u &&
            result.tileCursorMismatches == 0u &&
            result.maximumCenterError <= 0.5f &&
            result.maximumDepthError <= 1e-3f &&
            result.maximumConicRelativeError <= 2e-3f &&
            result.maximumColorError <= 2e-3f &&
            result.sortPassed &&
            statsPassed;

        if (!outputDirectory.empty()) {
            std::error_code error{};
            std::filesystem::create_directories(outputDirectory, error);
            if (!error) {
                nlohmann::json status{
                    {"mode", "gpu-validation"},
                    {"passed", result.passed},
                    {"sort_passed", result.sortPassed},
                    {"visibility_mismatches", result.visibilityMismatches},
                    {"tile_count_mismatches", result.tileCountMismatches},
                    {"tile_cursor_mismatches", result.tileCursorMismatches},
                    {"maximum_center_error", result.maximumCenterError},
                    {"maximum_depth_error", result.maximumDepthError},
                    {"maximum_conic_relative_error", result.maximumConicRelativeError},
                    {"maximum_color_error", result.maximumColorError},
                    {"invalid_sort_records", result.invalidSortRecords},
                    {"sort_order_mismatches", result.sortOrderMismatches},
                    {"first_sorted_reserved", result.firstSortedReserved},
                    {"first_sorted_key", result.firstSortedKey},
                    {"duplicate_sort_keys", result.duplicateSortKeys},
                    {"valid_sorted_records", result.validSortedRecords},
                    {"sort_failure", result.sortFailure},
                    {"cpu_active_gaussians", cpuActiveGaussians},
                    {"gpu_active_gaussians", diagnostics.stats.activeGaussians},
                    {"cpu_total_hits", cpuTotalHits},
                    {"gpu_total_hits", diagnostics.stats.totalHits},
                    {"cpu_maximum_tile_count", cpuMaximumTileCount},
                    {"gpu_maximum_tile_count", diagnostics.stats.maxTileCount},
                    {"overflow_hits", diagnostics.stats.overflowHits},
                    {"record_capacity", diagnostics.sortEntries.size()}};
                WriteJson(outputDirectory / "gpu-validation.json", status);
            }
        }

        return result;
    }

    bool CaptureFrameImage(
        GraphicsRenderer& renderer,
        CapturedImage& image,
        std::string& error)
    {
        auto device = renderer.GetDevice();
        auto texture = renderer.GetFrameGraphOutput().finalColorPhysical;
        if (device == nullptr || texture == nullptr) {
            error = "最终颜色纹理尚不可用。";
            return false;
        }

        const auto& desc = texture->GetDesc();
        if (desc.format != Format::RGBA8_UNORM) {
            error = "当前 BMP 捕获仅支持 RGBA8_UNORM 最终颜色。";
            return false;
        }

        const uint32_t rowPitch = static_cast<uint32_t>(
            (uint64_t(desc.width) * 4ull +
                D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1ull) &
            ~uint64_t(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1ull));
        const uint64_t byteSize = uint64_t(rowPitch) * desc.height;
        auto readback = device->CreateBuffer(BufferDesc()
            .SetByteSize(byteSize)
            .SetInitialState(ResourceStates::CopyDest)
            .SetCpuAccess(CpuAccessMode::Read)
            .SetDebugName("Gaussian.FinalColor.Readback"));
        if (readback == nullptr) {
            error = "创建最终颜色 Readback Buffer 失败。";
            return false;
        }

        auto commandList = device->CreateCommandList(CommandListParameters()
            .SetQueueType(CommandQueueType::Graphics)
            .SetDebugName("Gaussian Final Color Capture"));
        commandList->Open();
        commandList->SetTextureState(
            texture,
            AllSubresources,
            ResourceStates::CopySource);
        commandList->CommitBarriers();

        ID3D12Resource* nativeTexture = texture->GetNativeObject(
            ObjectTypes::D3D12_Resource);
        ID3D12Resource* nativeReadback = readback->GetNativeObject(
            ObjectTypes::D3D12_Resource);
        ID3D12GraphicsCommandList* nativeCommandList = commandList->GetNativeObject(
            ObjectTypes::D3D12_GraphicsCommandList);
        if (nativeTexture == nullptr || nativeReadback == nullptr ||
            nativeCommandList == nullptr) {
            commandList->Close();
            error = "无法取得最终颜色捕获所需的原生 D3D12 对象。";
            return false;
        }

        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = nativeTexture;
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = 0;

        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = nativeReadback;
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Offset = 0;
        destination.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        destination.PlacedFootprint.Footprint.Width = desc.width;
        destination.PlacedFootprint.Footprint.Height = desc.height;
        destination.PlacedFootprint.Footprint.Depth = 1;
        destination.PlacedFootprint.Footprint.RowPitch = rowPitch;
        nativeCommandList->CopyTextureRegion(
            &destination,
            0,
            0,
            0,
            &source,
            nullptr);

        commandList->SetTextureState(
            texture,
            AllSubresources,
            ResourceStates::Common);
        commandList->CommitBarriers();
        commandList->Close();
        device->ExecuteCommandList(commandList);
        if (!device->WaitForIdle()) {
            error = "等待最终颜色捕获失败。";
            return false;
        }

        const auto* mappedData = static_cast<const uint8_t*>(
            device->MapBuffer(readback, CpuAccessMode::Read));
        if (mappedData == nullptr) {
            error = "映射最终颜色 Readback Buffer 失败。";
            return false;
        }
        image.width = desc.width;
        image.height = desc.height;
        image.rgba.resize(size_t(desc.width) * desc.height * 4u);
        for (uint32_t row = 0; row < desc.height; ++row) {
            std::memcpy(
                image.rgba.data() + size_t(row) * desc.width * 4u,
                mappedData + size_t(row) * rowPitch,
                size_t(desc.width) * 4u);
        }
        device->UnmapBuffer(readback);
        error.clear();
        return true;
    }

    bool WriteImageBmp(
        const std::filesystem::path& filename,
        const CapturedImage& image,
        std::string& error)
    {
        if (image.width == 0 || image.height == 0 ||
            image.rgba.size() != size_t(image.width) * image.height * 4u) {
            error = "BMP 输入图像无效。";
            return false;
        }
        const uint32_t rowSize = (image.width * 3u + 3u) & ~3u;
        const uint32_t pixelBytes = rowSize * image.height;
        const uint32_t fileBytes = 54u + pixelBytes;
        std::vector<uint8_t> bytes(fileBytes, 0u);

        bytes[0] = 'B';
        bytes[1] = 'M';
        std::memcpy(bytes.data() + 2, &fileBytes, sizeof(fileBytes));
        const uint32_t pixelOffset = 54u;
        std::memcpy(bytes.data() + 10, &pixelOffset, sizeof(pixelOffset));
        const uint32_t dibSize = 40u;
        std::memcpy(bytes.data() + 14, &dibSize, sizeof(dibSize));
        const int32_t width = static_cast<int32_t>(image.width);
        const int32_t height = static_cast<int32_t>(image.height);
        std::memcpy(bytes.data() + 18, &width, sizeof(width));
        std::memcpy(bytes.data() + 22, &height, sizeof(height));
        const uint16_t planes = 1u;
        const uint16_t bitsPerPixel = 24u;
        std::memcpy(bytes.data() + 26, &planes, sizeof(planes));
        std::memcpy(bytes.data() + 28, &bitsPerPixel, sizeof(bitsPerPixel));
        std::memcpy(bytes.data() + 34, &pixelBytes, sizeof(pixelBytes));

        for (uint32_t y = 0; y < image.height; ++y) {
            const uint32_t sourceY = image.height - 1u - y;
            const uint8_t* sourceRow =
                image.rgba.data() + size_t(sourceY) * image.width * 4u;
            uint8_t* destinationRow =
                bytes.data() + pixelOffset + size_t(y) * rowSize;
            for (uint32_t x = 0; x < image.width; ++x) {
                destinationRow[size_t(x) * 3u + 0u] = sourceRow[size_t(x) * 4u + 2u];
                destinationRow[size_t(x) * 3u + 1u] = sourceRow[size_t(x) * 4u + 1u];
                destinationRow[size_t(x) * 3u + 2u] = sourceRow[size_t(x) * 4u + 0u];
            }
        }

        std::ofstream output{filename, std::ios::binary};
        if (!output) {
            error = "无法创建 BMP 文件。";
            return false;
        }
        output.write(
            reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
        if (!output) {
            error = "写入 BMP 文件失败。";
            return false;
        }
        error.clear();
        return true;
    }

    ImageValidationResult ValidateImage(
        const CapturedImage& image,
        const std::filesystem::path& outputDirectory)
    {
        ImageValidationResult result{};
        uint64_t sumR = 0;
        uint64_t sumG = 0;
        uint64_t sumB = 0;
        std::unordered_set<uint32_t> colors{};
        const size_t pixelCount = size_t(image.width) * image.height;
        for (size_t index = 0; index < pixelCount; ++index) {
            const uint8_t r = image.rgba[index * 4u + 0u];
            const uint8_t g = image.rgba[index * 4u + 1u];
            const uint8_t b = image.rgba[index * 4u + 2u];
            sumR += r;
            sumG += g;
            sumB += b;
            result.minimumR = std::min(result.minimumR, r);
            result.minimumG = std::min(result.minimumG, g);
            result.minimumB = std::min(result.minimumB, b);
            result.maximumR = std::max(result.maximumR, r);
            result.maximumG = std::max(result.maximumG, g);
            result.maximumB = std::max(result.maximumB, b);
            if (r > 16u || g > 20u || b > 24u) {
                ++result.nonBackgroundPixels;
            }
            colors.insert(
                (uint32_t(r) << 16u) |
                (uint32_t(g) << 8u) |
                uint32_t(b));
        }
        if (pixelCount > 0) {
            result.meanR = float(double(sumR) / double(pixelCount));
            result.meanG = float(double(sumG) / double(pixelCount));
            result.meanB = float(double(sumB) / double(pixelCount));
        }
        result.uniqueColors = static_cast<uint32_t>(colors.size());
        result.passed =
            image.width > 0 &&
            image.height > 0 &&
            result.uniqueColors > 4u &&
            result.nonBackgroundPixels > 0u &&
            (result.maximumR > result.minimumR ||
                result.maximumG > result.minimumG ||
                result.maximumB > result.minimumB);

        if (!outputDirectory.empty()) {
            std::error_code error{};
            std::filesystem::create_directories(outputDirectory, error);
            if (!error) {
                nlohmann::json status{
                    {"mode", "image-validation"},
                    {"passed", result.passed},
                    {"width", image.width},
                    {"height", image.height},
                    {"mean_rgb", {
                        result.meanR,
                        result.meanG,
                        result.meanB}},
                    {"minimum_rgb", {
                        result.minimumR,
                        result.minimumG,
                        result.minimumB}},
                    {"maximum_rgb", {
                        result.maximumR,
                        result.maximumG,
                        result.maximumB}},
                    {"non_background_pixels", result.nonBackgroundPixels},
                    {"unique_colors", result.uniqueColors}};
                WriteJson(outputDirectory / "image-validation.json", status);
            }
        }
        return result;
    }

    bool RenderCpuReference(
        const GaussianScene& scene,
        const GaussianCamera& camera,
        CapturedImage& image,
        std::string& error)
    {
        const uint32_t tileCountX =
            (camera.width + c_GaussianTileSize - 1u) / c_GaussianTileSize;
        const uint32_t tileCountY =
            (camera.height + c_GaussianTileSize - 1u) / c_GaussianTileSize;
        const uint32_t tileCount = tileCountX * tileCountY;
        std::vector<GaussianProjectedCpu> projected(scene.GetGaussianCount());
        std::vector<uint32_t> tileCounts(tileCount, 0u);
        struct CpuRecord
        {
            uint64_t key = 0;
            uint32_t gaussian = 0;
            uint32_t tile = 0;
        };
        std::vector<CpuRecord> records{};
        for (size_t index = 0; index < scene.GetGaussianCount(); ++index) {
            auto& projection = projected[index];
            projection = ProjectGaussianCpu(
                scene.GetGaussians()[index],
                camera,
                scene.GetShDegree());
            if (!projection.visible) {
                continue;
            }
            for (uint32_t tileY = projection.minTileY;
                 tileY <= projection.maxTileY;
                 ++tileY) {
                for (uint32_t tileX = projection.minTileX;
                     tileX <= projection.maxTileX;
                     ++tileX) {
                    const uint32_t tile = tileY * tileCountX + tileX;
                    ++tileCounts[tile];
                    const uint64_t key =
                        (uint64_t(tile) << 46u) |
                        (uint64_t(projection.depthBucket) << 32u) |
                        uint64_t(index);
                    records.push_back({
                        key,
                        static_cast<uint32_t>(index),
                        tile});
                }
            }
        }
        std::sort(records.begin(), records.end(), [](const auto& left, const auto& right)
        {
            return left.key < right.key;
        });

        std::vector<uint32_t> tileOffsets(size_t(tileCount) + 1u, 0u);
        for (uint32_t tile = 0; tile < tileCount; ++tile) {
            tileOffsets[tile + 1u] =
                tileOffsets[tile] + tileCounts[tile];
        }

        image.width = camera.width;
        image.height = camera.height;
        image.rgba.resize(size_t(camera.width) * camera.height * 4u);
        constexpr std::array<float, 3> background = {
            0.018f,
            0.024f,
            0.032f};
        for (uint32_t y = 0; y < camera.height; ++y) {
            for (uint32_t x = 0; x < camera.width; ++x) {
                const uint32_t tile =
                    (y / c_GaussianTileSize) * tileCountX +
                    x / c_GaussianTileSize;
                const uint32_t begin = tileOffsets[tile];
                const uint32_t end = tileOffsets[tile + 1u];
                const float pixelX = float(x) + 0.5f;
                const float pixelY = float(y) + 0.5f;
                std::array<float, 3> color{};
                float transmittance = 1.0f;
                for (uint32_t recordIndex = begin;
                     recordIndex < end;
                     ++recordIndex) {
                    const auto& record = records[recordIndex];
                    const auto& gaussian = projected[record.gaussian];
                    const float deltaX = pixelX - gaussian.centerX;
                    const float deltaY = pixelY - gaussian.centerY;
                    const float power = -0.5f * (
                        gaussian.conic[0] * deltaX * deltaX +
                        2.0f * gaussian.conic[1] * deltaX * deltaY +
                        gaussian.conic[2] * deltaY * deltaY);
                    if (power > 0.0f || power < -80.0f) {
                        continue;
                    }
                    const float alpha = std::min(
                        gaussian.opacity * std::exp(power),
                        0.999f);
                    if (alpha < 1e-3f) {
                        continue;
                    }
                    const float weight = transmittance * alpha;
                    color[0] += weight * gaussian.color[0];
                    color[1] += weight * gaussian.color[1];
                    color[2] += weight * gaussian.color[2];
                    transmittance *= 1.0f - alpha;
                    if (transmittance < 1e-4f) {
                        break;
                    }
                }
                color[0] += background[0] * transmittance;
                color[1] += background[1] * transmittance;
                color[2] += background[2] * transmittance;
                const size_t pixel = size_t(y) * camera.width + x;
                image.rgba[pixel * 4u + 0u] = static_cast<uint8_t>(
                    std::lround(std::clamp(color[0], 0.0f, 1.0f) * 255.0f));
                image.rgba[pixel * 4u + 1u] = static_cast<uint8_t>(
                    std::lround(std::clamp(color[1], 0.0f, 1.0f) * 255.0f));
                image.rgba[pixel * 4u + 2u] = static_cast<uint8_t>(
                    std::lround(std::clamp(color[2], 0.0f, 1.0f) * 255.0f));
                image.rgba[pixel * 4u + 3u] = 255u;
            }
        }
        error.clear();
        return true;
    }

    ImageComparisonResult CompareImages(
        const CapturedImage& gpuImage,
        const CapturedImage& cpuImage,
        const std::filesystem::path& outputDirectory)
    {
        ImageComparisonResult result{};
        if (gpuImage.width != cpuImage.width ||
            gpuImage.height != cpuImage.height ||
            gpuImage.rgba.size() != cpuImage.rgba.size() ||
            gpuImage.rgba.empty()) {
            return result;
        }

        uint64_t absoluteError = 0;
        uint64_t absoluteAlphaError = 0;
        uint64_t channelCount = 0;
        const size_t pixelCount = size_t(gpuImage.width) * gpuImage.height;
        for (size_t pixel = 0; pixel < pixelCount; ++pixel) {
            for (size_t channel = 0; channel < 3; ++channel) {
                const uint8_t gpu = gpuImage.rgba[pixel * 4u + channel];
                const uint8_t cpu = cpuImage.rgba[pixel * 4u + channel];
                const uint8_t difference = static_cast<uint8_t>(
                    std::abs(int(gpu) - int(cpu)));
                result.maximumChannelError = std::max(
                    result.maximumChannelError,
                    difference);
                absoluteError += difference;
                ++channelCount;
            }
            absoluteAlphaError += static_cast<uint64_t>(std::abs(
                int(gpuImage.rgba[pixel * 4u + 3u]) -
                int(cpuImage.rgba[pixel * 4u + 3u])));
        }
        result.meanAbsoluteError = channelCount > 0
            ? float(double(absoluteError) / double(channelCount))
            : 0.0f;
        result.meanAbsoluteAlphaError = pixelCount > 0
            ? float(double(absoluteAlphaError) / double(pixelCount))
            : 0.0f;
        result.passed =
            result.meanAbsoluteError <= 2.0f &&
            result.maximumChannelError <= 8u &&
            result.meanAbsoluteAlphaError <= 1.0f;

        if (!outputDirectory.empty()) {
            std::error_code error{};
            std::filesystem::create_directories(outputDirectory, error);
            if (!error) {
                nlohmann::json status{
                    {"mode", "image-comparison"},
                    {"passed", result.passed},
                    {"mean_absolute_error", result.meanAbsoluteError},
                    {"maximum_channel_error", result.maximumChannelError},
                    {"mean_absolute_alpha_error", result.meanAbsoluteAlphaError}};
                WriteJson(outputDirectory / "image-comparison.json", status);
            }
        }
        return result;
    }

}

