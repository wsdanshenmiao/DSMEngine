#pragma once
#ifndef __SHADOWS_H__
#define __SHADOWS_H__

#include <span>
#include <future>
#include <unordered_map>

#include "RenderResource.h"
#include "Collision/Frustum.h"

namespace DSM {
    namespace Math{
        class BoundingSphere;
    }


    struct ShadowSetting
    {
        constexpr static uint32_t sm_MaxCascadeCount = 4;

        enum MapSize
        {
            _256 = 256,
            _512 = 512,
            _1024 = 1024,
            _2048 = 2048,
            _4096 = 4096,
            _8192 = 8192
        };

        enum FilterMode
        {
            None,
            _PCF3x3,
            _PCF5x5,
            _PCF7x7,
            Count
        };

        struct Directional
        {
            MapSize size = MapSize::_2048;
            FilterMode filter = FilterMode::_PCF3x3;
            uint32_t cascadeCount = sm_MaxCascadeCount;
            // 级联所占的百分比
            Math::Vector3 cascadeRatio = { 0.1f, 0.25f, 0.5f };
            float cascadeFace = 0.1f;
        };

        struct Other
        {
            MapSize size = MapSize::_1024;
            FilterMode filter = FilterMode::_PCF3x3;
        };

        float distance = 1000.f;
        float distanceFade = 0.1f;
        Directional directionalSetting{};
        Other otherSetting{};
    };

    class Shadows
    {
        enum ShadowOption
        {
            None = 0,
            AlphaClip = 1 << 0,
            EnableDepthClip = 1 << 1,
            AllOptions = (1 << 2) - 1
        };
    public:
        Shadows(GraphicsRenderer& renderer);
        ~Shadows();

        // 阴影图由 RenderGraph 持有，本类只维护阴影渲染算法和 Framebuffer 缓存。
        // 拆成 LightCullPass / ShadowsPass 两个 graph pass 后，前者需要访问后者的实例来
        // 分配阴影槽位（Reserve*），因此提供这个访问点；构造时注册、析构时清除。
        static Shadows* GetActive() noexcept { return sm_Active; }

        void Setup();
        void SetShadowSetting(const ShadowSetting& setting) { sm_Setting = setting; }

        void Record(
            GraphicsRenderer& renderer,
            ICommandList& commandList,
            TextureHandle directionalShadowMap,
            TextureHandle otherShadowMap,
            BufferHandle shadowConstants,
            BufferHandle directionalMatrices,
            BufferHandle otherLightShadowData);
        void OnResize(GraphicsRenderer& renderer, uint32_t width, uint32_t height)
        {
            m_DirectionalShadowFramebuffers.clear();
            m_OtherShadowFramebuffers.clear();
            m_DirectionalShadowFB = nullptr;
            m_OtherShadowFB = nullptr;
            m_CachedDirectionalShadowMap = nullptr;
            m_CachedOtherShadowMap = nullptr;
        }

        Math::Vector4 ReserveDirectionalShadows(const SceneLightInstanceData& light);
        Math::Vector4 ReserveOtherShadows(const SceneLightInstanceData& light);

    private:
        void RenderDirectionalShadow(
            ICommandList& commandList,
            std::span<const SceneLightInstanceData> directionalLights,
            const Camera& camera);
        void RenderDirectionalShadow(
            ICommandList& commandList,
            const Math::BoundingSphere& boundingSphere,
            const SceneLightInstanceData& light,
            size_t index,
            size_t split,
            size_t tileSize);

        void RenderOtherShadow(
            ICommandList& commandList,
            std::span<const SceneLightInstanceData> otherLights);
        void RenderPointLightShadow(
            ICommandList& commandList,
            const SceneLightInstanceData& light,
            size_t index);
        void RenderSpotLightShadow(
            ICommandList& commandList,
            const SceneLightInstanceData& light,
            size_t index);

        void DrawModelShadow(
            ICommandList& commandList,
            IFramebuffer* framebuffer,
            const Math::Matrix4& viewProj,
            Viewport viewport,
            bool isDirectionalLightShadow,
            const Math::AxisAlignedBox& lightBounds);

        void DrawShadowObjects(
            ICommandList& commandList,
            IFramebuffer* framebuffer,
            const Math::Matrix4& viewProj,
            Viewport viewport,
            bool isDirectionalLightShadow,
            std::span<const GameObject> objects);

        Viewport GetTileViewport(size_t index, size_t split, size_t tileSize) const;

        Math::Matrix4 ConvertToAtlasMatrix(const Math::Matrix4& m, Math::Vector2 offset, float scale) const;

        void EnsureShadowTargets(
            TextureHandle directionalShadowMap,
            TextureHandle otherShadowMap);
        void CreateShadowPipelines(IFramebuffer* framebuffer);

        size_t GetCubeMapFaceIndex(const Math::Vector3& direction) const;
        Math::Vector3 GetCubeMapFaceDirection(size_t faceIndex) const;

        ShaderResource::OtherLightShadowData GetOtherLightShadowData(
            Math::Matrix4 viewProj,
            const Math::Vector2& offset,
            float scale,
            float border) const;

    private:
        IGraphicsPipeline* GetShadowPipeline(size_t index, ShadowSetting::FilterMode filter) const
        {
            return m_ShadowPipeline[index * ShadowSetting::FilterMode::Count + size_t(filter)].Get();
        }

    public:
        inline static ShadowSetting sm_Setting{};

        static constexpr size_t sm_MaxShadowedDirectionalLightCount = 4;
        static constexpr size_t sm_MaxShadowedOtherLightCount = 16;

    private:
        using ShadowMatrixArray = std::array<Math::Matrix4, sm_MaxShadowedDirectionalLightCount * ShadowSetting::sm_MaxCascadeCount>;
        using PipelineArray = std::array<GraphicsPipelineHandle, (AllOptions + 1) * ShadowSetting::FilterMode::Count>;

        inline static Shadows* sm_Active{ nullptr };

        IDevice* m_Device{nullptr};

        BufferHandle m_PassCB{};
        IBuffer* m_CacheMeshBuffer{nullptr};
        IBuffer* m_CacheMaterialBuffer{nullptr};

        ShadowMatrixArray m_DirectionalShadowMatrices{};
        std::array<ShaderResource::OtherLightShadowData, sm_MaxShadowedOtherLightCount> m_OtherLightShadowData{};
        std::vector<SceneLightInstanceData> m_ReservedDirectionalLights{};
        std::vector<SceneLightInstanceData> m_ReservedOtherLights{};
        size_t m_OtherLightShadowCount{0};

        FramebufferHandle m_DirectionalShadowFB;
        FramebufferHandle m_OtherShadowFB;
        // ShadowMap 来自多帧瞬态池；按物理纹理缓存 Framebuffer，避免每帧重建。
        std::unordered_map<ITexture*, FramebufferHandle> m_DirectionalShadowFramebuffers{};
        std::unordered_map<ITexture*, FramebufferHandle> m_OtherShadowFramebuffers{};
        // 仅用于快速判断当前帧是否需要切换活动 Framebuffer。
        ITexture* m_CachedDirectionalShadowMap = nullptr;
        ITexture* m_CachedOtherShadowMap = nullptr;

        ShaderHandle m_ShadowVS{};
        ShaderHandle m_ShadowVSClip{};
        ShaderHandle m_ShadowPS{};
        ShaderHandle m_ShadowPSClip{};
        std::array<VertexAttributeDesc, 2> m_VertexDescs{};

        PipelineArray m_ShadowPipeline{};
        BindingLayoutHandle m_ShadowBindingLayout;

        BindingSetHandle m_ShadowBindingSet;

        Math::Frustum m_CameraFrustum{};
    };
} // namespace DSM


#endif
