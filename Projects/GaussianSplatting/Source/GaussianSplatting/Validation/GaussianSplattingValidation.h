#pragma once

#include "Asset/GaussianScene.h"
#include "Math/GaussianProjection.h"
#include "Render/GaussianSplattingPass.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace DSM {
    class GraphicsRenderer;
}

namespace DSM::GaussianSplatting {

    struct ValidationOptions
    {
        std::filesystem::path outputDirectory{};
        bool flipY = false;
    };

    int RunAssetValidation(
        const std::filesystem::path& plyFile,
        const ValidationOptions& options);

    struct GpuValidationResult
    {
        bool passed = false;
        bool sortPassed = false;
        uint32_t visibilityMismatches = 0;
        uint32_t tileCountMismatches = 0;
        float maximumCenterError = 0.0f;
        float maximumDepthError = 0.0f;
        float maximumConicRelativeError = 0.0f;
        float maximumColorError = 0.0f;
        uint32_t invalidSortRecords = 0;
        uint32_t sortOrderMismatches = 0;
        uint32_t tileCursorMismatches = 0;
        uint32_t duplicateSortKeys = 0;
        uint32_t validSortedRecords = 0;
        uint32_t firstSortedReserved = 0;
        uint64_t firstSortedKey = 0;
        std::string sortFailure{};
    };

    [[nodiscard]] GpuValidationResult ValidateGpuFrame(
        const GaussianScene& scene,
        const GaussianCamera& camera,
        const GaussianGpuDiagnostics& diagnostics,
        const std::filesystem::path& outputDirectory);

    struct CapturedImage
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint8_t> rgba{};
    };

    struct ImageValidationResult
    {
        bool passed = false;
        float meanR = 0.0f;
        float meanG = 0.0f;
        float meanB = 0.0f;
        uint8_t minimumR = 255;
        uint8_t minimumG = 255;
        uint8_t minimumB = 255;
        uint8_t maximumR = 0;
        uint8_t maximumG = 0;
        uint8_t maximumB = 0;
        uint32_t nonBackgroundPixels = 0;
        uint32_t uniqueColors = 0;
    };

    struct ImageComparisonResult
    {
        bool passed = false;
        float meanAbsoluteError = 0.0f;
        uint8_t maximumChannelError = 0;
        float meanAbsoluteAlphaError = 0.0f;
    };

    [[nodiscard]] bool CaptureFrameImage(
        GraphicsRenderer& renderer,
        CapturedImage& image,
        std::string& error);

    [[nodiscard]] bool WriteImageBmp(
        const std::filesystem::path& filename,
        const CapturedImage& image,
        std::string& error);

    [[nodiscard]] ImageValidationResult ValidateImage(
        const CapturedImage& image,
        const std::filesystem::path& outputDirectory);

    [[nodiscard]] bool RenderCpuReference(
        const GaussianScene& scene,
        const GaussianCamera& camera,
        CapturedImage& image,
        std::string& error);

    [[nodiscard]] ImageComparisonResult CompareImages(
        const CapturedImage& gpuImage,
        const CapturedImage& cpuImage,
        const std::filesystem::path& outputDirectory);

}
