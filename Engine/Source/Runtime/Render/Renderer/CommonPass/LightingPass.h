#pragma once
#ifndef __LIGHTINGPASS_H__
#define __LIGHTINGPASS_H__

#include "RenderResource.h"
#include "LightCullPass.h"
#include "ShadowsPass.h"
#include "TaaPass.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphContext.h"
#include "Runtime/Render/Renderer/RenderPassInterfaces.h"
#include "Runtime/Math/MathCommon.h"
#include "Shaders/Common/ResourceData.h"

#include <algorithm>

namespace DSM {
    // 基于瓦片的光照计算 pass（compute）。
    //
    // 光源收集 + 阴影槽位分配已拆到 LightCullPass，阴影图渲染拆到 ShadowsPass：
    //   LightCullPass(G) -> ShadowsPass(G) -> LightingPass(C)
    // 三者原本是同一个 LightingPass 的内部顺序，拆开是为了让 Shadows 成为独立 graph 节点，
    // 从而由 graph 的队列分段自动插入跨队列等待。
    class LightingPass
    {
    public:
        struct LightSettings
        {
            enum TileSize
            {
                _8 = 8,
                _16 = 16,
                _32 = 32
            };

            TileSize tileSize = TileSize::_16;
        };

        LightingPass(
            GraphicsRenderer& renderer,
            const ISceneGeometryProvider& geometry,
            const ShadowsPass& shadows,
            const LightCullPass& lightCull)
            : m_Geometry(geometry)
            , m_Shadows(shadows)
            , m_LightCull(lightCull)
        {
            auto device = renderer.GetDevice();

            m_TileBasedLightCB = device->CreateBuffer(BufferDesc()
                .SetByteSize(sizeof(ShaderResource::TileBasedLightingConstants))
                .SetDebugName("Tile Based Lighting Constants Buffer")
                .SetIsConstantBuffer(true)
                .SetIsVolatile(true));

            m_BindingLayout = device->CreateBindingLayout(BindingLayoutDesc()
                .AddItem(BindingLayoutItem::StructuredBuffer_UAV(0))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
                .AddItem(BindingLayoutItem::Texture_SRV(1))
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)));

            for (size_t i = 0; i < 3; i++) {
                auto tileBasedLightShader = renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                    .SetType(ShaderType::Compute)
                    .SetEnterPoint("TileBasedLightingCS")
                    .SetMode(ShaderMode::SM_6_6)
                    .AddDefine("TILE_SIZE", std::to_string(1 << (i + 3)))
                    .SetFilename("/EngineShaders/Common/Passes/TileBasedLighting.hlsl"));
                m_TileBasedLightPipelines[i] = device->CreateComputePipeline(ComputePipelineDesc()
                    .SetComputeShader(tileBasedLightShader)
                    .AddBindingLayout(m_BindingLayout, 0));
            }
        }

        virtual ~LightingPass()
        {
        }

        void Setup(RenderGraphBuilder& builder)
        {
            const auto& frame = builder.GetFrame();
            const uint32_t width = std::max(frame.renderWidth, 1u);
            const uint32_t height = std::max(frame.renderHeight, 1u);
            const uint32_t tileSize = static_cast<uint32_t>(sm_Settings.tileSize);
            const uint32_t tileCountX = Math::DivideByMultiple(width, tileSize);
            const uint32_t tileCountY = Math::DivideByMultiple(height, tileSize);

            m_DepthHandle = m_Geometry.GetDepthHandle();
            m_DirShadowHandle = m_Shadows.GetDirectionalShadowHandle();
            m_OtherShadowHandle = m_Shadows.GetOtherShadowHandle();
            m_LightBoundsBuffer = m_LightCull.GetLightBoundsHandle();
            m_TileInfoBuffer = builder.GetPersistentBuffer(
                "Lighting.TileInfo",
                BufferDesc()
                    .SetByteSize(sizeof(ShaderResource::TileInfo) * tileCountX * tileCountY)
                    .SetStructStride(sizeof(ShaderResource::TileInfo))
                    .SetCanHaveUAVs(true)
                    .SetInitialState(ResourceStates::Common)
                    .SetDebugName("FrameGraph.TileInfo"));
            builder.Read(m_DepthHandle, ResourceStates::ShaderResource);
            builder.Read(m_DirShadowHandle, ResourceStates::ShaderResource);
            builder.Read(m_OtherShadowHandle, ResourceStates::ShaderResource);
            builder.Read(m_LightBoundsBuffer, ResourceStates::ShaderResource);
            builder.Write(m_TileInfoBuffer, ResourceStates::UnorderedAccess);
            builder.NeverCull();
        }

        RGBufferHandle GetTileInfoHandle() const noexcept { return m_TileInfoBuffer; }
        RGBufferHandle GetLightDataHandle() const noexcept
        {
            return m_LightCull.GetLightDataHandle();
        }
        RGBufferHandle GetDirectionalLightDataHandle() const noexcept
        {
            return m_LightCull.GetDirectionalLightDataHandle();
        }
        RGBufferHandle GetOtherLightDataHandle() const noexcept
        {
            return m_LightCull.GetOtherLightDataHandle();
        }

        void ExecutePass(RenderGraphContext& ctx)
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto device = renderer.GetDevice();
            const auto& camera = renderer.GetCamera();
            auto depthTex = ctx.GetTexture(m_DepthHandle);
            auto tileInfoBuffer = ctx.GetBuffer(m_TileInfoBuffer);
            auto lightBoundsBuffer = ctx.GetBuffer(m_LightBoundsBuffer);
            if (depthTex == nullptr || tileInfoBuffer == nullptr || lightBoundsBuffer == nullptr) {
                return;
            }

            auto width = camera.GetViewPort().Width();
            auto height = camera.GetViewPort().Height();
            size_t tileCountX = Math::DivideByMultiple(width, sm_Settings.tileSize);
            size_t tileCountY = Math::DivideByMultiple(height, sm_Settings.tileSize);
            if (tileCountX == 0 || tileCountY == 0)
                return;

            if (m_CachedDepthTexture != depthTex
                || m_CachedTileInfoBuffer != tileInfoBuffer
                || m_CachedLightBoundsBuffer != lightBoundsBuffer
                || m_BindingSet == nullptr) {
                CreateBindingSet(device, depthTex, tileInfoBuffer, lightBoundsBuffer);
            }

            ShaderResource::TileBasedLightingConstants tileBasedLightCBData{};
            tileBasedLightCBData.lightCount = LightCullPass::sm_LastLightData.otherLightCount;
            tileBasedLightCBData.proj = Math::Matrix4::Transpose(
                TaaPass::GetJitteredProjection(camera, renderer.GetFrameIndex()));
            tileBasedLightCBData.screenSizeAndCameraNearFar = Math::Vector4{width, height, camera.GetNearZ(), camera.GetFarZ()};
            // lightBounds 由 LightCullPass 写入；跨队列 fence 保证本 Pass 读取时已完成。
            cmdList.WriteBuffer(m_TileBasedLightCB, &tileBasedLightCBData, sizeof(tileBasedLightCBData));

            size_t baseIndex = std::countr_zero(uint32_t(LightSettings::TileSize::_8));
            cmdList.SetComputeState(ComputeState{}
                .AddBindingSet(m_BindingSet)
                .SetPipeline(m_TileBasedLightPipelines[std::countr_zero(uint32_t(sm_Settings.tileSize)) - baseIndex]));
            cmdList.Dispatch(tileCountX, tileCountY);
        }

        CommandQueueType GetQueueType() const noexcept { return CommandQueueType::Compute; }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
        {
            m_BindingSet = nullptr;
            m_CachedDepthTexture = nullptr;
            m_CachedTileInfoBuffer = nullptr;
            m_CachedLightBoundsBuffer = nullptr;
        }

        void SetLightSettings(const LightSettings& settings) { sm_Settings = settings; }

    private:
        void CreateBindingSet(
            IDevice* device,
            ITexture* depthTex,
            IBuffer* tileInfoBuffer,
            IBuffer* lightBoundsBuffer)
        {
            m_BindingSet = device->CreateBindingSet(BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, tileInfoBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, lightBoundsBuffer))
                .AddItem(BindingSetItem::Texture_SRV(1, depthTex))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_TileBasedLightCB))
                , m_BindingLayout);
            m_CachedDepthTexture = depthTex;
            m_CachedTileInfoBuffer = tileInfoBuffer;
            m_CachedLightBoundsBuffer = lightBoundsBuffer;
        }

    public:
        inline static LightSettings sm_Settings;

    private:
        const ISceneGeometryProvider& m_Geometry;
        const ShadowsPass& m_Shadows;
        const LightCullPass& m_LightCull;

        // 本 pass 声明的资源句柄（Setup 赋值，ExecutePass 解析为物理纹理）
        RGTextureHandle m_DepthHandle{};
        RGTextureHandle m_DirShadowHandle{};
        RGTextureHandle m_OtherShadowHandle{};
        RGBufferHandle m_LightBoundsBuffer{};
        RGBufferHandle m_TileInfoBuffer{};

        std::array<ComputePipelineHandle, 3> m_TileBasedLightPipelines;

        BufferHandle m_TileBasedLightCB{};

        BindingLayoutHandle m_BindingLayout;
        BindingSetHandle m_BindingSet{};
        ITexture* m_CachedDepthTexture = nullptr;
        IBuffer* m_CachedTileInfoBuffer = nullptr;
        IBuffer* m_CachedLightBoundsBuffer = nullptr;
    };
}

#endif
