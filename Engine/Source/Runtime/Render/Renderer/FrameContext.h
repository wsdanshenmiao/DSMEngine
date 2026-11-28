#pragma once
#ifndef __FRAME_CONTEXT_H__
#define __FRAME_CONTEXT_H__

#include "Runtime/Render/Camera/Camera.h"

#include <cstdint>

namespace DSM {
    // 每帧可变的渲染输入。
    // 目前 pass 仍直接读 GraphicsRenderer，这个结构先作为帧图 (P2) 的输入载体存在，
    // 后续逐步让 pass 从这里取相机、视口和帧序号，避免每个 pass 各自从全局对象上抓。
    struct FrameContext
    {
        const Camera* camera = nullptr;
        float deltaTime = 0.0f;
        uint64_t frameIndex = 0;
        uint32_t viewportWidth = 0;
        uint32_t viewportHeight = 0;

        [[nodiscard]] const Camera& GetCamera() const noexcept { return *camera; }
        [[nodiscard]] bool IsValid() const noexcept { return camera != nullptr; }
    };
}

#endif // !__FRAME_CONTEXT_H__
