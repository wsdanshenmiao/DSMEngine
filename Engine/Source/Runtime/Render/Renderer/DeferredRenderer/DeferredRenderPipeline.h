#pragma once
#ifndef __DEFERRED_RENDER_PIPELINE_H__
#define __DEFERRED_RENDER_PIPELINE_H__

#include "GBufferPass.h"
#include "DeferredLightingPass.h"
#include "Runtime/Render/Renderer/RenderPipelineBase.h"
#include "Runtime/Render/Renderer/CommonPass/LightCullPass.h"
#include "Runtime/Render/Renderer/CommonPass/LightingPass.h"
#include "Runtime/Render/Renderer/CommonPass/MotionVectorPass.h"
#include "Runtime/Render/Renderer/CommonPass/PostEffect/PostEffectManager.h"
#include "Runtime/Render/Renderer/CommonPass/ShadowsPass.h"
#include "Runtime/Render/Renderer/CommonPass/SkyboxPass.h"
#include "Runtime/Render/Renderer/CommonPass/SSAOPass.h"
#include "Runtime/Render/Renderer/CommonPass/TaaPass.h"
#include "Runtime/Render/Renderer/ForwardRenderer/LitPass.h"

namespace DSM {

    // Deferred 管线：GBuffer 先写几何与材质属性，DeferredLighting 全屏着色。
    // 透明物体仍走 Forward Lit；注册顺序同时定义同队列内的逻辑时间线。
    class DeferredRenderPipeline : public RenderPipelineBase
    {
    public:
        DeferredRenderPipeline()
        {
            auto& renderer = *DSMEngine::sm_GlobalContext.renderer;
            Initialize(renderer);

            auto& gbuffer = AddPass<GBufferPass>(renderer);
            // 全屏与对象速度拆成两个节点，分别使用 Depth SRV 和只读 DSV。
            auto& motionVector = AddPass<MotionVectorPass>(renderer, gbuffer);
            auto& motionVectorObjects = AddPass<MotionVectorObjectPass>(
                renderer,
                gbuffer,
                motionVector);
            auto& lightCull = AddPass<LightCullPass>(renderer);
            auto& shadows = AddPass<ShadowsPass>(renderer, lightCull);
            auto& ssao = AddPass<SSAOPass>(renderer, gbuffer);
            // SSAO 与 Lighting 同属 Compute 段，避免额外的队列往返。
            auto& lighting = AddPass<LightingPass>(renderer, gbuffer, shadows, lightCull);
            AddPass<DeferredLightingPass>(renderer, gbuffer, ssao, shadows, lighting);
            AddPass<SkyboxPass>(renderer, gbuffer);
            AddPass<LitPass>(renderer, true, gbuffer, ssao, shadows, lighting);
            if (TaaPass::GetSettings().enable) {
                AddPass<TaaPass>(renderer, gbuffer, motionVectorObjects);
            }
            if (PostEffectManager::sm_Enable) {
                AddPass<PostEffectManager>(renderer);
            }

            LogPipelineSetup(renderer, "Deferred");
        }
    };
}

#endif // __DEFERRED_RENDER_PIPELINE_H__
