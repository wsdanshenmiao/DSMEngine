#pragma once
#ifndef __GRAPHICS_TEXTURE_LOADER_H__
#define __GRAPHICS_TEXTURE_LOADER_H__

#include "DSM/Engine/ModuleExport.h"
#include "Device.h"

#include <string>

namespace DSM::Graphics
{
    DSM_GRAPHICS_API TextureHandle LoadDdsTextureFromFile(
        IDevice* device,
        const std::string& filename,
        const std::string& debugName,
        bool forceSRGB);
}

#endif
