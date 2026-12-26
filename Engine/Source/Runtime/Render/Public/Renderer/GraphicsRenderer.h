#pragma once
#ifndef __GRAPHICS_RENDERER_H__
#define __GRAPHICS_RENDERER_H__

#include "DSM/Engine/ModuleExport.h"

#include <set>
#include <functional>
#include <memory>
#include <vector>
#include "DSMRHI.h"
#include "Upscaler/UpscalerSettings.h"
#include "Macro.h"
#include "Camera/Camera.h"
#include "RenderGraph/RenderGraphTypes.h"

namespace DSM {
    class Window;
    class Event;
    class ShaderCache;
    struct WindowUI;
    class GraphicsRenderer;

    class DefaultMessageCallback : public IMessageCallback
    {
    public:
        void Message(MessageSeverity severity, const char* messageText) const override
        {
            std::string msg{messageText};
            switch (severity) {
            case MessageSeverity::Error:
                DSM_CORE_ERROR("{}", msg);
                break;
            case MessageSeverity::Fatal:
                DSM_CORE_CRITICAL("{}", msg);
                break;
            case MessageSeverity::Info:
                DSM_CORE_INFO("{}", msg);
                break;
            case MessageSeverity::Warning:
                DSM_CORE_WARN("{}", msg);
                break;
            default:
                break;
            }
        }
    };

    struct IRenderPipeline
    {
        virtual ~IRenderPipeline() = default;
        virtual FrameGraphOutput Render(GraphicsRenderer& renderer, float deltaTime) = 0;
        virtual void RenderUI(GraphicsRenderer& renderer) = 0;
        virtual void OnResizeFrameBuffer(GraphicsRenderer& renderer, uint32_t width, uint32_t height) = 0;
        virtual void OnResizeRenderTexture(GraphicsRenderer& renderer, uint32_t width, uint32_t height) = 0;
    };

    struct RenderParameters
    {
        GraphicsAPI api = GraphicsAPI::D3D12;
        bool logBufferLifetime = false;
        bool enableDebugLayer = true;
        bool allowModeSwitch = false;
        bool startFullscreen = false;
        bool vsyncEnabled = false;
        uint32_t swapChainBufferCount = 3;
        Format swapChainFormat = Format::SRGBA8_UNORM;
        uint32_t swapChainSampleCount = 1;
        uint32_t swapChainSampleQuality = 0;
        uint32_t refreshRate = 0;
        Window* window = nullptr;
        IMessageCallback* callback = nullptr;
        UpscalerMode upscalerMode = UpscalerMode::DlssQuality;
    };

    class GraphicsRenderer
    {
        friend class RendererDX12;
    public:
        using RenderCallbackFunc = std::function<void(GraphicsRenderer&, uint32_t)>;

        GraphicsRenderer(RenderParameters renderDesc);
        virtual ~GraphicsRenderer();

        // 各个图形后端初始化 UI
        DSM_RENDER_API void InitWindowUI(WindowUI* windowUI);
		DSM_RENDER_API void DestroyWindowUI();

       void SetRenderPipeline(std::unique_ptr<IRenderPipeline> renderPipeline) { m_RenderPipeline = std::move(renderPipeline); }
       void ResetRenderPipeline() { m_RenderPipeline = nullptr; }

       void Render(float deltaTime);
        void OnEvent(Event& event);

        DSM_RENDER_API void ResizeRenderTexture(uint32_t width, uint32_t height);
        void ResizeFrameBuffer(uint32_t width, uint32_t height) { m_Internal->ResizeFramebuffer(width, height); }
        bool SetUpscalerMode(UpscalerMode mode);
        // 相机瞬移、场景切换等无法从连续运动推断的情况由调用方显式通知。
        void RequestHistoryReset() noexcept { ++m_HistoryResetEpoch; }
        uint64_t GetHistoryResetEpoch() const noexcept { return m_HistoryResetEpoch; }

        IDevice* GetDevice() const { return m_Internal->device; }
        GraphicsAPI GetGraphicsAPI() const { return m_Internal->GetGraphicsAPI(); };
        uint32_t GetFrameIndex() const { return m_Internal->frameIndex; }
        UpscalerMode GetUpscalerMode() const noexcept { return m_UpscalerMode; }
        RenderExtent GetRenderExtent() const noexcept { return m_RenderExtent; }
        RenderExtent GetOutputExtent() const noexcept { return m_OutputExtent; }
        bool IsDlssSupported() const;

        ITexture* GetCurrentBackBuffer() { return m_Internal->GetCurrentBackBuffer(); }
        ITexture* GetBackBuffer(uint32_t index) { return m_Internal->GetBackBuffer(index); }
        uint32_t GetCurrentBackBufferIndex() { return m_Internal->GetCurrentBackBufferIndex(); }
        uint32_t GetBackBufferCount() { return m_Internal->GetBackBufferCount(); }
        IFramebuffer* GetCurrentFramebuffer() { return GetFramebuffer(GetCurrentBackBufferIndex()); }
        IFramebuffer* GetFramebuffer(uint32_t index);
        // 旧式独立渲染管线的目标纹理；RenderGraph 驱动管线必须读取 FrameGraphOutput。
        ITexture* GetColorTexture() { return m_Internal->colorTex; }

        Camera& GetCamera() noexcept { return m_Camera; }
        ShaderCache& GetShaderCache() noexcept { return *m_ShaderCache; }
        const ShaderCache& GetShaderCache() const noexcept { return *m_ShaderCache; }
        // 当前帧图最终输出，在 UI 与 Present 使用期间保持有效。
        const FrameGraphOutput& GetFrameGraphOutput() const noexcept { return m_FrameGraphOutput; }

    protected:
        bool BeginFrame() { return m_Internal->BeginFrame(); }
        void Present() { m_Internal->Present(); }

    public:
        RenderCallbackFunc beforeFrame = nullptr;
        RenderCallbackFunc beforeRender = nullptr;
        RenderCallbackFunc afterRender = nullptr;
        RenderCallbackFunc beforePresent = nullptr;
        RenderCallbackFunc afterPresent = nullptr;

    protected:
        struct IRendererInternal
        {
            DeviceHandle device;
            RenderParameters desc;
            std::vector<FramebufferHandle> swapChainFramebuffers{};
            TextureHandle colorTex;
            uint32_t frameIndex = 1;

            virtual ~IRendererInternal() = default;

            [[nodiscard]] virtual GraphicsAPI GetGraphicsAPI() const = 0;

            virtual ITexture* GetCurrentBackBuffer() = 0;
            virtual ITexture* GetBackBuffer(uint32_t index) = 0;
            virtual uint32_t GetCurrentBackBufferIndex() = 0;
            virtual uint32_t GetBackBufferCount() = 0;
            virtual void ResizeSwapChain(uint32_t width, uint32_t height) = 0;

            virtual void InitWindowUI(WindowUI* windowUI) = 0;
            virtual void DestroyWindowUI() = 0;

            virtual void BeginWindowUI() = 0;
            virtual void RenderWindowUI(ITexture* finalColor) = 0;

            virtual void OnEvent(Event& event) = 0;

            virtual bool BeginFrame() = 0;
            virtual void Present() = 0;

            void ResizeFramebuffer(uint32_t width, uint32_t height)
            {
                swapChainFramebuffers.clear();

                ResizeSwapChain(width, height);
                swapChainFramebuffers.resize(GetBackBufferCount());

                for(uint32_t i = 0; i < GetBackBufferCount(); ++i){
                    swapChainFramebuffers[i] = device->CreateFramebuffer(
                        FramebufferDesc().AddColorAttachment(GetBackBuffer(i)));
                }
            }
        };
        std::unique_ptr<IRendererInternal> m_Internal;
        std::unique_ptr<ShaderCache> m_ShaderCache;
        std::unique_ptr<IRenderPipeline> m_RenderPipeline;
        Camera m_Camera;
        FrameGraphOutput m_FrameGraphOutput{};
        UpscalerMode m_UpscalerMode = UpscalerMode::Taa;
        RenderExtent m_RenderExtent{};
        RenderExtent m_OutputExtent{};
        uint64_t m_HistoryResetEpoch = 0;
        bool m_HasProjectionSignature = false;
        float m_LastFovY = 0.0f;
        float m_LastAspect = 0.0f;
        float m_LastNearZ = 0.0f;
        float m_LastFarZ = 0.0f;
        bool m_LastReversedZ = false;

        void UpdateRenderExtent();
        void UpdateCameraExtent();
        void UpdateProjectionHistoryReset();
    };

} // namespace DSM


#endif
