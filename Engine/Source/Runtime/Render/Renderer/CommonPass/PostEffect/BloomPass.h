#pragma once
#ifndef __BLOOMPASS_H__
#define __BLOOMPASS_H__

#include "PostEffectManager.h"
#include "Runtime/RenderCore/Shader/ShaderCache.h"
#include "Runtime/Math/MathCommon.h"
#include "Runtime/Render/Renderer/CommonPass/GaussianBlurPass.h"

#include <algorithm>
#include <vector>

namespace DSM{
    struct BloomSettings
    {
        float threshold = 0.8f;
        uint32_t blurRadius = 3;
        uint32_t blurCount = 3;
    };


    class BloomPass : public IPostEffect
    {
    public:
        BloomPass(GraphicsRenderer& renderer)
            : m_GaussianBlurPass(std::make_unique<GaussianBlurPass>(renderer))
        {
            auto device = renderer.GetDevice();
            auto bindingLayout = device->CreateBindingLayout(BindingLayoutDesc()
                .SetVisibility(ShaderType::Compute)
                .AddItem(BindingLayoutItem::PushConstants(0, sizeof(float)))
                .AddItem(BindingLayoutItem::Texture_UAV(0))
                .AddItem(BindingLayoutItem::Texture_SRV(0)));
            
            auto createShader = [&](const auto& enter, const auto& name){
                return renderer.GetShaderCache().GetOrThrow(ShaderCompileDesc{}
                    .SetType(ShaderType::Compute)
                    .SetMode(ShaderMode::SM_6_6)
                    .SetFilename("/EngineShaders/Common/Passes/PostEffect/Bloom.hlsl")
                    .SetEnterPoint(enter));
            };
        
            m_ExtractPipeline = device->CreateComputePipeline(ComputePipelineDesc{}
                .AddBindingLayout(bindingLayout, 0)
                .SetComputeShader(createShader("BloomExtractCS", "Bloom Extract Compute Shader")));
            m_CompositePipeline = device->CreateComputePipeline(ComputePipelineDesc{}
                .AddBindingLayout(bindingLayout, 0)
                .SetComputeShader(createShader("BloomCompositeCS", "Bloom Composite Compute Shader")));
        }

        void SetSettings(const BloomSettings& settings) { m_Settings = settings; }

        void Record(GraphicsRenderer& renderer, ICommandList* cmdList, float deltaTime, ITexture* srcTex, ITexture* dstTex) override
        {
            auto device = renderer.GetDevice();
            // PostEffect 的 src/dst 也来自多帧池，按物理纹理组合缓存 BindingSet。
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
                auto bindingSet = device->CreateBindingSet(BindingSetDesc()
                    .AddItem(BindingSetItem::PushConstants(0, sizeof(float)))
                    .AddItem(BindingSetItem::Texture_UAV(0, dstTex))
                    .AddItem(BindingSetItem::Texture_SRV(0, srcTex)),
                    m_ExtractPipeline->GetDesc().bindingLayouts[0]);
                m_BindingSet = bindingSet;
                m_BindingSetCache.push_back({ srcTex, dstTex, bindingSet });
            }

            cmdList->SetTextureState(srcTex, AllSubresources, ResourceStates::ShaderResource);
            cmdList->SetTextureState(dstTex, AllSubresources, ResourceStates::UnorderedAccess);
            
            cmdList->SetComputeState(ComputeState()
                .SetPipeline(m_ExtractPipeline)
                .AddBindingSet(m_BindingSet));
            cmdList->SetPushConstants(&m_Settings.threshold, sizeof(float));
            uint32_t groupX = Math::DivideByMultiple(srcTex->GetDesc().width, sm_ThreadSize);
            uint32_t groupY = Math::DivideByMultiple(srcTex->GetDesc().height, sm_ThreadSize);
            cmdList->Dispatch(groupX, groupY);

            GaussianBlurSettings blurSettings{m_Settings.blurRadius, m_Settings.blurCount};
            m_GaussianBlurPass->BlurTexture(renderer, cmdList, dstTex, blurSettings);

            cmdList->SetTextureState(dstTex, AllSubresources, ResourceStates::UnorderedAccess);

            cmdList->SetComputeState(ComputeState()
                .SetPipeline(m_CompositePipeline)
                .AddBindingSet(m_BindingSet));
            cmdList->Dispatch(groupX, groupY);

            (void)deltaTime;
        }

    private:
        static constexpr uint32_t sm_MaxBlurRadius = 15;
        static constexpr uint32_t sm_ThreadSize = 8;

        BloomSettings m_Settings{};
        
        ComputePipelineHandle m_ExtractPipeline{};
        ComputePipelineHandle m_CompositePipeline{};
        
        struct BindingCacheEntry
        {
            ITexture* src = nullptr;
            ITexture* dst = nullptr;
            BindingSetHandle bindingSet{};
        };

        std::vector<BindingCacheEntry> m_BindingSetCache{};
        BindingSetHandle m_BindingSet{};
        
        std::unique_ptr<GaussianBlurPass> m_GaussianBlurPass{};
    };
}


#endif // __BLOOMPASS_H__
