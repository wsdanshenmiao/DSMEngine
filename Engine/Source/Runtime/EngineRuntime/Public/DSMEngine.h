#pragma once
#ifndef __DSMENGINE_H__
#define __DSMENGINE_H__

#include "DSM/Engine/ModuleExport.h"

#include <memory>
#include "CpuTimer.h"
#include "Upscaler/UpscalerSettings.h"

namespace DSM {
    class IRenderPipeline;
    class InputSystem;
    class LogSystem;
    class Window;
    class GraphicsRenderer;
    struct IMessageCallback;

    struct EngineGlobalContext
    {
        std::shared_ptr<GraphicsRenderer> renderer;
        std::shared_ptr<InputSystem> inputSystem;
        std::shared_ptr<Window> window;
        std::shared_ptr<LogSystem> loggerSystem;
    };

    struct EngineParameters
    {
        bool enableDebugLayer = true;
        bool enableStreamline = true;
        bool disableVSync = false;
        IMessageCallback* graphicsMessageCallback = nullptr;
        UpscalerMode upscalerMode = UpscalerMode::Taa;
        // 0 表示沿用引擎/项目配置中的窗口尺寸。
        uint32_t windowWidth = 0;
        uint32_t windowHeight = 0;
    };

    DSM_RUNTIME_API EngineGlobalContext& GetEngineGlobalContext() noexcept;

    class DSMEngine
    {
    public:
        DSM_RUNTIME_API DSMEngine();
        DSM_RUNTIME_API ~DSMEngine();
        DSM_RUNTIME_API bool StartEngine(const EngineParameters& params);
        DSM_RUNTIME_API void ShutDownEngine();

        DSM_RUNTIME_API void Run();
        void Close() { m_Running = false; }
        DSM_RUNTIME_API void Update();

        inline bool IsRunning() const { return m_Running; }

        const CpuTimer& GetTimer() const { return m_Timer; }

    protected:
        void Render(float deltaTime);

        void CalculateFPS();

    public:
        static EngineGlobalContext sm_GlobalContext;

    protected:
        bool m_Running = true;
        CpuTimer m_Timer{};
    };
}



#endif
