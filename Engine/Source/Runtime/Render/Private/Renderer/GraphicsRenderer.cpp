#include "Renderer/GraphicsRenderer.h"
#include "Renderer/RendererDX12.h"
#include "Event/ApplicationEvent.h"
#include "Window.h"
#include "InstrumentorTimer.h"
#include "InstrumentorMacro.h"
#include "Shader/ShaderCache.h"
#include "Upscaler/UpscalerContext.h"

#include <cmath>

namespace DSM{

    GraphicsRenderer::GraphicsRenderer(RenderParameters renderDesc)
        : m_UpscalerMode(renderDesc.upscalerMode)
    {
        DSM_CORE_ASSERT(renderDesc.window != nullptr, "RenderParameters.window must be valid");
        switch (renderDesc.api) {
        case GraphicsAPI::D3D12:
            m_Internal = std::make_unique<RendererDX12>(renderDesc);
            break;
        default:
            break;
        }

        DSM_CORE_ASSERT(m_Internal != nullptr, "Unsupported graphics API");
        if (m_Internal == nullptr) {
            return;
        }

        m_ShaderCache = std::make_unique<ShaderCache>(*m_Internal->device);

        m_OutputExtent = {
            std::max(renderDesc.window->GetWidth(), 1u),
            std::max(renderDesc.window->GetHeight(), 1u)};
        UpdateRenderExtent();
        ResizeFrameBuffer(renderDesc.window->GetWidth(), renderDesc.window->GetHeight());
        ResizeRenderTexture(renderDesc.window->GetWidth(), renderDesc.window->GetHeight());
    }

    GraphicsRenderer::~GraphicsRenderer()
    {
        m_RenderPipeline = nullptr;
        m_FrameGraphOutput = {};
        if (m_Internal != nullptr && m_Internal->device != nullptr) {
            m_Internal->device->WaitForIdle();
            m_Internal->device->RunGarbageCollection();
        }
        UpscalerContext::Get().ReleaseResources();
        m_ShaderCache = nullptr;
        m_Internal = nullptr;
    }


    void GraphicsRenderer::OnEvent(Event &event)
    {
        EventDispatcher dispatcher{event};
        dispatcher.Dispatch<WindowResizeEvent>([this](WindowResizeEvent& event){
            // 最小化/隐藏窗口会报告 0x0，不能把逻辑输出尺寸降成 1x1。
            if (event.GetWidth() == 0 || event.GetHeight() == 0) {
                return false;
            }
            const auto& bufferDesc = m_Internal->GetCurrentBackBuffer()->GetDesc();
            if(bufferDesc.width == event.GetWidth() && bufferDesc.height == event.GetHeight())
                return false;

            // 最小为1
            const uint32_t clampedWidth = std::max(event.GetWidth(), 1u);
            const uint32_t clampedHeight = std::max(event.GetHeight(), 1u);
            ResizeFrameBuffer(clampedWidth, clampedHeight);
            // Runtime 没有 EditorViewport，窗口尺寸就是输出尺寸；Editor 会在下一帧覆盖为视口尺寸。
            ResizeRenderTexture(clampedWidth, clampedHeight);
            if(m_RenderPipeline != nullptr){
                m_RenderPipeline->OnResizeFrameBuffer(*this, clampedWidth, clampedHeight);
            }
            return true;
        });
        m_Internal->OnEvent(event);
    }

    void GraphicsRenderer::ResizeRenderTexture(uint32_t width, uint32_t height)
    {
        m_Internal->device->WaitForIdle();
        m_FrameGraphOutput = {};

        const uint32_t clampedWidth = std::max(width, 1u);
        const uint32_t clampedHeight = std::max(height, 1u);
        const bool extentChanged =
            m_OutputExtent.width != clampedWidth ||
            m_OutputExtent.height != clampedHeight;
        if (IsDlssMode(m_UpscalerMode) &&
            extentChanged) {
            UpscalerContext::Get().ReleaseResources();
            UpscalerContext::Get().ResetHistory();
        }
        if (extentChanged) {
            RequestHistoryReset();
        }
        m_OutputExtent = {clampedWidth, clampedHeight};
        UpdateRenderExtent();
        UpdateCameraExtent();

        m_Internal->colorTex = m_Internal->device->CreateTexture(TextureDesc()
            .SetWidth(clampedWidth)
            .SetHeight(clampedHeight)
            .SetFormat(GetCurrentBackBuffer()->GetDesc().format)
            .SetClearValue(Color{0.0f, 0.0f, 0.0f, 1.0f})
            .SetInitialState(ResourceStates::RenderTarget)
            .SetIsRenderTarget(true)
            .SetDebugName("Renderer::ColorTexture"));

        // 由于交换链改变大小时所有额外的 Buffer 引用都需要释放
        if(m_RenderPipeline != nullptr){
            m_RenderPipeline->OnResizeRenderTexture(
                *this, m_RenderExtent.width, m_RenderExtent.height);
        }
    }

    bool GraphicsRenderer::SetUpscalerMode(UpscalerMode mode)
    {
        if (mode == m_UpscalerMode) {
            return true;
        }
        if (IsDlssMode(mode) && !IsDlssSupported()) {
            DSM_CORE_WARN("{} 不可用，继续使用 TAA", ToString(mode));
            return false;
        }

        m_Internal->device->WaitForIdle();
        // 模式切换可能发生在 UI 绘制帧内，当前帧输出仍需供 UI 与 Present 使用。
        // m_FrameGraphOutput 在下一帧 Render 开始前统一释放。
        UpscalerContext::Get().ReleaseResources();
        const UpscalerMode previousMode = m_UpscalerMode;
        m_UpscalerMode = mode;
        UpdateRenderExtent();
        if (m_UpscalerMode != mode) {
            m_UpscalerMode = previousMode;
            UpdateRenderExtent();
            return false;
        }
        UpdateCameraExtent();
        UpscalerContext::Get().ResetHistory();
        RequestHistoryReset();
        if (m_RenderPipeline != nullptr) {
            m_RenderPipeline->OnResizeRenderTexture(
                *this, m_RenderExtent.width, m_RenderExtent.height);
        }
        DSM_CORE_INFO("超分模式切换为 {}，渲染 {}x{}，输出 {}x{}",
            ToString(m_UpscalerMode), m_RenderExtent.width, m_RenderExtent.height,
            m_OutputExtent.width, m_OutputExtent.height);
        return true;
    }

    bool GraphicsRenderer::IsDlssSupported() const
    {
        return UpscalerContext::Get().IsDlssSupported();
    }

    IFramebuffer *GraphicsRenderer::GetFramebuffer(uint32_t index)
    {
        return index < m_Internal->swapChainFramebuffers.size() ? m_Internal->swapChainFramebuffers[index] : nullptr;
    }

    void GraphicsRenderer::InitWindowUI(WindowUI *windowUI)
    {
        m_Internal->InitWindowUI(windowUI);
    }

    void GraphicsRenderer::DestroyWindowUI()
    {
        m_Internal->DestroyWindowUI();
    }

   void GraphicsRenderer::Render(float deltaTime)
   {
        UpdateProjectionHistoryReset();
        if (IsDlssMode(m_UpscalerMode) && !IsDlssSupported()) {
            DSM_CORE_WARN("DLSS 运行时失效，回退 TAA：{}",
                UpscalerContext::Get().GetLastError());
            SetUpscalerMode(UpscalerMode::Taa);
        }
       auto callback = [this](const auto& func){
            if(func != nullptr){
                func(*this, m_Internal->frameIndex);
            }
        };

        // 执行渲染与回调函数
        callback(beforeFrame);
        if(InstrumentationTimer timer{"Begin Frame"}; BeginFrame()){
            if (IsDlssMode(m_UpscalerMode)) {
                if (!UpscalerContext::Get().BeginFrame(
                        static_cast<uint32_t>(m_Internal->frameIndex))) {
                    DSM_CORE_WARN(
                        "Streamline BeginFrame 失败，回退 TAA：{}",
                        UpscalerContext::Get().GetLastError());
                    SetUpscalerMode(UpscalerMode::Taa);
                }
            }
            timer.Stop();
            callback(beforeRender);
            // 输出引用需要跨过 UI 提交和 Present；下一帧开始时才释放旧输出。
            m_FrameGraphOutput = {};
            if(m_RenderPipeline != nullptr){
                PROFILE_SCOPE("Render Scene");
                m_FrameGraphOutput = m_RenderPipeline->Render(*this, deltaTime);
            }
            m_Internal->BeginWindowUI();
            if(m_RenderPipeline != nullptr){
                m_RenderPipeline->RenderUI(*this);
            }
            m_Internal->RenderWindowUI(m_FrameGraphOutput.finalColorPhysical);
            callback(afterRender);

            callback(beforePresent);
            PROFILE_SCOPE("Present");
            Present();
            callback(afterPresent);
        }

        m_Internal->frameIndex++;
    }

    void GraphicsRenderer::UpdateRenderExtent()
    {
        RenderExtent requested = m_OutputExtent;
        if (IsDlssMode(m_UpscalerMode)) {
            if (!UpscalerContext::Get().GetRenderExtent(
                    m_UpscalerMode, m_OutputExtent.width, m_OutputExtent.height, requested)) {
                DSM_CORE_WARN("无法获取 {} 渲染尺寸，回退 TAA：{}",
                    ToString(m_UpscalerMode), UpscalerContext::Get().GetLastError());
                m_UpscalerMode = UpscalerMode::Taa;
                requested = m_OutputExtent;
            }
        }
        m_RenderExtent = {
            std::max(requested.width, 1u),
            std::max(requested.height, 1u)};
    }

    void GraphicsRenderer::UpdateCameraExtent()
    {
        m_Camera.SetViewPort(Viewport{
            float(m_RenderExtent.width), float(m_RenderExtent.height)});
        const float aspect =
            float(std::max(m_OutputExtent.width, 1u)) /
            float(std::max(m_OutputExtent.height, 1u));
        m_Camera.SetFrustum(
            m_Camera.GetFovY(),
            aspect,
            m_Camera.GetNearZ(),
            m_Camera.GetFarZ());
    }

    void GraphicsRenderer::UpdateProjectionHistoryReset()
    {
        const float fovY = m_Camera.GetFovY();
        const float aspect = m_Camera.GetAspectRatio();
        const float nearZ = m_Camera.GetNearZ();
        const float farZ = m_Camera.GetFarZ();
        const bool reversedZ = m_Camera.IsReversedZ();
        const auto changed = [](float lhs, float rhs) {
            return std::abs(lhs - rhs) > 1e-6f;
        };
        if (!m_HasProjectionSignature ||
            changed(fovY, m_LastFovY) ||
            changed(aspect, m_LastAspect) ||
            changed(nearZ, m_LastNearZ) ||
            changed(farZ, m_LastFarZ) ||
            reversedZ != m_LastReversedZ) {
            m_LastFovY = fovY;
            m_LastAspect = aspect;
            m_LastNearZ = nearZ;
            m_LastFarZ = farZ;
            m_LastReversedZ = reversedZ;
            m_HasProjectionSignature = true;
            RequestHistoryReset();
        }
    }

}
