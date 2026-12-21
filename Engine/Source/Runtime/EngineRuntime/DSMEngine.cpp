#include "Runtime/EngineRuntime/DSMEngine.h"
#include "Runtime/Core/Window.h"
#include "Runtime/Core/ContentPaths.h"
#include "Runtime/Core/Config/EngineConfig.h"
#include "Runtime/Core/Macro.h"
#include "Runtime/Render/Renderer/GraphicsRenderer.h"
#include "Runtime/Render/Upscaler/UpscalerContext.h"
#include "Runtime/Core/Event/ApplicationEvent.h"
#include "Runtime/Core/Input/InputSystem.h"
#include "Runtime/Scene/Scene.h"
#include "Runtime/Core/InstrumentorTimer.h"
#include "Runtime/Core/InstrumentorMacro.h"
#include "Runtime/Project/Project.h"

#include <cstdio>
#include <exception>

namespace DSM {

    bool DSMEngine::StartEngine(const EngineParameters& params)
    {
        m_Running = false;
        try {
            ContentPaths::Initialize();
            sm_GlobalContext.loggerSystem = std::make_shared<LogSystem>();
            // 项目根若先于引擎启动就位（如 RestirDI），立即挂项目文件日志
            AttachProjectFileSink(*sm_GlobalContext.loggerSystem);
            // 分层配置：Engine/Config/BaseEngine.json + 项目 Config/DefaultEngine.json；
            // 读取回退 WindowProps 默认值，无配置文件时行为与硬编码一致
            EngineConfig::LoadBase();
            const uint32_t streamlineApplicationId =
                EngineConfig::Get<uint32_t>("streamline.applicationId", 0);
            const std::string streamlineProjectId =
                EngineConfig::Get<std::string>(
                    "streamline.projectId",
                    "5d6f7de4-2c95-4f67-9da5-cf6f3c8b1a71");
            const std::string streamlineEngineVersion =
                EngineConfig::Get<std::string>("streamline.engineVersion", "0.1.0");
            if (params.enableStreamline) {
                UpscalerContext::Get().Initialize(
                    streamlineApplicationId,
                    streamlineProjectId,
                    streamlineEngineVersion,
                    params.enableDebugLayer,
                    params.graphicsMessageCallback);
            }
            else {
                DSM_CORE_INFO("Streamline 已通过启动参数禁用，DLSS 将回退到 TAA");
            }
            WindowProps windowProps{};
            windowProps.m_Title = EngineConfig::Get<std::string>("window.title", windowProps.m_Title);
            windowProps.m_Width = EngineConfig::Get<uint32_t>("window.width", windowProps.m_Width);
            windowProps.m_Height = EngineConfig::Get<uint32_t>("window.height", windowProps.m_Height);
            windowProps.m_VSync = EngineConfig::Get<bool>("window.vsync", windowProps.m_VSync);
            sm_GlobalContext.window = std::make_shared<Window>(windowProps);
            sm_GlobalContext.inputSystem = std::make_shared<InputSystem>(sm_GlobalContext.window.get());

            RenderParameters renderParams{};
            renderParams.window = sm_GlobalContext.window.get();
            renderParams.enableDebugLayer = params.enableDebugLayer;
            renderParams.callback = params.graphicsMessageCallback;
            renderParams.upscalerMode = params.upscalerMode;
            sm_GlobalContext.renderer = std::make_shared<GraphicsRenderer>(renderParams);
            sm_GlobalContext.scene = std::make_shared<Scene>();
            Project::GetInstance().BindScene(&sm_GlobalContext.scene);

            sm_GlobalContext.window->SetEventCallback([this](Event& event) {
                EventDispatcher dispatcher{event};
                dispatcher.Dispatch<WindowCloseEvent>([this](auto&) {
                    m_Running = false;
                    return true;
                });

                if (DSMEngine::sm_GlobalContext.renderer != nullptr) {
                    DSMEngine::sm_GlobalContext.renderer->OnEvent(event);
                }
            });

            m_Timer.Reset();
            m_Running = true;
            return true;
        }
        catch (const std::exception& error) {
            std::fprintf(stderr, "DSMEngine startup failed: %s\n", error.what());
        }
        catch (...) {
            std::fprintf(stderr, "DSMEngine startup failed: unknown error\n");
        }

        ContentPaths::ClearProjectRoot();
        Project::GetInstance().BindScene(nullptr);
        sm_GlobalContext.scene = nullptr;
        sm_GlobalContext.renderer = nullptr;
        UpscalerContext::Get().Shutdown();
        sm_GlobalContext.inputSystem = nullptr;
        sm_GlobalContext.window = nullptr;
        sm_GlobalContext.loggerSystem = nullptr;
        return false;
    }

    void DSMEngine::ShutDownEngine()
    {
        ContentPaths::ClearProjectRoot();
        Project::GetInstance().BindScene(nullptr);
        DSMEngine::sm_GlobalContext.scene = nullptr;
        DSMEngine::sm_GlobalContext.renderer = nullptr;
        UpscalerContext::Get().Shutdown();
        DSMEngine::sm_GlobalContext.inputSystem = nullptr;
        DSMEngine::sm_GlobalContext.window = nullptr;
        DSMEngine::sm_GlobalContext.loggerSystem = nullptr;
        m_Running = false;
    }

    void DSMEngine::Run()
    {
        while (m_Running) {
            Update();
        }
    }

    void DSMEngine::Update()
    {
        m_Timer.Tick();
        float deltaTime = m_Timer.DeltaTime();
        CalculateFPS();

        DSMEngine::sm_GlobalContext.window->Update();
        DSMEngine::sm_GlobalContext.scene->Update(deltaTime);

        Render(deltaTime);
    }


    void DSMEngine::SetRenderPipeline(std::unique_ptr<IRenderPipeline> renderPipeline)
    {
        DSMEngine::sm_GlobalContext.renderer->SetRenderPipeline(std::move(renderPipeline));
    }

    void DSMEngine::ResetRenderPipeline()
    {
        DSMEngine::sm_GlobalContext.renderer->ResetRenderPipeline();
    }

    void DSMEngine::Render(float deltaTime)
    {
        DSMEngine::sm_GlobalContext.renderer->Render(deltaTime);
    }

    void DSMEngine::CalculateFPS()
    {
        static int frameCnt = 0;
        static float timeElapsed = 0.0f;
        static std::string originTitle = DSMEngine::sm_GlobalContext.window->GetTitle();

        frameCnt++;

        if ((m_Timer.TotalTime() - timeElapsed) >= 1.0f) {
            float fps = (float)frameCnt;
            float mspf = 1000.0f / fps;

            auto title = std::format("{}    FPS: {}    Frame Time: {} (ms)", originTitle, fps, mspf);
            DSMEngine::sm_GlobalContext.window->SetTitle(title);

            frameCnt = 0;
            timeElapsed += 1.0f;
        }
    }

} // namespace DSM

extern "C" void DSM_Runtime_Initialize()
{
}
