#pragma once
#ifndef __TEMPORAL_JITTER_H__
#define __TEMPORAL_JITTER_H__

#include "Runtime/Render/Camera/Camera.h"

#include <algorithm>
#include <cstdint>

namespace DSM {
    class TemporalJitter
    {
    public:
        static constexpr uint32_t SampleCount = 16;

        static float Halton(uint32_t index, uint32_t base)
        {
            float result = 0.0f;
            const float invBase = 1.0f / float(base);
            float fraction = invBase;
            uint32_t value = index + 1;
            while (value > 0) {
                result += float(value % base) * fraction;
                value /= base;
                fraction *= invBase;
            }
            return result;
        }

        static Math::Vector2 GetJitterOffset(uint32_t frameIndex)
        {
            frameIndex %= SampleCount;
            return {
                Halton(frameIndex, 2) - 0.5f,
                Halton(frameIndex, 3) - 0.5f};
        }

        static Math::Matrix4 GetJitteredProjection(const Camera& camera, uint32_t frameIndex)
        {
            auto projection = camera.GetProjMatrix();
            const auto& viewport = camera.GetViewPort();
            const auto jitter = GetJitterOffset(frameIndex);
            projection.Set(2, 0, projection.Get(2, 0) +
                float(jitter.Get(0)) * 2.0f / viewport.Width());
            projection.Set(2, 1, projection.Get(2, 1) +
                float(jitter.Get(1)) * 2.0f / viewport.Height());
            return projection;
        }

        static Math::Vector2 GetJitterUV(const Camera& camera, uint32_t frameIndex)
        {
            const auto jitter = GetJitterOffset(frameIndex);
            const auto& viewport = camera.GetViewPort();
            return {
                float(jitter.Get(0)) / viewport.Width(),
                -float(jitter.Get(1)) / viewport.Height()};
        }
    };
}

#endif // __TEMPORAL_JITTER_H__
