#pragma once
#ifndef __COMMON_PASS_REGISTRY_H__
#define __COMMON_PASS_REGISTRY_H__

#include "Runtime/Render/Renderer/CommonPass/RenderResource.h"
#include "Runtime/Render/Renderer/CommonPass/MotionVectorPass.h"
#include "Runtime/Render/Renderer/CommonPass/SSAOPass.h"
#include "Runtime/Render/Renderer/CommonPass/LightCullPass.h"
#include "Runtime/Render/Renderer/CommonPass/ShadowsPass.h"
#include "Runtime/Render/Renderer/CommonPass/LightingPass.h"
#include "Runtime/Render/Renderer/CommonPass/SkyboxPass.h"
#include "Runtime/Render/Renderer/CommonPass/TaaPass.h"
#include "Runtime/Render/Renderer/CommonPass/FinalPass.h"
#include "Runtime/Render/Renderer/CommonPass/PostEffect/PostEffectManager.h"
#include "Runtime/Render/Renderer/ForwardRenderer/LitPass.h"

#include <memory>

namespace DSM {

    // 两条管线共用的 pass 顺序（去掉各自的几何/主光照 pass 后）：
    //   MotionVector(G) -> SSAO(C) -> LightCull(C) -> Shadows(G) -> Lighting(C)
    //   -> [主光照] -> Skybox(G)
    //   -> Lit 透明(G) -> TAA(G) -> PostEffect(C) -> Final(G)
    //
    // 括号为队列归属。含主光照 pass 在内共 5 处队列切换，RenderGraph 会在切换处
    // 自动插入跨队列等待；原先这些等待散落在 SSAOPass / LitPass / DeferredLightingPass /
    // PostEffectManager / FinalPass 内部，且依赖一张全局 fence 表。

    // 主光照 pass 之前的公共部分。
    template <typename Pipeline>
    inline void AddCommonHeadPasses(Pipeline& pipeline, GraphicsRenderer& renderer)
    {
        pipeline.template AddPass<MotionVectorPass>(renderer);
        pipeline.template AddPass<SSAOPass>(renderer);
        // 光源收集 -> 阴影图渲染 -> 瓦片光照：三者原本是 LightingPass 的内部顺序，
        // 拆成三个 graph 节点后由队列分段自动插入两处跨队列等待（C->G、G->C）。
        pipeline.template AddPass<LightCullPass>(renderer);
        pipeline.template AddPass<ShadowsPass>(renderer);
        pipeline.template AddPass<LightingPass>(renderer);
    }

    // 主光照 pass 之后的公共部分。
    template <typename Pipeline>
    inline void AddCommonTailPasses(Pipeline& pipeline, GraphicsRenderer& renderer)
    {
        pipeline.template AddPass<SkyboxPass>(renderer);
        pipeline.template AddPass<LitPass>(renderer, true); // 透明物体
        pipeline.template AddPass<TaaPass>(renderer);
        pipeline.template AddPass<PostEffectManager>(renderer);
        pipeline.template AddPass<FinalPass>(renderer);
    }

}

#endif // !__COMMON_PASS_REGISTRY_H__
