#include "DSMEngine.h"
#include "Window.h"
#include "PlatformServices.h"
#include "ContentPaths.h"
#include "EngineConfig.h"
#include "Macro.h"
#include "Renderer/GraphicsRenderer.h"
#include "Upscaler/UpscalerContext.h"
#include "Event/ApplicationEvent.h"
#include "Input/InputSystem.h"
#include "RuntimeWorlds.h"
#include "Renderer/CommonPass/RenderResource.h"
#include "InstrumentorTimer.h"
#include "InstrumentorMacro.h"
#include "Project.h"

#include <cstdio>
#include <exception>

namespace DSM {

    EngineGlobalContext DSMEngine::sm_GlobalContext{};

    EngineGlobalContext& GetEngineGlobalContext() noexcept
    {
        return DSMEngine::sm_GlobalContext;
    }

    DSMEngine::DSMEngine() = default;
    DSMEngine::~DSMEngine() = default;

    bool DSMEngine::StartEngine(const EngineParameters& params)
    {
        m_Running = false;
        try {
            ContentPaths::Initialize();
            sm_GlobalContext.loggerSystem = std::make_shared<LogSystem>();
            SetGlobalLogSystem(sm_GlobalContext.loggerSystem.get());
            // 项目根若先于引擎启动就位（如 RestirDI），立即挂项目文件日志
            AttachProjectFileSink(*sm_GlobalContext.loggerSystem);
            // 分层配置：Engine/Config/BaseEngine.json + 项目 Config/DefaultEngine.json；
            // 读取回退 WindowProps 默认值，无配置文件时行为与硬编码一致
            EngineConfig::LoadBase();
            const uint32_t streamlineApplicationId =
                EngineConfig::GetUInt32("streamline.applicationId", 0);
            const std::string streamlineProjectId =
                EngineConfig::GetString(
                    "streamline.projectId",
                    "5d6f7de4-2c95-4f67-9da5-cf6f3c8b1a71");
            const std::string streamlineEngineVersion =
                EngineConfig::GetString("streamline.engineVersion", "0.1.0");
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
            windowProps.m_Title = EngineConfig::GetString("window.title", windowProps.m_Title);
            windowProps.m_Width = EngineConfig::GetUInt32("window.width", windowProps.m_Width);
            windowProps.m_Height = EngineConfig::GetUInt32("window.height", windowProps.m_Height);
            windowProps.m_VSync = EngineConfig::GetBool("window.vsync", windowProps.m_VSync);
            if (params.disableVSync) {
                windowProps.m_VSync = false;
            }
            if (params.windowWidth > 0) {
                windowProps.m_Width = params.windowWidth;
            }
            if (params.windowHeight > 0) {
                windowProps.m_Height = params.windowHeight;
            }
            sm_GlobalContext.window = std::make_shared<Window>(windowProps);
            sm_GlobalContext.inputSystem = std::make_shared<InputSystem>(sm_GlobalContext.window.get());
            SetPrimaryWindow(sm_GlobalContext.window.get());
            SetPrimaryInputSystem(sm_GlobalContext.inputSystem.get());

            RenderParameters renderParams{};
            renderParams.window = sm_GlobalContext.window.get();
            renderParams.enableDebugLayer = params.enableDebugLayer;
            renderParams.callback = params.graphicsMessageCallback;
            renderParams.upscalerMode = params.upscalerMode;
            sm_GlobalContext.renderer = std::make_shared<GraphicsRenderer>(renderParams);
            Runtime::Detail::ResetRuntimeWorlds();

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
        Runtime::Detail::ShutdownRuntimeWorlds();
        sm_GlobalContext.renderer = nullptr;
        UpscalerContext::Get().Shutdown();
        SetPrimaryInputSystem(nullptr);
        sm_GlobalContext.inputSystem = nullptr;
        SetPrimaryWindow(nullptr);
        sm_GlobalContext.window = nullptr;
        SetGlobalLogSystem(nullptr);
        sm_GlobalContext.loggerSystem = nullptr;
        return false;
    }

    void DSMEngine::ShutDownEngine()
    {
        ContentPaths::ClearProjectRoot();
        Runtime::Detail::ShutdownRuntimeWorlds();
        DSMEngine::sm_GlobalContext.renderer = nullptr;
        UpscalerContext::Get().Shutdown();
        SetPrimaryInputSystem(nullptr);
        DSMEngine::sm_GlobalContext.inputSystem = nullptr;
        SetPrimaryWindow(nullptr);
        DSMEngine::sm_GlobalContext.window = nullptr;
        SetGlobalLogSystem(nullptr);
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
        Runtime::Detail::TickRuntimeWorlds(deltaTime);
        if (DSMEngine::sm_GlobalContext.renderer != nullptr) {
            auto& renderResource = RenderResource::GetInstance();
            const uint64_t previousEpoch = renderResource.GetExtractionEpoch();
            renderResource.UpdateRenderResource(
                DSMEngine::sm_GlobalContext.renderer->GetCamera(),
                Runtime::Detail::GetActiveRuntimeWorld().GetHandle());
            if (renderResource.GetExtractionEpoch() != previousEpoch) {
                const auto& extracted = renderResource.GetRenderWorldData();
                DSM_CORE_INFO(
                    "Render 提取完成: 网格={}，灯光={}，相机={}",
                    extracted.meshes.size(),
                    extracted.lights.size(),
                    extracted.cameras.size());
            }
        }

        Render(deltaTime);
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
