#pragma once
#ifndef __RENDER_PIPELINE_BASE_H__
#define __RENDER_PIPELINE_BASE_H__

#include "Runtime/Render/Renderer/GraphicsRenderer.h"
#include "Runtime/Render/RenderGraph/RenderGraph.h"
#include "Runtime/Render/Renderer/CommonPass/RenderResource.h"
#include "Runtime/Render/Camera/CameraController.h"
#include "Runtime/Render/Shader/ShaderCache.h"
#include "Runtime/Core/InstrumentorTimer.h"

#include <imgui.h>

#include <memory>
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
            m_Passes.clear();
            m_RenderGraph.Clear();
            RenderResource::Destroy();
        }

        void Render(GraphicsRenderer& renderer, float deltaTime) override
        {
            m_CameraController->Update(deltaTime);
            {
                InstrumentationTimer timer{"Update Render Resource"};
                RenderResource::GetInstance().UpdateRenderResource(renderer.GetCamera());
            }

            FrameContext frame{};
            frame.camera = &renderer.GetCamera();
            frame.deltaTime = deltaTime;
            frame.frameIndex = renderer.GetFrameIndex();
            const auto& viewport = renderer.GetCamera().GetViewPort();
            frame.viewportWidth = static_cast<uint32_t>(viewport.Width());
            frame.viewportHeight = static_cast<uint32_t>(viewport.Height());

            auto& graph = m_RenderGraph;
            graph.NewFrame(renderer.GetDevice(), frame);
            DeclareFrameTextures(graph);
            for (auto& pass : m_Passes) {
                graph.AddPass(*pass);
            }
            graph.Compile();
            graph.Execute(renderer);
        }

        void RenderUI(GraphicsRenderer& renderer) override
        {
            if (ImGui::Begin("Camera Settings")) {
                float cameraSpeed = m_CameraController->GetMoveSpeed();
                if (ImGui::SliderFloat("Camera Move Speed", &cameraSpeed, 0.1f, 10.0f)) {
                    m_CameraController->SetMoveSpeed(cameraSpeed);
                }
            }
            ImGui::End();
        }

        void OnResizeRenderTexture(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override
        {
            RenderResource::GetInstance().OnResize(renderer, width, height);
            for (auto& pass : m_Passes) {
                pass->OnResize(renderer, width, height);
            }
        }

        void OnResizeFrameBuffer(GraphicsRenderer& renderer, uint32_t width, uint32_t height) override {}

        // 注册一个 pass（构造期使用），返回引用便于配置。
        template <typename T, typename... Args>
        T& AddPass(Args&&... args)
        {
            auto pass = std::make_unique<T>(std::forward<Args>(args)...);
            auto& ref = *pass;
            m_Passes.push_back(std::move(pass));
            return ref;
        }

        RenderGraph& GetRenderGraph() noexcept { return m_RenderGraph; }

    protected:
        // 在派生类构造函数中、注册 pass 之前调用。
        void Initialize(GraphicsRenderer& renderer)
        {
            DSM_CORE_ASSERT(DSMEngine::sm_GlobalContext.renderer != nullptr,
                "Renderer must be initialized before creating a render pipeline");
            renderer.GetShaderCache().ResetStats();
            RenderResource::Create(renderer.GetDevice());
            const auto& colorTextureDesc = renderer.GetColorTexture()->GetDesc();
            RenderResource::GetInstance().OnResize(renderer, colorTextureDesc.width, colorTextureDesc.height);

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
            for (size_t i = 0; i < m_Passes.size(); ++i) {
                std::string name = typeid(*m_Passes[i]).name();  // "class DSM::SkyboxPass"
                const auto pos = name.find_last_of(':');
                if (pos != std::string::npos) name = name.substr(pos + 1);
                passNames += std::format(" [{}]{}", i, name);
            }
            DSM_CORE_INFO("RenderGraph pass 序列:{}", passNames);
        }

    private:
        // 把 RenderResource 的公共纹理表声明为帧级命名纹理，
        // pass 在 Setup 里按名字引用。RG-1 阶段物理资源仍由 RenderResource 创建，
        // RG-3 起 transient 纹理由 graph 池接管。
        void DeclareFrameTextures(RenderGraph& graph)
        {
            auto& renderRes = RenderResource::GetInstance();
            graph.DeclareNamedTexture("Color", renderRes.GetCommonTexture(CommonTextureSlot::Color));
            graph.DeclareNamedTexture("Depth", renderRes.GetCommonTexture(CommonTextureSlot::Depth));
            graph.DeclareNamedTexture("Normal", renderRes.GetCommonTexture(CommonTextureSlot::Normal));
            graph.DeclareNamedTexture("Noise", renderRes.GetCommonTexture(CommonTextureSlot::Noise));
            graph.DeclareNamedTexture("SSAO", renderRes.GetCommonTexture(CommonTextureSlot::SSAO));
            graph.DeclareNamedTexture("DirectionalShadowMap", renderRes.GetCommonTexture(CommonTextureSlot::DirectionalShadowMap));
            graph.DeclareNamedTexture("OtherShadowMap", renderRes.GetCommonTexture(CommonTextureSlot::OtherShadowMap));
            graph.DeclareNamedTexture("MotionVector", renderRes.GetCommonTexture(CommonTextureSlot::MotionVector));
            graph.DeclareNamedTexture("AlbedoMetallic", renderRes.GetCommonTexture(CommonTextureSlot::AlbedoMetallic));
            graph.DeclareNamedTexture("MaterialAttributes", renderRes.GetCommonTexture(CommonTextureSlot::MaterialAttributes));
        }

        std::vector<std::unique_ptr<IRenderPass>> m_Passes{};
        RenderGraph m_RenderGraph{};
        std::unique_ptr<CameraController> m_CameraController{};
    };
}

#endif // !__RENDER_PIPELINE_BASE_H__
