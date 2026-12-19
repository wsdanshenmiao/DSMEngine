#pragma once

#include "Render/GaussianRenderSettings.h"

#include "Runtime/Render/Renderer/RenderPipelineBase.h"

#include <cstdint>
#include <memory>
#include <string>

namespace DSM::GaussianSplatting {

    class GaussianSplattingPass;
    class GaussianScene;
    struct GaussianGpuDiagnostics;

    class GaussianSplattingRenderPipeline final : public RenderPipelineBase
    {
    public:
        GaussianSplattingRenderPipeline(
            std::shared_ptr<GaussianScene> scene,
            const GaussianRenderSettings& settings = {});

        void RenderUI(GraphicsRenderer& renderer) override;

        [[nodiscard]] bool CaptureDiagnostics(
            GraphicsRenderer& renderer,
            GaussianGpuDiagnostics& diagnostics,
            std::string& error) const;

        [[nodiscard]] uint32_t GetGaussianCount() const noexcept;
        [[nodiscard]] uint32_t GetRecordCapacity() const noexcept;

    private:
        void FrameScene();

    private:
        GaussianSplattingPass* m_Pass = nullptr;
        std::shared_ptr<GaussianScene> m_Scene{};
    };

}
