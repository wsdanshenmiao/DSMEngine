#pragma once
#ifndef __DEFERRED_RENDER_PIPELINE_H__
#define __DEFERRED_RENDER_PIPELINE_H__

#include "GBufferPass.h"
#include "DeferredLightingPass.h"
#include "Runtime/Render/Renderer/RenderPipelineBase.h"
#include "Runtime/Render/Renderer/CommonPass/CommonPassRegistry.h"

namespace DSM {

    // Deferred 管线：GBuffer 先写几何与材质属性，DeferredLighting 全屏着色。
    // 透明物体仍走 Forward（AddCommonTailPasses 中的 LitPass(transparent)）。
    // 与 Forward 共用的 pass 由同一组函数注册，不再有下标→枚举映射表。
    class DeferredRenderPipeline : public RenderPipelineBase
    {
    public:
        DeferredRenderPipeline()
        {
            auto& renderer = *DSMEngine::sm_GlobalContext.renderer;
            Initialize(renderer);

            AddPass<GBufferPass>(renderer);
            AddCommonHeadPasses(*this, renderer);
            AddPass<DeferredLightingPass>(renderer);
            AddCommonTailPasses(*this, renderer);

            LogPipelineSetup(renderer, "Deferred");
        }
    };
}

#endif // __DEFERRED_RENDER_PIPELINE_H__
