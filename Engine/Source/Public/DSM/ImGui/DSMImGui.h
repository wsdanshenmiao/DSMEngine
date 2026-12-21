#pragma once

#include "DSM/Runtime/RuntimeOverlay.h"

#if defined(_WIN32)
#if defined(DSM_IMGUI_BUILD)
#define DSM_IMGUI_API __declspec(dllexport)
#else
#define DSM_IMGUI_API __declspec(dllimport)
#endif
#else
#define DSM_IMGUI_API
#endif

extern "C"
{
    DSM_IMGUI_API bool DSMImGui_Initialize();
    DSM_IMGUI_API void DSMImGui_Shutdown();
    DSM_IMGUI_API DSM::IRuntimeOverlay* DSMImGui_GetOverlay();
    DSM_IMGUI_API void* DSMImGui_GetCurrentWindow();
}
