#include "DSM/Engine/DSMEngineRuntimeApi.h"
#include "DSM/ImGui/DSMImGui.h"
#include "Runtime/Core/Input/InputSystem.h"
#include "Runtime/Core/Window.h"
#include "Runtime/EngineRuntime/DSMEngine.h"
#include "Runtime/Render/Renderer/GraphicsRenderer.h"
#include "Runtime/Render/WindowUI.h"

#include <imgui.h>
#include <windows.h>

#include <cmath>
#include <cstdio>

namespace
{
    class ProbeWindowUI final : public DSM::WindowUI
    {
    public:
        void OnGUI() override {}
        void OnEvent(DSM::Event&) override {}
    };
}

int main()
{
    bool passed = true;
    auto check = [&passed](bool condition, const char* message)
    {
        if (!condition)
        {
            std::fprintf(stderr, "[FAIL] %s\n", message);
            passed = false;
        }
    };

    check(DSM_InitializeRuntimeModules(), "Runtime 模块初始化失败");
    DSM::DSMEngine engine{};
    DSM::EngineParameters parameters{};
    parameters.enableDebugLayer = false;
    parameters.enableStreamline = false;
    check(engine.StartEngine(parameters), "引擎启动失败");

    check(DSMImGui_Initialize(), "DSMImGui 初始化失败");
    ProbeWindowUI windowUI{};
    auto renderer = DSM::DSMEngine::sm_GlobalContext.renderer;
    check(renderer != nullptr, "Renderer 不存在");
    if (renderer != nullptr)
    {
        renderer->InitWindowUI(&windowUI);
    }

    HWND nativeWindow = nullptr;
    if (auto window = DSM::DSMEngine::sm_GlobalContext.window; window != nullptr)
    {
        nativeWindow = static_cast<HWND>(window->GetNativeWindowHandle());
        ShowWindow(nativeWindow, SW_HIDE);
    }
    check(nativeWindow != nullptr, "原生窗口句柄不存在");

    SendMessageW(nativeWindow, WM_SETFOCUS, 0, 0);
    SendMessageW(nativeWindow, WM_MOUSEMOVE, 0, MAKELPARAM(120, 80));
    SendMessageW(nativeWindow, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(120, 80));
    const LPARAM keyLParam = static_cast<LPARAM>(
        (MapVirtualKeyW('W', MAPVK_VK_TO_VSC) << 16) | 1);
    SendMessageW(nativeWindow, WM_KEYDOWN, 'W', keyLParam);

    if (auto overlay = DSMImGui_GetOverlay(); overlay != nullptr)
    {
        overlay->BeginFrame();
        const ImGuiIO& io = ImGui::GetIO();
        check(std::fabs(io.MousePos.x - 120.0f) < 0.5f &&
              std::fabs(io.MousePos.y - 80.0f) < 0.5f,
            "ImGui 未收到鼠标位置");
        check(ImGui::IsMouseDown(ImGuiMouseButton_Left), "ImGui 未收到鼠标左键");
        ImGui::EndFrame();

        // 同一帧内同时到达鼠标按键和键盘事件时，ImGui 会按 trickle 规则延后处理键盘事件。
        overlay->BeginFrame();
        check(ImGui::IsKeyDown(ImGuiKey_W), "ImGui 未收到 W 键");
        ImGui::EndFrame();
    }
    else
    {
        check(false, "Runtime Overlay 不存在");
    }

    if (auto input = DSM::DSMEngine::sm_GlobalContext.inputSystem; input != nullptr)
    {
        check(input->IsKeyPressed(DSM::KeyCode::W), "GLFW 未收到 W 键");
    }

    if (renderer != nullptr)
    {
        renderer->DestroyWindowUI();
    }
    DSMImGui_Shutdown();
    engine.ShutDownEngine();

    if (!passed)
    {
        return 1;
    }
    std::printf("ImGuiInputTests 通过\n");
    return 0;
}
