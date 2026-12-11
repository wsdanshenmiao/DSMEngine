#pragma once
#ifndef __FRAME_CONTEXT_H__
#define __FRAME_CONTEXT_H__

#include "Runtime/Render/Camera/Camera.h"
#include "Runtime/Render/Upscaler/UpscalerSettings.h"

#include <cstdint>

namespace DSM {
    // 每帧可变的渲染输入，由 RenderGraph 在 NewFrame 时捕获。
    // Pass 可从这里获取相机、视口、帧序号和资源池所需的在途帧数量。
    struct FrameContext
    {
        const Camera* camera = nullptr;
        float deltaTime = 0.0f;
        uint64_t frameIndex = 0;
        // 决定图资源池的帧槽数量，必须与交换链在途帧数一致。
        uint32_t framesInFlight = 1;
        uint32_t renderWidth = 0;
        uint32_t renderHeight = 0;
        uint32_t outputWidth = 0;
        uint32_t outputHeight = 0;
        UpscalerMode upscalerMode = UpscalerMode::Taa;

        [[nodiscard]] const Camera& GetCamera() const noexcept { return *camera; }
        [[nodiscard]] bool IsValid() const noexcept { return camera != nullptr; }
    };
}

#endif // !__FRAME_CONTEXT_H__
