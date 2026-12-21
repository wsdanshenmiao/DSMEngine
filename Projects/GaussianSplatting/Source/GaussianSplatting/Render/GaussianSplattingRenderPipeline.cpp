#include "Render/GaussianSplattingRenderPipeline.h"

#include "Render/GaussianRenderSettings.h"
#include "Render/GaussianSplattingPass.h"

#include "Runtime/EngineRuntime/DSMEngine.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/RenderCore/RenderGraph/RenderGraphContext.h"
#include "Runtime/RenderCore/Shader/ShaderCache.h"

#include <algorithm>
#include <cstdint>
#include <imgui.h>

namespace DSM::GaussianSplatting {

    GaussianSplattingRenderPipeline::GaussianSplattingRenderPipeline(
        std::shared_ptr<GaussianScene> scene,
        const GaussianRenderSettings& settings)
        : m_Scene(std::move(scene))
    {
        auto& renderer = *DSMEngine::sm_GlobalContext.renderer;
        Initialize(renderer);
        m_Pass = &AddPass<GaussianSplattingPass>(renderer, m_Scene);
        m_Pass->GetSettings() = settings;
        FrameScene();
        LogPipelineSetup(renderer, "GaussianSplatting");
    }

    void GaussianSplattingRenderPipeline::FrameScene()
    {
        if (m_Scene == nullptr || m_Scene->GetGaussianCount() == 0) {
            return;
        }
        auto& camera = DSMEngine::sm_GlobalContext.renderer->GetCamera();
        const Math::Vector3 center = m_Scene->GetBoundsCenter();
        const float radius = std::max(m_Scene->GetBoundsRadius(), 0.5f);
        const Math::Vector3 direction =
            Math::Vector3{0.15f, 0.12f, -1.0f}.Normalized();
        const Math::Vector3 position = center + direction * (radius * 1.8f);
        camera.SetPosition(position);
        camera.LookAt(center, {0.0f, 1.0f, 0.0f});
        camera.SetNearZ(std::max(radius * 0.001f, 0.01f));
        camera.SetFarZ(std::max(radius * 100.0f, 1000.0f));
    }

    void GaussianSplattingRenderPipeline::RenderUI(GraphicsRenderer& renderer)
    {
        if (ImGui::GetCurrentContext() == nullptr) {
            return;
        }
        RenderPipelineBase::RenderUI(renderer);
        if (m_Pass == nullptr) {
            return;
        }

        if (ImGui::Begin("Gaussian Splatting")) {
            auto& settings = m_Pass->GetSettings();
            ImGui::Text(
                "Gaussians: %u",
                m_Pass->GetGaussianCount());
            ImGui::Text(
                "Record capacity: %u",
                m_Pass->GetRecordCapacity());
            ImGui::SliderFloat(
                "Low-pass",
                &settings.lowPassFilter,
                0.0f,
                2.0f,
                "%.3f");
            ImGui::SliderFloat(
                "Max radius",
                &settings.maximumRadiusPixels,
                64.0f,
                4096.0f,
                "%.0f");
            const char* debugModes[] = {"Final", "Alpha", "Depth"};
            int debugMode = static_cast<int>(settings.debugMode);
            if (ImGui::Combo(
                    "Debug",
                    &debugMode,
                    debugModes,
                    static_cast<int>(std::size(debugModes)))) {
                settings.debugMode = static_cast<uint32_t>(debugMode);
            }
        }
        ImGui::End();
    }

    bool GaussianSplattingRenderPipeline::CaptureDiagnostics(
        GraphicsRenderer& renderer,
        GaussianGpuDiagnostics& diagnostics,
        std::string& error) const
    {
        if (m_Pass == nullptr) {
            error = "Gaussian Splatting pass 未初始化。";
            return false;
        }
        return m_Pass->CaptureDiagnostics(renderer, diagnostics, error);
    }

    uint32_t GaussianSplattingRenderPipeline::GetGaussianCount() const noexcept
    {
        return m_Pass != nullptr ? m_Pass->GetGaussianCount() : 0u;
    }

    uint32_t GaussianSplattingRenderPipeline::GetRecordCapacity() const noexcept
    {
        return m_Pass != nullptr ? m_Pass->GetRecordCapacity() : 0u;
    }

}

