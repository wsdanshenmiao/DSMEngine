#pragma once
#ifndef __FORWARDRENDERPIPELINE_H__
#define __FORWARDRENDERPIPELINE_H__

#include "GeometryPass.h"
#include "LitPass.h"
#include "Renderer/RenderPipelineBase.h"
#include "Renderer/CommonPass/LightCullPass.h"
#include "Renderer/CommonPass/LightingPass.h"
#include "Renderer/CommonPass/MotionVectorPass.h"
#include "Renderer/CommonPass/PostEffect/PostEffectManager.h"
#include "Renderer/CommonPass/ShadowsPass.h"
#include "Renderer/CommonPass/SkyboxPass.h"
#include "Renderer/CommonPass/SSAOPass.h"
#include "Renderer/CommonPass/TaaPass.h"

namespace DSM {

    // Forward 管线：Geometry 做 PreZ + 法线，Lit 一次完成不透明着色。
    // 注册顺序同时定义同队列内的逻辑时间线。
    class ForwardRenderPipeline : public RenderPipelineBase
    {
    public:
        explicit ForwardRenderPipeline(GraphicsRenderer& renderer)
        {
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
            AddPass<TaaPass>(renderer, geometry, motionVectorObjects);
            AddPass<PostEffectManager>(renderer);

            LogPipelineSetup(renderer, "Forward");
        }
    };
}

#endif // __FORWARDRENDERPIPELINE_H__
