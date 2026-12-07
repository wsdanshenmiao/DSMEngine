#pragma once
#ifndef __GEOMETRYPASS_H__
#define __GEOMETRYPASS_H__

#include "Runtime/Render/Model.h"
#include "Runtime/Render/Shader/ShaderCache.h"
#include "Shaders/Common/ResourceData.h"
#include "Runtime/Core/InstrumentorTimer.h"
#include "Runtime/Render/Renderer/CommonPass/RenderResource.h"
#include "Runtime/Render/Renderer/CommonPass/Shadows.h"
#include "Runtime/Render/Renderer/CommonPass/ShadowsPass.h"
#include "Runtime/Render/Renderer/CommonPass/SSAOPass.h"
#include "Runtime/Render/Renderer/CommonPass/LightingPass.h"
#include "Runtime/Render/Renderer/CommonPass/TaaPass.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"
#include "Runtime/Render/Renderer/RenderPassInterfaces.h"

#include <algorithm>

namespace DSM {
    // 绘制所有模型
    class LitPass
    {
        enum ShaderSlot
        {
            LitVS,
            LitVSNoTangent,
            LitPS,
            LitPSPCF3,
            LitPSPCF5,
            LitPSPCF7,
            LitPSNoTangent,
            LitPSNoTangentPCF3,
            LitPSNoTangentPCF5,
            LitPSNoTangentPCF7,
            Count
        };
        
    public:
        LitPass(
            GraphicsRenderer& renderer,
            bool isTransparentPass,
            const ISceneGeometryProvider& geometry,
            const SSAOPass& ssao,
            const ShadowsPass& shadows,
            const LightingPass& lighting)
            :m_IsTransparentPass(isTransparentPass)
            , m_Geometry(geometry)
            , m_SSAO(ssao)
            , m_Shadows(shadows)
            , m_Lighting(lighting)
        {
            auto device = renderer.GetDevice();
            m_PassCB = device->CreateBuffer(BufferDesc()
                .SetByteSize(sizeof(ShaderResource::PassConstants))
                .SetIsConstantBuffer(true)
                .SetIsVolatile(true)
                .SetDebugName(std::string(isTransparentPass ? " Transparent" : " Opaque") + " CB"));

            // 将 ShadowMap 绑定到管线
            auto bindingLayoutDesc = BindingLayoutDesc{}
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(1))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(2))
                .AddItem(BindingLayoutItem::Texture_SRV(3))
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::PushConstants(1, sizeof(PushConstants)))
                .AddItem(BindingLayoutItem::ConstantBuffer(2))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(4))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(5))
                .AddItem(BindingLayoutItem::ConstantBuffer(3))
                .AddItem(BindingLayoutItem::Texture_SRV(6))
                .AddItem(BindingLayoutItem::Texture_SRV(7))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(8))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(9))
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::Shadow)))
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::AnisoWrap)));
            m_BindingLayout = device->CreateBindingLayout(bindingLayoutDesc);

            CreateShader(renderer);
        }

        void Setup(RenderGraphBuilder& builder)
        {
            m_ColorHandle = builder.GetFinalOutput();
            m_DepthHandle = m_Geometry.GetDepthHandle();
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
            targets.AddColor(RGRenderTargetBinding{}
                .SetTexture(m_ColorHandle)
                .SetLoad(m_IsTransparentPass));
            targets.SetDepth(m_DepthHandle, AllSubresources, true);
            builder.SetRenderTargets(targets);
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
            auto device = renderer.GetDevice();
            auto& renderRes = RenderResource::GetInstance();

            auto fb = ctx.GetFramebuffer();
            assert(fb != nullptr && 
                fb->GetDesc().colorAttachments.size() > 0 && 
                fb->GetDesc().depthAttachment.Valid());
            float width = (float)fb->GetFramebufferInfo().width;
            float height = (float)fb->GetFramebufferInfo().height;

            auto ssaoTexture = ctx.GetTexture(m_SSAOHandle);
            auto directionalShadowMap = ctx.GetTexture(m_DirShadowHandle);
            auto otherShadowMap = ctx.GetTexture(m_OtherShadowHandle);
            auto shadowConstantsBuffer = ctx.GetBuffer(m_ShadowConstantsBuffer);
            auto directionalShadowMatricesBuffer = ctx.GetBuffer(m_DirectionalShadowMatricesBuffer);
            auto otherLightShadowDataBuffer = ctx.GetBuffer(m_OtherLightShadowDataBuffer);
            auto lightDataBuffer = ctx.GetBuffer(m_LightDataBuffer);
            auto dirLightDataBuffer = ctx.GetBuffer(m_DirLightDataBuffer);
            auto otherLightDataBuffer = ctx.GetBuffer(m_OtherLightDataBuffer);
            auto tileInfoBuffer = ctx.GetBuffer(m_TileInfoBuffer);
            // Color/SSAO/Shadow 的物理对象按帧轮换；缓存键必须覆盖全部实际绑定资源。
            const auto cachedBinding = std::find_if(
                m_BindingSetCache.begin(),
                m_BindingSetCache.end(),
                [&](const BindingCacheEntry& entry) {
                    return entry.mesh == renderRes.GetMeshBuffer()
                        && entry.material == renderRes.GetMaterialBuffer()
                        && entry.ssao == ssaoTexture
                        && entry.directionalShadow == directionalShadowMap
                        && entry.otherShadow == otherShadowMap
                        && entry.shadowConstants == shadowConstantsBuffer
                        && entry.directionalMatrices == directionalShadowMatricesBuffer
                        && entry.otherShadowData == otherLightShadowDataBuffer
                        && entry.lightData == lightDataBuffer
                        && entry.directionalLights == dirLightDataBuffer
                        && entry.otherLights == otherLightDataBuffer
                        && entry.tileInfo == tileInfoBuffer;
                });
            if (cachedBinding != m_BindingSetCache.end()) {
                m_BindingSet = cachedBinding->bindingSet;
            }
            else {
                m_CacheMeshBuffer = renderRes.GetMeshBuffer();
                m_CacheMaterialBuffer = renderRes.GetMaterialBuffer();
                m_CacheSSAO = ssaoTexture;
                m_CacheDirectionalShadowMap = directionalShadowMap;
                m_CacheOtherShadowMap = otherShadowMap;
                m_CacheShadowConstantsBuffer = shadowConstantsBuffer;
                m_CacheDirectionalShadowMatricesBuffer = directionalShadowMatricesBuffer;
                m_CacheOtherLightShadowDataBuffer = otherLightShadowDataBuffer;
                m_CacheLightDataBuffer = lightDataBuffer;
                m_CacheDirLightDataBuffer = dirLightDataBuffer;
                m_CacheOtherLightDataBuffer = otherLightDataBuffer;
                m_CacheTileInfoBuffer = tileInfoBuffer;
                CreateBindingSet(
                    device,
                    ssaoTexture,
                    directionalShadowMap,
                    otherShadowMap,
                    shadowConstantsBuffer,
                    directionalShadowMatricesBuffer,
                    otherLightShadowDataBuffer,
                    lightDataBuffer,
                    dirLightDataBuffer,
                    otherLightDataBuffer,
                    tileInfoBuffer);
                m_BindingSetCache.push_back({
                    m_CacheMeshBuffer,
                    m_CacheMaterialBuffer,
                    m_CacheSSAO,
                    m_CacheDirectionalShadowMap,
                    m_CacheOtherShadowMap,
                    m_CacheShadowConstantsBuffer,
                    m_CacheDirectionalShadowMatricesBuffer,
                    m_CacheOtherLightShadowDataBuffer,
                    m_CacheLightDataBuffer,
                    m_CacheDirLightDataBuffer,
                    m_CacheOtherLightDataBuffer,
                    m_CacheTileInfoBuffer,
                    m_BindingSet });
            }

            // 使用了 PreZ Pass 无需清除深度
            const auto& rendertarget = fb->GetDesc().colorAttachments[0];
            if(!m_IsTransparentPass){
                cmdList.ClearTextureFloat(rendertarget.texture, AllSubresources, Color{0.0f, 0.0f, 0.0f, 1.0f});
            }

            float cameraNear = renderer.GetCamera().GetNearZ();
            float cameraFar = renderer.GetCamera().GetFarZ();
            auto proj = TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex());
            ShaderResource::PassConstants passCB{};
            passCB.view = Math::Matrix4::Transpose(renderer.GetCamera().GetViewMatrix());
            passCB.viewInv = Math::Matrix4::Inverse(passCB.view);
            passCB.proj = Math::Matrix4::Transpose(proj);
            passCB.projInv = Math::Matrix4::Inverse(passCB.proj);
            passCB.cameraPos = renderer.GetCamera().GetPosition();
            passCB.deltaTime = ctx.GetFrame().deltaTime;
            passCB.renderTargetSize = Math::Vector4{ width, height, 1.0f / width, 1.0f / height };
            passCB.nearFarZ = Math::Vector4{ cameraNear, cameraFar, 1.0f / cameraNear, 1.0f / cameraFar };

            cmdList.WriteBuffer(m_PassCB, &passCB, sizeof(ShaderResource::PassConstants));

            auto state = GraphicsState{}
                .SetFramebuffer(fb)
                .AddBindingSet(m_BindingSet, 0)
                .AddBindingSet(renderRes.GetTextureBindlessTable(), 1)
                .SetViewport(ViewportState{}.AddViewportAndScissorRect(renderer.GetCamera().GetViewPort()));
            for(const auto& object : renderRes.GetObjectInFrustum()) {
                PushConstants pushConstants{};
                pushConstants.objectIndex = (int)renderRes.GetObjectIndex().at(object);
                pushConstants.tileSize = LightingPass::sm_Settings.tileSize;
                const auto& materialIndex = renderRes.GetObjectMaterialIndex().at(object);
                auto meshRenderer = object->GetComponent<MeshRenderer>();
                if(meshRenderer == nullptr)
                    continue;
                auto mesh = meshRenderer->GetMesh();
                if(mesh == nullptr)
                    continue;

                for(size_t subMeshIndex = 0; subMeshIndex < mesh->GetSubMeshCount(); ++subMeshIndex){
                    auto matIndex = meshRenderer->GetMaterialIndex(subMeshIndex);
                    auto material = meshRenderer->GetMaterial(matIndex);
                    // 透明物体在渲染天空盒后渲染
                    if((material->IsTransparent() && !m_IsTransparentPass) ||
                        (!material->IsTransparent() && m_IsTransparentPass)){
                        continue;
                    }

                    state.vertexBuffers.resize(0);
                    state.SetPipeline(GetPipelineState(renderer, *mesh, *material, fb))
                        .SetIndexBuffer(mesh->GetIndexBufferBinding(subMeshIndex));
                    if(auto slot = Mesh::VertexAttributeSlot::Position; mesh->HasVertexAttribute(slot)) {
                        state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));
                    }
                    if(auto slot = Mesh::VertexAttributeSlot::UV; mesh->HasVertexAttribute(slot)) {
                        state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));
                    }
                    if(auto slot = Mesh::VertexAttributeSlot::Normal; mesh->HasVertexAttribute(slot)) {
                        state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));
                    }
                    if(auto slot = Mesh::VertexAttributeSlot::Tangent; mesh->HasVertexAttribute(slot)) {
                        state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));
                    }

                    cmdList.SetGraphicsState(state);
                    
                    pushConstants.materialIndex = materialIndex[subMeshIndex];
                    cmdList.SetPushConstants(&pushConstants, sizeof(pushConstants));

                    // 绘制
                    cmdList.DrawIndexed(DrawArguments{}
                        .SetStartIndexLocation(mesh->GetIndexOffset(subMeshIndex))
                        .SetStartVertexLocation(mesh->GetVertexOffset(subMeshIndex))
                        .SetVertexCount(mesh->GetIndexCount(subMeshIndex)));
                }
            }

            // 原先透明 pass 结尾手写的 Color -> ShaderResource 已删除：
            // 退出状态由 graph 按「下一个访问者（TaaPass）的期望状态」自动推导并在本 pass 的
            // graphics 列表上完成转换。
        }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
        {
            m_BindingSet = nullptr;
            m_CacheMeshBuffer = nullptr;
            m_CacheMaterialBuffer = nullptr;
            m_CacheTileInfoBuffer = nullptr;
            m_CacheLightDataBuffer = nullptr;
            m_CacheDirLightDataBuffer = nullptr;
            m_CacheOtherLightDataBuffer = nullptr;
            m_CacheSSAO = nullptr;
            m_CacheDirectionalShadowMap = nullptr;
            m_CacheOtherShadowMap = nullptr;
            m_CacheShadowConstantsBuffer = nullptr;
            m_CacheDirectionalShadowMatricesBuffer = nullptr;
            m_CacheOtherLightShadowDataBuffer = nullptr;
            m_BindingSetCache.clear();
            m_Pipelines.clear();
        }

    private:
        size_t GetPSOIndex(Mesh& mesh, Material& material, bool reverseZ) const
        {
            size_t index = 0;
            auto filterMode = Shadows::sm_Setting.directionalSetting.filter;
            if(!mesh.HasVertexAttribute(Mesh::VertexAttributeSlot::Position)) index |= 1 << 0;
            if(!mesh.HasVertexAttribute(Mesh::VertexAttributeSlot::Normal)) index |= 1 << 1;
            if(!mesh.HasVertexAttribute(Mesh::VertexAttributeSlot::UV)) index |= 1 << 2;
            if(mesh.HasVertexAttribute(Mesh::VertexAttributeSlot::Tangent)) index |= 1 << 3;
            if(!HasFlags(filterMode, ShadowSetting::_PCF3x3)) index |= 1 << 4;
            if(HasFlags(filterMode, ShadowSetting::_PCF5x5)) index |= 1 << 5;
            if(material.IsTransparent()) index |= 1 << 6;
            if(material.IsBothSide() && material.IsTransparent()) index |= 1 << 7;
            if(reverseZ) index |= 1 << 8;
            return index;
        }

        GraphicsPipelineHandle GetPipelineState(
            GraphicsRenderer& renderer,
            Mesh& mesh,
            Material& material,
            IFramebuffer* framebuffer)
        {
            auto psoIndex = GetPSOIndex(mesh, material, renderer.GetCamera().IsReversedZ());
            if(psoIndex >= std::size(m_Pipelines) || m_Pipelines[psoIndex] == nullptr){
                m_Pipelines.resize(std::max(m_Pipelines.size() * 2, psoIndex + 1));
                m_Pipelines[psoIndex] = CreatePipelineState(renderer, mesh, material, framebuffer);
            }
            return m_Pipelines[psoIndex];
        }

        GraphicsPipelineHandle CreatePipelineState(
            GraphicsRenderer& renderer,
            Mesh& mesh,
            Material& material,
            IFramebuffer* framebuffer)
        {
            auto device = renderer.GetDevice();

            BlendState hasBlend = BlendState{}.SetRenderTarget(0, 
                BlendState::RenderTarget{}
                    .SetBlendEnable(true)
                    .SetSrcBlend(BlendFactor::SrcAlpha)
                    .SetDestBlend(BlendFactor::InvSrcAlpha));
            BlendState noBlend = BlendState{}.SetRenderTarget(0, BlendState::RenderTarget{});

            auto reverseZ = renderer.GetCamera().IsReversedZ();
            DepthStencilState readDepth = DepthStencilState{}
                .SetDepthWriteEnable(false)
                .SetDepthFunc(reverseZ ? ComparisonFunc::GreaterOrEqual : ComparisonFunc::LessOrEqual);

            RasterState defaultRaster = RasterState{};
            RasterState twoSided = RasterState{}.SetCullMode(RasterCullMode::None);

            auto litVS = m_Shaders[ShaderSlot::LitVS];
            auto litVSNoTangent = m_Shaders[ShaderSlot::LitVSNoTangent];

            std::vector<VertexAttributeDesc> attributes{};
            if(auto slot = Mesh::VertexAttributeSlot::Position; mesh.HasVertexAttribute(slot)) {
                attributes.push_back(mesh.GetVertexAttribute(slot));
            }
            if(auto slot = Mesh::VertexAttributeSlot::UV; mesh.HasVertexAttribute(slot)) {
                attributes.push_back(mesh.GetVertexAttribute(slot));
            }
            if(auto slot = Mesh::VertexAttributeSlot::Normal; mesh.HasVertexAttribute(slot)) {
                attributes.push_back(mesh.GetVertexAttribute(slot));
            }
            bool hasTangent = mesh.HasVertexAttribute(Mesh::VertexAttributeSlot::Tangent);
            if(hasTangent) {
                attributes.push_back(mesh.GetVertexAttribute(Mesh::VertexAttributeSlot::Tangent));
            }
            InputLayoutHandle layout = device->CreateInputLayout(attributes, hasTangent ? litVS : litVSNoTangent);

            const auto& depthState = readDepth;
            const auto& blendState = material.IsTransparent() ? hasBlend : noBlend;
            const auto& rasterState = (material.IsBothSide() && material.IsTransparent()) ? twoSided : defaultRaster;
            // 创建渲染配置
            auto shadowFilter = Shadows::sm_Setting.directionalSetting.filter;
            ShaderHandle ps = hasTangent ? m_Shaders[size_t(ShaderSlot::LitPS) + shadowFilter] : 
                m_Shaders[size_t(ShaderSlot::LitPSNoTangent) + shadowFilter];
            auto pipelineDesc = GraphicsPipelineDesc()
                .SetInputLayout(layout)
                .SetVertexShader(hasTangent ? litVS : litVSNoTangent)
                .SetPixelShader(ps)
                .SetRenderState(RenderState{ blendState, depthState, rasterState })
                .AddBindingLayout(m_BindingLayout, 0)
                .AddBindingLayout(RenderResource::GetInstance().GetTextureBindlessLayout(), 1);

            return device->CreateGraphicsPipeline(pipelineDesc, framebuffer);
        }

        void CreateShader(GraphicsRenderer& renderer)
        {
            // 全部经 ShaderCache 去重：不透明与透明两个 LitPass 实例共享同一批已编译 shader
            ShaderCompileDesc litVSDesc{};
            litVSDesc.SetType(ShaderType::Vertex)
                .SetMode(ShaderMode::SM_6_6)
                .SetFilename("/EngineShaders/ForwardShader/LitPass.hlsl")
                .SetEnterPoint("LitPassVS");

            ShaderCompileDesc litPSDesc{};
            litPSDesc.SetType(ShaderType::Pixel)
                .SetMode(ShaderMode::SM_6_6)
                .SetFilename("/EngineShaders/ForwardShader/LitPass.hlsl")
                .SetEnterPoint("LitPassPS");

            // 无切线变体
            m_Shaders[ShaderSlot::LitVSNoTangent] = renderer.GetShaderCache().GetOrThrow(litVSDesc);
            m_Shaders[ShaderSlot::LitPSNoTangent] = renderer.GetShaderCache().GetOrThrow(litPSDesc);
            m_Shaders[ShaderSlot::LitPSNoTangentPCF3] = renderer.GetShaderCache().GetOrThrow(
                ShaderCompileDesc{litPSDesc}.AddDefine("DIRECTIONAL_PCF3", "1"));
            m_Shaders[ShaderSlot::LitPSNoTangentPCF5] = renderer.GetShaderCache().GetOrThrow(
                ShaderCompileDesc{litPSDesc}.AddDefine("DIRECTIONAL_PCF5", "1"));
            m_Shaders[ShaderSlot::LitPSNoTangentPCF7] = renderer.GetShaderCache().GetOrThrow(
                ShaderCompileDesc{litPSDesc}.AddDefine("DIRECTIONAL_PCF7", "1"));

            // 带切线变体：USE_TANGENT 必须加在 PCF 变体之前
            m_Shaders[ShaderSlot::LitVS] = renderer.GetShaderCache().GetOrThrow(
                ShaderCompileDesc{litVSDesc}.AddDefine("USE_TANGENT", "1"));
            m_Shaders[ShaderSlot::LitPS] = renderer.GetShaderCache().GetOrThrow(
                ShaderCompileDesc{litPSDesc}.AddDefine("USE_TANGENT", "1"));
            m_Shaders[ShaderSlot::LitPSPCF3] = renderer.GetShaderCache().GetOrThrow(
                ShaderCompileDesc{litPSDesc}.AddDefine("USE_TANGENT", "1").AddDefine("DIRECTIONAL_PCF3", "1"));
            m_Shaders[ShaderSlot::LitPSPCF5] = renderer.GetShaderCache().GetOrThrow(
                ShaderCompileDesc{litPSDesc}.AddDefine("USE_TANGENT", "1").AddDefine("DIRECTIONAL_PCF5", "1"));
            m_Shaders[ShaderSlot::LitPSPCF7] = renderer.GetShaderCache().GetOrThrow(
                ShaderCompileDesc{litPSDesc}.AddDefine("USE_TANGENT", "1").AddDefine("DIRECTIONAL_PCF7", "1"));
        }

        void CreateBindingSet(
            IDevice* device,
            ITexture* ssao,
            ITexture* directionalShadowMap,
            ITexture* otherShadowMap,
            IBuffer* shadowConstantsBuffer,
            IBuffer* directionalShadowMatricesBuffer,
            IBuffer* otherLightShadowDataBuffer,
            IBuffer* lightDataBuffer,
            IBuffer* dirLightDataBuffer,
            IBuffer* otherLightDataBuffer,
            IBuffer* tileInfoBuffer)
        {
            auto& renderRes = RenderResource::GetInstance();
            auto bindingSetDesc = BindingSetDesc{}
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, m_CacheMeshBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(1, m_CacheMaterialBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(2, m_CacheTileInfoBuffer))
                .AddItem(BindingSetItem::Texture_SRV(3, ssao))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_PassCB))
                .AddItem(BindingSetItem::PushConstants(1, sizeof(PushConstants)))
                .AddItem(BindingSetItem::ConstantBuffer(2, lightDataBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(4, dirLightDataBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(5, otherLightDataBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(2, tileInfoBuffer))
                .AddItem(BindingSetItem::ConstantBuffer(3, shadowConstantsBuffer))
                .AddItem(BindingSetItem::Texture_SRV(6, directionalShadowMap))
                .AddItem(BindingSetItem::Texture_SRV(7, otherShadowMap))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(8, directionalShadowMatricesBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(9, otherLightShadowDataBuffer))
                .AddItem(BindingSetItem::Sampler(uint32_t(SamplerSlot::Shadow), renderRes.GetCommonSampler(SamplerSlot::Shadow)))
                .AddItem(BindingSetItem::Sampler(uint32_t(SamplerSlot::AnisoWrap), renderRes.GetCommonSampler(SamplerSlot::AnisoWrap)));
            m_BindingSet = device->CreateBindingSet(bindingSetDesc, m_BindingLayout);
        }

    private:
        const ISceneGeometryProvider& m_Geometry;
        const SSAOPass& m_SSAO;
        const ShadowsPass& m_Shadows;
        const LightingPass& m_Lighting;

        struct PushConstants
        {
            uint32_t objectIndex;
            uint32_t materialIndex;
            uint32_t tileSize;
        };

        BufferHandle m_PassCB{};
        IBuffer* m_CacheMeshBuffer = nullptr;
        IBuffer* m_CacheMaterialBuffer = nullptr;
        IBuffer* m_CacheTileInfoBuffer = nullptr;
        IBuffer* m_CacheLightDataBuffer = nullptr;
        IBuffer* m_CacheDirLightDataBuffer = nullptr;
        IBuffer* m_CacheOtherLightDataBuffer = nullptr;
        ITexture* m_CacheSSAO = nullptr;
        ITexture* m_CacheDirectionalShadowMap = nullptr;
        ITexture* m_CacheOtherShadowMap = nullptr;
        IBuffer* m_CacheShadowConstantsBuffer = nullptr;
        IBuffer* m_CacheDirectionalShadowMatricesBuffer = nullptr;
        IBuffer* m_CacheOtherLightShadowDataBuffer = nullptr;
        
        BindingLayoutHandle m_BindingLayout{};
        BindingSetHandle m_BindingSet{};
        struct BindingCacheEntry
        {
            IBuffer* mesh = nullptr;
            IBuffer* material = nullptr;
            ITexture* ssao = nullptr;
            ITexture* directionalShadow = nullptr;
            ITexture* otherShadow = nullptr;
            IBuffer* shadowConstants = nullptr;
            IBuffer* directionalMatrices = nullptr;
            IBuffer* otherShadowData = nullptr;
            IBuffer* lightData = nullptr;
            IBuffer* directionalLights = nullptr;
            IBuffer* otherLights = nullptr;
            IBuffer* tileInfo = nullptr;
            BindingSetHandle bindingSet{};
        };
        std::vector<BindingCacheEntry> m_BindingSetCache{};

        // 本 pass 声明的资源句柄（Setup 赋值）
        RGTextureHandle m_ColorHandle{};
        RGTextureHandle m_DepthHandle{};
        RGTextureHandle m_SSAOHandle{};
        RGTextureHandle m_DirShadowHandle{};
        RGTextureHandle m_OtherShadowHandle{};
        RGBufferHandle m_ShadowConstantsBuffer{};
        RGBufferHandle m_DirectionalShadowMatricesBuffer{};
        RGBufferHandle m_OtherLightShadowDataBuffer{};
        RGBufferHandle m_LightDataBuffer{};
        RGBufferHandle m_DirLightDataBuffer{};
        RGBufferHandle m_OtherLightDataBuffer{};
        RGBufferHandle m_TileInfoBuffer{};
        
        std::vector<GraphicsPipelineHandle> m_Pipelines{};

        std::array<ShaderHandle, ShaderSlot::Count> m_Shaders{};

        bool m_IsTransparentPass = false;
    };

} // namespace DSM


#endif
