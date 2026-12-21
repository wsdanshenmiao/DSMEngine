#include "DSM/ProjectModuleApi/DSMProjectModuleApi.h"
#include "DSM/Runtime/ProjectRuntimeApi.h"

namespace
{
    DSMHostServiceTableV1 g_services{};

    int32_t RegisterModule(const DSMHostServiceTableV1* services, void** state)
    {
        if (services == nullptr || state == nullptr ||
            services->structSize < sizeof(DSMHostServiceTableV1))
        {
            return 1;
        }
        g_services = *services;
        *state = &g_services;
        return 0;
    }

    int32_t StartupModule(void*)
    {
        return DSM_RuntimeSetBuiltInPipeline(DSM_PROJECT_PIPELINE_FORWARD) == 0 &&
                DSM_RuntimeLoadProject(g_services.projectFile) == 0
            ? 0
            : 2;
    }

    int32_t ShutdownModule(void*) { return 0; }

    int32_t ValidateProject(void*)
    {
        return DSM_RuntimeHasLoadedProject() == 1 && DSM_RuntimeHasLoadedScene() == 1 ? 0 : 3;
    }

    const DSMProjectModuleApiV1 g_api{
        sizeof(DSMProjectModuleApiV1),
        DSM_PROJECT_MODULE_ABI_MAJOR,
        DSM_PROJECT_MODULE_ABI_MINOR,
        "gaussiansplatting.runtime",
        "development",
        &RegisterModule,
        &StartupModule,
        &ShutdownModule,
        &ValidateProject
    };
}

extern "C" DSM_PROJECT_MODULE_API const DSMProjectModuleApiV1*
DSM_ProjectModule_GetApi(uint32_t)
{
    return &g_api;
}
