#pragma once
#ifndef __RENDER_GRAPH_TYPES_H__
#define __RENDER_GRAPH_TYPES_H__

#include "Runtime/Graphics/GraphicsCommon.h"

#include <cstdint>

namespace DSM {

    // 帧内纹理句柄：RenderGraph 帧内资源表的索引。
    // pass 在 Setup 阶段获得，ExecutePass 阶段通过 RenderGraphContext 解析为物理纹理。
    // 只在帧内有效，禁止跨帧保存。
    struct RGTextureHandle
    {
        uint32_t id = UINT32_MAX;

        constexpr bool Valid() const noexcept { return id != UINT32_MAX; }
        constexpr bool operator==(const RGTextureHandle&) const noexcept = default;
    };
    inline constexpr RGTextureHandle RGInvalidTextureHandle{};

    enum class RGResourceKind : uint8_t
    {
        Transient,   // 帧内创建、帧内消费，可被池化复用
        Persistent,  // 跨帧存活（如 TAA history），desc 变化时重建
        Imported     // 外部创建，graph 只引用（backbuffer、已上传的贴图等）
    };

    // pass 对一张纹理的一次声明访问
    struct RGTextureAccess
    {
        RGTextureHandle handle{};
        ResourceStates state = ResourceStates::Unknown;
        bool isWrite = false;
        // 本 pass 退出后资源应处于的状态，由 Compile 推导（= 下一个访问该资源的 pass 的
        // 期望状态；没有后续访问时退回 state）。单独保存是因为「进入状态」与「退出状态」
        // 常常不同（GBuffer 写 RT、下一个 pass 读 SRV），而两者必须分别由不同队列的
        // command list 承担：从 graphics-only 状态（RENDER_TARGET / DEPTH_WRITE）出发的
        // 转换只能在 graphics 队列上做，compute 队列的状态掩码会把它们剥成 COMMON 而失效。
        ResourceStates exitState = ResourceStates::Unknown;
        bool explicitExit = false;      // true = 由 pass 用 SetExitState 显式指定，推导不覆盖
    };
}

#endif // !__RENDER_GRAPH_TYPES_H__
