#include "PlatformServices.h"

namespace DSM
{
    namespace
    {
        Window* g_PrimaryWindow = nullptr;
        InputSystem* g_PrimaryInputSystem = nullptr;
    }

    Window* GetPrimaryWindow() noexcept
    {
        return g_PrimaryWindow;
    }

    void SetPrimaryWindow(Window* window) noexcept
    {
        g_PrimaryWindow = window;
    }

    InputSystem* GetPrimaryInputSystem() noexcept
    {
        return g_PrimaryInputSystem;
    }

    void SetPrimaryInputSystem(InputSystem* inputSystem) noexcept
    {
        g_PrimaryInputSystem = inputSystem;
    }
}
