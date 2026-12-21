#pragma once

#include "DSM/Engine/DSMEngineRuntimeApi.h"

#include <cstdint>
#include <vector>

namespace DSM
{
    DSM_RUNTIME_API bool DSM_LoadImageRGBA8(
        const char* path,
        uint32_t& width,
        uint32_t& height,
        std::vector<uint8_t>& pixels);

    DSM_RUNTIME_API bool DSM_LoadImageRGBA32F(
        const char* path,
        uint32_t& width,
        uint32_t& height,
        std::vector<float>& pixels);
}
