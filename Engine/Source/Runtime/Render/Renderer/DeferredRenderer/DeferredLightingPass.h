#pragma once
#ifndef __DEFERRED_LIGHTING_PASS_H__
#define __DEFERRED_LIGHTING_PASS_H__

#include "Runtime/Render/Renderer/CommonPass/RenderResource.h"
#include "Runtime/Render/Renderer/CommonPass/LightingPass.h"
#include "Runtime/Render/Renderer/CommonPass/ShadowsPass.h"
#include "Runtime/Render/Renderer/CommonPass/SSAOPass.h"
#include "Runtime/Render/Renderer/CommonPass/Shadows.h"
#include "Runtime/Render/Renderer/DeferredRenderer/GBufferPass.h"
#include "Runtime/RenderCore/Shader/ShaderCache.h"
#include "Runtime/Render/Renderer/CommonPass/TaaPass.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphContext.h"

#include <array>
#include <algorithm>

namespace DSM {
    class DeferredLightingPass
    {
    public:
        DeferredLightingPass(
            GraphicsRenderer& renderer,
            const GBufferPass& gbuffer,
            const SSAOPass& ssao,
            const ShadowsPass& shadows,
            const LightingPass& lighting)
            : m_GBuffer(gbuffer)
            , m_SSAO(ssao)
            , m_Shadows(shadows)
            , m_Lighting(lighting)
        {
            auto device = renderer.GetDevice();

            m_PassCB = device->CreateBuffer(BufferDesc()
                .SetByteSize(sizeof(ShaderResource::PassConstants))
                .SetIsConstantBuffer(true)
                .SetIsVolatile(true)
                .SetDebugName("DeferredLightingPassCB"));

            // Deferred Lighting 全屏 Pass 的绑定布局。
            auto bindingLayoutDesc = BindingLayoutDesc{}
                .AddItem(BindingLayoutItem::Texture_SRV(10))      // t10: AlbedoMetallic
                .AddItem(BindingLayoutItem::Texture_SRV(11))      // t11: Normal
                .AddItem(BindingLayoutItem::Texture_SRV(12))      // t12: MaterialAttributes
                .AddItem(BindingLayoutItem::Texture_SRV(13))      // t13: Depth
                .AddItem(BindingLayoutItem::Texture_SRV(14))      // t14: SSAO
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(15)) // t15: TileInfo
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0)) // b0: PassConstants
                .AddItem(BindingLayoutItem::ConstantBuffer(2))         // b2: LightData (from Light.hlsli)
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(4))   // t4: DirLightData (from Light.hlsli)
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(5))   // t5: OtherLightData (from Light.hlsli)
                .AddItem(BindingLayoutItem::ConstantBuffer(3))         // b3: ShadowConstants (from Shadow.hlsli)
                .AddItem(BindingLayoutItem::Texture_SRV(6))            // t6: DirectionalShadowMap
                .AddItem(BindingLayoutItem::Texture_SRV(7))            // t7: OtherShadowMap
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(8))   // t8: DirShadowMatrices
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(9))   // t9: OtherShadowData
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::AnisoWrap)))
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::PointClamp)))
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::Shadow)));
            m_BindingLayout = device->CreateBindingLayout(bindingLayoutDesc);

            auto createShader = [&](ShaderType type, const std::string& entryPoint) {
                return renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                    .SetType(type)
                    .SetMode(ShaderMode::SM_6_6)
                    .SetFilename("/EngineShaders/DeferredShader/DeferredLightingPass.hlsl")
                    .SetEnterPoint(entryPoint));
            };

            auto createPixelShader = [&](const char* pcfDefine) {
                ShaderCompileDesc desc{};
                desc.SetType(ShaderType::Pixel)
                    .SetMode(ShaderMode::SM_6_6)
                    .SetFilename("/EngineShaders/DeferredShader/DeferredLightingPass.hlsl")
                    .SetEnterPoint("DeferredLightingPS");
                if (pcfDefine != nullptr) {
                    desc.AddDefine(pcfDefine, "1");
                }
                return renderer.GetShaderCache().GetOrThrow(desc);
            };

            m_VertexShader = createShader(ShaderType::Vertex, "DeferredLightingVS");
            // 下标与 ShadowSetting::FilterMode 一致：
            // 0=None, 1=PCF3x3, 2=PCF5x5, 3=PCF7x7
            m_PixelShaders[0] = createPixelShader(nullptr);
            m_PixelShaders[1] = createPixelShader("DIRECTIONAL_PCF3");
            m_PixelShaders[2] = createPixelShader("DIRECTIONAL_PCF5");
            m_PixelShaders[3] = createPixelShader("DIRECTIONAL_PCF7");

            const Viewport& viewport = renderer.GetCamera().GetViewPort();
            OnResize(renderer, viewport.Width(), viewport.Height());
        }

        void Setup(RenderGraphBuilder& builder)
        {
            m_ColorHandle = builder.GetSceneOutput();
            m_DepthHandle = m_GBuffer.GetDepthHandle();
            m_AlbedoHandle = m_GBuffer.GetAlbedoMetallicHandle();
            m_NormalHandle = m_GBuffer.GetNormalHandle();
            m_MaterialHandle = m_GBuffer.GetMaterialAttributesHandle();
            m_SSAOHandle = m_SSAO.GetSSAOHandle();
            m_DirShadowHandle = m_Shadows.GetDirectionalShadowHandle();
            m_OtherShadowHandle = m_Shadows.GetOtherShadowHandle();
            m_ShadowConstantsBuffer = m_Shadows.GetConstantsHandle();
            m_DirectionalShadowMatricesBuffer = m_Shadows.GetDirectionalMatricesHandle();
            m_OtherLightShadowDataBuffer = m_Shadows.GetOtherLightShadowDataHandle();
            m_LightDataBuffer = m_Lighting.GetLightDataHandle();
            m_DirLightDataBuffer = m_Lighting.GetDirectionalLightDataHandle();
            m_OtherLightDataBuffer = m_Lighting.GetOtherLightDataHandle();
            m_TileInfoBuffer = m_Lighting.GetTileInfoHandle();

            RGRenderTargetInfo targets{};
            targets.AddColor(RGRenderTargetBinding{}.SetTexture(m_ColorHandle));
            builder.SetRenderTargets(targets);
            builder.Read(m_DepthHandle, ResourceStates::ShaderResource);
            builder.Read(m_AlbedoHandle, ResourceStates::ShaderResource);
            builder.Read(m_NormalHandle, ResourceStates::ShaderResource);
            builder.Read(m_MaterialHandle, ResourceStates::ShaderResource);
            builder.Read(m_SSAOHandle, ResourceStates::ShaderResource);
            builder.Read(m_DirShadowHandle, ResourceStates::ShaderResource);
            builder.Read(m_OtherShadowHandle, ResourceStates::ShaderResource);
            builder.Read(m_ShadowConstantsBuffer, ResourceStates::ShaderResource);
            builder.Read(m_DirectionalShadowMatricesBuffer, ResourceStates::ShaderResource);
            builder.Read(m_OtherLightShadowDataBuffer, ResourceStates::ShaderResource);
            builder.Read(m_LightDataBuffer, ResourceStates::ShaderResource);
            builder.Read(m_DirLightDataBuffer, ResourceStates::ShaderResource);
            builder.Read(m_OtherLightDataBuffer, ResourceStates::ShaderResource);
            builder.Read(m_TileInfoBuffer, ResourceStates::ShaderResource);
        }

        void ExecutePass(RenderGraphContext& ctx)
        {

            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto fb = ctx.GetFramebuffer();
            if (fb == nullptr) {
                return;
            }
            const auto& fbDesc = fb->GetDesc();
            float width = (float)fb->GetFramebufferInfo().width;
            float height = (float)fb->GetFramebufferInfo().height;

            // 更新帧常量；投影与 GBuffer 保持一致，确保深度重建正确。
            float cameraNear = renderer.GetCamera().GetNearZ();
            float cameraFar = renderer.GetCamera().GetFarZ();
            ShaderResource::PassConstants passCB{};
            passCB.view = Math::Matrix4::Transpose(renderer.GetCamera().GetViewMatrix());
            passCB.viewInv = Math::Matrix4::Inverse(passCB.view);
            // 与 GBuffer 使用相同的抖动投影重建位置。
            auto jitterProj = TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex());
            passCB.proj = Math::Matrix4::Transpose(jitterProj);
            passCB.projInv = Math::Matrix4::Inverse(passCB.proj);
            passCB.cameraPos = renderer.GetCamera().GetPosition();
            passCB.deltaTime = ctx.GetFrame().deltaTime;
            passCB.renderTargetSize = Math::Vector4{width, height, 1.0f / width, 1.0f / height};
            passCB.nearFarZ = Math::Vector4{cameraNear, cameraFar, 1.0f / cameraNear, 1.0f / cameraFar};

            cmdList.WriteBuffer(m_PassCB, &passCB, sizeof(ShaderResource::PassConstants));

            // GBuffer/Shadow/SSAO 物理资源变化时按完整组合重建绑定集。
            CheckAndRebind(renderer, ctx);

            cmdList.ClearTextureFloat(fbDesc.colorAttachments[0].texture, AllSubresources, Color{0.0f, 0.0f, 0.0f, 1.0f});

            size_t filterIndex =
                static_cast<size_t>(Shadows::sm_Setting.directionalSetting.filter);
            if (filterIndex >= m_Pipelines.size()) {
                filterIndex = 1;
            }
            EnsurePipelines(renderer.GetDevice(), fb);

            cmdList.SetGraphicsState(GraphicsState{}
                .SetPipeline(m_Pipelines[filterIndex])
                .SetFramebuffer(fb)
                .AddBindingSet(m_BindingSet, 0)
                .SetViewport(ViewportState{}.AddViewportAndScissorRect(renderer.GetCamera().GetViewPort())));

            cmdList.Draw(DrawArguments().SetVertexCount(3));
        }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
        {
            m_Pipelines.fill(nullptr);
            m_BindingSet = nullptr;
            m_BindingSetCache.clear();
        }

    private:
        const GBufferPass& m_GBuffer;
        const SSAOPass& m_SSAO;
        const ShadowsPass& m_Shadows;
        const LightingPass& m_Lighting;

        void EnsurePipelines(IDevice* device, IFramebuffer* framebuffer)
        {
            for (size_t i = 0; i < m_Pipelines.size(); ++i) {
                if (m_Pipelines[i] != nullptr) {
                    continue;
                }
                m_Pipelines[i] = device->CreateGraphicsPipeline(GraphicsPipelineDesc{}
                    .SetVertexShader(m_VertexShader)
                    .SetPixelShader(m_PixelShaders[i])
                    .AddBindingLayout(m_BindingLayout, 0)
                    .SetRenderState(RenderState()
                        .SetDepthStencilState(DepthStencilState()
                            .SetDepthWriteEnable(false)
                            .SetDepthTestEnable(false))
                        .SetRasterState(RasterState().SetCullMode(RasterCullMode::None))),
                    framebuffer);
            }
        }

        void CheckAndRebind(GraphicsRenderer& renderer, RenderGraphContext& context)
        {
            auto& renderRes = RenderResource::GetInstance();

            auto albedoMetallicTex = context.GetTexture(m_AlbedoHandle);
            auto normalTex = context.GetTexture(m_NormalHandle);
            auto materialAttribTex = context.GetTexture(m_MaterialHandle);
            auto depthTex = context.GetTexture(m_DepthHandle);
            auto ssaoTex = context.GetTexture(m_SSAOHandle);
            auto directionalShadowMap = context.GetTexture(m_DirShadowHandle);
            auto otherShadowMap = context.GetTexture(m_OtherShadowHandle);
            auto shadowConstantsBuffer = context.GetBuffer(m_ShadowConstantsBuffer);
            auto directionalShadowMatricesBuffer = context.GetBuffer(m_DirectionalShadowMatricesBuffer);
            auto otherLightShadowDataBuffer = context.GetBuffer(m_OtherLightShadowDataBuffer);
            auto lightDataBuffer = context.GetBuffer(m_LightDataBuffer);
            auto dirLightDataBuffer = context.GetBuffer(m_DirLightDataBuffer);
            auto otherLightDataBuffer = context.GetBuffer(m_OtherLightDataBuffer);
            auto tileInfoBuffer = context.GetBuffer(m_TileInfoBuffer);

            // GBuffer、Shadow、SSAO 使用多帧瞬态资源，按完整物理组合缓存 BindingSet。
            const auto cached = std::find_if(
                m_BindingSetCache.begin(),
                m_BindingSetCache.end(),
                [&](const BindingCacheEntry& entry) {
                    return entry.albedoMetallic == albedoMetallicTex
                        && entry.normal == normalTex
                        && entry.materialAttributes == materialAttribTex
                        && entry.depth == depthTex
                        && entry.ssao == ssaoTex
                        && entry.lightData == lightDataBuffer
                        && entry.directionalLights == dirLightDataBuffer
                        && entry.otherLights == otherLightDataBuffer
                        && entry.tileInfo == tileInfoBuffer
                        && entry.shadowConstants == shadowConstantsBuffer
                        && entry.directionalMatrices == directionalShadowMatricesBuffer
                        && entry.otherShadowData == otherLightShadowDataBuffer
                        && entry.directionalShadow == directionalShadowMap
                        && entry.otherShadow == otherShadowMap;
                });
            if (cached != m_BindingSetCache.end()) {
                m_BindingSet = cached->bindingSet;
                return;
            }

            auto& samplers = renderRes;

            m_BindingSet = renderer.GetDevice()->CreateBindingSet(BindingSetDesc{}
                .AddItem(BindingSetItem::Texture_SRV(10, albedoMetallicTex))
                .AddItem(BindingSetItem::Texture_SRV(11, normalTex))
                .AddItem(BindingSetItem::Texture_SRV(12, materialAttribTex))
                .AddItem(BindingSetItem::Texture_SRV(13, depthTex))
                .AddItem(BindingSetItem::Texture_SRV(14, ssaoTex))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(15, tileInfoBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_PassCB))
                .AddItem(BindingSetItem::ConstantBuffer(2, lightDataBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(4, dirLightDataBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(5, otherLightDataBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(3, shadowConstantsBuffer))
                .AddItem(BindingSetItem::Texture_SRV(6, directionalShadowMap))
                .AddItem(BindingSetItem::Texture_SRV(7, otherShadowMap))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(8, directionalShadowMatricesBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(9, otherLightShadowDataBuffer))
                .AddItem(BindingSetItem::Sampler(uint32_t(SamplerSlot::AnisoWrap), renderRes.GetCommonSampler(SamplerSlot::AnisoWrap)))
                .AddItem(BindingSetItem::Sampler(uint32_t(SamplerSlot::PointClamp), renderRes.GetCommonSampler(SamplerSlot::PointClamp)))
                .AddItem(BindingSetItem::Sampler(uint32_t(SamplerSlot::Shadow), renderRes.GetCommonSampler(SamplerSlot::Shadow))),
                m_BindingLayout);

            m_BindingSetCache.push_back({
                albedoMetallicTex,
                normalTex,
                materialAttribTex,
                depthTex,
                ssaoTex,
                lightDataBuffer,
                dirLightDataBuffer,
                otherLightDataBuffer,
                tileInfoBuffer,
                shadowConstantsBuffer,
                directionalShadowMatricesBuffer,
                otherLightShadowDataBuffer,
                directionalShadowMap,
                otherShadowMap,
                m_BindingSet });
        }

        BufferHandle m_PassCB{};
        ShaderHandle m_VertexShader{};
        std::array<ShaderHandle, 4> m_PixelShaders{};
        std::array<GraphicsPipelineHandle, 4> m_Pipelines{};
        BindingLayoutHandle m_BindingLayout{};
        BindingSetHandle m_BindingSet{};

        // 本 pass 声明的资源句柄（Setup 赋值）
        RGTextureHandle m_ColorHandle{};
        RGTextureHandle m_DepthHandle{};
        RGTextureHandle m_AlbedoHandle{};
        RGTextureHandle m_NormalHandle{};
        RGTextureHandle m_MaterialHandle{};
        RGTextureHandle m_SSAOHandle{};
        RGTextureHandle m_DirShadowHandle{};
        RGTextureHandle m_OtherShadowHandle{};
        RGBufferHandle m_LightDataBuffer{};
        RGBufferHandle m_DirLightDataBuffer{};
        RGBufferHandle m_OtherLightDataBuffer{};
        RGBufferHandle m_TileInfoBuffer{};
        RGBufferHandle m_ShadowConstantsBuffer{};
        RGBufferHandle m_DirectionalShadowMatricesBuffer{};
        RGBufferHandle m_OtherLightShadowDataBuffer{};

        struct BindingCacheEntry
        {
            ITexture* albedoMetallic = nullptr;
            ITexture* normal = nullptr;
            ITexture* materialAttributes = nullptr;
            ITexture* depth = nullptr;
            ITexture* ssao = nullptr;
            IBuffer* lightData = nullptr;
            IBuffer* directionalLights = nullptr;
            IBuffer* otherLights = nullptr;
            IBuffer* tileInfo = nullptr;
            IBuffer* shadowConstants = nullptr;
            IBuffer* directionalMatrices = nullptr;
            IBuffer* otherShadowData = nullptr;
            ITexture* directionalShadow = nullptr;
            ITexture* otherShadow = nullptr;
            BindingSetHandle bindingSet{};
        };
        std::vector<BindingCacheEntry> m_BindingSetCache{};
    };
}

#endif // __DEFERRED_LIGHTING_PASS_H__
