#pragma once
#ifndef __TEXTUREMANAGER__H__
#define __TEXTUREMANAGER__H__

#include "DSM/Engine/ModuleExport.h"
#include "Device.h"

namespace DSM::TextureManager {
    enum DefaultTexture
    {
        kMagenta2D,
        kBlackOpaque2D,
        kWhiteOpaque2D,
        kBlackTransparent2D,
        kWhiteTransparent2D,
        kDefaultNormalTex,
        kBlackCubeTex,

        kNumDefaultTexture
    };

	DSM_ASSETS_API void Init(IDevice* device);
	DSM_ASSETS_API void Destroy();

    DSM_ASSETS_API TextureHandle GetDefaultTexture(DefaultTexture texID);

	DSM_ASSETS_API TextureHandle LoadTextureFromFile(const std::string& fileName, bool forceSRGB = false);
	DSM_ASSETS_API TextureHandle LoadTextureFromMemory(
		const std::string& name,
		const void* data,
		size_t dataSize,
		bool forceSRGB = false);
	DSM_ASSETS_API TextureHandle LoadTextureFromMemory(const std::string& name, const TextureDesc& texDesc, const void* data);
	DSM_ASSETS_API bool DestroyTexture(const std::string& name);
}

#endif
