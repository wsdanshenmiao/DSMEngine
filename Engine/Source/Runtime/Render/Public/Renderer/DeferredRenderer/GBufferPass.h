#pragma once
#ifndef __GBUFFER_PASS_H__
#define __GBUFFER_PASS_H__

#include "Renderer/CommonPass/RenderResource.h"
#include "Model.h"
#include "Mesh.h"
#include "Shader/ShaderCache.h"
#include "Renderer/CommonPass/TaaPass.h"
#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "Renderer/RenderPassInterfaces.h"

#include <algorithm>

namespace DSM {
class GBufferPass final : public ISceneGeometryProvider
{
public:
    GBufferPass(GraphicsRenderer& renderer)
    {
        IDevice* device = renderer.GetDevice();

        m_PassCB = device->CreateBuffer(
            BufferDesc()
                .SetByteSize(sizeof(ShaderResource::PassConstants))
                .SetIsConstantBuffer(true)
                .SetIsVolatile(true)
                .SetDebugName("GBufferPassConstants"));

        auto createShader = [&](ShaderType type, const auto& entryPoint, bool useTangent) {
            ShaderCompileDesc compileDesc =
                ShaderCompileDesc()
                    .SetType(type)
                    .SetMode(ShaderMode::SM_6_6)
                    .SetFilename("/EngineShaders/DeferredShader/GBufferPass.hlsl")
                    .SetEnterPoint(entryPoint);
            if (useTangent) {
                compileDesc.AddDefine("USE_TANGENT", "1");
            }
            return renderer.GetShaderCache().GetOrThrow(compileDesc);
        };

        m_VertexShaders[0] = createShader(ShaderType::Vertex, "GBufferPassVS", false);
        m_VertexShaders[1] = createShader(ShaderType::Vertex, "GBufferPassVS", true);
        m_PixelShaders[0] = createShader(ShaderType::Pixel, "GBufferPassPS", false);
        m_PixelShaders[1] = createShader(ShaderType::Pixel, "GBufferPassPS", true);

        // 绑定布局必须覆盖 Shader 使用的全部资源，包括纹理采样 Sampler。
        m_BindingLayout = device->CreateBindingLayout(
            BindingLayoutDesc()
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(1))
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::PushConstants(1, sizeof(PushConstants)))
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::AnisoWrap))));

        const Viewport& viewport = renderer.GetCamera().GetViewPort();
        OnResize(renderer, viewport.Width(), viewport.Height());
    }

    void Setup(RenderGraphBuilder& builder)
    {
        // GBuffer 同时生产颜色附件和供光照阶段消费的 Depth/Normal。
        const auto& frame = builder.GetFrame();
        const uint32_t width = std::max(frame.renderWidth, 1u);
        const uint32_t height = std::max(frame.renderHeight, 1u);

        m_AlbedoHandle = builder.CreateTexture(
            {TextureDesc()
                 .SetWidth(width)
                 .SetHeight(height)
                 .SetFormat(Format::R11G11B10_FLOAT)
                 .SetInitialState(ResourceStates::RenderTarget)
                 .SetIsRenderTarget(true)
                 .SetClearValue({})
                 .SetDebugName("FrameGraph.AlbedoMetallic"),
             "GBuffer.AlbedoMetallic",
             RGResourceKind::Transient,
             ResourceStates::RenderTarget,
             ResourceStates::Unknown});

        m_NormalHandle = builder.CreateTexture(
            {TextureDesc()
                 .SetWidth(width)
                 .SetHeight(height)
                 .SetFormat(Format::RG16_SNORM)
                 .SetInitialState(ResourceStates::RenderTarget)
                 .SetIsRenderTarget(true)
                 .SetClearValue({})
                 .SetDebugName("FrameGraph.Normal"),
             "GBuffer.Normal",
             RGResourceKind::Transient,
             ResourceStates::RenderTarget,
             ResourceStates::Unknown});

        m_MaterialHandle = builder.CreateTexture(
            {TextureDesc()
                 .SetWidth(width)
                 .SetHeight(height)
                 .SetFormat(Format::RGBA8_UNORM)
                 .SetInitialState(ResourceStates::RenderTarget)
                 .SetIsRenderTarget(true)
                 .SetClearValue({})
                 .SetDebugName("FrameGraph.MaterialAttributes"),
             "GBuffer.MaterialAttributes",
             RGResourceKind::Transient,
             ResourceStates::RenderTarget,
             ResourceStates::Unknown});

        m_DepthHandle = builder.CreateTexture(
            {TextureDesc()
                 .SetWidth(width)
                 .SetHeight(height)
                 .SetFormat(Format::D32)
                 .SetInitialState(ResourceStates::DepthWrite)
                 .SetIsRenderTarget(true)
                 .SetClearValue(Color{1.0f, 0.0f, 0.0f, 0.0f})
                 .SetDebugName("FrameGraph.Depth"),
             "GBuffer.Depth",
             RGResourceKind::Transient,
             ResourceStates::DepthWrite,
             ResourceStates::Unknown});

        RGRenderTargetInfo targets{};
        targets.AddColor(RGRenderTargetBinding{}.SetTexture(m_AlbedoHandle));
        targets.AddColor(RGRenderTargetBinding{}.SetTexture(m_NormalHandle));
        targets.AddColor(RGRenderTargetBinding{}.SetTexture(m_MaterialHandle));
        targets.SetDepth(m_DepthHandle);
        builder.SetRenderTargets(targets);
    }

    RGTextureHandle GetDepthHandle() const noexcept override { return m_DepthHandle; }
    RGTextureHandle GetNormalHandle() const noexcept override { return m_NormalHandle; }
    RGTextureHandle GetAlbedoMetallicHandle() const noexcept { return m_AlbedoHandle; }
    RGTextureHandle GetMaterialAttributesHandle() const noexcept { return m_MaterialHandle; }

    void ExecutePass(RenderGraphContext& ctx)
    {

        auto& renderer = ctx.GetRenderer();
        auto& cmdList = ctx.GetCommandList();
        auto device = renderer.GetDevice();
        auto& renderRes = RenderResource::GetInstance();

        m_Framebuffer = ctx.GetFramebuffer();
        auto fb = m_Framebuffer;
        if (fb == nullptr)
            return;
        const auto& fbDesc = fb->GetDesc();
        float width = renderer.GetCamera().GetViewPort().Width();
        float height = renderer.GetCamera().GetViewPort().Height();

        if (auto meshBuffer = renderRes.GetMeshBuffer();
            m_BindingSet == nullptr || m_CacheMeshBuffer != meshBuffer) {
            m_CacheMeshBuffer = meshBuffer;
            m_BindingSet = device->CreateBindingSet(
                BindingSetDesc()
                    .AddItem(BindingSetItem::StructuredBuffer_SRV(0, meshBuffer))
                    .AddItem(BindingSetItem::StructuredBuffer_SRV(1, renderRes.GetMaterialBuffer()))
                    .AddItem(BindingSetItem::ConstantBuffer(0, m_PassCB))
                    .AddItem(BindingSetItem::PushConstants(1, sizeof(PushConstants)))
                    .AddItem(
                        BindingSetItem::Sampler(
                            uint32_t(SamplerSlot::AnisoWrap),
                            renderRes.GetCommonSampler(SamplerSlot::AnisoWrap))),
                m_BindingLayout);
        }

        float depthClear = float(!renderer.GetCamera().IsReversedZ());
        cmdList.ClearDepthStencilTexture(
            fbDesc.depthAttachment.texture,
            AllSubresources,
            true,
            depthClear,
            false,
            0);
        for (size_t i = 0; i < fbDesc.colorAttachments.size(); ++i) {
            cmdList.ClearTextureFloat(fbDesc.colorAttachments[i].texture, AllSubresources, {});
        }

        auto proj = TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex());

        ShaderResource::PassConstants passCB{};
        passCB.view = Math::Matrix4::Transpose(renderer.GetCamera().GetViewMatrix());
        passCB.viewInv = Math::Matrix4::Inverse(passCB.view);
        passCB.proj = Math::Matrix4::Transpose(proj);
        passCB.projInv = Math::Matrix4::Inverse(passCB.proj);
        passCB.cameraPos = renderer.GetCamera().GetPosition();
        passCB.deltaTime = ctx.GetFrame().deltaTime;
        passCB.renderTargetSize = Math::Vector4{width, height, 1.0f / width, 1.0f / height};
        passCB.nearFarZ = Math::Vector4{
            renderer.GetCamera().GetNearZ(),
            renderer.GetCamera().GetFarZ(),
            1.0f / renderer.GetCamera().GetNearZ(),
            1.0f / renderer.GetCamera().GetFarZ()};
        cmdList.WriteBuffer(m_PassCB, &passCB, sizeof(passCB));

        for (const auto& object : renderRes.GetObjectInFrustum()) {
            const auto* renderObject = renderRes.FindRenderObject(object);
            if (renderObject == nullptr || renderObject->mesh == nullptr)
                continue;
            const auto mesh = renderObject->mesh;

            PushConstants pushConstants{};
            pushConstants.objectIndex = (int)renderRes.GetObjectIndex().at(object);
            const auto& materialIndex = renderRes.GetObjectMaterialIndex().at(object);

            for (size_t subMeshIndex = 0; subMeshIndex < mesh->GetSubMeshCount(); ++subMeshIndex) {
                const auto material = subMeshIndex < renderObject->subMeshMaterials.size()
                                          ? renderObject->subMeshMaterials[subMeshIndex]
                                          : nullptr;
                if (material == nullptr)
                    continue;
                if (material->IsTransparent())
                    continue;

                auto pipeline = GetPipelineState(renderer, *mesh, *material);
                if (pipeline == nullptr)
                    continue;

                GraphicsState state = GraphicsState{}
                                          .SetPipeline(pipeline)
                                          .SetFramebuffer(fb)
                                          .AddBindingSet(m_BindingSet, 0)
                                          .AddBindingSet(renderRes.GetTextureBindlessTable(), 1)
                                          .SetViewport(
                                              ViewportState{}.AddViewportAndScissorRect(
                                                  renderer.GetCamera().GetViewPort()));

                state.vertexBuffers.resize(0);
                state.SetIndexBuffer(mesh->GetIndexBufferBinding(subMeshIndex));
                if (auto slot = Mesh::VertexAttributeSlot::Position; mesh->HasVertexAttribute(slot))
                    state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));
                if (auto slot = Mesh::VertexAttributeSlot::UV; mesh->HasVertexAttribute(slot))
                    state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));
                if (auto slot = Mesh::VertexAttributeSlot::Normal; mesh->HasVertexAttribute(slot))
                    state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));
                if (auto slot = Mesh::VertexAttributeSlot::Tangent; mesh->HasVertexAttribute(slot))
                    state.AddVertexBuffer(mesh->GetVertexBufferBinding(slot));

                cmdList.SetGraphicsState(state);
                pushConstants.materialIndex = materialIndex[subMeshIndex];
                cmdList.SetPushConstants(&pushConstants, sizeof(pushConstants));

                cmdList.DrawIndexed(
                    DrawArguments{}
                        .SetStartIndexLocation(mesh->GetIndexOffset(subMeshIndex))
                        .SetStartVertexLocation(mesh->GetVertexOffset(subMeshIndex))
                        .SetVertexCount(mesh->GetIndexCount(subMeshIndex)));
            }
        }

        // GBuffer 各 RT 的退出状态由 graph 按下一个访问者（DeferredLightingPass 读 SRV）
        // 自动推导，原先这里手写的 RT -> ShaderResource 已删除。
    }

    void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
    {
        m_Framebuffer = nullptr;
        m_Pipelines.clear();
    }

private:
    struct PushConstants
    {
        int objectIndex;
        int materialIndex;
    };

    size_t GetPSOIndex(Mesh& mesh, bool reverseZ, bool bothSide) const
    {
        size_t index = 0;
        if (mesh.HasVertexAttribute(Mesh::VertexAttributeSlot::Tangent))
            index |= 1 << 0;
        if (reverseZ)
            index |= 1 << 1;
        if (bothSide)
            index |= 1 << 2;
        return index;
    }

    GraphicsPipelineHandle
        GetPipelineState(GraphicsRenderer& renderer, Mesh& mesh, Material& material)
    {
        auto psoIndex =
            GetPSOIndex(mesh, renderer.GetCamera().IsReversedZ(), material.IsBothSide());
        if (psoIndex >= m_Pipelines.size() || m_Pipelines[psoIndex] == nullptr) {
            m_Pipelines.resize(std::max(m_Pipelines.size() * 2, psoIndex + 1));
            m_Pipelines[psoIndex] = CreatePipelineState(renderer, mesh, material);
        }
        return m_Pipelines[psoIndex];
    }

    GraphicsPipelineHandle
        CreatePipelineState(GraphicsRenderer& renderer, Mesh& mesh, Material& material)
    {
        auto device = renderer.GetDevice();
        bool hasTangent = mesh.HasVertexAttribute(Mesh::VertexAttributeSlot::Tangent);
        auto reverseZ = renderer.GetCamera().IsReversedZ();

        std::vector<VertexAttributeDesc> attributes{};
        if (auto slot = Mesh::VertexAttributeSlot::Position; mesh.HasVertexAttribute(slot))
            attributes.push_back(mesh.GetVertexAttribute(slot));
        if (auto slot = Mesh::VertexAttributeSlot::UV; mesh.HasVertexAttribute(slot))
            attributes.push_back(mesh.GetVertexAttribute(slot));
        if (auto slot = Mesh::VertexAttributeSlot::Normal; mesh.HasVertexAttribute(slot))
            attributes.push_back(mesh.GetVertexAttribute(slot));
        if (hasTangent)
            attributes.push_back(mesh.GetVertexAttribute(Mesh::VertexAttributeSlot::Tangent));

        auto vs = m_VertexShaders[hasTangent ? 1 : 0];
        auto ps = m_PixelShaders[hasTangent ? 1 : 0];
        auto inputLayout = device->CreateInputLayout(attributes, vs);

        RasterState rasterState{};
        if (material.IsBothSide()) {
            rasterState.SetCullMode(RasterCullMode::None);
        }

        auto pipelineDesc = GraphicsPipelineDesc()
                                .SetInputLayout(inputLayout)
                                .SetVertexShader(vs)
                                .SetPixelShader(ps)
                                .SetRenderState(
                                    RenderState{}
                                        .SetDepthStencilState(
                                            DepthStencilState{}
                                                .SetDepthWriteEnable(true)
                                                .SetDepthTestEnable(true)
                                                .SetDepthFunc(
                                                    reverseZ ? ComparisonFunc::GreaterOrEqual
                                                             : ComparisonFunc::LessOrEqual))
                                        .SetRasterState(rasterState))
                                .AddBindingLayout(m_BindingLayout, 0)
                                .AddBindingLayout(
                                    RenderResource::GetInstance().GetTextureBindlessLayout(),
                                    1);

        return device->CreateGraphicsPipeline(pipelineDesc, m_Framebuffer);
    }

private:
    // 本 pass 声明的资源句柄（Setup 赋值）
    RGTextureHandle m_AlbedoHandle{};
    RGTextureHandle m_NormalHandle{};
    RGTextureHandle m_MaterialHandle{};
    RGTextureHandle m_DepthHandle{};

    BufferHandle m_PassCB{};
    IBuffer* m_CacheMeshBuffer = nullptr;

    FramebufferHandle m_Framebuffer{};
    BindingLayoutHandle m_BindingLayout{};
    BindingSetHandle m_BindingSet{};
    std::vector<GraphicsPipelineHandle> m_Pipelines{};

    std::array<ShaderHandle, 2> m_VertexShaders{};
    std::array<ShaderHandle, 2> m_PixelShaders{};
};
} // namespace DSM

#endif // __GBUFFER_PASS_H__
