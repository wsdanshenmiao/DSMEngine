#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __POSTEFFECTMANAGER_H__
#define __POSTEFFECTMANAGER_H__

#include "Runtime/Core/DSMEngineAPI.h"
#include "Runtime/Render/Renderer/CommonPass/RenderResource.h"

namespace DSM {
    class BloomPass;
    class ToneMappingPass;

    struct IPostEffect
    {
        virtual ~IPostEffect() = default;
        virtual void Record(
            GraphicsRenderer& renderer, 
            ICommandList* cmdList, 
            float deltaTime, 
            ITexture* srcTex, 
            ITexture* dstTex) = 0;

        bool m_Enable = true;
        size_t m_Priority = 0; // 后处理执行顺序，数值越小优先执行
    };

    class DSM_RUNTIME_API PostEffectManager final
    {
    public:
        PostEffectManager(GraphicsRenderer& renderer);
        PostEffectManager(const PostEffectManager&) = delete;
        PostEffectManager& operator=(const PostEffectManager&) = delete;

        void AddPostEffect(std::unique_ptr<IPostEffect> postEffect);
        void Setup(RenderGraphBuilder& builder);
        void ExecutePass(RenderGraphContext& context);
        // 后处理依赖 TAA 最终颜色，放回 Graphics 可避免一次无收益的 Compute Join。
        CommandQueueType GetQueueType() const noexcept { return CommandQueueType::Graphics; }
        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height);

        inline static bool sm_Enable = true;
        
    private:
        std::vector<std::unique_ptr<IPostEffect>> m_PostEffects;
        // 每帧只收集启用的效果，复用容器避免热路径分配。
        std::vector<IPostEffect*> m_EnabledEffects;
        RGTextureHandle m_InputHandle{};
        RGTextureHandle m_OutputHandle{};
        RGTextureHandle m_Temp0Handle{};
        RGTextureHandle m_Temp1Handle{};
        BloomPass* m_Bloom = nullptr;
        ToneMappingPass* m_ToneMapping = nullptr;
    };
}


#endif // __POSTEFFECTMANAGER_H__
