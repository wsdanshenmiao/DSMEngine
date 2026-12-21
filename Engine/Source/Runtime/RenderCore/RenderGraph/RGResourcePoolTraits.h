#pragma once
#ifndef __RG_RESOURCE_POOL_TRAITS_H__
#define __RG_RESOURCE_POOL_TRAITS_H__

#include "RGResourcePool.h"
#include "RenderGraphTypes.h"

#include "Runtime/Graphics/Device.h"

#include <cstdint>

namespace DSM {
    struct RGTexturePoolTraits
    {
        using Resource = TextureHandle;
        using Desc = TextureDesc;

        static Resource Create(IDevice* device, const Desc& desc)
        {
            return device->CreateTexture(desc);
        }

        // 普通帧槽池只接收独占的提交式物理纹理。
        // Virtual/Tiled 资源需要外部绑定物理内存或 Tile 映射，共享资源也有独立的生命周期。
        static bool CanPool(const Desc& desc) noexcept
        {
            return !desc.isVirtual
                && !desc.isTiled
                && desc.sharedResourceFlags == SharedResourceFlags::None;
        }

        // 池命中会直接复用原 RHI 对象，因此这里比较的是描述符可复用性，而不只是显存布局。
        // clearValue 只影响创建时的优化清除信息，调试名只用于标识，两者不参与匹配。
        static bool LayoutEquals(const Desc& a, const Desc& b) noexcept
        {
            return a.width == b.width
                && a.height == b.height
                && a.depth == b.depth
                && a.arraySize == b.arraySize
                && a.mipLevels == b.mipLevels
                && a.sampleCount == b.sampleCount
                && a.sampleQuality == b.sampleQuality
                && a.format == b.format
                && a.dimension == b.dimension
                && a.isShaderResource == b.isShaderResource
                && a.isRenderTarget == b.isRenderTarget
                && a.isUAV == b.isUAV
                && a.isTypeless == b.isTypeless
                && a.isShadingRateSurface == b.isShadingRateSurface
                && a.sharedResourceFlags == b.sharedResourceFlags
                && a.isVirtual == b.isVirtual
                && a.isTiled == b.isTiled
                && a.initialState == b.initialState
                && a.keepInitialState == b.keepInitialState;
        }

        // 使用 D3D12 GetResourceAllocationInfo 的实际分配大小，而不是逻辑内容大小。
        static uint64_t GetResourceBytes(
            IDevice* device,
            const Resource& resource,
            const Desc&)
        {
            return device->GetTextureMemoryRequirements(resource.Get()).size;
        }
    };

    struct RGBufferPoolTraits
    {
        using Resource = BufferHandle;
        using Desc = BufferDesc;

        static Resource Create(IDevice* device, const Desc& desc)
        {
            return device->CreateBuffer(desc);
        }

        // 上传路径、虚拟内存和共享资源由各自的生命周期管理者持有，不进入普通帧槽池。
        static bool CanPool(const Desc& desc) noexcept
        {
            return !desc.isVolatile
                && desc.cpuAccess == CpuAccessMode::None
                && !desc.isVirtual
                && desc.sharedResourceFlags == SharedResourceFlags::None;
        }

        static bool LayoutEquals(const Desc& a, const Desc& b) noexcept
        {
            return a.byteSize == b.byteSize
                && a.structStride == b.structStride
                && a.format == b.format
                && a.canHaveUAVs == b.canHaveUAVs
                && a.isVertexBuffer == b.isVertexBuffer
                && a.isIndexBuffer == b.isIndexBuffer
                && a.isConstantBuffer == b.isConstantBuffer
                && a.isDrawIndirectArgs == b.isDrawIndirectArgs
                && a.isAccelStructBuildInput == b.isAccelStructBuildInput
                && a.isAccelStructStorage == b.isAccelStructStorage
                && a.isShaderBindingTable == b.isShaderBindingTable
                && a.isVirtual == b.isVirtual
                && a.isVolatile == b.isVolatile
                && a.cpuAccess == b.cpuAccess
                && a.sharedResourceFlags == b.sharedResourceFlags
                && a.initialState == b.initialState
                && a.keepInitialState == b.keepInitialState;
        }

        static uint64_t GetResourceBytes(
            IDevice* device,
            const Resource& resource,
            const Desc&)
        {
            return device->GetBufferMemoryRequirements(resource.Get()).size;
        }
    };

    // 对调用方保留语义化类型名，但不再维护独立的池实现或转发头。
    using RGTexturePool = RGResourcePool<RGTexturePoolTraits>;
    using RGBufferPool = RGResourcePool<RGBufferPoolTraits>;
}

#endif // !__RG_RESOURCE_POOL_TRAITS_H__
