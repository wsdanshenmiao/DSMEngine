#include "TextureLoader.h"

#include "D3D12/D3D12Common.h"
#include "DDSTextureLoader12.h"

#include <algorithm>
#include <memory>
#include <vector>

namespace DSM::Graphics
{
    TextureHandle LoadDdsTextureFromFile(
        IDevice* device,
        const std::string& filename,
        const std::string& debugName,
        bool forceSRGB)
    {
        if (device == nullptr || filename.empty()) {
            return {};
        }

        std::unique_ptr<std::uint8_t[]> ddsData{};
        std::vector<D3D12_SUBRESOURCE_DATA> subResources{};
        const DirectX::DDS_LOADER_FLAGS loadFlags =
            forceSRGB ? DirectX::DDS_LOADER_FORCE_SRGB : DirectX::DDS_LOADER_DEFAULT;
        const std::wstring wideFilename = Utility::UTF8ToWString(filename);
        ID3D12Resource* resource = nullptr;
        bool isCubeMap = false;
        if (FAILED(DirectX::LoadDDSTextureFromFileEx(
                device->GetNativeObject(ObjectTypes::D3D12_Device),
                wideFilename.c_str(),
                0,
                D3D12_RESOURCE_FLAG_NONE,
                loadFlags,
                &resource,
                ddsData,
                subResources,
                nullptr,
                &isCubeMap))) {
            return {};
        }

        const D3D12_RESOURCE_DESC d3dDesc = resource->GetDesc();
        const TextureDesc texDesc =
            D3D12::ConvertD3D12TextureDesc(d3dDesc, debugName, isCubeMap);
        TextureHandle texture = device->CreateHandleForNativeTexture(
            ObjectTypes::D3D12_Resource,
            resource,
            texDesc);
        if (texture == nullptr) {
            return {};
        }

        auto commandList = device->CreateCommandList(
            CommandListParameters().SetDebugName("Init DDSTexture: " + debugName));
        commandList->Open();
        for (size_t index = 0; index < subResources.size(); ++index) {
            const size_t arraySlice = index / std::max(texDesc.mipLevels, 1u);
            const size_t mipLevel = index % texDesc.mipLevels;
            commandList->WriteTexture(
                texture,
                arraySlice,
                mipLevel,
                subResources[index].pData,
                subResources[index].RowPitch,
                subResources[index].SlicePitch);
        }
        commandList->SetTextureState(
            texture,
            AllSubresources,
            ResourceStates::ShaderResource);
        commandList->Close();
        device->ExecuteCommandList(commandList);
        return texture;
    }
}
