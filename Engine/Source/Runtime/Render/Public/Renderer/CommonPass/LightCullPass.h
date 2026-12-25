#pragma once
#ifndef __LIGHTCULLPASS_H__
#define __LIGHTCULLPASS_H__

#include "RenderResource.h"
#include "Component/Light.h"
#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "Shadows.h"

#include "MathCommon.h"
#include "Shaders/Common/ResourceData.h"

#include <algorithm>
#include <array>

namespace DSM {
    // 光照剔除 pass：收集相机可见光源、为其分配阴影槽位（Reserve*）、把光照数据上传到常量/结构化缓冲。
    //
    // 为什么它必须从 LightingPass 里拆出来：
    //   原来的 LightingPass 内部顺序是「收集光源并 Reserve -> Shadows::Render -> 瓦片光照」。
    //   Reserve 必须发生在 Shadows::Render 之前，瓦片光照在其后：
    //     LightCullPass(G) -> ShadowsPass(G) -> LightingPass(C)
    //   LightCull 只有缓冲上传和槽位预留，没有 Compute Dispatch，因此放在 Graphics
    //   队列并与 Shadows 合并批次，避免无意义的 G->C->G 队列往返。
    //   本 pass 不读写纹理，但会更新光照缓冲和图外可见状态，因此显式标记 NeverCull。
    class LightCullPass
    {
    public:
        explicit LightCullPass(GraphicsRenderer& renderer)
        {
            (void)renderer;
        }

        virtual ~LightCullPass()
        {
        }

        void Setup(RenderGraphBuilder& builder)
        {
            m_PassHandle = builder.GetPassHandle();
            m_LightDataBuffer = builder.GetPersistentBuffer(
                "LightCull.LightData",
                BufferDesc()
                    .SetByteSize(sizeof(ShaderResource::LightData))
                    .SetIsConstantBuffer(true)
                    .SetInitialState(ResourceStates::ShaderResource)
                    .SetDebugName("FrameGraph.LightData"));
            m_DirLightDataBuffer = builder.GetPersistentBuffer(
                "LightCull.DirectionalLights",
                BufferDesc()
                    .SetByteSize(sizeof(ShaderResource::DirectionalLightData) * sm_MaxDirLightCount)
                    .SetStructStride(sizeof(ShaderResource::DirectionalLightData))
                    .SetInitialState(ResourceStates::ShaderResource)
                    .SetDebugName("FrameGraph.DirectionalLightData"));
            m_OtherLightDataBuffer = builder.GetPersistentBuffer(
                "LightCull.OtherLights",
                BufferDesc()
                    .SetByteSize(sizeof(ShaderResource::OtherLightData) * sm_MaxOtherLightCount)
                    .SetStructStride(sizeof(ShaderResource::OtherLightData))
                    .SetInitialState(ResourceStates::ShaderResource)
                    .SetDebugName("FrameGraph.OtherLightData"));
            m_LightBoundsBuffer = builder.GetPersistentBuffer(
                "LightCull.Bounds",
                BufferDesc()
                    .SetByteSize(sizeof(Math::AxisAlignedBox) * sm_MaxOtherLightCount)
                    .SetStructStride(sizeof(Math::AxisAlignedBox))
                    .SetInitialState(ResourceStates::ShaderResource)
                    .SetDebugName("FrameGraph.LightBounds"));
            builder.Write(m_LightDataBuffer, ResourceStates::ShaderResource);
            builder.Write(m_DirLightDataBuffer, ResourceStates::ShaderResource);
            builder.Write(m_OtherLightDataBuffer, ResourceStates::ShaderResource);
            builder.Write(m_LightBoundsBuffer, ResourceStates::ShaderResource);
            builder.NeverCull();
        }

        RGPassHandle GetPassHandle() const noexcept { return m_PassHandle; }
        RGBufferHandle GetLightDataHandle() const noexcept { return m_LightDataBuffer; }
        RGBufferHandle GetDirectionalLightDataHandle() const noexcept { return m_DirLightDataBuffer; }
        RGBufferHandle GetOtherLightDataHandle() const noexcept { return m_OtherLightDataBuffer; }
        RGBufferHandle GetLightBoundsHandle() const noexcept { return m_LightBoundsBuffer; }

        void ExecutePass(RenderGraphContext& ctx)
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto lightDataBuffer = ctx.GetBuffer(m_LightDataBuffer);
            auto dirLightDataBuffer = ctx.GetBuffer(m_DirLightDataBuffer);
            auto otherLightDataBuffer = ctx.GetBuffer(m_OtherLightDataBuffer);
            auto lightBoundsBuffer = ctx.GetBuffer(m_LightBoundsBuffer);
            if (lightDataBuffer == nullptr || dirLightDataBuffer == nullptr
                || otherLightDataBuffer == nullptr || lightBoundsBuffer == nullptr) {
                return;
            }
            auto shadows = Shadows::GetActive();
            DSM_CORE_ASSERT(shadows != nullptr, "LightCullPass 需要 Shadows 实例，ShadowsPass 必须排在本 pass 之后构造");
            if (shadows == nullptr) return;

            shadows->Setup();

            const auto& camera = renderer.GetCamera();
            auto cameraFrustum = camera.GetFrustum();

            size_t directionalLightCount = 0;
            size_t otherLightCount = 0;
            std::array<ShaderResource::DirectionalLightData, sm_MaxDirLightCount> dirLightData{};
            std::array<ShaderResource::OtherLightData, sm_MaxOtherLightCount> otherLightData{};
            std::array<Math::AxisAlignedBox, sm_MaxOtherLightCount> lightBounds{};

            const auto& lights = RenderResource::GetInstance().GetSceneSnapshot().lights;
            for (const auto& light : lights) {
                auto bounds = light.bounds;
                // 将光源包围盒变换到视图空间
                bounds *= camera.GetViewMatrix();
                if (!cameraFrustum.Intersects(bounds))
                    continue;

                switch (light.type) {
                case LightType::Directional:
                    if (directionalLightCount < sm_MaxDirLightCount) {
                        dirLightData[directionalLightCount++] = CreateDirLightData(
                            light,
                            shadows->ReserveDirectionalShadows(light));
                    }
                    break;
                case LightType::Point:
                    if (otherLightCount < sm_MaxOtherLightCount) {
                        lightBounds[otherLightCount] = bounds;
                        otherLightData[otherLightCount++] = CreatePointLightData(light, shadows->ReserveOtherShadows(light));
                    }
                    break;
                case LightType::Spot:
                    if (otherLightCount < sm_MaxOtherLightCount) {
                        lightBounds[otherLightCount] = bounds;
                        otherLightData[otherLightCount++] = CreateSpotLightData(light, shadows->ReserveOtherShadows(light));
                    }
                    break;
                default:
                    DSM_ERROR("Error light type.");
                    continue;
                }
            }

            ShaderResource::LightData lightData;
            lightData.dirLightCount = std::min(directionalLightCount, sm_MaxDirLightCount);
            lightData.otherLightCount = std::min(otherLightCount, sm_MaxOtherLightCount);
            cmdList.WriteBuffer(lightDataBuffer, &lightData, sizeof(lightData));
            cmdList.WriteBuffer(dirLightDataBuffer, dirLightData.data(), lightData.dirLightCount * sizeof(ShaderResource::DirectionalLightData));
            cmdList.WriteBuffer(otherLightDataBuffer, otherLightData.data(), lightData.otherLightCount * sizeof(ShaderResource::OtherLightData));
            cmdList.WriteBuffer(lightBoundsBuffer, lightBounds.data(), lightData.otherLightCount * sizeof(Math::AxisAlignedBox));

            // 供 LightingPass 的瓦片光照使用（同帧、同队列，无竞态）
            sm_LastLightData = lightData;
        }

        CommandQueueType GetQueueType() const noexcept { return CommandQueueType::Graphics; }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height) {}

    private:
        /// @brief
        /// @param light
        /// @param shadowData x 分量储存了阴影强度，若小于等于 0 则不进行阴影计算，
        ///                 y 分量存储了该光源在阴影图中的起始索引，要获得实际的索引还需要加上级联的索引
        /// @return
        ShaderResource::DirectionalLightData CreateDirLightData(
            const SceneLightInstanceData& light,
            Math::Vector4 shadowData)
        {
            ShaderResource::DirectionalLightData data;
            data.color = light.color;
            data.direction = -Math::Vector4(light.direction).Normalized();
            data.shadowData = std::move(shadowData);
            return data;
        }

        /// @brief
        /// @param light
        /// @param shadowData x 分量储存了阴影强度，若小于等于 0 则不进行阴影计算，
        ///                 y 分量存储了该光源在阴影图中的起始索引，还需要加上面向的立方体贴图面索引
        ///                 z 分量储存了该光源是否为点光源，若为 1 则是点光源，否则为聚光灯
        /// @return
        ShaderResource::OtherLightData CreatePointLightData(
            const SceneLightInstanceData& light,
            Math::Vector4 shadowData)
        {
            ShaderResource::OtherLightData data;
            data.color = light.color;
            data.direction = Math::Vector4::Zero();
            data.positionAndRange = Math::Vector4{light.position, 1 / light.range};
            float angle = std::numbers::pi;
            data.spotAngle = Math::Vector4{angle * 0.5f, angle};   // 计算出的聚光灯衰减为 1
            data.shadowData = std::move(shadowData);
            return data;
        }

        /// @brief
        /// @param light
        /// @param shadowData x 分量储存了阴影强度，若小于等于 0 则不进行阴影计算，
        ///                 y 分量存储了该光源在阴影图中的起始索引
        ///                 z 分量储存了该光源是否为点光源，若为 1 则是点光源，否则为聚光灯
        /// @return
        ShaderResource::OtherLightData CreateSpotLightData(
            const SceneLightInstanceData& light,
            Math::Vector4 shadowData)
        {
            ShaderResource::OtherLightData data;
            data.color = light.color;
            data.direction = -Math::Vector4(light.direction).Normalized();
            data.positionAndRange = Math::Vector4{light.position, 1 / light.range};
            data.spotAngle = Math::Vector4{light.innerAngle, light.outerAngle};
            data.shadowData = std::move(shadowData);
            return data;
        }

    public:
        static constexpr size_t sm_MaxDirLightCount = 4;
        static constexpr size_t sm_MaxOtherLightCount = 128;

        RGBufferHandle m_LightDataBuffer{};
        RGBufferHandle m_DirLightDataBuffer{};
        RGBufferHandle m_OtherLightDataBuffer{};
        RGBufferHandle m_LightBoundsBuffer{};
        RGPassHandle m_PassHandle{};

        // 本帧上传的光源数量，供后续 pass（瓦片光照、Lit）读取
        inline static ShaderResource::LightData sm_LastLightData{};

    };
}

#endif // !__LIGHTCULLPASS_H__
