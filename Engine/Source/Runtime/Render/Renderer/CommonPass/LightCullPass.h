#pragma once
#ifndef __LIGHTCULLPASS_H__
#define __LIGHTCULLPASS_H__

#include "RenderResource.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"
#include "Shadows.h"

#include "Runtime/Math/MathCommon.h"
#include "Shaders/Common/ResourceData.h"

#include <algorithm>
#include <array>

namespace DSM {
    // 光照剔除 pass：收集相机可见光源、为其分配阴影槽位（Reserve*）、把光照数据上传到常量/结构化缓冲。
    //
    // 为什么它必须从 LightingPass 里拆出来：
    //   原来的 LightingPass 内部顺序是「收集光源并 Reserve -> Shadows::Render -> 瓦片光照」。
    //   把 Shadows 提成独立 graph pass 后，Reserve 必须发生在 Shadows::Render **之前**，
    //   而瓦片光照又必须发生在它**之后**，同一个 pass 无法同时满足，只能拆成三段：
    //     LightCullPass(C) -> ShadowsPass(G) -> LightingPass(C)
    //   本 pass 不读写任何纹理，只用 graph 的 cmdlist 写缓冲，故用 UseGraphPath() 显式
    //   声明「走 graph 路径但不产生纹理依赖」，避免被当作不透明节点又走回旧 Render()。
    class LightCullPass : public IRenderPass
    {
    public:
        explicit LightCullPass(GraphicsRenderer& renderer)
        {
            auto device = renderer.GetDevice();
            sm_LightDataBuffer = device->CreateBuffer(BufferDesc()
                .SetInitialState(ResourceStates::ShaderResource)
                .SetByteSize(sizeof(ShaderResource::LightData))
                .SetDebugName("Light Data Buffer")
                .SetKeepInitialState(true)
                .SetIsConstantBuffer(true));
            sm_DirLightDataBuffer = device->CreateBuffer(BufferDesc()
                .SetByteSize(sm_MaxDirLightCount * sizeof(ShaderResource::DirectionalLightData))
                .SetStructStride(sizeof(ShaderResource::DirectionalLightData))
                .SetInitialState(ResourceStates::ShaderResource)
                .SetDebugName("Directional Light Data Buffer")
                .SetKeepInitialState(true));
            sm_OtherLightDataBuffer = device->CreateBuffer(BufferDesc()
                .SetByteSize(sm_MaxOtherLightCount * sizeof(ShaderResource::OtherLightData))
                .SetStructStride(sizeof(ShaderResource::OtherLightData))
                .SetInitialState(ResourceStates::ShaderResource)
                .SetDebugName("Other Light Data Buffer")
                .SetKeepInitialState(true));

            sm_LightBoundsBuffer = device->CreateBuffer(BufferDesc()
                .SetByteSize(sm_MaxOtherLightCount * sizeof(Math::AxisAlignedBox))
                .SetStructStride(sizeof(Math::AxisAlignedBox))
                .SetDebugName("Light Bounds Buffer"));
        }

        virtual ~LightCullPass()
        {
            sm_LightDataBuffer = nullptr;
            sm_DirLightDataBuffer = nullptr;
            sm_OtherLightDataBuffer = nullptr;
            sm_LightBoundsBuffer = nullptr;
        }

        uint64_t Render(GraphicsRenderer& renderer, float deltaTime) override
        {
            // 已迁移到 RenderGraph：graph 只走 Setup/ExecutePass，此路径不应被调用。
            DSM_CORE_ASSERT(false, "LightCullPass::Render 是旧路径，迁移后不应被调用");
            return 0;
        }

        void Setup(RenderGraphBuilder& builder) override
        {
            // 无纹理依赖，但必须在 graph 内执行（需要 graph 队列分段带来的跨队列等待）
            builder.UseGraphPath();
        }

        void ExecutePass(RenderGraphContext& ctx) override
        {
            auto& renderer = ctx.GetRenderer();
            auto& cmdList = ctx.GetCommandList();
            auto shadows = Shadows::GetActive();
            DSM_CORE_ASSERT(shadows != nullptr, "LightCullPass 需要 Shadows 实例，ShadowsPass 必须排在本 pass 之后构造");
            if (shadows == nullptr) return;

            shadows->Setup();

            auto lights = DSMEngine::sm_GlobalContext.scene->GetObjectsWithComponents<Light>();
            const auto& camera = renderer.GetCamera();
            auto cameraFrustum = camera.GetFrustum();

            size_t directionalLightCount = 0;
            size_t otherLightCount = 0;
            std::array<ShaderResource::DirectionalLightData, sm_MaxDirLightCount> dirLightData{};
            std::array<ShaderResource::OtherLightData, sm_MaxOtherLightCount> otherLightData{};
            std::array<Math::AxisAlignedBox, sm_MaxOtherLightCount> lightBounds{};

            for (const auto& [id, light] : lights.each()) {
                auto bounds = light.GetBounds();
                // 将光源包围盒变换到视图空间
                bounds *= camera.GetViewMatrix();
                if (!cameraFrustum.Intersects(bounds))
                    continue;

                switch (light.GetType()) {
                case LightType::Directional:
                    dirLightData[directionalLightCount++] = CreateDirLightData(light, shadows->ReserveDirectionalShadows(light));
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
                    return;
                }
            }

            ShaderResource::LightData lightData;
            lightData.dirLightCount = std::min(directionalLightCount, sm_MaxDirLightCount);
            lightData.otherLightCount = std::min(otherLightCount, sm_MaxOtherLightCount);
            cmdList.WriteBuffer(sm_LightDataBuffer, &lightData, sizeof(lightData));
            cmdList.WriteBuffer(sm_DirLightDataBuffer, dirLightData.data(), lightData.dirLightCount * sizeof(ShaderResource::DirectionalLightData));
            cmdList.WriteBuffer(sm_OtherLightDataBuffer, otherLightData.data(), lightData.otherLightCount * sizeof(ShaderResource::OtherLightData));
            cmdList.WriteBuffer(sm_LightBoundsBuffer, lightBounds.data(), lightData.otherLightCount * sizeof(Math::AxisAlignedBox));

            // 供 LightingPass 的瓦片光照使用（同帧、同队列，无竞态）
            sm_LastLightData = lightData;
        }

        CommandQueueType GetQueueType() const noexcept override { return CommandQueueType::Compute; }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override {}

    private:
        /// @brief 
        /// @param light 
        /// @param shadowData x 分量储存了阴影强度，若小于等于 0 则不进行阴影计算，
        ///                 y 分量存储了该光源在阴影图中的起始索引，要获得实际的索引还需要加上级联的索引
        /// @return 
        ShaderResource::DirectionalLightData CreateDirLightData(const Light& light, Math::Vector4 shadowData)
        {
            ShaderResource::DirectionalLightData data;
            data.color = light.GetColor();
            data.direction = -Math::Vector4(light.GetDirection()).Normalized();
            data.shadowData = std::move(shadowData);
            return data;
        }

        /// @brief 
        /// @param light
        /// @param shadowData x 分量储存了阴影强度，若小于等于 0 则不进行阴影计算，
        ///                 y 分量存储了该光源在阴影图中的起始索引，还需要加上面向的立方体贴图面索引
        ///                 z 分量储存了该光源是否为点光源，若为 1 则是点光源，否则为聚光灯
        /// @return
        ShaderResource::OtherLightData CreatePointLightData(const Light& light, Math::Vector4 shadowData)
        {
            ShaderResource::OtherLightData data;
            data.color = light.GetColor();
            data.direction = Math::Vector4::Zero();
            data.positionAndRange = Math::Vector4{light.GetPosition(), 1 / light.GetRange()};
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
        ShaderResource::OtherLightData CreateSpotLightData(const Light& light, Math::Vector4 shadowData)
        {
            ShaderResource::OtherLightData data;
            data.color = light.GetColor();
            data.direction = -Math::Vector4(light.GetDirection()).Normalized();
            data.positionAndRange = Math::Vector4{light.GetPosition(), 1 / light.GetRange()};
            data.spotAngle = Math::Vector4{light.GetInnerAngle(), light.GetOuterAngle()};
            data.shadowData = std::move(shadowData);
            return data;
        }

    public:
        static constexpr size_t sm_MaxDirLightCount = 4;
        static constexpr size_t sm_MaxOtherLightCount = 128;

        inline static BufferHandle sm_LightDataBuffer{};
        inline static BufferHandle sm_DirLightDataBuffer{};
        inline static BufferHandle sm_OtherLightDataBuffer{};
        inline static BufferHandle sm_LightBoundsBuffer{};

        // 本帧上传的光源数量，供后续 pass（瓦片光照、Lit）读取
        inline static ShaderResource::LightData sm_LastLightData{};

    };
}

#endif // !__LIGHTCULLPASS_H__
