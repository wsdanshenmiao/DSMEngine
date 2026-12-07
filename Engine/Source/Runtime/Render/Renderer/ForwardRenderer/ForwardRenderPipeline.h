#pragma once
#ifndef __FORWARDRENDERPIPELINE_H__
#define __FORWARDRENDERPIPELINE_H__

#include "GeometryPass.h"
#include "LitPass.h"
#include "Runtime/Render/Renderer/RenderPipelineBase.h"
#include "Runtime/Render/Renderer/CommonPass/LightCullPass.h"
#include "Runtime/Render/Renderer/CommonPass/LightingPass.h"
#include "Runtime/Render/Renderer/CommonPass/MotionVectorPass.h"
#include "Runtime/Render/Renderer/CommonPass/PostEffect/PostEffectManager.h"
#include "Runtime/Render/Renderer/CommonPass/ShadowsPass.h"
#include "Runtime/Render/Renderer/CommonPass/SkyboxPass.h"
#include "Runtime/Render/Renderer/CommonPass/SSAOPass.h"
#include "Runtime/Render/Renderer/CommonPass/TaaPass.h"

namespace DSM {

    // Forward 管线：Geometry 做 PreZ + 法线，Lit 一次完成不透明着色。
    // 注册顺序同时定义同队列内的逻辑时间线。
    class ForwardRenderPipeline : public RenderPipelineBase
    {
    public:
        ForwardRenderPipeline()
        {
            auto& renderer = *DSMEngine::sm_GlobalContext.renderer;
            Initialize(renderer);

            auto& geometry = AddPass<GeometryPass>(renderer);
            // 全屏与对象速度拆成两个节点，分别使用 Depth SRV 和只读 DSV。
            auto& motionVector = AddPass<MotionVectorPass>(renderer, geometry);
            auto& motionVectorObjects = AddPass<MotionVectorObjectPass>(
                renderer,
                geometry,
                motionVector);
            auto& lightCull = AddPass<LightCullPass>(renderer);
            auto& shadows = AddPass<ShadowsPass>(renderer, lightCull);
            auto& ssao = AddPass<SSAOPass>(renderer, geometry);
            // SSAO 与 Lighting 同属 Compute 段，避免额外的队列往返。
            auto& lighting = AddPass<LightingPass>(renderer, geometry, shadows, lightCull);
            AddPass<LitPass>(renderer, false, geometry, ssao, shadows, lighting);
            AddPass<SkyboxPass>(renderer, geometry);
            AddPass<LitPass>(renderer, true, geometry, ssao, shadows, lighting);
            if (TaaPass::GetSettings().enable) {
                AddPass<TaaPass>(renderer, geometry, motionVectorObjects);
            }
            if (PostEffectManager::sm_Enable) {
                AddPass<PostEffectManager>(renderer);
            }

            LogPipelineSetup(renderer, "Forward");
        }
    };
}

#endif // __FORWARDRENDERPIPELINE_H__
