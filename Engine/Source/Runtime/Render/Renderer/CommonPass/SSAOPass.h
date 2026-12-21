#pragma once
#ifndef __SSAOPASS_H__
#define __SSAOPASS_H__

#include "RenderResource.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphContext.h"
#include "Runtime/Render/Renderer/RenderPassInterfaces.h"
#include "TaaPass.h"

namespace DSM {
    static_assert(sizeof(ShaderResource::SSAOConstants) == 160);
    static_assert(sizeof(ShaderResource::SSAOBlurConstants) == 96);

    struct SSAOSettings
    {
        uint32_t sampleCount = 16;
        float occlusionRadius = 0.4f;
        float depthBias = 0.02f;
        uint32_t contrast = 1; // 调试阶段先显示原始 AO
        uint32_t blurRadius = 3; // 模糊半径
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

            // SSAO 主 Pass 使用点采样读取半分辨率中心输入和屏幕空间遮挡。
            m_SSAOBindingLayout = device->CreateBindingLayout(BindingLayoutDesc()
                .SetVisibility(ShaderType::Compute)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::Texture_UAV(0))
                .AddItem(BindingLayoutItem::Texture_SRV(0))
                .AddItem(BindingLayoutItem::Texture_SRV(1))
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::PointClamp))));

            // 模糊读取 AO、法线和全分辨率深度。
            m_BlurBindingLayout = device->CreateBindingLayout(BindingLayoutDesc()
                .SetVisibility(ShaderType::Compute)
                .AddItem(BindingLayoutItem::VolatileConstantBuffer(0))
                .AddItem(BindingLayoutItem::Texture_UAV(0))
                .AddItem(BindingLayoutItem::Texture_SRV(0))
                .AddItem(BindingLayoutItem::Texture_SRV(1))
                .AddItem(BindingLayoutItem::Texture_SRV(2))
                .AddItem(BindingLayoutItem::StructuredBuffer_SRV(3))
                .AddItem(BindingLayoutItem::Sampler(uint32_t(SamplerSlot::PointBorder))));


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
            const uint32_t width = std::max(frame.renderWidth / 2u, 1u);
            const uint32_t height = std::max(frame.renderHeight / 2u, 1u);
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
            m_SSAOConstants = builder.GetPersistentBuffer(
                "SSAO.Constants",
                BufferDesc()
                    .SetByteSize(sizeof(ShaderResource::SSAOConstants))
                    .SetIsConstantBuffer(true)
                    .SetIsVolatile(true)
                    .SetInitialState(ResourceStates::ShaderResource)
                    .SetDebugName("FrameGraph.SSAO.Constants"));
            m_BlurConstants = builder.GetPersistentBuffer(
                "SSAO.BlurConstants",
                BufferDesc()
                    .SetByteSize(sizeof(ShaderResource::SSAOBlurConstants))
                    .SetIsConstantBuffer(true)
                    .SetIsVolatile(true)
                    .SetInitialState(ResourceStates::ShaderResource)
                    .SetDebugName("FrameGraph.SSAO.BlurConstants"));
            m_BlurWeights = builder.GetPersistentBuffer(
                "SSAO.BlurWeights",
                BufferDesc()
                    .SetByteSize(sizeof(float) * (sm_MaxBlurRadius * 2 + 1))
                    .SetStructStride(sizeof(float))
                    .SetDebugName("FrameGraph.SSAO.BlurWeights"));

            builder.Write(m_SSAOHandle, ResourceStates::UnorderedAccess);
            builder.Write(m_SSAOTempHandle, ResourceStates::UnorderedAccess);
            builder.Write(m_SSAOConstants, ResourceStates::ShaderResource);
            builder.Write(m_BlurConstants, ResourceStates::ShaderResource);
            builder.Write(m_BlurWeights, ResourceStates::ShaderResource);
            // Compute 队列使用 Common 作为只读状态，避免 PIXEL/NON_PIXEL
            // 组合状态在 D3D12 Compute 列表中被过滤后与跟踪状态分叉。
            builder.Read(m_NormalHandle, ResourceStates::Common);
            builder.Read(m_DepthHandle, ResourceStates::Common);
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
            auto ssaoConstantsBuffer = ctx.GetBuffer(m_SSAOConstants);
            auto blurConstantsBuffer = ctx.GetBuffer(m_BlurConstants);
            auto blurWeightsBuffer = ctx.GetBuffer(m_BlurWeights);
            if (ssaoTexture == nullptr || tempTexture == nullptr
                || normalTexture == nullptr || depthTexture == nullptr
                || ssaoConstantsBuffer == nullptr
                || blurConstantsBuffer == nullptr || blurWeightsBuffer == nullptr) {
                return;
            }
            EnsureBindings(
                renderer.GetDevice(),
                ssaoTexture,
                tempTexture,
                normalTexture,
                depthTexture,
                ssaoConstantsBuffer,
                blurConstantsBuffer,
                blurWeightsBuffer);

            if(sm_Settings.enable){
                ShaderResource::SSAOConstants ssaoConstants{};
                ssaoConstants.proj = Math::Matrix4::Transpose(
                    TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex()));
                ssaoConstants.projInv = Math::Matrix4::Inverse(ssaoConstants.proj);
                ssaoConstants.sampleCount = float(std::min(sm_Settings.sampleCount, sm_MaxSampleCount));
                ssaoConstants.occlusionRadius = sm_Settings.occlusionRadius;
                ssaoConstants.depthBias = sm_Settings.depthBias;
                ssaoConstants.contrast = sm_Settings.contrast;
                ssaoConstants.isReversedZ = renderer.GetCamera().IsReversedZ() ? 1u : 0u;
                cmdList.WriteBuffer(ssaoConstantsBuffer, &ssaoConstants, sizeof(ssaoConstants));

                // SSAO 的 UnorderedAccess 状态由 graph 按 Setup 声明在其录制前 Require
                cmdList.SetComputeState(ComputeState()
                    .SetPipeline(m_SSAOPipeline)
                    .AddBindingSet(m_SSAOBindingSet));
                auto groupX = Math::DivideByMultiple(ssaoTexture->GetDesc().width, 16u);
                auto groupY = Math::DivideByMultiple(ssaoTexture->GetDesc().height, 16u);
                cmdList.Dispatch(groupX, groupY, 1);

                BlurSSAO(
                    renderer,
                    &cmdList,
                    ssaoTexture,
                    tempTexture,
                    blurConstantsBuffer,
                    blurWeightsBuffer);
            }
            else if(m_PreEnable){
                cmdList.ClearTextureFloat(ssaoTexture, AllSubresources, Color{1,0,0,0});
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
            m_PreBlurWeightsBuffer = nullptr;
        }

    private:
        void EnsureBindings(
            IDevice* device,
            ITexture* ssao,
            ITexture* temp,
            ITexture* normal,
            ITexture* depth,
            IBuffer* ssaoConstants,
            IBuffer* blurConstants,
            IBuffer* blurWeights)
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
                        && entry.ssaoConstants == ssaoConstants
                        && entry.blurConstants == blurConstants
                        && entry.blurWeights == blurWeights;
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
                .AddItem(BindingSetItem::Sampler(size_t(SamplerSlot::PointClamp), renderRes.GetCommonSampler(SamplerSlot::PointClamp)))
                .AddItem(BindingSetItem::ConstantBuffer(0, ssaoConstants)),
                m_SSAOBindingLayout);

            auto blurBindingSetDesc = BindingSetDesc()
                .AddItem(BindingSetItem::ConstantBuffer(0, blurConstants))
                .AddItem(BindingSetItem::Texture_SRV(1, normal))
                .AddItem(BindingSetItem::Texture_SRV(2, depth))
                .AddItem(BindingSetItem::StructuredBuffer_SRV(3, blurWeights))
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
                ssaoConstants,
                blurConstants,
                blurWeights,
                ssaoBindingSet,
                blurToSSAOBindingSet,
                blurToTmpBindingSet });
        }

        void BlurSSAO(
            GraphicsRenderer& renderer,
            ICommandList* cmdList,
            ITexture* ssao,
            ITexture* temp,
            IBuffer* blurConstantsBuffer,
            IBuffer* blurWeightsBuffer)
        {
            if(sm_Settings.blurRadius < 1) 
                return;

            if(sm_Settings.blurRadius != m_PreBlurRadius
                || m_PreBlurWeightsBuffer != blurWeightsBuffer){
                sm_Settings.blurRadius = std::min(sm_Settings.blurRadius, sm_MaxBlurRadius);
                std::vector<float> weights = CalculGaussWeights(sm_Settings.blurRadius);
                cmdList->SetEnableAutomaticBarriers(true);
                cmdList->WriteBuffer(
                    blurWeightsBuffer,
                    weights.data(),
                    sizeof(float) * weights.size());
                cmdList->SetBufferState(blurWeightsBuffer, ResourceStates::ShaderResource);
                cmdList->SetEnableAutomaticBarriers(false);
                m_PreBlurRadius = sm_Settings.blurRadius;
                m_PreBlurWeightsBuffer = blurWeightsBuffer;
            }

            ShaderResource::SSAOBlurConstants blurConstants{};
            blurConstants.proj = Math::Matrix4::Transpose(
                TaaPass::GetJitteredProjection(renderer.GetCamera(), renderer.GetFrameIndex()));
            blurConstants.blurRadius = float(sm_Settings.blurRadius);
            blurConstants.depthSigma = std::max(
                sm_Settings.depthBias, sm_Settings.occlusionRadius * 0.25f);
            blurConstants.normalPower = 8.0f;
            blurConstants.isReversedZ = renderer.GetCamera().IsReversedZ() ? 1u : 0u;
            blurConstants.depthBias = sm_Settings.depthBias;
            for(int i = 0; i < sm_Settings.blurCount; ++i){
                blurConstants.isHorizontal = 1u;
                cmdList->WriteBuffer(blurConstantsBuffer, &blurConstants, sizeof(blurConstants));
                
                cmdList->SetTextureState(ssao, AllSubresources, ResourceStates::Common);
                cmdList->SetTextureState(temp, AllSubresources, ResourceStates::UnorderedAccess);
                cmdList->SetComputeState(ComputeState()
                    .SetPipeline(m_BlurPipeline)
                    .AddBindingSet(m_BlurToTmpBindingSet));
                uint32_t groupX = Math::Align(temp->GetDesc().width, sm_ThreadSize) / sm_ThreadSize;
                cmdList->Dispatch(groupX, temp->GetDesc().height, 1);

                blurConstants.isHorizontal = 0u;
                cmdList->WriteBuffer(blurConstantsBuffer, &blurConstants, sizeof(blurConstants));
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
        inline static constexpr uint32_t sm_MaxSampleCount = 16;
        inline static constexpr uint32_t sm_MaxBlurRadius = 5;
        inline static SSAOSettings sm_Settings{};
        inline static TimerQueryHandle sm_TimerQuery{};

    private:
        inline static constexpr uint32_t sm_ThreadSize = 256;

        RGBufferHandle m_SSAOConstants{};
        RGBufferHandle m_BlurConstants{};
        RGBufferHandle m_BlurWeights{};

        BindingLayoutHandle m_SSAOBindingLayout;
        BindingLayoutHandle m_BlurBindingLayout;

        BindingSetHandle m_SSAOBindingSet;
        BindingSetHandle m_BlurToSSAOBindingSet;
        BindingSetHandle m_BlurToTmpBindingSet;

        ComputePipelineHandle m_SSAOPipeline;
        ComputePipelineHandle m_BlurPipeline;

        bool m_PreEnable = true;
        uint32_t m_PreBlurRadius = 0;
        IBuffer* m_PreBlurWeightsBuffer = nullptr;

        const ISceneGeometryProvider& m_Geometry;
        RGTextureHandle m_SSAOHandle{};
        RGTextureHandle m_SSAOTempHandle{};
        RGTextureHandle m_NormalHandle{};
        RGTextureHandle m_DepthHandle{};

        struct BindingCacheEntry
        {
            ITexture* ssao = nullptr;
            ITexture* ssaoTemp = nullptr;
            ITexture* normal = nullptr;
            ITexture* depth = nullptr;
            IBuffer* ssaoConstants = nullptr;
            IBuffer* blurConstants = nullptr;
            IBuffer* blurWeights = nullptr;
            BindingSetHandle ssaoBindingSet{};
            BindingSetHandle blurToSSAOBindingSet{};
            BindingSetHandle blurToTmpBindingSet{};
        };
        std::vector<BindingCacheEntry> m_BindingSetCache{};
    };

} // namespace DSM


#endif // !__SSAOPASS_H__
