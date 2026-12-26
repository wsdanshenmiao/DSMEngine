#pragma once
#ifndef __FRAME_CONTEXT_H__
#define __FRAME_CONTEXT_H__

#include "Upscaler/UpscalerSettings.h"

#include <cstdint>

namespace DSM {
    // 每帧可变的渲染输入，由 RenderGraph 在 NewFrame 时捕获。
    // Pass 可从这里获取相机、视口、帧序号和资源池所需的在途帧数量。
    struct FrameContext
    {
        float deltaTime = 0.0f;
        uint64_t frameIndex = 0;
        // 决定图资源池的帧槽数量，必须与交换链在途帧数一致。
        uint32_t framesInFlight = 1;
        uint32_t renderWidth = 0;
        uint32_t renderHeight = 0;
        uint32_t outputWidth = 0;
        uint32_t outputHeight = 0;
        UpscalerMode upscalerMode = UpscalerMode::Taa;
        // 帧级时间历史失效（场景切换、投影变化、尺寸变化或显式相机跳变）。
        bool historyReset = false;
    };
}

#endif // !__FRAME_CONTEXT_H__
