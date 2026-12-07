#pragma once
#ifndef __TAA_PASS_H__
#define __TAA_PASS_H__

#include "RenderResource.h"
#include "Runtime/Math/MathCommon.h"
#include "Runtime/Render/Shader/ShaderCache.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"
#include "Runtime/Render/Renderer/RenderPassInterfaces.h"

#include <algorithm>

namespace DSM {
    class TaaPass
    {
    public:
        struct TaaSettings
        {
            // false 时管线不注册 TAA，MotionVector 会被后续剔除。
            bool enable = true;
            size_t sampleCount = 10;
            float baseHistoryWeight = 0.9f;
            float varianceClip = 100;
            bool enableColorClip = true;
            bool useYCoCg = true;
            bool useClosestFragment = true;
        };

        TaaPass(
            GraphicsRenderer& renderer,
            const ISceneGeometryProvider& geometry,
            const IMotionVectorProvider& motionVector)
            : m_Geometry(geometry)
            , m_MotionVector(motionVector)
        {
            auto device = renderer.GetDevice();
            m_TaaBindingLayout = device->CreateBindingLayout(BindingLayoutDesc()
                .SetVisibility(ShaderType::Pixel)
                .AddItem(BindingLayoutItem::PushConstants(0,  sizeof(TaaConstants)))
                .AddItem(BindingLayoutItem::Texture_SRV(0))
                .AddItem(BindingLayoutItem::Texture_SRV(1))
                .AddItem(BindingLayoutItem::Texture_SRV(2))
                .AddItem(BindingLayoutItem::Texture_SRV(3))
                .AddItem(BindingLayoutItem::Sampler((uint32_t)SamplerSlot::LinearClamp))
                .AddItem(BindingLayoutItem::Sampler((uint32_t)SamplerSlot::PointClamp)));

            auto createShader = [&](ShaderType type, const std::string& entryPoint, const std::vector<std::string>& defines) {
                auto compileDesc = ShaderCompileDesc()
                    .SetType(type)
                    .SetMode(ShaderMode::SM_6_6)
                    .SetFilename("/EngineShaders/Common/Passes/TaaPass.hlsl")
                    .SetEnterPoint(entryPoint);
                for(const auto& define : defines) {
                    compileDesc.AddDefine(define, "1");
                }
                return renderer.GetShaderCache().GetOrThrow(compileDesc);
            };

            m_TaaVS = createShader(ShaderType::Vertex, "TaaPassVS", {});
            for(size_t i = 0; i <= AllOptions; ++i) {
                std::vector<std::string> defines{};
                if(HasFlags(ShaderOptions(i), ShaderOptions::UseColorClip)) {
                    defines.push_back("USE_COLOR_CLIP");
                }
                if(HasFlags(ShaderOptions(i), ShaderOptions::UseYCoCg)) {
                    defines.push_back("USE_YCOCG");
                }
                if(HasFlags(ShaderOptions(i), ShaderOptions::ReverseZ)){
                    defines.push_back("REVERSED_Z");
                }
                if(HasFlags(ShaderOptions(i), ShaderOptions::UseClosestFragment)){
                    defines.push_back("USE_CLOSEST_FRAGMENT");
                }
                m_TaaPS[i] = createShader(ShaderType::Pixel, "TaaPassPS", defines);
            }

            const auto& viewport = renderer.GetCamera().GetViewPort();
            OnResize(renderer, viewport.Width(), viewport.Height());
        }

        void Setup(RenderGraphBuilder& builder)
        {
            m_ColorHandle = builder.GetFinalOutput();
            m_MotionVectorHandle = m_MotionVector.GetMotionVectorHandle();
            m_DepthHandle = m_Geometry.GetDepthHandle();

            const TextureDesc colorDesc = builder.GetTextureDesc(m_ColorHandle);
            const uint64_t frameIndex = builder.GetFrame().frameIndex;
            m_HistoryReadHandle = builder.GetPersistentTexture(
                (frameIndex & 1u) == 0u ? "TAA.History0" : "TAA.History1",
                TextureDesc(colorDesc)
                    .SetInitialState(ResourceStates::Common)
                    .SetDebugName("FrameGraph.TaaHistoryRead"));
            m_HistoryWriteHandle = builder.GetPersistentTexture(
                (frameIndex & 1u) == 0u ? "TAA.History1" : "TAA.History0",
                TextureDesc(colorDesc)
                    .SetInitialState(ResourceStates::Common)
                    .SetDebugName("FrameGraph.TaaHistoryWrite"));
            m_CurrentHandle = builder.CreateTexture({
                TextureDesc(colorDesc)
                    .SetInitialState(ResourceStates::CopyDest)
                    .SetDebugName("FrameGraph.TaaCurrent"),
                "TAA.Current",
                RGResourceKind::Transient,
                ResourceStates::CopyDest,
                ResourceStates::Unknown });

            builder.Read(m_ColorHandle, ResourceStates::CopySource);
            builder.Read(m_MotionVectorHandle, ResourceStates::ShaderResource);
            builder.Read(m_DepthHandle, ResourceStates::ShaderResource);
            builder.Read(m_HistoryReadHandle, ResourceStates::ShaderResource);
            builder.Write(m_CurrentHandle, ResourceStates::CopyDest);
            builder.Write(m_HistoryWriteHandle, ResourceStates::CopyDest);
            RGRenderTargetInfo targets{};
            targets.AddColor(RGRenderTargetBinding{}.SetTexture(m_ColorHandle));
            builder.SetRenderTargets(targets);
        }

        RGTextureHandle GetHistoryReadHandle() const noexcept { return m_HistoryReadHandle; }
        RGTextureHandle GetHistoryWriteHandle() const noexcept { return m_HistoryWriteHandle; }
        RGTextureHandle GetCurrentHandle() const noexcept { return m_CurrentHandle; }

        void ExecutePass(RenderGraphContext& ctx)
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto colorTex = ctx.GetTexture(m_ColorHandle);
            auto motionVectorTex = ctx.GetTexture(m_MotionVectorHandle);
            auto depthTex = ctx.GetTexture(m_DepthHandle);
            auto historyReadTex = ctx.GetTexture(m_HistoryReadHandle);
            auto historyWriteTex = ctx.GetTexture(m_HistoryWriteHandle);
            auto currentTex = ctx.GetTexture(m_CurrentHandle);
            auto framebuffer = ctx.GetFramebuffer();
            if (colorTex == nullptr || motionVectorTex == nullptr || depthTex == nullptr
                || historyReadTex == nullptr || historyWriteTex == nullptr
                || currentTex == nullptr || framebuffer == nullptr) {
                return;
            }
            EnsureResources(
                renderer.GetDevice(),
                framebuffer,
                motionVectorTex,
                depthTex,
                historyReadTex,
                currentTex);
            // 首帧也要重建到固定像素网格，不能直接保存带 jitter 的原始颜色。
            ExecuteTaaPass(
                renderer,
                &cmdList,
                colorTex,
                historyReadTex,
                historyWriteTex,
                currentTex,
                framebuffer);
            m_ResetHistory = false;
        }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
        {
            m_TaaPipeline.fill(nullptr);
            m_BindingSetCache.clear();
            m_ResetHistory = true;
        }

        static const TaaSettings& GetSettings() { return sm_Settings; }
        static void SetSettings(const TaaSettings& settings) { sm_Settings = settings; }

        static float Halton(uint32_t index, uint32_t base)
        {
            float result = 0.0f;
            float invBase = 1.0f / float(base);
            float fraction = invBase;
            uint32_t i = index + 1;

            while (i > 0) {
                result += float(i % base) * fraction;
                i /= base;
                fraction *= invBase;
            }
            return result;
        }

        static Math::Vector2 GetJitterOffset(uint32_t frameIndex)
        {
            // 使用 Halton 序列生成 2D 抖动偏移
            frameIndex %= std::max(sm_Settings.sampleCount, 1zu);
            float jitterX = Halton(frameIndex, 2) - 0.5f;
            float jitterY = Halton(frameIndex, 3) - 0.5f;
            return Math::Vector2{jitterX, jitterY};
        }

        static Math::Matrix4 GetJitteredProjection(const Camera& camera, uint32_t frameIndex)
        {
            auto proj = camera.GetProjMatrix();
            const auto& viewport = camera.GetViewPort();
            const auto jitter = GetJitterOffset(frameIndex);
            proj.Set(2, 0, proj.Get(2, 0) + float(jitter.Get(0)) * 2.f / viewport.Width());
            proj.Set(2, 1, proj.Get(2, 1) + float(jitter.Get(1)) * 2.f / viewport.Height());
            return proj;
        }

        static Math::Vector2 GetJitterUV(const Camera& camera, uint32_t frameIndex)
        {
            const auto jitter = GetJitterOffset(frameIndex);
            const auto& viewport = camera.GetViewPort();
            // 返回图像位移而非采样位置；纹理 UV 的 Y 方向与 NDC 相反。
            return {float(jitter.Get(0)) / viewport.Width(), -float(jitter.Get(1)) / viewport.Height()};
        }

    private:
        void EnsureResources(
            IDevice* device,
            IFramebuffer* framebuffer,
            ITexture* motionVector,
            ITexture* depth,
            ITexture* history,
            ITexture* current)
        {
            if (m_TaaPipeline[0] == nullptr) {
                for (size_t i = 0; i < m_TaaPipeline.size(); ++i) {
                    m_TaaPipeline[i] = device->CreateGraphicsPipeline(GraphicsPipelineDesc{}
                        .SetVertexShader(m_TaaVS)
                        .SetPixelShader(m_TaaPS[i])
                        .AddBindingLayout(m_TaaBindingLayout, 0)
                        .SetRenderState(RenderState()
                            .SetDepthStencilState(DepthStencilState()
                                .SetDepthWriteEnable(false)
                                .SetDepthTestEnable(false))
                            .SetRasterState(RasterState().SetCullMode(RasterCullMode::None))),
                        framebuffer);
                }
            }

            // Current/History 会随 frame slot 和奇偶历史切换，必须按完整物理组合缓存。
            const auto cached = std::find_if(
                m_BindingSetCache.begin(),
                m_BindingSetCache.end(),
                [&](const BindingCacheEntry& entry) {
                    return entry.current == current
                        && entry.history == history
                        && entry.motionVector == motionVector
                        && entry.depth == depth;
                });
            if (cached != m_BindingSetCache.end()) {
                m_TaaBindingSet = cached->bindingSet;
                return;
            }

            auto& renderRes = RenderResource::GetInstance();
            auto linearClampSampler = renderRes.GetCommonSampler(SamplerSlot::LinearClamp);
            auto pointClampSampler = renderRes.GetCommonSampler(SamplerSlot::PointClamp);
            auto bindingSet = device->CreateBindingSet(BindingSetDesc()
                .AddItem(BindingSetItem::PushConstants(0, sizeof(TaaConstants)))
                .AddItem(BindingSetItem::Texture_SRV(0, current))
                .AddItem(BindingSetItem::Texture_SRV(1, history))
                .AddItem(BindingSetItem::Texture_SRV(2, motionVector))
                .AddItem(BindingSetItem::Texture_SRV(3, depth))
                .AddItem(BindingSetItem::Sampler((uint32_t)SamplerSlot::LinearClamp, linearClampSampler))
                .AddItem(BindingSetItem::Sampler((uint32_t)SamplerSlot::PointClamp, pointClampSampler)),
                m_TaaBindingLayout);
            m_TaaBindingSet = bindingSet;
            // 首次见到该组合时创建 BindingSet，后续同槽位帧直接复用。
            m_BindingSetCache.push_back({
                current,
                history,
                motionVector,
                depth,
                bindingSet });
        }

        void ExecuteTaaPass(
            GraphicsRenderer& renderer,
            ICommandList* cmdList,
            ITexture* colorTex,
            ITexture* historyReadTex,
            ITexture* historyWriteTex,
            ITexture* currentTex,
            IFramebuffer* framebuffer)
        {
            cmdList->CopyTexture(currentTex, {}, colorTex, {});

            float blendFactor = std::clamp(sm_Settings.baseHistoryWeight, 0.0f, 0.99f);
            size_t sampleCount = std::max(sm_Settings.sampleCount, 1zu);
            // 根据历史帧的数量限制历史权重的最大值
            if (sampleCount > 0) {
                blendFactor = std::min(blendFactor, float(sampleCount - 1) / float(sampleCount));
            }

            size_t optionIndex = 0;
            if(sm_Settings.enableColorClip) {
                optionIndex |= ShaderOptions::UseColorClip;
            }
            if(sm_Settings.useYCoCg) {
                optionIndex |= ShaderOptions::UseYCoCg;
            }
            if(renderer.GetCamera().IsReversedZ()){
                optionIndex |= ShaderOptions::ReverseZ;
            }
            if(sm_Settings.useClosestFragment){
                optionIndex |= ShaderOptions::UseClosestFragment;
            }
            const auto& viewPort = renderer.GetCamera().GetViewPort();
            cmdList->SetGraphicsState(GraphicsState()
                .SetPipeline(m_TaaPipeline[optionIndex])
                .AddBindingSet(m_TaaBindingSet, 0)
                .SetFramebuffer(framebuffer)
                .SetViewport(ViewportState().AddViewportAndScissorRect(viewPort)));

            TaaConstants constants{};
            constants.historyWeight = m_ResetHistory ? 0.f : blendFactor;
            constants.varianceClip = std::max(sm_Settings.varianceClip, 0.0f);
            constants.texelSizeX = 1.f / viewPort.Width();
            constants.texelSizeY = 1.f / viewPort.Height();
            const auto jitterUV = GetJitterUV(renderer.GetCamera(), renderer.GetFrameIndex());
            const auto jitterDeltaUV = m_ResetHistory ? Math::Vector2{} : jitterUV - m_PreviousJitterUV;
            constants.jitterUVX = jitterUV.Get(0);
            constants.jitterUVY = jitterUV.Get(1);
            constants.jitterDeltaUVX = jitterDeltaUV.Get(0);
            constants.jitterDeltaUVY = jitterDeltaUV.Get(1);
            cmdList->SetPushConstants(&constants, sizeof(constants));

            cmdList->Draw(DrawArguments().SetVertexCount(3));

            // 拷贝历史帧
            cmdList->CopyTexture(historyWriteTex, {}, colorTex, {});
            m_PreviousJitterUV = jitterUV;
            (void)historyReadTex;
        }

    private:
        enum ShaderOptions
        {
            UseColorClip = 1 << 0,
            UseYCoCg = 1 << 1,
            ReverseZ = 1 << 2,
            UseClosestFragment = 1 << 3,
            AllOptions = (1 << 4) - 1
        };

        struct TaaConstants
        {
            float historyWeight;
            float varianceClip;
            float texelSizeX;
            float texelSizeY;
            float jitterUVX;
            float jitterUVY;
            float jitterDeltaUVX;
            float jitterDeltaUVY;
        };

        inline static TaaSettings sm_Settings{};

        const ISceneGeometryProvider& m_Geometry;
        const IMotionVectorProvider& m_MotionVector;
        
        std::array<GraphicsPipelineHandle, AllOptions + 1> m_TaaPipeline{};

        BindingLayoutHandle m_TaaBindingLayout{};
        BindingSetHandle m_TaaBindingSet{};
        // 同一个 Pass 会看到多个 frame-slot 物理组合，逐组合保存 BindingSet。
        struct BindingCacheEntry
        {
            ITexture* current = nullptr;
            ITexture* history = nullptr;
            ITexture* motionVector = nullptr;
            ITexture* depth = nullptr;
            BindingSetHandle bindingSet{};
        };
        std::vector<BindingCacheEntry> m_BindingSetCache{};

        ShaderHandle m_TaaVS{};
        std::array<ShaderHandle, AllOptions + 1> m_TaaPS{};

        // 本 pass 声明的资源句柄（Setup 赋值）
        RGTextureHandle m_ColorHandle{};
        RGTextureHandle m_MotionVectorHandle{};
        RGTextureHandle m_DepthHandle{};
        RGTextureHandle m_HistoryReadHandle{};
        RGTextureHandle m_HistoryWriteHandle{};
        RGTextureHandle m_CurrentHandle{};

        bool m_ResetHistory = true;
        Math::Vector2 m_PreviousJitterUV{};
    };
}

#endif // !__TAA_PASS_H__
