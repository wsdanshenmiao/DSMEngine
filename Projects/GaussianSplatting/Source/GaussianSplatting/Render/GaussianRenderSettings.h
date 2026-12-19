#pragma once

#include <cstdint>

namespace DSM::GaussianSplatting {

    struct GaussianRenderSettings
    {
        float lowPassFilter = 0.3f;
        float minimumRadiusPixels = 0.0f;
        float maximumRadiusPixels = 4096.0f;
        float alphaCutoff = 1e-3f;
        uint32_t maximumRecordCapacity = 16u * 1024u * 1024u;
        uint32_t maximumSplatsPerPixel = 4096u;
        uint32_t debugMode = 0;
    };

}
