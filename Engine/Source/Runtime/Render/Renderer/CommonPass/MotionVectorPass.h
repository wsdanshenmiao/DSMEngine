#ifndef __MOTION_VECTOR_PASS_H__
#define __MOTION_VECTOR_PASS_H__

#include "RenderResource.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"
#include "TaaPass.h"

namespace DSM {
    class MotionVectorPass : public IRenderPass
    {
    public:
        MotionVectorPass(GraphicsRenderer& renderer)
        {
            auto device = renderer.GetDevice();

            m_Constants = device->CreateBuffer(BufferDesc{}
                .SetIsVolatile(true)
                .SetIsConstantBuffer(true)
                .SetByteSize(sizeof(MotionVecFullScreenConstants))
                .SetDebugName("Motion Vector Constants"));

            m_BindingLayout = device->CreateBindingLayout(BindingLayoutDesc{}
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::PushConstants(1, sizeof(MotionVecObjConstants)))
                .AddItem(BindingLayoutItem::Texture_SRV(0))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(1))
                .AddItem(BindingLayoutItem::Sampler((size_t)SamplerSlot::PointClamp)));

            auto createShader = [&](ShaderType type, const std::string& entryPoint) {
                return renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                    .SetType(type)
                    .SetMode(ShaderMode::SM_6_6)
                    .SetFilename("/EngineShaders/Common/Passes/MotionVectorPass.hlsl")
                    .SetEnterPoint(entryPoint));
            };
            m_MotionVecVS = createShader(ShaderType::Vertex, "MotionVectorFullScreenVS");
            m_MotionVecPS = createShader(ShaderType::Pixel, "MotionVectorFullScreenPS");
            m_MotionVecObjectVS = createShader(ShaderType::Vertex, "MotionVectorVS");
            m_MotionVecObjectPS = createShader(ShaderType::Pixel, "MotionVectorPS");

            auto& vertexAttr = Mesh::GetVertexAttribute(Mesh::VertexAttributeSlot::Position);
            m_InputLayout = device->CreateInputLayout({&vertexAttr, 1}, m_MotionVecObjectVS);

            const auto& viewport = renderer.GetCamera().GetViewPort();
            OnResize(renderer, viewport.Width(), viewport.Height());
        }

        uint64_t Render(GraphicsRenderer& renderer, float deltaTime) override
        {
            // 已迁移到 RenderGraph：graph 只走 Setup/ExecutePass，此路径不应被调用。
            DSM_CORE_ASSERT(false, "MotionVectorPass::Render 是旧路径，迁移后不应被调用");
            return 0;
        }

        void Setup(RenderGraphBuilder& builder) override
        {
            m_DepthHandle = builder.FindTexture("Depth");
            m_MotionVecHandle = builder.FindTexture("MotionVector");
            builder.Read(m_DepthHandle, ResourceStates::ShaderResource);
            builder.Write(m_MotionVecHandle, ResourceStates::RenderTarget);
        }

        void ExecutePass(RenderGraphContext& ctx) override
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto& renderRes = RenderResource::GetInstance();
            if (ctx.GetTexture(m_MotionVecHandle) == nullptr) {
                return;
            }

            auto device = renderer.GetDevice();
            if(m_CachedMeshBuffer != renderRes.GetMeshBuffer() ||
                m_CachedLastFrameMeshBuffer != renderRes.GetLastFrameMeshBuffer())
            {
                m_MotionVecObjectBindingSet = device->CreateBindingSet(BindingSetDesc()
                    .AddItem(BindingSetItem::ConstantBuffer(0, m_Constants))
                    .AddItem(BindingSetItem::PushConstants(1, sizeof(MotionVecObjConstants)))
                    .AddItem(BindingSetItem::StructuredBuffer_SRV(0, renderRes.GetMeshBuffer()))
                    .AddItem(BindingSetItem::StructuredBuffer_SRV(1, renderRes.GetLastFrameMeshBuffer()))
                    , m_BindingLayout);
                m_CachedMeshBuffer = renderRes.GetMeshBuffer();
                m_CachedLastFrameMeshBuffer = renderRes.GetLastFrameMeshBuffer();
            }

            auto viewport = renderer.GetCamera().GetViewPort();
            auto view = renderer.GetCamera().GetViewMatrix();
            // 光栅化、深度重建和速度使用同一抖动矩阵；resolve 再消除 jitter 差。
            auto proj = TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex());

            MotionVecFullScreenConstants constants{};
            constants.prevMatrix = m_PreViewProjMatrix;
            m_PreViewProjMatrix = Math::Matrix4::Transpose(view * proj);
            constants.currMatrix = Math::Matrix4::Inverse(m_PreViewProjMatrix);
            constants.cameraPosition = Math::Vector4{renderer.GetCamera().GetPosition(), 1.f};
            cmdList.WriteBuffer(m_Constants, &constants, sizeof(constants));

            MotionVecObjConstants objConstants{};
            objConstants.objectIndex = renderer.GetCamera().IsReversedZ();

            cmdList.SetGraphicsState(GraphicsState()
                .SetPipeline(m_MotionVecPipeline)
                .AddBindingSet(m_MotionVecBindingSet, 0)
                .SetFramebuffer(m_MotionVecFB)
                .SetViewport(ViewportState().AddViewportAndScissorRect(viewport)));
            cmdList.SetPushConstants(&objConstants, sizeof(objConstants));
            cmdList.Draw(DrawArguments().SetVertexCount(3));


            constants.currMatrix = m_PreViewProjMatrix;
            cmdList.WriteBuffer(m_Constants, &constants, sizeof(constants));
            for(const auto& obj : renderRes.GetObjectInFrustum()){
                auto objIdx = renderRes.GetObjectIndex().at(obj);
                auto meshRenderer = obj->GetComponent<MeshRenderer>();
                if(!renderRes.GetLastFrameObjectIndex().contains(obj) || meshRenderer == nullptr){
                    continue;
                }

                auto mesh = meshRenderer->GetMesh();
                if(mesh == nullptr){
                    continue;
                }

                auto lastFrameObjIdx = renderRes.GetLastFrameObjectIndex().at(obj);
                objConstants.objectIndex = objIdx;
                objConstants.lastFrameObjectIndex = lastFrameObjIdx;

                for(size_t subMeshIndex = 0; subMeshIndex < mesh->GetSubMeshCount(); ++subMeshIndex){
                    cmdList.SetGraphicsState(GraphicsState()
                        .SetPipeline(m_MotionVecObjectPipeline)
                        .SetIndexBuffer(mesh->GetIndexBufferBinding(subMeshIndex))
                        .AddVertexBuffer(mesh->GetVertexBufferBinding(Mesh::VertexAttributeSlot::Position))
                        .AddBindingSet(m_MotionVecObjectBindingSet, 0)
                        .SetFramebuffer(m_MotionVecFBWithDepth)
                        .SetViewport(ViewportState().AddViewportAndScissorRect(renderer.GetCamera().GetViewPort())));

                    cmdList.SetPushConstants(&objConstants, sizeof(objConstants));

                    cmdList.DrawIndexed(DrawArguments{}
                        .SetStartIndexLocation(mesh->GetIndexOffset(subMeshIndex))
                        .SetStartVertexLocation(mesh->GetVertexOffset(subMeshIndex))
                        .SetVertexCount(mesh->GetIndexCount(subMeshIndex)));
                }
            }

            // Depth 在本 pass 内被当作 DSV 使用（m_MotionVecFBWithDepth），离开时的
            // ShaderResource 状态由后续声明 Read(Depth) 的 SSAO 在 graph 录制前自动 Require，
            // 不再需要在本 pass 末尾手写转换。
        }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override
        {
            auto device = renderer.GetDevice();
            auto& renderRes = RenderResource::GetInstance();
            auto colorTexDesc = renderRes.GetCommonTexture(CommonTextureSlot::Color)->GetDesc();
            m_MotionVecTex = device->CreateTexture(colorTexDesc
                .SetDebugName("TAA Motion Vector Texture")
                .SetFormat(Format::RG16_FLOAT)
                .SetIsRenderTarget(true));
            renderRes.SetCommonTexture(CommonTextureSlot::MotionVector, m_MotionVecTex);

            m_MotionVecFB = device->CreateFramebuffer(FramebufferDesc()
                .AddColorAttachment(m_MotionVecTex, AllSubresources));
            m_MotionVecFBWithDepth = device->CreateFramebuffer(FramebufferDesc()
                .AddColorAttachment(m_MotionVecTex, AllSubresources)
                .SetDepthAttachment(renderRes.GetCommonTexture(CommonTextureSlot::Depth), AllSubresources));

            auto reversedZ = renderer.GetCamera().IsReversedZ();
            auto depthFunc = reversedZ ? ComparisonFunc::GreaterOrEqual : ComparisonFunc::LessOrEqual;
            m_MotionVecPipeline = device->CreateGraphicsPipeline(GraphicsPipelineDesc{}
                .SetVertexShader(m_MotionVecVS)
                .SetPixelShader(m_MotionVecPS)
                .AddBindingLayout(m_BindingLayout, 0)
                .SetRenderState(RenderState()
                    .SetDepthStencilState(DepthStencilState()
                        .SetDepthWriteEnable(false)
                        .SetDepthTestEnable(false))
                    .SetRasterState(RasterState().SetCullMode(RasterCullMode::None)))
                , m_MotionVecFB);
            
            m_MotionVecObjectPipeline = device->CreateGraphicsPipeline(GraphicsPipelineDesc{}
                .SetVertexShader(m_MotionVecObjectVS)
                .SetPixelShader(m_MotionVecObjectPS)
                .SetInputLayout(m_InputLayout)
                .AddBindingLayout(m_BindingLayout, 0)
                .SetRenderState(RenderState()
                    .SetDepthStencilState(DepthStencilState()
                        .SetDepthWriteEnable(false)
                        .SetDepthFunc(depthFunc)))
                , m_MotionVecFBWithDepth);
            
            auto pointClampSampler = RenderResource::GetInstance().GetCommonSampler(SamplerSlot::PointClamp);
            m_MotionVecBindingSet = device->CreateBindingSet(BindingSetDesc()
                .AddItem(BindingSetItem::ConstantBuffer(0, m_Constants))
                .AddItem(BindingSetItem::PushConstants(1, sizeof(MotionVecObjConstants)))
                .AddItem(BindingSetItem::Texture_SRV(0, renderRes.GetCommonTexture(CommonTextureSlot::Depth)))
                .AddItem(BindingSetItem::Sampler((uint32_t)SamplerSlot::PointClamp, pointClampSampler))
                , m_BindingLayout);
        }

    private:
        struct MotionVecFullScreenConstants
        {
            Math::Matrix4 currMatrix;
            Math::Matrix4 prevMatrix;
            Math::Vector4 cameraPosition;
        };

        struct MotionVecObjConstants
        {
            int objectIndex;
            int lastFrameObjectIndex;
        };

        BindingLayoutHandle m_BindingLayout{};
        BindingSetHandle m_MotionVecBindingSet{};
        BindingSetHandle m_MotionVecObjectBindingSet{};

        TextureHandle m_MotionVecTex{};
        BufferHandle m_Constants{};

        IBuffer* m_CachedMeshBuffer = nullptr;
        IBuffer* m_CachedLastFrameMeshBuffer = nullptr;

        ShaderHandle m_MotionVecVS{};
        ShaderHandle m_MotionVecPS{};
        ShaderHandle m_MotionVecObjectVS{};
        ShaderHandle m_MotionVecObjectPS{};

        InputLayoutHandle m_InputLayout{};
        
        GraphicsPipelineHandle m_MotionVecPipeline{};
        GraphicsPipelineHandle m_MotionVecObjectPipeline{};
        
        FramebufferHandle m_MotionVecFB{};
        FramebufferHandle m_MotionVecFBWithDepth{};

        Math::Matrix4 m_PreViewProjMatrix = Math::Matrix4::Identity;

        RGTextureHandle m_DepthHandle{};
        RGTextureHandle m_MotionVecHandle{};
    };
}


#endif // !__MOTION_VECTOR_PASS_H__
