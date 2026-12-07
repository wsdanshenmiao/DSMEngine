#pragma once
#ifndef __RENDER_GRAPH_TYPES_H__
#define __RENDER_GRAPH_TYPES_H__

#include "Runtime/Graphics/Buffer.h"
#include "Runtime/Graphics/FrameBuffer.h"
#include "Runtime/Graphics/GraphicsCommon.h"
#include "Runtime/Graphics/Texture.h"

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace DSM {

    // 图句柄只在当前 RenderGraph 帧内有效；物理资源由图统一解析，
    // Pass 不应把句柄当作跨帧稳定的 RHI 对象。
    struct RGTextureHandle
    {
        uint32_t id = UINT32_MAX;

        constexpr RGTextureHandle() = default;
        constexpr RGTextureHandle(uint32_t value) : id(value) {}
        constexpr bool Valid() const noexcept { return id != UINT32_MAX; }
        constexpr operator uint32_t() const noexcept { return id; }
        constexpr bool operator==(const RGTextureHandle&) const noexcept = default;
    };
    inline constexpr RGTextureHandle RGInvalidTextureHandle{};

    struct RGBufferHandle
    {
        uint32_t id = UINT32_MAX;

        constexpr RGBufferHandle() = default;
        constexpr RGBufferHandle(uint32_t value) : id(value) {}
        constexpr bool Valid() const noexcept { return id != UINT32_MAX; }
        constexpr operator uint32_t() const noexcept { return id; }
        constexpr bool operator==(const RGBufferHandle&) const noexcept = default;
    };
    inline constexpr RGBufferHandle RGInvalidBufferHandle{};

    struct RGPassHandle
    {
        uint32_t id = UINT32_MAX;

        constexpr RGPassHandle() = default;
        constexpr RGPassHandle(uint32_t value) : id(value) {}
        constexpr bool Valid() const noexcept { return id != UINT32_MAX; }
        constexpr operator uint32_t() const noexcept { return id; }
        constexpr bool operator==(const RGPassHandle&) const noexcept = default;
    };
    inline constexpr RGPassHandle RGInvalidPassHandle{};

    enum class RGResourceKind : uint8_t
    {
        Imported,   // 由调用方持有，图只跟踪本帧状态
        Transient,  // 图内临时资源，按帧槽池化复用
        Persistent, // 图持有并跨帧保留
        Extracted   // 图内创建并导出到图外
    };

    enum class RGAccessType : uint8_t
    {
        Read,
        Write,
        ReadWrite,
        CopySource,
        CopyDestination,
        ResolveSource,
        ResolveDestination
    };

    constexpr bool IsRGAccessWrite(RGAccessType type) noexcept
    {
        switch (type) {
        case RGAccessType::Write:
        case RGAccessType::ReadWrite:
        case RGAccessType::CopyDestination:
        case RGAccessType::ResolveDestination:
            return true;
        default:
            return false;
        }
    }

    constexpr bool IsRGAccessRead(RGAccessType type) noexcept
    {
        switch (type) {
        case RGAccessType::Read:
        case RGAccessType::ReadWrite:
        case RGAccessType::CopySource:
        case RGAccessType::ResolveSource:
            return true;
        default:
            return false;
        }
    }

    enum class RGPassFlags : uint32_t
    {
        None = 0,
        NeverCull = 1u << 0,
        ExternalOutput = 1u << 1,
        SideEffect = 1u << 2
    };
    ENABLE_ENUM_BIT_OPERATOR(RGPassFlags)

    struct RGTextureAccess
    {
        RGTextureHandle handle{};
        ResourceStates state = ResourceStates::Unknown; // 本次访问需要的状态
        RGAccessType type = RGAccessType::Read;         // 读写语义，用于建立依赖
        TextureSubresourceSet subresources = AllSubresources; // 当前仍以整资源为主

    };

    struct RGBufferAccess
    {
        RGBufferHandle handle{};
        ResourceStates state = ResourceStates::Unknown;
        RGAccessType type = RGAccessType::Read;
    };

    struct RGTextureResourceDesc
    {
        TextureDesc desc{};
        std::string name{};
        RGResourceKind kind = RGResourceKind::Transient;
        ResourceStates initialState = ResourceStates::Unknown;
        ResourceStates finalState = ResourceStates::Unknown;
    };

    struct RGBufferResourceDesc
    {
        BufferDesc desc{};
        std::string name{};
        RGResourceKind kind = RGResourceKind::Transient;
        ResourceStates initialState = ResourceStates::Unknown;
        ResourceStates finalState = ResourceStates::Unknown;
    };

    struct RGRenderTargetBinding
    {
        RGTextureHandle texture{};
        TextureSubresourceSet subresources = AllSubresources;
        Format format = Format::UNKNOWN;
        bool load = false;     // true 时需要保留已有内容，会推导为 ReadWrite
        bool store = true;     // 为后续 Render Pass 合并预留
        bool readOnly = false; // 只读附件绑定

        constexpr RGRenderTargetBinding& SetTexture(RGTextureHandle value) { texture = value; return *this; }
        constexpr RGRenderTargetBinding& SetSubresources(TextureSubresourceSet value) { subresources = value; return *this; }
        constexpr RGRenderTargetBinding& SetFormat(Format value) { format = value; return *this; }
        constexpr RGRenderTargetBinding& SetLoad(bool value) { load = value; return *this; }
        constexpr RGRenderTargetBinding& SetStore(bool value) { store = value; return *this; }
        constexpr RGRenderTargetBinding& SetReadOnly(bool value) { readOnly = value; return *this; }
    };

    struct RGRenderTargetInfo
    {
        std::array<RGRenderTargetBinding, c_MaxRenderTargets> color{};
        uint32_t colorCount = 0;
        RGTextureHandle depth{};
        TextureSubresourceSet depthSubresources = AllSubresources;
        Format depthFormat = Format::UNKNOWN;
        bool depthReadOnly = false;
        bool hasDepth = false;

        RGRenderTargetInfo& AddColor(const RGRenderTargetBinding& binding)
        {
            if (colorCount < color.size()) {
                color[colorCount++] = binding;
            }
            return *this;
        }

        // readOnly=true 时图把深度附件声明为 DepthRead，避免错误产生 WAW 依赖。
        RGRenderTargetInfo& SetDepth(
            RGTextureHandle texture,
            TextureSubresourceSet subresources = AllSubresources,
            bool readOnly = false)
        {
            depth = texture;
            depthSubresources = subresources;
            depthReadOnly = readOnly;
            hasDepth = texture.Valid();
            return *this;
        }

        bool HasRenderTargets() const noexcept
        {
            return colorCount != 0 || hasDepth;
        }
    };

    struct RGTextureExtraction
    {
        RGTextureHandle handle{};
        TextureHandle* output = nullptr;
        // 图执行结束时把资源转换到该状态，再交给图外持有者。
        ResourceStates finalState = ResourceStates::Common;
    };

    // Pass 在 Setup 阶段提交给 RenderGraph 的完整声明。
    // Builder 只修改这份临时数据，注册结束时再由 RenderGraph 一次性接管。
    struct RGPassDeclaration
    {
        RGPassFlags flags = RGPassFlags::None;
        std::vector<RGTextureAccess> textureAccesses{};
        std::vector<RGBufferAccess> bufferAccesses{};
        RGRenderTargetInfo renderTargets{};
        std::vector<uint32_t> explicitDependencies{};
        std::vector<RGTextureHandle> externalOutputTextures{};
        std::vector<RGTextureExtraction> extractions{};
        bool hasDeclaration = false;
        bool externalOutput = false;
    };

    struct RGTextureLifetime
    {
        RGTextureHandle handle{};
        RGResourceKind kind = RGResourceKind::Transient;
        uint32_t firstPass = UINT32_MAX;
        uint32_t lastPass = 0;
        uint32_t firstBatch = UINT32_MAX;
        uint32_t lastBatch = 0;
        std::string name{};
    };

    struct RGTextureTransition
    {
        RGTextureHandle handle{};
        TextureSubresourceSet subresources = AllSubresources;
        ResourceStates before = ResourceStates::Unknown;
        ResourceStates after = ResourceStates::Unknown;
    };

    struct RGCommandBatch
    {
        CommandQueueType queue = CommandQueueType::Graphics;
        std::vector<uint32_t> passes{};
    };

    struct RGCompiledTexture
    {
        RGTextureHandle handle{};
        TextureHandle physical{};
        RGResourceKind kind = RGResourceKind::Transient;
        uint32_t firstPass = UINT32_MAX;
        uint32_t lastPass = 0;
        uint32_t firstBatch = UINT32_MAX;
        uint32_t lastBatch = 0;
        std::string name{};
    };

    struct RGCompiledPass
    {
        std::string name{};
        CommandQueueType queue = CommandQueueType::Graphics;
        std::vector<RGTextureTransition> prologueTransitions{};
        std::vector<RGTextureTransition> epilogueTransitions{};
        std::vector<uint32_t> producers{};
        bool culled = false;
        bool externalOutput = false;
    };

    struct RGCompiledGraph
    {
        std::vector<RGCompiledPass> passes{};
        std::vector<RGCommandBatch> batches{};
        std::vector<RGCompiledTexture> textures{};
        std::vector<RGTextureExtraction> extractions{};
    };

    struct RGCompileStats
    {
        uint32_t passCount = 0;
        uint32_t alivePassCount = 0;
        uint32_t culledPassCount = 0;
        uint32_t commandBatchCount = 0;
        uint32_t textureTransitionCount = 0;
    };

    struct FrameGraphOutput
    {
        RGTextureHandle finalColor{};
        // Renderer 需要持有该物理引用直到当前帧 Present 完成。
        TextureHandle finalColorPhysical{};
        uint32_t viewportWidth = 0;
        uint32_t viewportHeight = 0;
        bool Valid() const noexcept { return finalColorPhysical != nullptr; }
    };
}

#endif // !__RENDER_GRAPH_TYPES_H__
