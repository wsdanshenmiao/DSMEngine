#pragma once
#ifndef __TONEMAPPINGPASS_H__
#define __TONEMAPPINGPASS_H__

#include "PostEffectManager.h"
#include "Shader/ShaderCache.h"
#include "MathCommon.h"
#include "Shaders/Common/ResourceData.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace DSM {
enum class ToneMappingType
{
    Reinhard = 0,
    ReinhardExtended,
    ACESFitted,
    ACEAApprox,
    Uncharted2,
    ToneMappingCount
};

struct ToneMappingSettings
{
    ToneMappingType method = ToneMappingType::ACESFitted;
    float exposure = 1.0f;
    float whitePoint = 11.2f; // 仅在使用 ReinhardExtended 时有效
    bool gammaCorrection = false;
};

class ToneMappingPass : public IPostEffect
{
public:
    ToneMappingPass(GraphicsRenderer& renderer)
    {
        m_Priority = std::numeric_limits<size_t>::max();

        auto device = renderer.GetDevice();
        auto bindingLayout = device->CreateBindingLayout(
            BindingLayoutDesc()
                .SetVisibility(ShaderType::Compute)
                .AddItem(BindingLayoutItem::PushConstants(0, sizeof(ToneMappingConstants)))
                .AddItem(BindingLayoutItem::Texture_UAV(0))
                .AddItem(BindingLayoutItem::Texture_SRV(0)));

        for (uint32_t i = 0; i < (size_t)ToneMappingType::ToneMappingCount * 2; ++i) {
            auto byteCodeDesc = ShaderCompileDesc()
                                    .SetType(ShaderType::Compute)
                                    .SetMode(ShaderMode::SM_6_6)
                                    .SetFilename(
                                        "/EngineShaders/Common/Passes/PostEffect/ToneMapping.hlsl")
                                    .SetEnterPoint("ToneMappingCS")
                                    .AddDefine("TONEMAP_TYPE", std::to_string(i));
            if (i < (size_t)ToneMappingType::ToneMappingCount) {
                byteCodeDesc.AddDefine("TONEMAP_APPLY_GAMMA", "1");
            }
            auto cs = renderer.GetShaderCache().GetOrThrow(byteCodeDesc);

            m_Pipelines[i] = device->CreateComputePipeline(
                ComputePipelineDesc{}.AddBindingLayout(bindingLayout, 0).SetComputeShader(cs));
        }
    }

    void SetSettings(const ToneMappingSettings& settings) { m_Settings = settings; }

    void Record(
        GraphicsRenderer& renderer,
        ICommandList* cmdList,
        float deltaTime,
        ITexture* srcTex,
        ITexture* dstTex) override
    {
        auto device = renderer.GetDevice();
        // 输入/输出纹理随 frame slot 轮换，不能只缓存上一组。
        const auto cached = std::find_if(
            m_BindingSetCache.begin(),
            m_BindingSetCache.end(),
            [&](const BindingCacheEntry& entry) {
                return entry.src == srcTex && entry.dst == dstTex;
            });
        if (cached != m_BindingSetCache.end()) {
            m_BindingSet = cached->bindingSet;
        }
        else {
            auto bindingSet = device->CreateBindingSet(
                BindingSetDesc()
                    .AddItem(BindingSetItem::PushConstants(0, sizeof(ToneMappingConstants)))
                    .AddItem(BindingSetItem::Texture_UAV(0, dstTex))
                    .AddItem(BindingSetItem::Texture_SRV(0, srcTex)),
                m_Pipelines[0]->GetDesc().bindingLayouts[0]);
            m_BindingSet = bindingSet;
            m_BindingSetCache.push_back({srcTex, dstTex, bindingSet});
        }

        cmdList->SetTextureState(srcTex, AllSubresources, ResourceStates::NonPixelShaderResource);
        cmdList->SetTextureState(dstTex, AllSubresources, ResourceStates::UnorderedAccess);

        int methodIndex = std::min(
            int(m_Settings.method),
            (int)ToneMappingType::ToneMappingCount - 1);
        if (!m_Settings.gammaCorrection) {
            methodIndex += (size_t)ToneMappingType::ToneMappingCount;
        }
        cmdList->SetComputeState(
            ComputeState().SetPipeline(m_Pipelines[methodIndex]).AddBindingSet(m_BindingSet));

        ToneMappingConstants toneMappingConstants = {m_Settings.exposure, m_Settings.whitePoint};
        cmdList->SetPushConstants(&toneMappingConstants, sizeof(ToneMappingConstants));

        uint32_t groupX = Math::DivideByMultiple(srcTex->GetDesc().width, sm_ThreadSize);
        uint32_t groupY = Math::DivideByMultiple(srcTex->GetDesc().height, sm_ThreadSize);
        cmdList->BeginEvent("PostEffect.ToneMapping");
        cmdList->Dispatch(groupX, groupY);
        cmdList->EndEvent();

        (void)deltaTime;
    }

private:
    struct ToneMappingConstants
    {
        float exposure;
        float whitePoint; // 仅在使用 ReinhardExtended 时有效
    };

    static constexpr uint32_t sm_ThreadSize = 8;

    ToneMappingSettings m_Settings{};
    std::array<ComputePipelineHandle, (size_t)ToneMappingType::ToneMappingCount * 2> m_Pipelines{};

    struct BindingCacheEntry
    {
        ITexture* src = nullptr;
        ITexture* dst = nullptr;
        BindingSetHandle bindingSet{};
    };

    std::vector<BindingCacheEntry> m_BindingSetCache{};
    BindingSetHandle m_BindingSet{};
};
} // namespace DSM

#endif // __TONEMAPPINGPASS_H__
