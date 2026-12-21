#include "DSM/ProjectModuleApi/DSMProjectModuleApi.h"
#include "DSM/Runtime/ProjectRuntimeApi.h"

#include <cstdio>
#include <string_view>

namespace
{
    struct ModuleState
    {
        DSMHostServiceTableV1 services{};
    };

    ModuleState g_state{};

    bool HasArgument(const DSMHostServiceTableV1& services, std::string_view expected)
    {
        for (int32_t index = 1; index < services.argc; ++index)
        {
            if (services.argv != nullptr &&
                services.argv[index] != nullptr &&
                expected == services.argv[index])
            {
                return true;
            }
        }
        return false;
    }

    const char* FindArgumentValue(const DSMHostServiceTableV1& services, std::string_view expected)
    {
        for (int32_t index = 1; index + 1 < services.argc; ++index)
        {
            if (services.argv != nullptr &&
                services.argv[index] != nullptr &&
                expected == services.argv[index] &&
                services.argv[index + 1] != nullptr)
            {
                return services.argv[index + 1];
            }
        }
        return nullptr;
    }

    int32_t RegisterModule(const DSMHostServiceTableV1* services, void** moduleState)
    {
        if (services == nullptr || moduleState == nullptr ||
            services->structSize < sizeof(DSMHostServiceTableV1) ||
            services->abiMajor != DSM_PROJECT_MODULE_ABI_MAJOR ||
            services->projectFile == nullptr)
        {
            return 1;
        }
        g_state = {};
        g_state.services = *services;
        *moduleState = &g_state;
        return 0;
    }

    int32_t StartupModule(void* moduleState)
    {
        const auto* state = static_cast<const ModuleState*>(moduleState);
        if (state == nullptr)
        {
            return 1;
        }
        const auto& services = state->services;
        const uint32_t pipeline = HasArgument(services, "--deferred")
            ? DSM_PROJECT_PIPELINE_DEFERRED
            : DSM_PROJECT_PIPELINE_FORWARD;
        if (DSM_RuntimeSetBuiltInPipeline(pipeline) != 0 ||
            DSM_RuntimeLoadProject(services.projectFile) != 0)
        {
            return 3;
        }
        if (const char* scene = FindArgumentValue(services, "--scene");
            scene != nullptr && DSM_RuntimeLoadScene(scene) != 0)
        {
            return 4;
        }
        return 0;
    }

    int32_t ShutdownModule(void*) { return 0; }

    int32_t ValidateProject(void*)
    {
        char summary[512]{};
        const int32_t result = DSM_RuntimeValidateLoadedProject(summary, sizeof(summary));
        if (result == 0 && summary[0] != '\0')
        {
            std::printf("%s\n", summary);
        }
        return result;
    }

    const DSMProjectModuleApiV1 g_api{
        sizeof(DSMProjectModuleApiV1),
        DSM_PROJECT_MODULE_ABI_MAJOR,
        DSM_PROJECT_MODULE_ABI_MINOR,
        "pbr.runtime",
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
