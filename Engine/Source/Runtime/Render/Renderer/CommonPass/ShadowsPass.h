#pragma once
#ifndef __SHADOWSPASS_H__
#define __SHADOWSPASS_H__

#include "RenderResource.h"
#include "LightCullPass.h"
#include "Shadows.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphContext.h"

#include <memory>

namespace DSM {
    // 阴影渲染 pass：把原先内嵌在 LightingPass 里的 Shadows 提出来，成为独立的 graph 节点。
    //
    // 阴影算法由 Shadows 维护，所有命令都录制到 RenderGraph 提供的 Command List。
    class ShadowsPass
    {
    public:
        ShadowsPass(GraphicsRenderer& renderer, const LightCullPass& lightCull)
            : m_Shadows(std::make_unique<Shadows>(renderer))
            , m_LightCull(lightCull)
        {}

        void Setup(RenderGraphBuilder& builder)
        {
            builder.AddDependency(m_LightCull.GetPassHandle());

            TextureDesc directionalDesc = TextureDesc()
                .SetWidth(Shadows::sm_Setting.directionalSetting.size)
                .SetHeight(Shadows::sm_Setting.directionalSetting.size)
                .SetFormat(Format::D32)
                .SetInitialState(ResourceStates::DepthWrite)
                .SetIsRenderTarget(true)
                .SetClearValue(Color{1.0f, 0.0f, 0.0f, 0.0f})
                .SetDebugName("FrameGraph.DirectionalShadowMap");
            m_DirectionalHandle = builder.CreateTexture({
                directionalDesc,
                "Shadows.Directional",
                RGResourceKind::Transient,
                ResourceStates::DepthWrite,
                ResourceStates::Unknown });

            TextureDesc otherDesc = TextureDesc()
                .SetWidth(Shadows::sm_Setting.otherSetting.size)
                .SetHeight(Shadows::sm_Setting.otherSetting.size)
                .SetFormat(Format::D32)
                .SetInitialState(ResourceStates::DepthWrite)
                .SetIsRenderTarget(true)
                .SetClearValue(Color{1.0f, 0.0f, 0.0f, 0.0f})
                .SetDebugName("FrameGraph.OtherShadowMap");
            m_OtherHandle = builder.CreateTexture({
                otherDesc,
                "Shadows.Other",
                RGResourceKind::Transient,
                ResourceStates::DepthWrite,
                ResourceStates::Unknown });

            m_ConstantsBuffer = builder.GetPersistentBuffer(
                "Shadows.Constants",
                BufferDesc()
                    .SetByteSize(sizeof(ShaderResource::ShadowConstants))
                    .SetIsConstantBuffer(true)
                    .SetInitialState(ResourceStates::ShaderResource)
                    .SetDebugName("FrameGraph.ShadowConstants"));
            m_DirectionalMatricesBuffer = builder.GetPersistentBuffer(
                "Shadows.DirectionalMatrices",
                BufferDesc()
                    .SetByteSize(sizeof(Math::Matrix4)
                        * Shadows::sm_MaxShadowedDirectionalLightCount
                        * ShadowSetting::sm_MaxCascadeCount)
                    .SetStructStride(sizeof(Math::Matrix4))
                    .SetInitialState(ResourceStates::ShaderResource)
                    .SetDebugName("FrameGraph.DirectionalShadowMatrices"));
            m_OtherLightShadowDataBuffer = builder.GetPersistentBuffer(
                "Shadows.OtherLightData",
                BufferDesc()
                    .SetByteSize(sizeof(ShaderResource::OtherLightShadowData)
                        * Shadows::sm_MaxShadowedOtherLightCount)
                    .SetStructStride(sizeof(ShaderResource::OtherLightShadowData))
                    .SetInitialState(ResourceStates::ShaderResource)
                    .SetDebugName("FrameGraph.OtherLightShadowData"));

            builder.Write(m_DirectionalHandle, ResourceStates::DepthWrite);
            builder.Write(m_OtherHandle, ResourceStates::DepthWrite);
            builder.Write(m_ConstantsBuffer, ResourceStates::ShaderResource);
            builder.Write(m_DirectionalMatricesBuffer, ResourceStates::ShaderResource);
            builder.Write(m_OtherLightShadowDataBuffer, ResourceStates::ShaderResource);
        }

        RGTextureHandle GetDirectionalShadowHandle() const noexcept { return m_DirectionalHandle; }
        RGTextureHandle GetOtherShadowHandle() const noexcept { return m_OtherHandle; }
        RGBufferHandle GetConstantsHandle() const noexcept { return m_ConstantsBuffer; }
        RGBufferHandle GetDirectionalMatricesHandle() const noexcept
        {
            return m_DirectionalMatricesBuffer;
        }
        RGBufferHandle GetOtherLightShadowDataHandle() const noexcept
        {
            return m_OtherLightShadowDataBuffer;
        }

        void ExecutePass(RenderGraphContext& context)
        {
            auto directional = context.GetTexture(m_DirectionalHandle);
            auto other = context.GetTexture(m_OtherHandle);
            auto constants = context.GetBuffer(m_ConstantsBuffer);
            auto directionalMatrices = context.GetBuffer(m_DirectionalMatricesBuffer);
            auto otherLightShadowData = context.GetBuffer(m_OtherLightShadowDataBuffer);
            if (directional == nullptr || other == nullptr || constants == nullptr
                || directionalMatrices == nullptr || otherLightShadowData == nullptr) {
                return;
            }
            m_Shadows->Record(
                context.GetRenderer(),
                context.GetCommandList(),
                directional,
                other,
                constants,
                directionalMatrices,
                otherLightShadowData);
        }

        CommandQueueType GetQueueType() const noexcept { return CommandQueueType::Graphics; }

        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
        {
            m_Shadows->OnResize(renderer, width, height);
        }

        Shadows& GetShadows() noexcept { return *m_Shadows; }

    private:
        std::unique_ptr<Shadows> m_Shadows;
        const LightCullPass& m_LightCull;
        RGTextureHandle m_DirectionalHandle{};
        RGTextureHandle m_OtherHandle{};
        RGBufferHandle m_ConstantsBuffer{};
        RGBufferHandle m_DirectionalMatricesBuffer{};
        RGBufferHandle m_OtherLightShadowDataBuffer{};
    };
}

#endif // !__SHADOWSPASS_H__
