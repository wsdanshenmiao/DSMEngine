#pragma once

#include "DSM/Engine/ModuleExport.h"

namespace DSM
{
    class Window;
    class InputSystem;

    DSM_PLATFORM_API Window* GetPrimaryWindow() noexcept;
    DSM_PLATFORM_API void SetPrimaryWindow(Window* window) noexcept;
    DSM_PLATFORM_API InputSystem* GetPrimaryInputSystem() noexcept;
    DSM_PLATFORM_API void SetPrimaryInputSystem(InputSystem* inputSystem) noexcept;
}
