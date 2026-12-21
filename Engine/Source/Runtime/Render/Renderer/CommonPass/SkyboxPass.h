#pragma once
#ifndef __SKYBOXPASS_H__
#define __SKYBOXPASS_H__

#include "Runtime/Assets/TextureManager.h"
#include "Runtime/RenderCore/Shader/ShaderCache.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphContext.h"
#include "Runtime/Render/Renderer/RenderPassInterfaces.h"
#include "TaaPass.h"

namespace DSM {
    class SkyboxPass {
    public:
        explicit SkyboxPass(GraphicsRenderer& renderer, const ISceneGeometryProvider& geometry)
            : m_Geometry(geometry)
        {
            auto device = renderer.GetDevice();

            m_SkyboxCB = device->CreateBuffer(BufferDesc()
                .SetByteSize(sizeof(ShaderResource::SkyboxConstants))
                .SetIsConstantBuffer(true)
                .SetIsVolatile(true)
                .SetDebugName("SkyboxCB"));

            // 加载环境贴图
            std::array<TextureHandle, 6> skyboxTextures{};
            for(int i = 0 ; i < 6; ++i){
                skyboxTextures[i] = TextureManager::LoadTextureFromFile(
                    "/Engine/Textures/DefaultSkybox/daylight" + std::to_string(i) + ".png");
            }
            
            TextureDesc skyboxTexDesc = skyboxTextures.front()->GetDesc();
            skyboxTexDesc.SetArraySize(6)
                .SetDimension(TextureDimension::TextureCube)
                // 源 png 会生成完整 mip 链，但这里只拷贝 mip0 到 6 个 array slice。
                // 若沿用源的 mipLevels，cubemap 的高 mip 全是未初始化内容，
                // 用各向异性采样时会采到垃圾数据，天空盒出现错色/黑块。
                .SetMipLevels(1);
            m_SkyboxTexture = device->CreateTexture(skyboxTexDesc);

            // 拷贝到 CubeMap
            auto cmdList = device->CreateCommandList(CommandListParameters().SetDebugName("Init SkyBox"));
            cmdList->Open();
            for(int i = 0; i < 6; ++i){
                cmdList->CopyTexture(m_SkyboxTexture, TextureSlice().SetArraySlice(i), skyboxTextures[i], {});
            }
            cmdList->Close();
            device->ExecuteCommandList(cmdList);

            // 绑定布局长期稳定；实际 BindingSet 在 Execute 中按图解析后的纹理创建。
            m_BindingLayout = device->CreateBindingLayout(BindingLayoutDesc()
                .AddItem(BindingLayoutItem().VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem().Texture_SRV(0))
                .AddItem(BindingLayoutItem().Sampler(uint32_t(SamplerSlot::AnisoWrap))));

            // 编译 Shader
            m_VertexShader = renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                .SetType(ShaderType::Vertex)
                .SetMode(ShaderMode::SM_6_6)
                .SetEnterPoint("SkyboxVS")
                .SetFilename("/EngineShaders/Common/Passes/SkyboxPass.hlsl"));
            m_PixelShader = renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                .SetType(ShaderType::Pixel)
                .SetMode(ShaderMode::SM_6_6)
                .SetEnterPoint("SkyboxPS")
                .SetFilename("/EngineShaders/Common/Passes/SkyboxPass.hlsl"));
            m_ReversedZ = renderer.GetCamera().IsReversedZ();
        }

        void Setup(RenderGraphBuilder& builder)
        {
            m_ColorHandle = builder.GetSceneOutput();
            m_DepthHandle = m_Geometry.GetDepthHandle();
            m_SkyboxGraphTexture = builder.ImportTexture(
                m_SkyboxTexture,
                "Skybox.Cube",
                ResourceStates::Common,
                ResourceStates::Common);
            RGRenderTargetInfo targets{};
            targets.AddColor(RGRenderTargetBinding{}
                .SetTexture(m_ColorHandle)
                .SetLoad(true));
            targets.SetDepth(m_DepthHandle, AllSubresources, true);
            builder.SetRenderTargets(targets);
            builder.Read(m_SkyboxGraphTexture, ResourceStates::Common);
        }

        void ExecutePass(RenderGraphContext& ctx)
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto fb = ctx.GetFramebuffer();
            auto skyboxTexture = ctx.GetTexture(m_SkyboxGraphTexture);
            if (fb == nullptr || skyboxTexture == nullptr) {
                return;
            }
            auto device = renderer.GetDevice();
            EnsureBindingSet(device, skyboxTexture);
            EnsurePipeline(device, fb);

            ShaderResource::SkyboxConstants skyboxConstants{};
            skyboxConstants.isReversedZ = renderer.GetCamera().IsReversedZ();
            skyboxConstants.cameraPos = float4(renderer.GetCamera().GetPosition(), 1.0f);
            const auto jitteredProj = TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex());
            skyboxConstants.invViewProj = Math::Matrix4::InverseTranspose(
                renderer.GetCamera().GetViewMatrix() * jitteredProj);
            cmdList.WriteBuffer(m_SkyboxCB, &skyboxConstants, sizeof(ShaderResource::SkyboxConstants));

            GraphicsState graphicsState = GraphicsState()
                .SetPipeline(m_Pipeline)
                .SetFramebuffer(fb)
                .SetViewport(ViewportState().AddViewportAndScissorRect(renderer.GetCamera().GetViewPort()))
                .AddBindingSet(m_BindingSet, 0);
            cmdList.SetGraphicsState(graphicsState);

            cmdList.Draw(DrawArguments().SetVertexCount(3));
        }
        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
        {
            m_ReversedZ = renderer.GetCamera().IsReversedZ();
            m_Pipeline = nullptr;
        }

    private:
        void EnsureBindingSet(IDevice* device, ITexture* skyboxTexture)
        {
            if (m_BindingSet != nullptr && m_CachedSkyboxTexture == skyboxTexture) {
                return;
            }
            auto& renderRes = RenderResource::GetInstance();
            m_BindingSet = device->CreateBindingSet(BindingSetDesc()
                .AddItem(BindingSetItem().ConstantBuffer(0, m_SkyboxCB))
                .AddItem(BindingSetItem().Texture_SRV(0, skyboxTexture))
                .AddItem(BindingSetItem().Sampler(
                    uint32_t(SamplerSlot::AnisoWrap),
                    renderRes.GetCommonSampler(SamplerSlot::AnisoWrap))),
                m_BindingLayout);
            m_CachedSkyboxTexture = skyboxTexture;
        }

        void EnsurePipeline(IDevice* device, IFramebuffer* framebuffer)
        {
            if (m_Pipeline != nullptr) {
                return;
            }
            const auto cmpFunc = m_ReversedZ
                ? ComparisonFunc::GreaterOrEqual
                : ComparisonFunc::LessOrEqual;
            m_Pipeline = device->CreateGraphicsPipeline(GraphicsPipelineDesc()
                .AddBindingLayout(m_BindingLayout, 0)
                .SetRenderState(RenderState()
                    .SetDepthStencilState(DepthStencilState()
                        .SetDepthWriteEnable(false)
                        .SetDepthFunc(cmpFunc)))
                .SetVertexShader(m_VertexShader)
                .SetPixelShader(m_PixelShader),
                framebuffer);
        }

        const ISceneGeometryProvider& m_Geometry;
        TextureHandle m_SkyboxTexture;
        BufferHandle m_SkyboxCB;
        BindingLayoutHandle m_BindingLayout;
        ShaderHandle m_VertexShader;
        ShaderHandle m_PixelShader;
        GraphicsPipelineHandle m_Pipeline;

        BindingSetHandle m_BindingSet;
        ITexture* m_CachedSkyboxTexture = nullptr;

        RGTextureHandle m_ColorHandle{};
        RGTextureHandle m_DepthHandle{};
        RGTextureHandle m_SkyboxGraphTexture{};
        bool m_ReversedZ = false;
    };
} // namespace DSM


#endif // !__SKYBOXPASS_H__
