#pragma once
#ifndef __SSAOPASS_H__
#define __SSAOPASS_H__

#include "RenderResource.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"
#include "Runtime/Render/Renderer/RenderPassInterfaces.h"
#include "TaaPass.h"

namespace DSM {
    struct SSAOSettings
    {
        uint32_t sampleCount = 14;
        float occlusionRadius = 0.4f;
        float occlusionThreshold = 0.05f;
        float fadeEnd = 2; // SSAO 衰减结束距离
        uint32_t contrast = 2; // SSAO 的对比度
        uint32_t blurRadius = 5; // 模糊半径
        uint32_t blurCount = 1; // 模糊次数
        bool enable = true;
    };

    class SSAOPass
    {
    public:
        SSAOPass(GraphicsRenderer& renderer, const ISceneGeometryProvider& geometry)
            : m_Geometry(geometry)
        {
            auto device = renderer.GetDevice();

            m_SSAOConstants = device->CreateBuffer(BufferDesc()
                .SetByteSize(sizeof(ShaderResource::SSAOConstants))
                .SetIsConstantBuffer(true)
                .SetIsVolatile(true)
                .SetDebugName("SSAO Constants"));
            m_BlurConstants = device->CreateBuffer(BufferDesc()
                .SetByteSize(sizeof(ShaderResource::SSAOBlurConstants))
                .SetIsConstantBuffer(true)
                .SetIsVolatile(true)
                .SetDebugName("SSAO Blur Constants"));
            m_BlurWeights = device->CreateBuffer(BufferDesc()
                .SetByteSize(sizeof(float) * (sm_MaxBlurRadius * 2 + 1))
                .SetStructStride(sizeof(float))
                .SetDebugName("SSAO Blur Weights"));

            auto bindingLayoutDesc = BindingLayoutDesc()
                .SetVisibility(ShaderType::Compute)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::Texture_UAV(0))
                .AddItem(BindingLayoutItem::Texture_SRV(0))
                .AddItem(BindingLayoutItem::Texture_SRV(1))
                .AddItem(BindingLayoutItem::Texture_SRV(2));

            // SSAO 的绑定布局
            m_SSAOBindingLayout = device->CreateBindingLayout(BindingLayoutDesc(bindingLayoutDesc)
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::PointWrap)))  // 采样噪声
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::LinearBorder)))); // 采样深度及法线

            // 对 SSAO 进行滤波的绑定布局
            m_BlurBindingLayout = device->CreateBindingLayout(BindingLayoutDesc(bindingLayoutDesc)
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(3))
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::PointBorder)))
            );


            auto cs = renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                .SetType(ShaderType::Compute)
                .SetMode(ShaderMode::SM_6_6)
                .SetEnterPoint("SSAOCS")
                .SetFilename("/EngineShaders/Common/Passes/SSAO.hlsl"));
            m_SSAOPipeline = device->CreateComputePipeline(ComputePipelineDesc()
                .SetComputeShader(cs)
                .AddBindingLayout(m_SSAOBindingLayout, 0));

            auto blurCs = renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc()
                .SetType(ShaderType::Compute)
                .SetMode(ShaderMode::SM_6_6)
                .SetEnterPoint("SSAOBlurCS")
                .SetFilename("/EngineShaders/Common/Passes/SSAOBlur.hlsl"));
            m_BlurPipeline = device->CreateComputePipeline(ComputePipelineDesc()
                .SetComputeShader(blurCs)
                .AddBindingLayout(m_BlurBindingLayout, 0));
            
            const Viewport& viewport = renderer.GetCamera().GetViewPort();
            OnResize(renderer, viewport.Width(), viewport.Height());

        }

        void Setup(RenderGraphBuilder& builder)
        {
            const auto& frame = builder.GetFrame();
            const uint32_t width = std::max(frame.viewportWidth / 2u, 1u);
            const uint32_t height = std::max(frame.viewportHeight / 2u, 1u);
            m_NormalHandle = m_Geometry.GetNormalHandle();
            m_DepthHandle = m_Geometry.GetDepthHandle();

            m_SSAOHandle = builder.CreateTexture({
                TextureDesc()
                    .SetWidth(width)
                    .SetHeight(height)
                    .SetFormat(Format::R32_FLOAT)
                    .SetInitialState(ResourceStates::UnorderedAccess)
                    .SetIsUAV(true)
                    .SetDebugName("FrameGraph.SSAO"),
                "SSAO",
                RGResourceKind::Transient,
                ResourceStates::UnorderedAccess,
                ResourceStates::Unknown });
            m_SSAOTempHandle = builder.CreateTexture({
                TextureDesc()
                    .SetWidth(width)
                    .SetHeight(height)
                    .SetFormat(Format::R32_FLOAT)
                    .SetInitialState(ResourceStates::UnorderedAccess)
                    .SetIsUAV(true)
                    .SetDebugName("FrameGraph.SSAOTemp"),
                "SSAOTemp",
                RGResourceKind::Transient,
                ResourceStates::UnorderedAccess,
                ResourceStates::Unknown });
            m_NoiseHandle = builder.ImportTexture(
                RenderResource::GetInstance().GetNoiseTexture(),
                "SSAO.Noise",
                ResourceStates::Common,
                ResourceStates::Common);

            builder.Write(m_SSAOHandle, ResourceStates::UnorderedAccess);
            builder.Write(m_SSAOTempHandle, ResourceStates::UnorderedAccess);
            // Compute 队列使用 Common 作为只读状态，避免 PIXEL/NON_PIXEL
            // 组合状态在 D3D12 Compute 列表中被过滤后与跟踪状态分叉。
            builder.Read(m_NormalHandle, ResourceStates::Common);
            builder.Read(m_DepthHandle, ResourceStates::Common);
            builder.Read(m_NoiseHandle, ResourceStates::Common);
        }

        RGTextureHandle GetSSAOHandle() const noexcept { return m_SSAOHandle; }

        void ExecutePass(RenderGraphContext& ctx)
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            cmdList.SetEnableAutomaticBarriers(false);
            auto ssaoTexture = ctx.GetTexture(m_SSAOHandle);
            auto tempTexture = ctx.GetTexture(m_SSAOTempHandle);
            auto normalTexture = ctx.GetTexture(m_NormalHandle);
            auto depthTexture = ctx.GetTexture(m_DepthHandle);
            auto noiseTexture = ctx.GetTexture(m_NoiseHandle);
            if (ssaoTexture == nullptr || tempTexture == nullptr
                || normalTexture == nullptr || depthTexture == nullptr
                || noiseTexture == nullptr) {
                return;
            }
            EnsureBindings(
                renderer.GetDevice(),
                ssaoTexture,
                tempTexture,
                normalTexture,
                depthTexture,
                noiseTexture);

            if(sm_Settings.enable){
                ShaderResource::SSAOConstants ssaoConstants{};
                ssaoConstants.proj = Math::Matrix4::Transpose(
                    TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex()));
                ssaoConstants.projInv = Math::Matrix4::Inverse(ssaoConstants.proj);
                ssaoConstants.sampleCount = std::min(sm_Settings.sampleCount, 14u);
                ssaoConstants.occlusionRadius = sm_Settings.occlusionRadius;
                ssaoConstants.ssaoThreshold = sm_Settings.occlusionThreshold;
                ssaoConstants.fadeEnd = sm_Settings.fadeEnd;
                ssaoConstants.contrast = sm_Settings.contrast;
                cmdList.WriteBuffer(m_SSAOConstants, &ssaoConstants, sizeof(ssaoConstants));

                // SSAO 的 UnorderedAccess 状态由 graph 按 Setup 声明在其录制前 Require
                cmdList.SetComputeState(ComputeState()
                    .SetPipeline(m_SSAOPipeline)
                    .AddBindingSet(m_SSAOBindingSet));
                auto groupX = Math::DivideByMultiple(ssaoTexture->GetDesc().width, 16u);
                auto groupY = Math::DivideByMultiple(ssaoTexture->GetDesc().height, 16u);
                cmdList.Dispatch(groupX, groupY, 1);

                BlurSSAO(renderer, &cmdList, ssaoTexture, tempTexture);
            }
            else if(m_PreEnable){
                cmdList.ClearTextureFloat(ssaoTexture, AllSubresources, Color{1,1,1,1});
            }
            m_PreEnable = sm_Settings.enable;
            cmdList.SetEnableAutomaticBarriers(true);
        }

        CommandQueueType GetQueueType() const noexcept { return CommandQueueType::Compute; }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
        {
            m_SSAOBindingSet = nullptr;
            m_BlurToSSAOBindingSet = nullptr;
            m_BlurToTmpBindingSet = nullptr;
            m_BindingSetCache.clear();
        }

    private:
        void EnsureBindings(
            IDevice* device,
            ITexture* ssao,
            ITexture* temp,
            ITexture* normal,
            ITexture* depth,
            ITexture* noise)
        {
            auto& renderRes = RenderResource::GetInstance();
            // SSAO 输入来自多帧瞬态池，按实际物理资源组合缓存三组 BindingSet。
            const auto cached = std::find_if(
                m_BindingSetCache.begin(),
                m_BindingSetCache.end(),
                [&](const BindingCacheEntry& entry) {
                    return entry.ssao == ssao
                        && entry.ssaoTemp == temp
                        && entry.normal == normal
                        && entry.depth == depth
                        && entry.noise == noise;
                });
            if (cached != m_BindingSetCache.end()) {
                m_SSAOBindingSet = cached->ssaoBindingSet;
                m_BlurToSSAOBindingSet = cached->blurToSSAOBindingSet;
                m_BlurToTmpBindingSet = cached->blurToTmpBindingSet;
                return;
            }

            auto ssaoBindingSet = device->CreateBindingSet(BindingSetDesc()
                .AddItem(BindingSetItem::Texture_UAV(0, ssao))
                .AddItem(BindingSetItem::Texture_SRV(0, normal))
                .AddItem(BindingSetItem::Texture_SRV(1, depth))
                .AddItem(BindingSetItem::Texture_SRV(2, noise))
                .AddItem(BindingSetItem::Sampler(size_t(SamplerSlot::PointWrap), renderRes.GetCommonSampler(SamplerSlot::PointWrap)))
                .AddItem(BindingSetItem::Sampler(size_t(SamplerSlot::LinearBorder), renderRes.GetCommonSampler(SamplerSlot::LinearBorder)))
                .AddItem(BindingSetItem::ConstantBuffer(0, m_SSAOConstants)),
                m_SSAOBindingLayout);

            auto blurBindingSetDesc = BindingSetDesc()
                .AddItem(BindingSetItem::ConstantBuffer(0, m_BlurConstants))
                .AddItem(BindingSetItem::Texture_SRV(1, normal))
                .AddItem(BindingSetItem::Texture_SRV(2, depth))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(3, m_BlurWeights))
                .AddItem(BindingSetItem::Sampler(size_t(SamplerSlot::PointBorder), renderRes.GetCommonSampler(SamplerSlot::PointBorder)));
            auto blurToSSAOBindingSet = device->CreateBindingSet(BindingSetDesc(blurBindingSetDesc)
                .AddItem(BindingSetItem::Texture_UAV(0, ssao))
                .AddItem(BindingSetItem::Texture_SRV(0, temp)),
                m_BlurBindingLayout);
            auto blurToTmpBindingSet = device->CreateBindingSet(BindingSetDesc(blurBindingSetDesc)
                .AddItem(BindingSetItem::Texture_UAV(0, temp))
                .AddItem(BindingSetItem::Texture_SRV(0, ssao)),
                m_BlurBindingLayout);

            m_SSAOBindingSet = ssaoBindingSet;
            m_BlurToSSAOBindingSet = blurToSSAOBindingSet;
            m_BlurToTmpBindingSet = blurToTmpBindingSet;
            m_BindingSetCache.push_back({
                ssao,
                temp,
                normal,
                depth,
                noise,
                ssaoBindingSet,
                blurToSSAOBindingSet,
                blurToTmpBindingSet });
        }

        void BlurSSAO(
            GraphicsRenderer& renderer,
            ICommandList* cmdList,
            ITexture* ssao,
            ITexture* temp)
        {
            if(sm_Settings.blurRadius < 1) 
                return;

            if(sm_Settings.blurRadius != m_PreBlurRadius){
                sm_Settings.blurRadius = std::min(sm_Settings.blurRadius, sm_MaxBlurRadius);
                std::vector<float> weights = CalculGaussWeights(sm_Settings.blurRadius);
                cmdList->WriteBuffer(m_BlurWeights, weights.data(), sizeof(float) * weights.size());
                m_PreBlurRadius = sm_Settings.blurRadius;
            }

            ShaderResource::SSAOBlurConstants blurConstants{};
            blurConstants.proj = Math::Matrix4::Transpose(
                TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex()));
            blurConstants.blurRadius = sm_Settings.blurRadius;
            for(int i = 0; i < sm_Settings.blurCount; ++i){
                blurConstants.isHorizontal = true;
                cmdList->WriteBuffer(m_BlurConstants, &blurConstants, sizeof(blurConstants));
                
                cmdList->SetTextureState(ssao, AllSubresources, ResourceStates::Common);
                cmdList->SetTextureState(temp, AllSubresources, ResourceStates::UnorderedAccess);
                cmdList->SetComputeState(ComputeState()
                    .SetPipeline(m_BlurPipeline)
                    .AddBindingSet(m_BlurToTmpBindingSet));
                uint32_t groupX = Math::Align(temp->GetDesc().width, sm_ThreadSize) / sm_ThreadSize;
                cmdList->Dispatch(groupX, temp->GetDesc().height, 1);

                blurConstants.isHorizontal = false;
                cmdList->WriteBuffer(m_BlurConstants, &blurConstants, sizeof(blurConstants));
                cmdList->SetTextureState(temp, AllSubresources, ResourceStates::Common);
                cmdList->SetTextureState(ssao, AllSubresources, ResourceStates::UnorderedAccess);
                cmdList->SetComputeState(ComputeState()
                    .SetPipeline(m_BlurPipeline)
                    .AddBindingSet(m_BlurToSSAOBindingSet));
                groupX = Math::Align(temp->GetDesc().height, sm_ThreadSize) / sm_ThreadSize;
                cmdList->Dispatch(groupX, ssao->GetDesc().width, 1);
            }
        }

        float GaussFunction(float x, float sigma) const
        {
            return std::exp(- x * x / (2 * sigma * sigma));
        }

        std::vector<float> CalculGaussWeights(int blurRadius) const
        {
            // 取 2 sigma 范围，计算高斯核范围
            float sigma = (float)blurRadius / 2.0f;

            // 计算权重
            float weightSum = 0;
            std::vector<float> ret(2 * blurRadius + 1);
            for (int i = -int(blurRadius); i <= blurRadius; ++i) {
                ret[i + blurRadius] = GaussFunction(i, sigma);
                weightSum += ret[i + blurRadius];
            }
            
            float invWeightSum = 1 / weightSum;
            for (auto& weight : ret) {
                weight *= invWeightSum;
            }

            return ret;
        }


    public:
        inline static constexpr uint32_t sm_MaxBlurRadius = 5;
        inline static SSAOSettings sm_Settings{};
        inline static TimerQueryHandle sm_TimerQuery{};

    private:
        inline static constexpr uint32_t sm_ThreadSize = 256;

        BufferHandle m_SSAOConstants;
        BufferHandle m_BlurConstants;
        BufferHandle m_BlurWeights;

        BindingLayoutHandle m_SSAOBindingLayout;
        BindingLayoutHandle m_BlurBindingLayout;

        BindingSetHandle m_SSAOBindingSet;
        BindingSetHandle m_BlurToSSAOBindingSet;
        BindingSetHandle m_BlurToTmpBindingSet;

        ComputePipelineHandle m_SSAOPipeline;
        ComputePipelineHandle m_BlurPipeline;

        bool m_PreEnable = true;
        uint32_t m_PreBlurRadius = 0;

        const ISceneGeometryProvider& m_Geometry;
        RGTextureHandle m_SSAOHandle{};
        RGTextureHandle m_SSAOTempHandle{};
        RGTextureHandle m_NormalHandle{};
        RGTextureHandle m_DepthHandle{};
        RGTextureHandle m_NoiseHandle{};

        struct BindingCacheEntry
        {
            ITexture* ssao = nullptr;
            ITexture* ssaoTemp = nullptr;
            ITexture* normal = nullptr;
            ITexture* depth = nullptr;
            ITexture* noise = nullptr;
            BindingSetHandle ssaoBindingSet{};
            BindingSetHandle blurToSSAOBindingSet{};
            BindingSetHandle blurToTmpBindingSet{};
        };
        std::vector<BindingCacheEntry> m_BindingSetCache{};
    };

} // namespace DSM


#endif // !__SSAOPASS_H__
