#pragma once
#ifndef __LIGHTINGPASS_H__
#define __LIGHTINGPASS_H__

#include "RenderResource.h"
#include "LightCullPass.h"
#include "TaaPass.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"
#include "Runtime/Math/MathCommon.h"
#include "Shaders/Common/ResourceData.h"

#include <algorithm>

namespace DSM {
    // 基于瓦片的光照计算 pass（compute）。
    //
    // 光源收集 + 阴影槽位分配已拆到 LightCullPass，阴影图渲染拆到 ShadowsPass：
    //   LightCullPass(C) -> ShadowsPass(G) -> LightingPass(C)
    // 三者原本是同一个 LightingPass 的内部顺序，拆开是为了让 Shadows 成为独立 graph 节点，
    // 从而由 graph 的队列分段自动插入跨队列等待。
    class LightingPass : public IRenderPass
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

        explicit LightingPass(GraphicsRenderer& renderer)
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
            sm_TileInfoBuffer = nullptr;
        }

        uint64_t Render(GraphicsRenderer& renderer, float deltaTime) override
        {
            // 已迁移到 RenderGraph：graph 只走 Setup/ExecutePass，此路径不应被调用。
            DSM_CORE_ASSERT(false, "LightingPass::Render 是旧路径，迁移后不应被调用");
            return 0;
        }

        void Setup(RenderGraphBuilder& builder) override
        {
            m_DepthHandle = builder.FindTexture("Depth");
            m_DirShadowHandle = builder.FindTexture("DirectionalShadowMap");
            m_OtherShadowHandle = builder.FindTexture("OtherShadowMap");
            builder.Read(m_DepthHandle, ResourceStates::ShaderResource);
            builder.Read(m_DirShadowHandle, ResourceStates::ShaderResource);
            builder.Read(m_OtherShadowHandle, ResourceStates::ShaderResource);
        }

        void ExecutePass(RenderGraphContext& ctx) override
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto device = renderer.GetDevice();
            const auto& camera = renderer.GetCamera();

            auto width = camera.GetViewPort().Width();
            auto height = camera.GetViewPort().Height();
            size_t tileCountX = Math::DivideByMultiple(width, sm_Settings.tileSize);
            size_t tileCountY = Math::DivideByMultiple(height, sm_Settings.tileSize);
            if (tileCountX == 0 || tileCountY == 0)
                return;

            size_t tileInfoSize = sizeof(ShaderResource::TileInfo);
            if (auto tileCount = tileCountX * tileCountY; sm_TileInfoBuffer == nullptr ||
                sm_TileInfoBuffer->GetDesc().byteSize < tileCount * tileInfoSize)
            {
                sm_TileInfoBuffer = device->CreateBuffer(BufferDesc()
                    .SetInitialState(ResourceStates::UnorderedAccess)
                    .SetByteSize(tileCount * tileInfoSize)
                    .SetDebugName("Tile Info Buffer")
                    .SetStructStride(tileInfoSize)
                    .SetKeepInitialState(true)
                    .SetCanHaveUAVs(true));
                CreateBindingSet(device);
            }

            ShaderResource::TileBasedLightingConstants tileBasedLightCBData{};
            tileBasedLightCBData.lightCount = LightCullPass::sm_LastLightData.otherLightCount;
            tileBasedLightCBData.proj = Math::Matrix4::Transpose(
                TaaPass::GetJitteredProjection(camera, renderer.GetFrameIndex()));
            tileBasedLightCBData.screenSizeAndCameraNearFar = Math::Vector4{width, height, camera.GetNearZ(), camera.GetFarZ()};
            // 注意：lightBounds 缓冲由 LightCullPass 写入（同帧、其所在 compute 提交先于本 pass）
            cmdList.WriteBuffer(m_TileBasedLightCB, &tileBasedLightCBData, sizeof(tileBasedLightCBData));

            size_t baseIndex = std::countr_zero(uint32_t(LightSettings::TileSize::_8));
            cmdList.SetComputeState(ComputeState{}
                .AddBindingSet(m_BindingSet)
                .SetPipeline(m_TileBasedLightPipelines[std::countr_zero(uint32_t(sm_Settings.tileSize)) - baseIndex]));
            cmdList.Dispatch(tileCountX, tileCountY);
        }

        CommandQueueType GetQueueType() const noexcept override { return CommandQueueType::Compute; }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override
        {
            CreateBindingSet(renderer.GetDevice());
        }

        void SetLightSettings(const LightSettings& settings) { sm_Settings = settings; }

    private:
        void CreateBindingSet(IDevice* device)
        {
            auto depthTex = RenderResource::GetInstance().GetCommonTexture(CommonTextureSlot::Depth);
            m_BindingSet = device->CreateBindingSet(BindingSetDesc()
                .AddItem(BindingSetItem::StructuredBuffer_UAV(0, sm_TileInfoBuffer))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(0, LightCullPass::sm_LightBoundsBuffer))
                .AddItem(BindingSetItem::Texture_SRV(1, depthTex))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_TileBasedLightCB))
                , m_BindingLayout);
        }

    public:
        inline static LightSettings sm_Settings;

        inline static BufferHandle sm_TileInfoBuffer{};

    private:
        // 本 pass 声明的资源句柄（Setup 赋值，ExecutePass 解析为物理纹理）
        RGTextureHandle m_DepthHandle{};
        RGTextureHandle m_DirShadowHandle{};
        RGTextureHandle m_OtherShadowHandle{};

        std::array<ComputePipelineHandle, 3> m_TileBasedLightPipelines;

        BufferHandle m_TileBasedLightCB{};

        BindingLayoutHandle m_BindingLayout;
        BindingSetHandle m_BindingSet{};
    };
}

#endif
