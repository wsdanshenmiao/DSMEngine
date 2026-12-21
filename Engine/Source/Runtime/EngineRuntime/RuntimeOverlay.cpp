#include "DSM/Runtime/RuntimeOverlay.h"

namespace
{
    DSM::IRuntimeOverlay* g_runtimeOverlay = nullptr;
}

namespace DSM
{
    void DSM_SetRuntimeOverlay(IRuntimeOverlay* overlay)
    {
        g_runtimeOverlay = overlay;
    }

    IRuntimeOverlay* DSM_GetRuntimeOverlay()
    {
        return g_runtimeOverlay;
    }
}
