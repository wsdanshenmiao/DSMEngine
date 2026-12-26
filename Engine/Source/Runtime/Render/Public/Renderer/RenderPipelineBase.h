#pragma once
#ifndef __RENDER_PIPELINE_BASE_H__
#define __RENDER_PIPELINE_BASE_H__

#include "Renderer/GraphicsRenderer.h"
#include "RenderGraph/RenderGraph.h"
#include "Renderer/CommonPass/RenderResource.h"
#include "Renderer/CommonPass/Shadows.h"
#include "Renderer/CommonPass/LightingPass.h"
#include "Camera/CameraController.h"
#include "Shader/ShaderCache.h"
#include "InstrumentorTimer.h"
#include "RuntimeOverlay.h"
#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

namespace DSM {

    // Forward / Deferred 两条管线的公共骨架。
    // 管线持有 pass 所有权；每帧把 pass 注册进 RenderGraph，
    // 由 graph 完成声明收集、culling 与分段执行。
    class RenderPipelineBase : public IRenderPipeline
    {
    public:
        ~RenderPipelineBase() override
        {
            m_PassRegistrars.clear();
            m_PassResizeCallbacks.clear();
            m_RenderGraph.Clear();
            RenderResource::Destroy();
        }

        FrameGraphOutput Render(GraphicsRenderer& renderer, float deltaTime) override
        {
            m_CameraController->Update(deltaTime);
            {
                InstrumentationTimer timer{"Update Render Resource"};
                RenderResource::GetInstance().UpdateRenderResource(renderer.GetCamera());
            }

            FrameContext frame{};
            frame.deltaTime = deltaTime;
            frame.frameIndex = renderer.GetFrameIndex();
            frame.framesInFlight = renderer.GetBackBufferCount();
            const auto renderExtent = renderer.GetRenderExtent();
            const auto outputExtent = renderer.GetOutputExtent();
            frame.renderWidth = renderExtent.width;
            frame.renderHeight = renderExtent.height;
            frame.outputWidth = outputExtent.width;
            frame.outputHeight = outputExtent.height;
            frame.upscalerMode = renderer.GetUpscalerMode();
            const Scene activeScene = GetActiveScene();
            const uint64_t sceneHandle = activeScene.IsValid()
                ? activeScene.GetHandle().value : 0;
            const uint64_t historyEpoch = renderer.GetHistoryResetEpoch();
            frame.historyReset =
                !m_HasRenderedFrame ||
                sceneHandle != m_LastSceneHandle ||
                historyEpoch != m_LastHistoryResetEpoch;
            m_HasRenderedFrame = true;
            m_LastSceneHandle = sceneHandle;
            m_LastHistoryResetEpoch = historyEpoch;

            auto& graph = m_RenderGraph;
            graph.NewFrame(renderer.GetDevice(), frame);
            if (std::getenv("DSM_RG_DUMP") != nullptr) {
                graph.SetDumpCompileInfo(true);
            }
            // 管线只声明跨 Pass 的最终颜色；其余帧资源由生产 Pass 自己声明。
            DeclareFrameOutput(graph, renderer, frame);
            for (auto& registerPass : m_PassRegistrars) {
                registerPass(graph);
            }
            graph.Compile();
            return graph.Execute(renderer);
        }

        void RenderUI(GraphicsRenderer& renderer) override
        {
            IRuntimeOverlay* overlay = DSM_GetRuntimeOverlay();
            if (overlay == nullptr || !overlay->BeginWindow("Camera Settings")) {
                return;
            }

            float cameraSpeed = m_CameraController->GetMoveSpeed();
            if (overlay->SliderFloat("Camera Move Speed", &cameraSpeed, 0.1f, 10.0f)) {
                m_CameraController->SetMoveSpeed(cameraSpeed);
            }

            static constexpr UpscalerMode modes[] = {
                UpscalerMode::Taa,
                UpscalerMode::DlssQuality,
                UpscalerMode::DlssBalanced,
                UpscalerMode::DlssPerformance,
                UpscalerMode::DlssUltraPerformance,
                UpscalerMode::Dlaa};
            const UpscalerMode currentMode = renderer.GetUpscalerMode();
            if (overlay->BeginCombo("Upscaler", ToString(currentMode))) {
                for (const UpscalerMode mode : modes) {
                    const bool available = !IsDlssMode(mode) || renderer.IsDlssSupported();
                    const bool selected = mode == currentMode;
                    if (overlay->Selectable(ToString(mode), selected, available) && available) {
                        renderer.SetUpscalerMode(mode);
                    }
                }
                overlay->EndCombo();
            }
            const auto renderExtent = renderer.GetRenderExtent();
            const auto outputExtent = renderer.GetOutputExtent();
            const std::string extentText = std::format(
                "{} x {} -> {} x {}",
                renderExtent.width, renderExtent.height,
                outputExtent.width, outputExtent.height);
            overlay->Text(extentText.c_str());
            overlay->EndWindow();
        }

        void OnResizeRenderTexture(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override
        {
            m_RenderGraph.ResetResourcePools();
            for (auto& resizePass : m_PassResizeCallbacks) {
                resizePass(renderer, width, height);
            }
        }

        void OnResizeFrameBuffer(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override {}

        // 注册一个 pass（构造期使用），返回引用便于配置。
        template <typename T, typename... Args>
        T& AddPass(Args&&... args)
        {
            auto pass = std::make_shared<T>(std::forward<Args>(args)...);
            auto& ref = *pass;

            std::string name = typeid(T).name();
            if (const auto pos = name.find_last_of(':'); pos != std::string::npos) {
                name = name.substr(pos + 1);
            }
            m_PassNames.push_back(name);

            CommandQueueType queue = CommandQueueType::Graphics;
            if constexpr (requires(const T& value) { value.GetQueueType(); }) {
                queue = pass->GetQueueType();
            }

            m_PassRegistrars.emplace_back(
                [pass, name, queue](RenderGraph& graph) {
                    graph.AddPass(
                        name,
                        queue,
                        RGPassFlags::None,
                        [pass](RenderGraphBuilder& builder) { pass->Setup(builder); },
                        [pass](RenderGraphContext& context) { pass->ExecutePass(context); });
                });

            if constexpr (requires(T& value, GraphicsRenderer& renderer, uint32_t width, uint32_t height)
                { value.OnResize(renderer, width, height); }) {
                m_PassResizeCallbacks.emplace_back(
                    [pass](GraphicsRenderer& renderer, uint32_t width, uint32_t height) {
                        pass->OnResize(renderer, width, height);
                    });
            }
            return ref;
        }

        RenderGraph& GetRenderGraph() noexcept { return m_RenderGraph; }

    protected:
        // 在派生类构造函数中、注册 pass 之前调用。
        void Initialize(GraphicsRenderer& renderer)
        {
            renderer.GetShaderCache().ResetStats();
            RenderResource::Create(renderer.GetDevice());

            m_CameraController = std::make_unique<CameraController>();
            m_CameraController->InitCamera(&renderer.GetCamera());
        }

        // 派生类构造结束后调用，输出一次 shader 编译统计与 pass 名单。
        void LogPipelineSetup(GraphicsRenderer& renderer, const char* pipelineName)
        {
            const auto stats = renderer.GetShaderCache().GetStats();
            DSM_CORE_INFO("{} 管线构建完成，shader 编译 {} 次，内存命中 {} 次，磁盘命中 {} 次",
                pipelineName, stats.compilations, stats.memoryHits, stats.diskHits);
            std::string passNames;
            for (size_t i = 0; i < m_PassNames.size(); ++i) {
                passNames += std::format(" [{}]{}", i, m_PassNames[i]);
            }
            DSM_CORE_INFO("RenderGraph pass 序列:{}", passNames);
        }

    private:
        void DeclareFrameOutput(
            RenderGraph& graph,
            GraphicsRenderer& renderer,
            const FrameContext& frame)
        {
            // 最终颜色由 Graph 创建和池化，UI 只消费 FrameGraphOutput。
            const uint32_t renderWidth = std::max(frame.renderWidth, 1u);
            const uint32_t renderHeight = std::max(frame.renderHeight, 1u);
            const uint32_t outputWidth = std::max(frame.outputWidth, 1u);
            const uint32_t outputHeight = std::max(frame.outputHeight, 1u);

            TextureDesc sceneDesc = TextureDesc()
                .SetWidth(renderWidth)
                .SetHeight(renderHeight)
                .SetFormat(Format::RGBA16_FLOAT)
                .SetInitialState(ResourceStates::RenderTarget)
                .SetIsRenderTarget(true)
                .SetClearValue(Color{0.0f, 0.0f, 0.0f, 1.0f})
                .SetDebugName("FrameGraph.SceneColor");
            m_SceneColor = graph.CreateTexture({
                sceneDesc,
                "Frame.SceneColor",
                RGResourceKind::Transient,
                ResourceStates::RenderTarget,
                ResourceStates::Unknown });

            TextureDesc temporalDesc = TextureDesc()
                .SetWidth(outputWidth)
                .SetHeight(outputHeight)
                .SetFormat(Format::RGBA16_FLOAT)
                .SetInitialState(ResourceStates::UnorderedAccess)
                .SetIsRenderTarget(true)
                .SetIsUAV(true)
                .SetDebugName("FrameGraph.TemporalColor");
            m_TemporalColor = graph.CreateTexture({
                temporalDesc,
                "Frame.TemporalColor",
                RGResourceKind::Transient,
                ResourceStates::UnorderedAccess,
                ResourceStates::Unknown });

            const Format colorFormat = Format::RGBA8_UNORM;
            TextureDesc colorDesc = TextureDesc()
                .SetWidth(outputWidth)
                .SetHeight(outputHeight)
                .SetFormat(colorFormat)
                .SetInitialState(ResourceStates::RenderTarget)
                .SetIsRenderTarget(true)
                .SetIsUAV(true)
                .SetClearValue(Color{0.0f, 0.0f, 0.0f, 1.0f})
                .SetDebugName("FrameGraph.Color");
            m_FrameColor = graph.CreateTexture({
                colorDesc,
                "Frame.Color",
                RGResourceKind::Extracted,
                ResourceStates::RenderTarget,
                ResourceStates::Common });
            graph.SetSceneOutput(m_SceneColor);
            graph.SetTemporalOutput(m_TemporalColor);
            graph.SetFinalOutput(m_FrameColor);
        }

        std::vector<std::function<void(RenderGraph&)>> m_PassRegistrars{};
        std::vector<std::function<void(GraphicsRenderer&, uint32_t, uint32_t)>> m_PassResizeCallbacks{};
        std::vector<std::string> m_PassNames{};
        RenderGraph m_RenderGraph{};
        std::unique_ptr<CameraController> m_CameraController{};
        RGTextureHandle m_SceneColor{};
        RGTextureHandle m_TemporalColor{};
        RGTextureHandle m_FrameColor{};
        bool m_HasRenderedFrame = false;
        uint64_t m_LastSceneHandle = 0;
        uint64_t m_LastHistoryResetEpoch = 0;
    };
}

#endif // !__RENDER_PIPELINE_BASE_H__
