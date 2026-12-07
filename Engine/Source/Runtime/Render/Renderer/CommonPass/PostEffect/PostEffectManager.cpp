#include "PostEffectManager.h"
#include "BloomPass.h"
#include "ToneMappingPass.h"
#include "Runtime/Render/Renderer/CommonPass/MipmapPass.h"
#include "Runtime/Render/Renderer/CommonPass/GaussianBlurPass.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"

#include <cmath>

namespace DSM{
    PostEffectManager::PostEffectManager(GraphicsRenderer& renderer)
    {
        AddPostEffect(std::make_unique<BloomPass>(renderer));
        AddPostEffect(std::make_unique<ToneMappingPass>(renderer));
    }

    void PostEffectManager::AddPostEffect(std::unique_ptr<IPostEffect> postEffect)
    {
        DSM_CORE_ASSERT(postEffect != nullptr, "Post effect cannot be null");
        m_PostEffects.push_back(std::move(postEffect));
        m_EnabledEffects.reserve(m_PostEffects.size());

        std::sort(m_PostEffects.begin(), m_PostEffects.end(), [](const std::unique_ptr<IPostEffect>& lhs, const std::unique_ptr<IPostEffect>& rhs) {
            return lhs->m_Priority < rhs->m_Priority;
        });
    }

    void PostEffectManager::Setup(RenderGraphBuilder& builder)
    {
        m_ColorHandle = builder.GetFinalOutput();
        const TextureDesc colorDesc = builder.GetTextureDesc(m_ColorHandle);
        const uint32_t postMipLevels =
            static_cast<uint32_t>(std::log2(std::max(colorDesc.width, colorDesc.height))) + 1u;
        const auto makeTemp = [&](const char* name) {
            return builder.CreateTexture({
                TextureDesc(colorDesc)
                    .SetFormat(Format::RGBA8_UNORM)
                    .SetMipLevels(postMipLevels)
                    .SetIsRenderTarget(false)
                    .SetIsUAV(true)
                    .SetUseClearValue(false)
                    .SetInitialState(ResourceStates::UnorderedAccess)
                    .SetDebugName(name),
                name,
                RGResourceKind::Transient,
                ResourceStates::UnorderedAccess,
                ResourceStates::Unknown });
        };
        m_Temp0Handle = makeTemp("PostEffect.Temp0");
        m_Temp1Handle = makeTemp("PostEffect.Temp1");
        builder.ReadWrite(m_ColorHandle, ResourceStates::Common);
        builder.ReadWrite(m_Temp0Handle, ResourceStates::Common);
        builder.ReadWrite(m_Temp1Handle, ResourceStates::Common);
    }

    void PostEffectManager::ExecutePass(RenderGraphContext& context)
    {
        auto& renderer = context.GetRenderer();
        auto& cmdList = context.GetCommandList();
        auto colorTex = context.GetTexture(m_ColorHandle);
        auto temp0 = context.GetTexture(m_Temp0Handle);
        auto temp1 = context.GetTexture(m_Temp1Handle);
        if (colorTex == nullptr || temp0 == nullptr || temp1 == nullptr) {
            return;
        }

        auto& enabledEffects = m_EnabledEffects;
        enabledEffects.clear();
        for (const auto& postEffect : m_PostEffects) {
            if (postEffect != nullptr && postEffect->m_Enable) {
                enabledEffects.push_back(postEffect.get());
            }
        }

        // 图输出先复制到临时纹理，效果链在 temp0/temp1 间乒乓，最后写回 Color。
        cmdList.CopyTexture(temp0, {}, colorTex, {});
        for (size_t i = 0; i < std::size(enabledEffects); ++i) {
            auto* srcTex = (i % 2 == 0) ? temp0.Get() : temp1.Get();
            auto* dstTex = (i % 2 == 0) ? temp1.Get() : temp0.Get();
            enabledEffects[i]->Record(
                renderer,
                &cmdList,
                context.GetFrame().deltaTime,
                srcTex,
                dstTex);
        }

        auto* finalTemp = (enabledEffects.size() % 2 == 0) ? temp0.Get() : temp1.Get();
        cmdList.CopyTexture(colorTex, {}, finalTemp, {});
    }
    
    void PostEffectManager::OnResize(GraphicsRenderer &renderer, uint32_t width, uint32_t height)
    {
    }
}
