#pragma once
#ifndef __SHADOWSPASS_H__
#define __SHADOWSPASS_H__

#include "RenderResource.h"
#include "Shadows.h"

#include <memory>

namespace DSM {
    // 阴影渲染 pass：把原先内嵌在 LightingPass 里的 Shadows 提出来，成为独立的 graph 节点。
    //
    // 为什么它是「不透明节点」（不做 Read/Write 声明）：
    //   Shadows::Render 内部会自行创建并提交多条 command list（清屏、逐光源绘制、收尾切状态）。
    //   而 graph 的声明屏障是录制在**外层** command list 上、且在该 pass 返回之后才提交的；
    //   Shadows 的内部提交恰好发生在这两者之间。若声明了资源，外层屏障的 before 状态会与
    //   GPU 实际状态错位（内部 list 已经把资源切走了），触发
    //   「Before state ... does not match with the state ...」验证错误。
    //   同一原因下，「一个 graph pass 内部再提交流水线」这种写法只能在 pass 自管状态时成立，
    //   所以这里显式回到 opaque 路径，由 Shadows 自己负责把两张阴影图收尾为 ShaderResource。
    //   ResourceStateTracker 是 Device 级持久跟踪器，能记录到内部 list 的真实状态，
    //   因此后续 LightingPass 的 Read(...ShaderResource) 声明是幂等空操作，不会重复转换。
    //
    // 队列：Shadows 内部提交走 graphics 队列，故本 pass 的队列类型必须是 Graphics，
    // graph 的队列分段会自动在「Compute -> 本 pass -> Compute」两端插入跨队列等待，
    // 不再需要手写 QueueWaitForCommandList。
    class ShadowsPass : public IRenderPass
    {
    public:
        explicit ShadowsPass(GraphicsRenderer& renderer)
            : m_Shadows(std::make_unique<Shadows>(renderer))
        {}

        uint64_t Render(GraphicsRenderer& renderer, float deltaTime) override
        {
            return m_Shadows->Render(renderer, deltaTime);
        }

        CommandQueueType GetQueueType() const noexcept override { return CommandQueueType::Graphics; }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override
        {
            m_Shadows->OnResize(renderer, width, height);
        }

        Shadows& GetShadows() noexcept { return *m_Shadows; }

    private:
        std::unique_ptr<Shadows> m_Shadows;
    };
}

#endif // !__SHADOWSPASS_H__
