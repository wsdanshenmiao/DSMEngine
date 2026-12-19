#pragma once

#include "Asset/GaussianScene.h"

#include <filesystem>
#include <expected>
#include <string>

namespace DSM::GaussianSplatting {

    struct GaussianPlyLoadOptions
    {
        bool flipY = false;
    };

    [[nodiscard]] std::expected<GaussianScene, std::string> LoadGaussianPly(
        const std::filesystem::path& filename,
        const GaussianPlyLoadOptions& options = {});

}
