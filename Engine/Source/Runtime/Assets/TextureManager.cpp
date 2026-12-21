#define STB_IMAGE_IMPLEMENTATION

#include "TextureManager.h"
#include "DSM/Runtime/ImageIo.h"
#include "Runtime/Core/ContentPaths.h"
#include "stb_image.h"
#include "Runtime/Core/PlatformDetection.h"
#include "Runtime/Core/Macro.h"
#include <condition_variable>
#include <unordered_map>

#if defined(DSM_PLATFORM_WINDOWS)
#include "DDSTextureLoader12.h"
#include "Runtime/Graphics/D3D12/D3D12Common.h"
using namespace DirectX;
#endif

namespace DSM::TextureManager {
	DeviceHandle s_GraphicsDevice;
	struct TextureCacheEntry
	{
		std::mutex mutex{};
		std::condition_variable cv{};
		bool ready = false;
		TextureHandle texture = nullptr;
	};

	std::unordered_map<std::string, std::shared_ptr<TextureCacheEntry>> s_Textures;
	std::array<TextureHandle, kNumDefaultTexture> s_DefaultTextures;
	std::mutex s_Mutex;

	TextureHandle CreateTextureFromRGBA8(
		const std::string& texName,
		const stbi_uc* imgData,
		uint32_t width,
		uint32_t height,
		bool forceSRGB)
	{
		if (imgData == nullptr || width == 0 || height == 0) {
			return nullptr;
		}

		TextureDesc texDesc{};
		texDesc.format = forceSRGB ? Format::SRGBA8_UNORM : Format::RGBA8_UNORM;
		texDesc.width = width;
		texDesc.height = height;
		texDesc.debugName = texName;
		texDesc.initialState = ResourceStates::CopyDest;

		constexpr uint32_t kChannels = 4;
		uint32_t mipLevels = 1;
		for (uint32_t maxDim = std::max(texDesc.width, texDesc.height); maxDim > 1; maxDim >>= 1) {
			++mipLevels;
		}
		texDesc.SetMipLevels(mipLevels);

		struct MipLevel {
			uint32_t width;
			uint32_t height;
			std::vector<std::uint8_t> pixels;
		};

		std::vector<MipLevel> mips{};
		mips.push_back(MipLevel{
			texDesc.width,
			texDesc.height,
			std::vector<std::uint8_t>(
				imgData,
				imgData + size_t(width) * height * kChannels)});
		for (uint32_t level = 1; level < mipLevels; ++level) {
			const auto& prev = mips.back();
			const uint32_t mipW = std::max(1u, texDesc.width >> level);
			const uint32_t mipH = std::max(1u, texDesc.height >> level);
			std::vector<std::uint8_t> pixels(size_t(mipW) * mipH * kChannels);
			for (uint32_t y = 0; y < mipH; ++y) {
				for (uint32_t x = 0; x < mipW; ++x) {
					const uint32_t sx0 = std::min(x * 2, prev.width - 1);
					const uint32_t sx1 = std::min(x * 2 + 1, prev.width - 1);
					const uint32_t sy0 = std::min(y * 2, prev.height - 1);
					const uint32_t sy1 = std::min(y * 2 + 1, prev.height - 1);
					for (uint32_t c = 0; c < kChannels; ++c) {
						const uint32_t sum =
							prev.pixels[(size_t(sy0) * prev.width + sx0) * kChannels + c] +
							prev.pixels[(size_t(sy0) * prev.width + sx1) * kChannels + c] +
							prev.pixels[(size_t(sy1) * prev.width + sx0) * kChannels + c] +
							prev.pixels[(size_t(sy1) * prev.width + sx1) * kChannels + c];
						pixels[(size_t(y) * mipW + x) * kChannels + c] =
							static_cast<std::uint8_t>((sum + 2) / 4);
					}
				}
			}
			mips.push_back(MipLevel{mipW, mipH, std::move(pixels)});
		}

		TextureHandle texture = s_GraphicsDevice->CreateTexture(texDesc);
		if (texture == nullptr) {
			return nullptr;
		}

		auto cmdList = s_GraphicsDevice->CreateCommandList(
			CommandListParameters().SetDebugName("Init Texture: " + texName));
		cmdList->Open();
		for (uint32_t level = 0; level < mipLevels; ++level) {
			const auto& mip = mips[level];
			cmdList->WriteTexture(
				texture,
				0,
				level,
				mip.pixels.data(),
				size_t(mip.width) * kChannels);
		}
		cmdList->SetTextureState(texture, AllSubresources, ResourceStates::ShaderResource);
		cmdList->Close();
		s_GraphicsDevice->ExecuteCommandList(cmdList);
		return texture;
	}

	void Init(IDevice* device)
	{
		assert(device != nullptr);
		s_GraphicsDevice = device;

		auto cmdList = s_GraphicsDevice->CreateCommandList(CommandListParameters().SetDebugName("Init Default Textures"));
		cmdList->Open();

        // 创建默认纹理
        TextureDesc texDesc{};
		texDesc.format = Format::RGBA8_UNORM;
		texDesc.initialState = ResourceStates::ShaderResource;
		texDesc.debugName = "Magenta2D";
        uint32_t MagentaPixel = 0xFFFF00FF;
		s_DefaultTextures[kMagenta2D] = s_GraphicsDevice->CreateTexture(texDesc);
		cmdList->WriteTexture(s_DefaultTextures[kMagenta2D], 0, 0, &MagentaPixel, 4);

		texDesc.debugName = "BlackOpaque2D";
        uint32_t BlackOpaqueTexel = 0xFF000000;
        s_DefaultTextures[kBlackOpaque2D] = s_GraphicsDevice->CreateTexture(texDesc);
        cmdList->WriteTexture(s_DefaultTextures[kBlackOpaque2D], 0, 0, &BlackOpaqueTexel, 4);

		texDesc.debugName = "BlackTransparent2D";
        uint32_t BlackTransparentTexel = 0x00000000;
		s_DefaultTextures[kBlackTransparent2D] = s_GraphicsDevice->CreateTexture(texDesc);
		cmdList->WriteTexture(s_DefaultTextures[kBlackTransparent2D], 0, 0, &BlackTransparentTexel, 4);

		texDesc.debugName = "WhiteOpaque2D";
		uint32_t WhiteOpaqueTexel = 0xFFFFFFFF;
        s_DefaultTextures[kWhiteOpaque2D] = s_GraphicsDevice->CreateTexture(texDesc);
        cmdList->WriteTexture(s_DefaultTextures[kWhiteOpaque2D], 0, 0, &WhiteOpaqueTexel, 4);

		texDesc.debugName = "WhiteTransparent2D";
        uint32_t WhiteTransparentTexel = 0x00FFFFFF;
        s_DefaultTextures[kWhiteTransparent2D] = s_GraphicsDevice->CreateTexture(texDesc);
		cmdList->WriteTexture(s_DefaultTextures[kWhiteTransparent2D], 0, 0, &WhiteTransparentTexel, 4);

		texDesc.debugName = "DefaultNormalTex";
		uint32_t FlatNormalTexel = 0x00FF8080;
        s_DefaultTextures[kDefaultNormalTex] = s_GraphicsDevice->CreateTexture(texDesc);
        cmdList->WriteTexture(s_DefaultTextures[kDefaultNormalTex], 0, 0, &FlatNormalTexel, 4);

		texDesc.debugName = "BlackCubeTex";
		uint32_t BlackCubeTexels[6] = {};
        texDesc.arraySize = 6;
		texDesc.dimension = TextureDimension::TextureCube;
        s_DefaultTextures[kBlackCubeTex] = s_GraphicsDevice->CreateTexture(texDesc);
        cmdList->WriteTexture(s_DefaultTextures[kBlackCubeTex], 0, 0, BlackCubeTexels, 6 * 4);
		
		for(auto& tex : s_DefaultTextures) {
			cmdList->SetTextureState(tex, AllSubresources, ResourceStates::ShaderResource);
		}

		cmdList->Close();
		s_GraphicsDevice->ExecuteCommandList(cmdList);
	}

	void Destroy()
	{
		assert(s_GraphicsDevice != nullptr);
		s_GraphicsDevice = nullptr;
		s_Textures.clear();
		std::array<TextureHandle, kNumDefaultTexture>().swap(s_DefaultTextures);
	}

    TextureHandle GetDefaultTexture(DefaultTexture texID)
    {
		return s_DefaultTextures[texID];
    }

    TextureHandle CreateTextureFromFile(const std::string& texName, const std::string& filename, bool forceSRGB)
    {
		TextureHandle texture = nullptr;
		TextureDesc texDesc{};
		
		stbi_uc* imgData = nullptr;

#if defined(DSM_PLATFORM_WINDOWS)
        std::unique_ptr<std::uint8_t[]> ddsData{};
        std::vector<D3D12_SUBRESOURCE_DATA> subResources{};
        DDS_LOADER_FLAGS loadFlags = forceSRGB ? DDS_LOADER_FORCE_SRGB : DDS_LOADER_DEFAULT;
        std::wstring wFilename = Utility::UTF8ToWString(filename);
		ID3D12Resource* resource = nullptr;
		bool isCubeMap = false;
        if (SUCCEEDED(LoadDDSTextureFromFileEx(
            s_GraphicsDevice->GetNativeObject(ObjectTypes::D3D12_Device),
            wFilename.c_str(),
            0,
            D3D12_RESOURCE_FLAG_NONE,
            loadFlags,
			&resource,
            ddsData,
            subResources,
            nullptr,
            &isCubeMap))) {
	        D3D12_RESOURCE_DESC d3dDesc = resource->GetDesc();
			texDesc = D3D12::ConvertD3D12TextureDesc(d3dDesc, texName, isCubeMap);
			texture = s_GraphicsDevice->CreateHandleForNativeTexture(ObjectTypes::D3D12_Resource, resource, texDesc);
			
			auto debugName = "Init DDSTexture: " + texName;
			auto cmdList = s_GraphicsDevice->CreateCommandList(CommandListParameters().SetDebugName(debugName));
			cmdList->Open();	
			for(size_t i = 0; i < subResources.size(); ++i){
				size_t arraySlice = i / std::max(texDesc.mipLevels, 1u);
				size_t mipLevel = i % texDesc.mipLevels;
				cmdList->WriteTexture(texture, arraySlice, mipLevel, subResources[i].pData, subResources[i].RowPitch, subResources[i].SlicePitch);
			}
			cmdList->SetTextureState(texture, AllSubresources, ResourceStates::ShaderResource);
			cmdList->Close();
			s_GraphicsDevice->ExecuteCommandList(cmdList);

			return texture;
		}
#endif

		int width, height, components;
		imgData = stbi_load(filename.c_str(), &width, &height, &components, 4);
		if (imgData == nullptr) return nullptr;

		texture = CreateTextureFromRGBA8(
			texName,
			imgData,
			static_cast<uint32_t>(width),
			static_cast<uint32_t>(height),
			forceSRGB);

		if(imgData != nullptr) {
			stbi_image_free(imgData);
		}

        return texture;
    }

	TextureHandle LoadTextureFromMemory(
		const std::string& name,
		const void* data,
		size_t dataSize,
		bool forceSRGB)
	{
		if (data == nullptr || dataSize == 0) {
			DSM_CORE_ERROR("内嵌纹理数据为空: {}", name);
			return GetDefaultTexture(kMagenta2D);
		}

		std::shared_ptr<TextureCacheEntry> entry{};
		bool shouldLoad = false;
		{
			std::lock_guard lock{s_Mutex};
			if (auto it = s_Textures.find(name); it != s_Textures.end()) {
				entry = it->second;
			}
			else {
				entry = std::make_shared<TextureCacheEntry>();
				s_Textures.emplace(name, entry);
				shouldLoad = true;
			}
		}

		if (!shouldLoad) {
			std::unique_lock entryLock(entry->mutex);
			entry->cv.wait(entryLock, [&] { return entry->ready; });
			return entry->texture;
		}

		int width = 0;
		int height = 0;
		int components = 0;
		stbi_uc* imgData = stbi_load_from_memory(
			static_cast<const stbi_uc*>(data),
			static_cast<int>(dataSize),
			&width,
			&height,
			&components,
			4);
		TextureHandle texture = CreateTextureFromRGBA8(
			name,
			imgData,
			static_cast<uint32_t>(width),
			static_cast<uint32_t>(height),
			forceSRGB);
		if (imgData != nullptr) {
			stbi_image_free(imgData);
		}

		if (texture == nullptr) {
			{
				std::lock_guard lock{s_Mutex};
				s_Textures.erase(name);
			}
			{
				std::lock_guard entryLock(entry->mutex);
				entry->texture = GetDefaultTexture(kMagenta2D);
				entry->ready = true;
			}
			entry->cv.notify_all();
			DSM_CORE_WARN("内嵌纹理解码失败，回退默认纹理: {}", name);
			return GetDefaultTexture(kMagenta2D);
		}

		{
			std::lock_guard entryLock(entry->mutex);
			entry->texture = texture;
			entry->ready = true;
		}
		entry->cv.notify_all();
		return texture;
	}

    TextureHandle CreateTextureFromMemory(const std::string& name, const TextureDesc& texDesc, const void* data)
	{
		TextureHandle texture = s_GraphicsDevice->CreateTexture(texDesc);
		if (texture == nullptr) return nullptr;

		auto cmdList = s_GraphicsDevice->CreateCommandList(CommandListParameters().SetDebugName("Init Texture"));
		cmdList->Open();
		uint32_t rowPitch = GetRowPitch(texDesc.format, texDesc.width);
		uint32_t slicePitch = GetSlicePitch(texDesc.format, texDesc.width, texDesc.height);
		cmdList->WriteTexture(texture, 0, 0, data, rowPitch, slicePitch);
		cmdList->SetTextureState(texture, AllSubresources, ResourceStates::ShaderResource);
		cmdList->Close();
		s_GraphicsDevice->ExecuteCommandList(cmdList);

		return texture;
	}

	TextureHandle LoadTextureFromFile(const std::string& fileName, bool forceSRGB)
	{
		const auto virtualPath = fileName.starts_with("/")
			? VirtualPath::Parse(fileName)
			: ContentPaths::ToVirtualPath(fileName);
		const auto resolvedPath = ContentPaths::ResolveContent(
			virtualPath ? virtualPath->ToString() : std::filesystem::path(fileName));
		if (resolvedPath.empty()) {
            DSM_CORE_ERROR("纹理虚拟路径无法解析: {}", fileName);
            return nullptr;
        }
        const std::string resolvedFileName = resolvedPath.string();
		const std::string baseKey = virtualPath ? virtualPath->ToString() : resolvedFileName;
		std::string key = forceSRGB ? (baseKey + "_SRGB") : baseKey;
		std::shared_ptr<TextureCacheEntry> entry{};
		bool shouldLoad = false;

		{
			std::lock_guard lock{s_Mutex};
			if (auto it = s_Textures.find(key); it != s_Textures.end()) {
				entry = it->second;
			}
			else {
				entry = std::make_shared<TextureCacheEntry>();
				s_Textures.emplace(key, entry);
				shouldLoad = true;
			}
		}

		if (!shouldLoad) {
			std::unique_lock entryLock(entry->mutex);
			entry->cv.wait(entryLock, [&] { return entry->ready; });
			return entry->texture;
		}

		TextureHandle texture = CreateTextureFromFile(key, resolvedFileName, forceSRGB);

		// 加载失败不要把空句柄留在缓存里：否则后续所有请求都会命中这个空值，
		// 且永远没有重试机会。改为移除条目，并回退到洋红占位纹理。
		if (texture == nullptr) {
			{
				std::lock_guard lock{s_Mutex};
				s_Textures.erase(key);
			}
			{
				std::lock_guard entryLock(entry->mutex);
				entry->texture = GetDefaultTexture(kMagenta2D);
				entry->ready = true;
			}
			entry->cv.notify_all();
			DSM_CORE_WARN("纹理加载失败，回退默认纹理: {}", fileName);
			return GetDefaultTexture(kMagenta2D);
		}

		{
			std::lock_guard entryLock(entry->mutex);
			entry->texture = texture;
			entry->ready = true;
		}
		entry->cv.notify_all();

		return texture;
	}
	
	TextureHandle LoadTextureFromMemory(const std::string& name, const TextureDesc& texDesc, const void* data)
	{
		std::shared_ptr<TextureCacheEntry> entry{};
		bool shouldLoad = false;

		{
			std::lock_guard lock{s_Mutex};
			if (auto it = s_Textures.find(name); it != s_Textures.end()) {
				entry = it->second;
			}
			else {
				entry = std::make_shared<TextureCacheEntry>();
				s_Textures.emplace(name, entry);
				shouldLoad = true;
			}
		}

		if (!shouldLoad) {
			std::unique_lock entryLock(entry->mutex);
			entry->cv.wait(entryLock, [&] { return entry->ready; });
			return entry->texture;
		}

		TextureHandle texture = CreateTextureFromMemory(name, texDesc, data);
		{
			std::lock_guard entryLock(entry->mutex);
			entry->texture = texture;
			entry->ready = true;
		}
		entry->cv.notify_all();

		return texture;
	}

	bool TextureManager::DestroyTexture(const std::string& name)
	{
		std::lock_guard lock(s_Mutex);

		// 调用Unload的时候还有一个引用，因此是小于等于两个
		if (auto it = s_Textures.find(name); it != s_Textures.end()) {
			s_Textures.erase(it);
			return true;
		}
		return false;
	}

}

namespace DSM
{
    bool DSM_LoadImageRGBA8(
        const char* path,
        uint32_t& width,
        uint32_t& height,
        std::vector<uint8_t>& pixels)
    {
        if (path == nullptr)
        {
            return false;
        }
        int sourceWidth = 0;
        int sourceHeight = 0;
        int channels = 0;
        stbi_uc* data = stbi_load(path, &sourceWidth, &sourceHeight, &channels, 4);
        if (data == nullptr || sourceWidth <= 0 || sourceHeight <= 0)
        {
            if (data != nullptr)
            {
                stbi_image_free(data);
            }
            return false;
        }
        width = static_cast<uint32_t>(sourceWidth);
        height = static_cast<uint32_t>(sourceHeight);
        const size_t byteCount = static_cast<size_t>(width) * height * 4u;
        pixels.assign(data, data + byteCount);
        stbi_image_free(data);
        return true;
    }

    bool DSM_LoadImageRGBA32F(
        const char* path,
        uint32_t& width,
        uint32_t& height,
        std::vector<float>& pixels)
    {
        if (path == nullptr)
        {
            return false;
        }
        int sourceWidth = 0;
        int sourceHeight = 0;
        int channels = 0;
        float* data = stbi_loadf(path, &sourceWidth, &sourceHeight, &channels, 4);
        if (data == nullptr || sourceWidth <= 0 || sourceHeight <= 0)
        {
            if (data != nullptr)
            {
                stbi_image_free(data);
            }
            return false;
        }
        width = static_cast<uint32_t>(sourceWidth);
        height = static_cast<uint32_t>(sourceHeight);
        const size_t valueCount = static_cast<size_t>(width) * height * 4u;
        pixels.assign(data, data + valueCount);
        stbi_image_free(data);
        return true;
    }
}
