#pragma once
#ifndef __RENDER_PASS_INTERFACES_H__
#define __RENDER_PASS_INTERFACES_H__

#include "Runtime/RenderCore/RenderGraph/RenderGraphTypes.h"

namespace DSM {
    // 几何生产者的公共输出契约。资源仍由图创建和调度，
    // 消费 Pass 只通过生产 Pass 取得当前帧句柄。
    class ISceneGeometryProvider
    {
    public:
        virtual ~ISceneGeometryProvider() = default;
        virtual RGTextureHandle GetDepthHandle() const noexcept = 0;
        virtual RGTextureHandle GetNormalHandle() const noexcept = 0;
    };

    // 运动向量最终生产者接口；TAA 只依赖这个最小输出契约。
    class IMotionVectorProvider
    {
    public:
        virtual ~IMotionVectorProvider() = default;
        virtual RGTextureHandle GetMotionVectorHandle() const noexcept = 0;
    };
}

#endif // !__RENDER_PASS_INTERFACES_H__
