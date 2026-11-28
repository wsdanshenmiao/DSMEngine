#pragma once
#ifndef __TAA_PASS_H__
#define __TAA_PASS_H__

#include "RenderResource.h"
#include "Runtime/Math/MathCommon.h"
#include "Runtime/Render/Shader/ShaderCache.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"

namespace DSM {
    class TaaPass : public IRenderPass
    {
    public:
        struct TaaSettings
        {
            size_t sampleCount = 10;
            float baseHistoryWeight = 0.9f;
            float varianceClip = 100;
            bool enableColorClip = true;
            bool useYCoCg = true;
            bool useClosestFragment = true;
        };

        TaaPass(GraphicsRenderer& renderer)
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

        uint64_t Render(GraphicsRenderer& renderer, float deltaTime) override
        {
            // 已迁移到 RenderGraph：graph 只走 Setup/ExecutePass，此路径不应被调用。
            DSM_CORE_ASSERT(false, "TaaPass::Render 是旧路径，迁移后不应被调用");
            return 0;
        }

        void Setup(RenderGraphBuilder& builder) override
        {
            m_ColorHandle = builder.FindTexture("Color");
            m_MotionVectorHandle = builder.FindTexture("MotionVector");
            m_DepthHandle = builder.FindTexture("Depth");

            // TAA 把结果写回颜色目标，并采样运动向量与深度
            builder.Write(m_ColorHandle, ResourceStates::RenderTarget);
            builder.Read(m_MotionVectorHandle, ResourceStates::ShaderResource);
            builder.Read(m_DepthHandle, ResourceStates::ShaderResource);
            // 下一个消费者 PostEffectManager 仍是「不透明节点」（内部自提交、逐特效开关
            // command list），graph 推导不到它，会退回 RENDER_TARGET；而它的 compute 列表
            // 既无法从 RENDER_TARGET 出发做转换，也无法表达带 PIXEL_SHADER_RESOURCE 的目标状态。
            // 跨队列交接的标准做法就是先落到 COMMON：本 pass 在自己的 graphics 列表上做
            // RENDER_TARGET -> COMMON（合法），消费方再从 COMMON 出发（compute 侧同样合法）。
            builder.SetExitState(m_ColorHandle, ResourceStates::Common);
        }

        void ExecutePass(RenderGraphContext& ctx) override
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto& renderRes = RenderResource::GetInstance();
            auto colorTex = renderRes.GetCommonTexture(CommonTextureSlot::Color);
            if (colorTex == nullptr || m_HistoryColorTex == nullptr || m_CurrTex == nullptr) {
                return;
            }
            // 首帧也要重建到固定像素网格，不能直接保存带 jitter 的原始颜色。
            ExecuteTaaPass(renderer, &cmdList, colorTex.Get());
            m_ResetHistory = false;
        }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override
        {
            auto device = renderer.GetDevice();
            auto& renderRes = RenderResource::GetInstance();

            auto colorTexDesc = renderRes.GetCommonTexture(CommonTextureSlot::Color)->GetDesc();
            m_HistoryColorTex = device->CreateTexture(colorTexDesc.SetDebugName("TAA History Color Texture"));
            m_CurrTex = device->CreateTexture(colorTexDesc.SetDebugName("TAA Output Texture"));

            for (size_t i = 0; i < m_TaaPipeline.size(); ++i) {
                m_TaaPipeline[i] = device->CreateGraphicsPipeline(GraphicsPipelineDesc{}
                    .SetVertexShader(m_TaaVS)
                    .SetPixelShader(m_TaaPS[i])
                    .AddBindingLayout(m_TaaBindingLayout, 0)
                    .SetRenderState(RenderState()
                        .SetDepthStencilState(DepthStencilState()
                            .SetDepthWriteEnable(false)
                            .SetDepthTestEnable(false))
                        .SetRasterState(RasterState().SetCullMode(RasterCullMode::None)))
                    , renderRes.GetFramebuffer());
            }

            auto linearClampSampler = renderRes.GetCommonSampler(SamplerSlot::LinearClamp);
            auto pointClampSampler = renderRes.GetCommonSampler(SamplerSlot::PointClamp);
            m_TaaBindingSet = device->CreateBindingSet(BindingSetDesc()
                .AddItem(BindingSetItem::PushConstants(0, sizeof(TaaConstants)))
                .AddItem(BindingSetItem::Texture_SRV(0, m_CurrTex))
                .AddItem(BindingSetItem::Texture_SRV(1, m_HistoryColorTex))
                .AddItem(BindingSetItem::Texture_SRV(2, renderRes.GetCommonTexture(CommonTextureSlot::MotionVector)))
                .AddItem(BindingSetItem::Texture_SRV(3, renderRes.GetCommonTexture(CommonTextureSlot::Depth)))
                .AddItem(BindingSetItem::Sampler((uint32_t)SamplerSlot::LinearClamp, linearClampSampler))
                .AddItem(BindingSetItem::Sampler((uint32_t)SamplerSlot::PointClamp, pointClampSampler))
                , m_TaaBindingLayout);

            m_ResetHistory = true;
        }

        static const TaaSettings& GetSettings() { return sm_Settings; }
        void SetSettings(const TaaSettings& settings) { sm_Settings = settings; }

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
        void ExecuteTaaPass(GraphicsRenderer& renderer, ICommandList* cmdList, ITexture* colorTex)
        {
            auto device = renderer.GetDevice();
            auto& renderRes = RenderResource::GetInstance();

            cmdList->CopyTexture(m_CurrTex, {}, colorTex, {});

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
                .SetFramebuffer(renderRes.GetFramebuffer())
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
            cmdList->CopyTexture(m_HistoryColorTex, {}, colorTex, {});
            m_PreviousJitterUV = jitterUV;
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
        
        std::array<GraphicsPipelineHandle, AllOptions + 1> m_TaaPipeline{};

        BindingLayoutHandle m_TaaBindingLayout{};
        BindingSetHandle m_TaaBindingSet{};

        ShaderHandle m_TaaVS{};
        std::array<ShaderHandle, AllOptions + 1> m_TaaPS{};

        // 本 pass 声明的资源句柄（Setup 赋值）
        RGTextureHandle m_ColorHandle{};
        RGTextureHandle m_MotionVectorHandle{};
        RGTextureHandle m_DepthHandle{};

        // 缓存的历史帧
        TextureHandle m_HistoryColorTex{};
        TextureHandle m_CurrTex{};

        bool m_ResetHistory = true;
        Math::Vector2 m_PreviousJitterUV{};
    };
}

#endif // !__TAA_PASS_H__
