#pragma once
#ifndef __SHADING_PASS_H__
#define __SHADING_PASS_H__

#include "Runtime/Render/Model.h"
#include "Runtime/Render/Shader/ShaderCache.h"
#include "Runtime/Render/Renderer/CommonPass/RenderResource.h"
#include "Runtime/Render/Renderer/CommonPass/TaaPass.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"
#include "Runtime/Render/Renderer/RenderPassInterfaces.h"

#include <algorithm>

namespace DSM {
    // 在该 Pass 中进行着色
    class GeometryPass final : public ISceneGeometryProvider {
    public:
        GeometryPass(GraphicsRenderer& renderer)
        {
            IDevice* device = renderer.GetDevice();

            // 常量缓冲由 Pass 长期持有，帧内变化的数据通过映射/写入更新。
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
                .AddItem(BindingLayoutItem().PushConstants(0, sizeof(int))) // 物体索引
                .AddItem(BindingLayoutItem().VolatileConstantBuffer(1))
                .AddItem(BindingLayoutItem().StructuredBuffer_SRV(0)));

            const Viewport& viewport = renderer.GetCamera().GetViewPort();
            OnResize(renderer, viewport.Width(), viewport.Height());
        }

        void Setup(RenderGraphBuilder& builder)
        {
            // 几何阶段声明 Normal/Depth 生产资源；后续 Pass 通过接口取得句柄。
            const auto& frame = builder.GetFrame();
            const uint32_t width = std::max(frame.viewportWidth, 1u);
            const uint32_t height = std::max(frame.viewportHeight, 1u);

            m_NormalHandle = builder.CreateTexture({
                TextureDesc()
                    .SetWidth(width)
                    .SetHeight(height)
                    .SetFormat(Format::RG16_SNORM)
                    .SetInitialState(ResourceStates::RenderTarget)
                    .SetIsRenderTarget(true)
                    .SetClearValue({})
                    .SetDebugName("FrameGraph.Normal"),
                "Geometry.Normal",
                RGResourceKind::Transient,
                ResourceStates::RenderTarget,
                ResourceStates::Unknown });

            m_DepthHandle = builder.CreateTexture({
                TextureDesc()
                    .SetWidth(width)
                    .SetHeight(height)
                    .SetFormat(Format::D32)
                    .SetInitialState(ResourceStates::DepthWrite)
                    .SetIsRenderTarget(true)
                    .SetClearValue(Color{1.0f, 0.0f, 0.0f, 0.0f})
                    .SetDebugName("FrameGraph.Depth"),
                "Geometry.Depth",
                RGResourceKind::Transient,
                ResourceStates::DepthWrite,
                ResourceStates::Unknown });

            RGRenderTargetInfo targets{};
            targets.AddColor(RGRenderTargetBinding{}.SetTexture(m_NormalHandle));
            targets.SetDepth(m_DepthHandle);
            builder.SetRenderTargets(targets);
        }

        RGTextureHandle GetDepthHandle() const noexcept override { return m_DepthHandle; }
        RGTextureHandle GetNormalHandle() const noexcept override { return m_NormalHandle; }

        void ExecutePass(RenderGraphContext& ctx)
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto device = renderer.GetDevice();
            m_Framebuffer = ctx.GetFramebuffer();
            if (m_Framebuffer == nullptr) {
                return;
            }
            EnsurePipeline(device, m_Framebuffer);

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

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
        {
            m_Pipeline = nullptr;
        }

    private:
        void EnsurePipeline(IDevice* device, IFramebuffer* framebuffer)
        {
            if (m_Pipeline != nullptr) {
                return;
            }
            m_Pipeline = device->CreateGraphicsPipeline(GraphicsPipelineDesc()
                .SetVertexShader(m_VertexShader)
                .SetPixelShader(m_PixelShader)
                .SetInputLayout(m_InputLayout)
                .SetRenderState(RenderState{})
                .AddBindingLayout(m_BindingLayout, 0),
                framebuffer);
        }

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
