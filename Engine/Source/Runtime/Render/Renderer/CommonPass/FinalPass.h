#pragma once
#ifndef __FINALPASS_H__
#define __FINALPASS_H__

#include "Runtime/Render/Renderer/CommonPass/RenderResource.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"

namespace DSM {
    class FinalPass : public IRenderPass
    {
    public:
        FinalPass(GraphicsRenderer& renderer)
        {
        }

        uint64_t Render(GraphicsRenderer& renderer, float deltaTime) override
        {
            // 已迁移到 RenderGraph：graph 只走 Setup/ExecutePass，此路径不应被调用。
            DSM_CORE_ASSERT(false, "FinalPass::Render 是旧路径，迁移后不应被调用");
            return 0;
        }

        void Setup(RenderGraphBuilder& builder) override
        {
            // 无资源依赖，但必须每帧执行（帧末资源回收），因此不能被 culling 剔除
            builder.NeverCull();
        }

        void ExecutePass(RenderGraphContext& ctx) override
        {
            ctx.GetRenderer().GetDevice()->RunGarbageCollection();
        }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override { }
    };

} // namespace DSM


#endif