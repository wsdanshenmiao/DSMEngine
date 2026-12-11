#ifndef __MOTION_VECTOR_PASS_H__
#define __MOTION_VECTOR_PASS_H__

#include "RenderResource.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"
#include "Runtime/Render/Renderer/RenderPassInterfaces.h"
#include "TaaPass.h"

#include <algorithm>

namespace DSM {
    // 全屏速度阶段：读取上一帧/当前帧矩阵和 Depth SRV，不绑定 DSV。
    class MotionVectorPass final : public IMotionVectorProvider
    {
    public:
        MotionVectorPass(GraphicsRenderer& renderer, const ISceneGeometryProvider& geometry)
            : m_Geometry(geometry)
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

            const auto& viewport = renderer.GetCamera().GetViewPort();
            OnResize(renderer, viewport.Width(), viewport.Height());
        }

        void Setup(RenderGraphBuilder& builder)
        {
            const auto& frame = builder.GetFrame();
            m_DepthHandle = m_Geometry.GetDepthHandle();
            m_MotionVecHandle = builder.CreateTexture({
                TextureDesc()
                    .SetWidth(std::max(frame.renderWidth, 1u))
                    .SetHeight(std::max(frame.renderHeight, 1u))
                    .SetFormat(Format::RG16_FLOAT)
                    .SetInitialState(ResourceStates::RenderTarget)
                    .SetIsRenderTarget(true)
                    .SetClearValue({})
                    .SetDebugName("FrameGraph.MotionVector"),
                "MotionVector",
                RGResourceKind::Transient,
                ResourceStates::RenderTarget,
                ResourceStates::Unknown });
            RGRenderTargetInfo targets{};
            targets.AddColor(RGRenderTargetBinding{}.SetTexture(m_MotionVecHandle));
            builder.SetRenderTargets(targets);
            builder.Read(m_DepthHandle, ResourceStates::ShaderResource);
        }

        RGTextureHandle GetMotionVectorHandle() const noexcept override
        {
            return m_MotionVecHandle;
        }

        void ExecutePass(RenderGraphContext& ctx)
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto& renderRes = RenderResource::GetInstance();
            auto motionVectorTexture = ctx.GetTexture(m_MotionVecHandle);
            auto depthTexture = ctx.GetTexture(m_DepthHandle);
            auto framebuffer = ctx.GetFramebuffer();
            if (motionVectorTexture == nullptr || depthTexture == nullptr || framebuffer == nullptr) {
                return;
            }

            auto device = renderer.GetDevice();
            EnsurePipelines(device, framebuffer);
            if (m_CachedDepthTexture != depthTexture) {
                // 瞬态 Depth 会随 frame slot 轮换，因此缓存完整物理组合而非只缓存一份。
                const auto cached = std::find_if(
                    m_DepthBindingSetCache.begin(),
                    m_DepthBindingSetCache.end(),
                    [&](const DepthBindingCacheEntry& entry) {
                        return entry.depth == depthTexture;
                    });
                if (cached != m_DepthBindingSetCache.end()) {
                    m_MotionVecBindingSet = cached->bindingSet;
                }
                else {
                    auto pointClampSampler = renderRes.GetCommonSampler(SamplerSlot::PointClamp);
                    auto bindingSet = device->CreateBindingSet(BindingSetDesc()
                        .AddItem(BindingSetItem::ConstantBuffer(0, m_Constants))
                        .AddItem(BindingSetItem::PushConstants(1, sizeof(MotionVecObjConstants)))
                        .AddItem(BindingSetItem::Texture_SRV(0, depthTexture))
                        .AddItem(BindingSetItem::Sampler((uint32_t)SamplerSlot::PointClamp, pointClampSampler)),
                        m_BindingLayout);
                    m_MotionVecBindingSet = bindingSet;
                    m_DepthBindingSetCache.push_back({ depthTexture, bindingSet });
                }
                m_CachedDepthTexture = depthTexture;
            }

            auto viewport = renderer.GetCamera().GetViewPort();
            auto view = renderer.GetCamera().GetViewMatrix();
            // 光栅化、深度重建和速度使用同一抖动矩阵；resolve 再消除 jitter 差。
            auto proj = TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex());

            MotionVecFullScreenConstants constants{};
            const auto jitterUV = TaaPass::GetJitterUV(
                renderer.GetCamera(), renderer.GetFrameIndex());
            const auto jitterDeltaUV = m_HasPreviousJitter
                ? jitterUV - m_PreviousJitterUV : Math::Vector2{};
            constants.prevMatrix = m_PreViewProjMatrix;
            m_PreViewProjMatrix = Math::Matrix4::Transpose(view * proj);
            constants.currMatrix = Math::Matrix4::Inverse(m_PreViewProjMatrix);
            constants.cameraPosition = Math::Vector4{renderer.GetCamera().GetPosition(), 1.f};
            constants.jitterDeltaUV = jitterDeltaUV;
            cmdList.WriteBuffer(m_Constants, &constants, sizeof(constants));
            m_PreviousJitterUV = jitterUV;
            m_HasPreviousJitter = true;

            MotionVecObjConstants objConstants{};
            objConstants.objectIndex = renderer.GetCamera().IsReversedZ();
            objConstants.jitterDeltaUV = jitterDeltaUV;

            cmdList.SetGraphicsState(GraphicsState()
                .SetPipeline(m_MotionVecPipeline)
                .AddBindingSet(m_MotionVecBindingSet, 0)
                .SetFramebuffer(framebuffer)
                .SetViewport(ViewportState().AddViewportAndScissorRect(viewport)));
            cmdList.SetPushConstants(&objConstants, sizeof(objConstants));
            cmdList.Draw(DrawArguments().SetVertexCount(3));
        }

        void OnResize(GraphicsRenderer&, uint32_t, uint32_t)
        {
            m_MotionVecPipeline = nullptr;
            m_MotionVecBindingSet = nullptr;
            m_CachedDepthTexture = nullptr;
            m_DepthBindingSetCache.clear();
            m_PreviousJitterUV = {};
            m_HasPreviousJitter = false;
        }

    private:
        void EnsurePipelines(IDevice* device, IFramebuffer* framebuffer)
        {
            if (m_MotionVecPipeline == nullptr) {
                m_MotionVecPipeline = device->CreateGraphicsPipeline(GraphicsPipelineDesc{}
                    .SetVertexShader(m_MotionVecVS)
                    .SetPixelShader(m_MotionVecPS)
                    .AddBindingLayout(m_BindingLayout, 0)
                    .SetRenderState(RenderState()
                        .SetDepthStencilState(DepthStencilState()
                            .SetDepthWriteEnable(false)
                            .SetDepthTestEnable(false))
                        .SetRasterState(RasterState().SetCullMode(RasterCullMode::None))),
                    framebuffer);
            }
        }

        struct MotionVecFullScreenConstants
        {
            Math::Matrix4 currMatrix;
            Math::Matrix4 prevMatrix;
            Math::Vector4 cameraPosition;
            Math::Vector2 jitterDeltaUV;
        };

        struct MotionVecObjConstants
        {
            int objectIndex;
            int lastFrameObjectIndex;
            Math::Vector2 jitterDeltaUV;
        };

        BindingLayoutHandle m_BindingLayout{};
        BindingSetHandle m_MotionVecBindingSet{};
        struct DepthBindingCacheEntry
        {
            ITexture* depth = nullptr;
            BindingSetHandle bindingSet{};
        };
        std::vector<DepthBindingCacheEntry> m_DepthBindingSetCache{};

        BufferHandle m_Constants{};

        ITexture* m_CachedDepthTexture = nullptr;

        ShaderHandle m_MotionVecVS{};
        ShaderHandle m_MotionVecPS{};

        GraphicsPipelineHandle m_MotionVecPipeline{};

        Math::Matrix4 m_PreViewProjMatrix = Math::Matrix4::Identity;
        Math::Vector2 m_PreviousJitterUV{};
        bool m_HasPreviousJitter = false;

        const ISceneGeometryProvider& m_Geometry;
        RGTextureHandle m_DepthHandle{};
        RGTextureHandle m_MotionVecHandle{};
    };

    // 对象速度阶段只把 Depth 当只读 DSV，不再与全屏阶段的 Depth SRV 冲突。
    // 目标颜色以 load=true 写入，保留全屏阶段已经生成的速度。
    class MotionVectorObjectPass final : public IMotionVectorProvider
    {
    public:
        MotionVectorObjectPass(
            GraphicsRenderer& renderer,
            const ISceneGeometryProvider& geometry,
            const MotionVectorPass& motionVectorSource)
            : m_Geometry(geometry)
            , m_MotionVectorSource(motionVectorSource)
        {
            auto device = renderer.GetDevice();
            m_Constants = device->CreateBuffer(BufferDesc{}
                .SetIsVolatile(true)
                .SetIsConstantBuffer(true)
                .SetByteSize(sizeof(MotionVecFullScreenConstants))
                .SetDebugName("Motion Vector Object Constants"));

            m_BindingLayout = device->CreateBindingLayout(BindingLayoutDesc{}
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::PushConstants(1, sizeof(MotionVecObjConstants)))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(0))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(1)));

            auto createShader = [&](ShaderType type, const std::string& entryPoint) {
                return renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                    .SetType(type)
                    .SetMode(ShaderMode::SM_6_6)
                    .SetFilename("/EngineShaders/Common/Passes/MotionVectorPass.hlsl")
                    .SetEnterPoint(entryPoint));
            };
            m_VertexShader = createShader(ShaderType::Vertex, "MotionVectorVS");
            m_PixelShader = createShader(ShaderType::Pixel, "MotionVectorPS");

            auto& vertexAttr = Mesh::GetVertexAttribute(Mesh::VertexAttributeSlot::Position);
            m_InputLayout = device->CreateInputLayout({&vertexAttr, 1}, m_VertexShader);
            const auto& viewport = renderer.GetCamera().GetViewPort();
            OnResize(renderer, viewport.Width(), viewport.Height());
        }

        void Setup(RenderGraphBuilder& builder)
        {
            m_MotionVectorHandle = m_MotionVectorSource.GetMotionVectorHandle();
            m_DepthHandle = m_Geometry.GetDepthHandle();
            RGRenderTargetInfo targets{};
            targets.AddColor(RGRenderTargetBinding{}
                .SetTexture(m_MotionVectorHandle)
                .SetLoad(true));
            targets.SetDepth(m_DepthHandle, AllSubresources, true);
            builder.SetRenderTargets(targets);
        }

        RGTextureHandle GetMotionVectorHandle() const noexcept override
        {
            return m_MotionVectorHandle;
        }

        void ExecutePass(RenderGraphContext& ctx)
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto& renderRes = RenderResource::GetInstance();
            auto framebuffer = ctx.GetFramebuffer();
            if (framebuffer == nullptr) {
                return;
            }

            auto device = renderer.GetDevice();
            EnsurePipeline(device, framebuffer);
            EnsureBindingSet(
                device,
                renderRes.GetMeshBuffer(),
                renderRes.GetLastFrameMeshBuffer());

            auto view = renderer.GetCamera().GetViewMatrix();
            auto proj = TaaPass::GetJitteredProjection(
                renderer.GetCamera(),
                renderer.GetFrameIndex());
            MotionVecFullScreenConstants constants{};
            constants.prevMatrix = m_PreViewProjMatrix;
            m_PreViewProjMatrix = Math::Matrix4::Transpose(view * proj);
            constants.currMatrix = m_PreViewProjMatrix;
            constants.cameraPosition = Math::Vector4{renderer.GetCamera().GetPosition(), 1.f};
            cmdList.WriteBuffer(m_Constants, &constants, sizeof(constants));

            const auto currentJitterUV = TaaPass::GetJitterUV(
                renderer.GetCamera(), renderer.GetFrameIndex());
            const auto currentJitterDeltaUV = m_HasPreviousJitter
                ? currentJitterUV - m_PreviousJitterUV : Math::Vector2{};
            for (const auto& object : renderRes.GetObjectInFrustum()) {
                if (!renderRes.GetLastFrameObjectIndex().contains(object)) {
                    continue;
                }
                auto meshRenderer = object->GetComponent<MeshRenderer>();
                if (meshRenderer == nullptr || meshRenderer->GetMesh() == nullptr) {
                    continue;
                }

                MotionVecObjConstants objConstants{};
                objConstants.objectIndex = renderRes.GetObjectIndex().at(object);
                objConstants.lastFrameObjectIndex =
                    renderRes.GetLastFrameObjectIndex().at(object);
                objConstants.jitterDeltaUV = currentJitterDeltaUV;

                auto mesh = meshRenderer->GetMesh();
                for (size_t subMeshIndex = 0; subMeshIndex < mesh->GetSubMeshCount(); ++subMeshIndex) {
                    cmdList.SetGraphicsState(GraphicsState{}
                        .SetPipeline(m_Pipeline)
                        .SetIndexBuffer(mesh->GetIndexBufferBinding(subMeshIndex))
                        .AddVertexBuffer(mesh->GetVertexBufferBinding(Mesh::VertexAttributeSlot::Position))
                        .AddBindingSet(m_BindingSet, 0)
                        .SetFramebuffer(framebuffer)
                        .SetViewport(ViewportState{}.AddViewportAndScissorRect(
                            renderer.GetCamera().GetViewPort())));
                    cmdList.SetPushConstants(&objConstants, sizeof(objConstants));
                    cmdList.DrawIndexed(DrawArguments{}
                        .SetStartIndexLocation(mesh->GetIndexOffset(subMeshIndex))
                        .SetStartVertexLocation(mesh->GetVertexOffset(subMeshIndex))
                        .SetVertexCount(mesh->GetIndexCount(subMeshIndex)));
                }
            }
            m_PreviousJitterUV = currentJitterUV;
            m_HasPreviousJitter = true;
        }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
        {
            m_ReversedZ = renderer.GetCamera().IsReversedZ();
            m_Pipeline = nullptr;
            m_BindingSet = nullptr;
            m_BindingSetCache.clear();
            m_PreviousJitterUV = {};
            m_HasPreviousJitter = false;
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
            Math::Vector2 jitterDeltaUV;
        };

        struct BindingCacheEntry
        {
            IBuffer* mesh = nullptr;
            IBuffer* lastFrameMesh = nullptr;
            BindingSetHandle bindingSet{};
        };

        void EnsurePipeline(IDevice* device, IFramebuffer* framebuffer)
        {
            if (m_Pipeline != nullptr) {
                return;
            }
            auto depthFunc = m_ReversedZ
                ? ComparisonFunc::GreaterOrEqual
                : ComparisonFunc::LessOrEqual;
            m_Pipeline = device->CreateGraphicsPipeline(GraphicsPipelineDesc{}
                .SetVertexShader(m_VertexShader)
                .SetPixelShader(m_PixelShader)
                .SetInputLayout(m_InputLayout)
                .AddBindingLayout(m_BindingLayout, 0)
                .SetRenderState(RenderState()
                    .SetDepthStencilState(DepthStencilState()
                        .SetDepthWriteEnable(false)
                        .SetDepthFunc(depthFunc))),
                framebuffer);
        }

        void EnsureBindingSet(IDevice* device, IBuffer* mesh, IBuffer* lastFrameMesh)
        {
            // Mesh/Layout Buffer 扩容时会换物理对象，因此同样按物理组合缓存。
            const auto cached = std::find_if(
                m_BindingSetCache.begin(),
                m_BindingSetCache.end(),
                [&](const BindingCacheEntry& entry) {
                    return entry.mesh == mesh && entry.lastFrameMesh == lastFrameMesh;
                });
            if (cached != m_BindingSetCache.end()) {
                m_BindingSet = cached->bindingSet;
                return;
            }

            auto bindingSet = device->CreateBindingSet(BindingSetDesc()
                .AddItem(BindingSetItem::ConstantBuffer(0, m_Constants))
                .AddItem(BindingSetItem::PushConstants(1, sizeof(MotionVecObjConstants)))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, mesh))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(1, lastFrameMesh)),
                m_BindingLayout);
            m_BindingSet = bindingSet;
            m_BindingSetCache.push_back({ mesh, lastFrameMesh, bindingSet });
        }

        const ISceneGeometryProvider& m_Geometry;
        const MotionVectorPass& m_MotionVectorSource;
        BufferHandle m_Constants{};
        BindingLayoutHandle m_BindingLayout{};
        BindingSetHandle m_BindingSet{};
        std::vector<BindingCacheEntry> m_BindingSetCache{};
        ShaderHandle m_VertexShader{};
        ShaderHandle m_PixelShader{};
        InputLayoutHandle m_InputLayout{};
        GraphicsPipelineHandle m_Pipeline{};
        Math::Matrix4 m_PreViewProjMatrix = Math::Matrix4::Identity;
        Math::Vector2 m_PreviousJitterUV{};
        bool m_HasPreviousJitter = false;
        bool m_ReversedZ = false;
        RGTextureHandle m_MotionVectorHandle{};
        RGTextureHandle m_DepthHandle{};
    };
}


#endif // !__MOTION_VECTOR_PASS_H__
