#pragma once
#ifndef __FORWARDRENDERPIPELINE_H__
#define __FORWARDRENDERPIPELINE_H__

#include "GeometryPass.h"
#include "LitPass.h"
#include "Runtime/Render/Renderer/RenderPipelineBase.h"
#include "Runtime/Render/Renderer/CommonPass/CommonPassRegistry.h"

namespace DSM {

    // Forward 管线：Geometry 做 PreZ + 法线，Lit 一次完成不透明着色。
    // 与 Deferred 共用的 pass 由 AddCommonHeadPasses / AddCommonTailPasses 注册。
    class ForwardRenderPipeline : public RenderPipelineBase
    {
    public:
        ForwardRenderPipeline()
        {
            auto& renderer = *DSMEngine::sm_GlobalContext.renderer;
            Initialize(renderer);

            AddPass<GeometryPass>(renderer);
            AddCommonHeadPasses(*this, renderer);
            AddPass<LitPass>(renderer); // 不透明物体
            AddCommonTailPasses(*this, renderer);

            LogPipelineSetup(renderer, "Forward");
        }
    };
}

#endif // __FORWARDRENDERPIPELINE_H__
