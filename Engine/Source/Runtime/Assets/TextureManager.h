#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __TEXTUREMANAGER__H__
#define __TEXTUREMANAGER__H__

#include "Runtime/Graphics/Device.h"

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

	DSM_RUNTIME_API void Init(IDevice* device);
	DSM_RUNTIME_API void Destroy();

    DSM_RUNTIME_API TextureHandle GetDefaultTexture(DefaultTexture texID);
	
	DSM_RUNTIME_API TextureHandle LoadTextureFromFile(const std::string& fileName, bool forceSRGB = false);
	DSM_RUNTIME_API TextureHandle LoadTextureFromMemory(
		const std::string& name,
		const void* data,
		size_t dataSize,
		bool forceSRGB = false);
	DSM_RUNTIME_API TextureHandle LoadTextureFromMemory(const std::string& name, const TextureDesc& texDesc, const void* data);
	DSM_RUNTIME_API bool DestroyTexture(const std::string& name);
}

#endif
