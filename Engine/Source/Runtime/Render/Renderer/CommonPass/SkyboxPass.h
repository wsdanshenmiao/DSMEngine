#pragma once
#ifndef __SKYBOXPASS_H__
#define __SKYBOXPASS_H__

#include "Runtime/Render/TextureManager.h"
#include "Runtime/Render/Shader/ShaderCache.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"
#include "TaaPass.h"

namespace DSM {
    class SkyboxPass : public IRenderPass {
    public:
        SkyboxPass(GraphicsRenderer& renderer)
        {
            auto& renderRes = RenderResource::GetInstance();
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

            // 创建绑定集
            auto bindingLayout = device->CreateBindingLayout(BindingLayoutDesc()
                .AddItem(BindingLayoutItem().VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem().Texture_SRV(0))
                .AddItem(BindingLayoutItem().Sampler(uint32_t(SamplerSlot::AnisoWrap))));
            m_BindingSet = device->CreateBindingSet(BindingSetDesc()
                .AddItem(BindingSetItem().ConstantBuffer(0, m_SkyboxCB))
                .AddItem(BindingSetItem().Texture_SRV(0, m_SkyboxTexture))
                .AddItem(BindingSetItem().Sampler(uint32_t(SamplerSlot::AnisoWrap), renderRes.GetCommonSampler(SamplerSlot::AnisoWrap))), 
                bindingLayout);

            // 编译 Shader
            auto vs = renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                .SetType(ShaderType::Vertex)
                .SetMode(ShaderMode::SM_6_6)
                .SetEnterPoint("SkyboxVS")
                .SetFilename("/EngineShaders/Common/Passes/SkyboxPass.hlsl"));
            auto ps = renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                .SetType(ShaderType::Pixel)
                .SetMode(ShaderMode::SM_6_6)
                .SetEnterPoint("SkyboxPS")
                .SetFilename("/EngineShaders/Common/Passes/SkyboxPass.hlsl"));

            auto cmpFunc = renderer.GetCamera().IsReversedZ() ? 
                ComparisonFunc::GreaterOrEqual : ComparisonFunc::LessOrEqual;
            auto pipelineDesc = GraphicsPipelineDesc()
                .AddBindingLayout(bindingLayout, 0)
                .SetRenderState(RenderState()
                    .SetDepthStencilState(DepthStencilState()
                        .SetDepthWriteEnable(false)
                        .SetDepthFunc(cmpFunc)))
                .SetVertexShader(vs)
                .SetPixelShader(ps);
            m_Pipeline = device->CreateGraphicsPipeline(pipelineDesc, renderRes.GetFramebuffer());
        }

        uint64_t Render(DSM::GraphicsRenderer& renderer, float deltaTime) override
        {
            // 已迁移到 RenderGraph：graph 只走 Setup/ExecutePass，此路径不应被调用。
            DSM_CORE_ASSERT(false, "SkyboxPass::Render 是旧路径，迁移后不应被调用");
            return 0;
        }

        void Setup(RenderGraphBuilder& builder) override
        {
            m_ColorHandle = builder.FindTexture("Color");
            m_DepthHandle = builder.FindTexture("Depth");
            builder.Write(m_ColorHandle, ResourceStates::RenderTarget);
            builder.Write(m_DepthHandle, ResourceStates::DepthWrite);
        }

        void ExecutePass(RenderGraphContext& ctx) override
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();

            ShaderResource::SkyboxConstants skyboxConstants{};
            skyboxConstants.isReversedZ = renderer.GetCamera().IsReversedZ();
            skyboxConstants.cameraPos = float4(renderer.GetCamera().GetPosition(), 1.0f);
            const auto jitteredProj = TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex());
            skyboxConstants.invViewProj = Math::Matrix4::InverseTranspose(
                renderer.GetCamera().GetViewMatrix() * jitteredProj);
            cmdList.WriteBuffer(m_SkyboxCB, &skyboxConstants, sizeof(ShaderResource::SkyboxConstants));

            GraphicsState graphicsState = GraphicsState()
                .SetPipeline(m_Pipeline)
                .SetFramebuffer(RenderResource::GetInstance().GetFramebuffer())
                .SetViewport(ViewportState().AddViewportAndScissorRect(renderer.GetCamera().GetViewPort()))
                .AddBindingSet(m_BindingSet, 0);
            cmdList.SetGraphicsState(graphicsState);

            cmdList.Draw(DrawArguments().SetVertexCount(3));
        }
        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override {}

    private:
        TextureHandle m_SkyboxTexture;
        BufferHandle m_SkyboxCB;
        GraphicsPipelineHandle m_Pipeline;

        BindingSetHandle m_BindingSet;

        RGTextureHandle m_ColorHandle{};
        RGTextureHandle m_DepthHandle{};
    };
} // namespace DSM


#endif // !__SKYBOXPASS_H__
