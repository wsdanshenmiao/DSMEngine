#include "Renderer/CommonPass/PostEffect/PostEffectManager.h"
#include "Renderer/CommonPass/PostEffect/BloomPass.h"
#include "Renderer/CommonPass/PostEffect/ToneMappingPass.h"
#include "Renderer/CommonPass/MipmapPass.h"
#include "Renderer/CommonPass/GaussianBlurPass.h"
#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"

#include <cmath>

namespace DSM{
    PostEffectManager::PostEffectManager(GraphicsRenderer& renderer)
    {
        auto bloom = std::make_unique<BloomPass>(renderer);
        m_Bloom = bloom.get();
        AddPostEffect(std::move(bloom));
        auto toneMapping = std::make_unique<ToneMappingPass>(renderer);
        m_ToneMapping = toneMapping.get();
        AddPostEffect(std::move(toneMapping));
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
        m_InputHandle = builder.GetTemporalOutput();
        m_OutputHandle = builder.GetFinalOutput();
        const TextureDesc colorDesc = builder.GetTextureDesc(m_InputHandle);
        const uint32_t postMipLevels =
            static_cast<uint32_t>(std::log2(std::max(colorDesc.width, colorDesc.height))) + 1u;
        const auto makeTemp = [&](const char* name) {
            return builder.CreateTexture({
                TextureDesc(colorDesc)
                    .SetFormat(Format::RGBA16_FLOAT)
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
        builder.Read(m_InputHandle, ResourceStates::ShaderResource);
        builder.Write(m_OutputHandle, ResourceStates::UnorderedAccess);
        builder.ReadWrite(m_Temp0Handle, ResourceStates::UnorderedAccess);
        builder.ReadWrite(m_Temp1Handle, ResourceStates::UnorderedAccess);
    }

    void PostEffectManager::ExecutePass(RenderGraphContext& context)
    {
        auto& renderer = context.GetRenderer();
        auto& cmdList = context.GetCommandList();
        auto inputTex = context.GetTexture(m_InputHandle);
        auto outputTex = context.GetTexture(m_OutputHandle);
        auto temp0 = context.GetTexture(m_Temp0Handle);
        auto temp1 = context.GetTexture(m_Temp1Handle);
        if (inputTex == nullptr || outputTex == nullptr ||
            temp0 == nullptr || temp1 == nullptr || m_ToneMapping == nullptr) {
            return;
        }

        auto& enabledEffects = m_EnabledEffects;
        enabledEffects.clear();
        for (const auto& postEffect : m_PostEffects) {
            if (postEffect != nullptr && postEffect->m_Enable &&
                postEffect.get() != m_ToneMapping &&
                (postEffect.get() != m_Bloom || sm_Enable)) {
                enabledEffects.push_back(postEffect.get());
            }
        }

        // 时间处理输出先复制到 HDR 临时纹理，再执行 Bloom，最后单独 ToneMapping。
        cmdList.CopyTexture(temp0, {}, inputTex, {});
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
        m_ToneMapping->Record(
            renderer,
            &cmdList,
            context.GetFrame().deltaTime,
            finalTemp,
            outputTex);
    }

    void PostEffectManager::OnResize(GraphicsRenderer &renderer, uint32_t width, uint32_t height)
    {
    }
}
