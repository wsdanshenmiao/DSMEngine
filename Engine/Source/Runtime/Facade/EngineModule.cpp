#include "DSM/Engine/DSMEngineRuntimeApi.h"
#include "Runtime/EngineRuntime/RuntimeModuleInit.h"

extern "C" DSM_RUNTIME_API std::uint32_t DSM_GetRuntimeApiVersion()
{
    return (DSM_RUNTIME_API_MAJOR << 16u) | DSM_RUNTIME_API_MINOR;
}

extern "C" DSM_RUNTIME_API bool DSM_InitializeRuntimeModules()
{
    DSM_Math_Initialize();
    DSM_Core_Initialize();
    DSM_Platform_Initialize();
    DSM_Graphics_Initialize();
    DSM_RenderCore_Initialize();
    DSM_Assets_Initialize();
    DSM_Scene_Initialize();
    DSM_Render_Initialize();
    DSM_Runtime_Initialize();
    return true;
}
