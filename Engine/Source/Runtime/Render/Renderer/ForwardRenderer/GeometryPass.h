#pragma once
#ifndef __SHADING_PASS_H__
#define __SHADING_PASS_H__

#include "Runtime/Render/Model.h"
#include "Runtime/Render/Shader/ShaderCache.h"
#include "Runtime/Render/Renderer/CommonPass/RenderResource.h"
#include "Runtime/Render/Renderer/CommonPass/TaaPass.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"

namespace DSM {
    // 在该 Pass 中进行着色
    class GeometryPass : public IRenderPass {
    public:
        GeometryPass(GraphicsRenderer& renderer)
        {
            IDevice* device = renderer.GetDevice();

            // create constant buffer
            m_PassCB = device->CreateBuffer(BufferDesc()
                .SetByteSize(sizeof(Math::Matrix4) * 2)
                .SetIsConstantBuffer(true)
                .SetIsVolatile(true)
                .SetDebugName("GeometryPassConstants"));

            std::array<VertexAttributeDesc, 2> attributes = {
                VertexAttributeDesc()
                    .SetName("POSITION")
                    .SetFormat(Format::RGB32_FLOAT)
                    .SetBufferIndex(0)
                    .SetElementStride(sizeof(Math::Vector3)),
                VertexAttributeDesc()
                    .SetName("NORMAL")
                    .SetFormat(Format::RGB32_FLOAT)
                    .SetBufferIndex(1)
                    .SetElementStride(sizeof(Math::Vector3))
            };

            // 编译 Shader
            auto createShader = [&](ShaderType type, const auto& entryPoint) {
                return renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                    .SetType(type)
                    .SetMode(ShaderMode::SM_6_6)
                    .SetFilename("/EngineShaders/ForwardShader/GeometryPass.hlsl")
                    .SetEnterPoint(entryPoint));
            };

            m_VertexShader = createShader(ShaderType::Vertex, "GeometryPassVS");
            m_PixelShader = createShader(ShaderType::Pixel, "GeometryPassPS");
            m_InputLayout = device->CreateInputLayout(attributes, m_VertexShader);
            m_BindingLayout = device->CreateBindingLayout(BindingLayoutDesc()
                .AddItem(BindingLayoutItem().PushConstants(0, sizeof(int))) // obj index
                .AddItem(BindingLayoutItem().VolatileConstantBuffer(1))
                .AddItem(BindingLayoutItem().StructuredBuffer_SRV(0)));

            const Viewport& viewport = renderer.GetCamera().GetViewPort();
            OnResize(renderer, viewport.Width(), viewport.Height());
        }

        uint64_t Render(DSM::GraphicsRenderer& renderer, float deltaTime) override
        {
            // 已迁移到 RenderGraph：graph 只走 Setup/ExecutePass，此路径不应被调用。
            DSM_CORE_ASSERT(false, "GeometryPass::Render 是旧路径，迁移后不应被调用");
            return 0;
        }

        void Setup(RenderGraphBuilder& builder) override
        {
            m_NormalHandle = builder.FindTexture("Normal");
            m_DepthHandle = builder.FindTexture("Depth");
            builder.Write(m_NormalHandle, ResourceStates::RenderTarget);
            builder.Write(m_DepthHandle, ResourceStates::DepthWrite);
        }

        void ExecutePass(RenderGraphContext& ctx) override
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto device = renderer.GetDevice();

            auto& fbDesc = m_Framebuffer->GetDesc();
            float depth = float(!renderer.GetCamera().IsReversedZ());
            cmdList.ClearDepthStencilTexture(fbDesc.depthAttachment.texture, AllSubresources, true, depth, false, 0);
            cmdList.ClearTextureFloat(fbDesc.colorAttachments[0].texture, AllSubresources, {});

            auto view = renderer.GetCamera().GetViewMatrix();
            auto proj = TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex());
            std::array<Math::Matrix4, 2> viewProj = {Math::Matrix4::Transpose(view), Math::Matrix4::Transpose(proj)};
            cmdList.WriteBuffer(m_PassCB, viewProj.data(), sizeof(viewProj));

            if(auto meshBuffer = RenderResource::GetInstance().GetMeshBuffer(); 
                m_BindingSet == nullptr || m_CacheMeshBuffer != meshBuffer)
            {
                auto bindingSet = device->CreateBindingSet(BindingSetDesc()
                    .AddItem(BindingSetItem().ConstantBuffer(1, m_PassCB))
                    .AddItem(BindingSetItem().StructuredBuffer_SRV(0, meshBuffer)),
                    m_Pipeline->GetDesc().bindingLayouts[0]);
                m_BindingSet = bindingSet;
                m_CacheMeshBuffer = meshBuffer;
            }

            GraphicsState state = GraphicsState()
                .SetPipeline(m_Pipeline)
                .SetFramebuffer(m_Framebuffer)
                .AddBindingSet(m_BindingSet, 0)
                .SetViewport(ViewportState().
                    AddViewportAndScissorRect(renderer.GetCamera().GetViewPort()));
            for(const auto& obj : RenderResource::GetInstance().GetObjectInFrustum()){
                int objIndex = RenderResource::GetInstance().GetObjectIndex().at(obj);
                auto meshRenderer = obj->GetComponent<MeshRenderer>();
                if(meshRenderer == nullptr)
                    continue;
                auto mesh = meshRenderer->GetMesh();
                if(mesh == nullptr)
                    continue;

                for(size_t subMeshIndex = 0; subMeshIndex < mesh->GetSubMeshCount(); ++subMeshIndex){
                    auto matIndex = meshRenderer->GetMaterialIndex(subMeshIndex);
                    auto material = meshRenderer->GetMaterial(matIndex);
                    // 透明物体不需要渲染深度
                    if(material->IsTransparent())
                        continue;

                    state.vertexBuffers.resize(0);
                    state.SetIndexBuffer(mesh->GetIndexBufferBinding(subMeshIndex));
                    if(auto slot = Mesh::VertexAttributeSlot::Position; mesh->HasVertexAttribute(slot)){
                        state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));
                    }
                    if(auto slot = Mesh::VertexAttributeSlot::Normal; mesh->HasVertexAttribute(slot)){
                        state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot).SetSlot(1));
                    }
                    cmdList.SetGraphicsState(state);
                    cmdList.SetPushConstants(&objIndex, sizeof(int));

                    // 绘制
                    cmdList.DrawIndexed(DrawArguments{}
                        .SetStartIndexLocation(mesh->GetIndexOffset(subMeshIndex))
                        .SetStartVertexLocation(mesh->GetVertexOffset(subMeshIndex))
                        .SetVertexCount(mesh->GetIndexCount(subMeshIndex)));
                }
            }
            // 出口状态由 graph 统一归一化到声明状态（RenderTarget / DepthWrite），
            // 原先这里手写的 Normal -> ShaderResource 已删除。
        }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override
        {
            // 创建法线法线纹理等资源
            IDevice* device = renderer.GetDevice();
            auto& renderRes = RenderResource::GetInstance();
            // 与 Deferred 的 GBuffer 保持一致：octahedral 编码只需两通道 16 位精度
            renderRes.SetCommonTexture(CommonTextureSlot::Normal, device->CreateTexture(TextureDesc()
                .SetWidth(width)
                .SetHeight(height)
                .SetFormat(Format::RG16_SNORM)
                .SetIsRenderTarget(true)
                .SetClearValue({})
                .SetDebugName("NormalTexture")));
            m_Framebuffer = device->CreateFramebuffer(FramebufferDesc()
                .AddColorAttachment(renderRes.GetCommonTexture(CommonTextureSlot::Normal))
                .SetDepthAttachment(renderRes.GetCommonTexture(CommonTextureSlot::Depth)));

            m_Pipeline = device->CreateGraphicsPipeline(GraphicsPipelineDesc()
                .SetVertexShader(m_VertexShader)
                .SetPixelShader(m_PixelShader)
                .SetInputLayout(m_InputLayout)
                .SetRenderState(RenderState{})
                .AddBindingLayout(m_BindingLayout, 0),
                m_Framebuffer);
        }

    private:
        // 本 pass 声明的资源句柄（Setup 赋值）
        RGTextureHandle m_NormalHandle{};
        RGTextureHandle m_DepthHandle{};

        BufferHandle m_PassCB{};
        IBuffer* m_CacheMeshBuffer = nullptr;

        FramebufferHandle m_Framebuffer{};

        GraphicsPipelineHandle m_Pipeline{};
        
        ShaderHandle m_VertexShader{};
        ShaderHandle m_PixelShader{};

        InputLayoutHandle m_InputLayout{};
        BindingLayoutHandle m_BindingLayout{};

        BindingSetHandle m_BindingSet{};
    };
} // namespace DSM


#endif // !__SHADING_PASS_H__
