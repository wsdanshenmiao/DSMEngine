#include "DSM/ProjectModuleApi/DSMProjectModuleApi.h"
#include "RenderLabDlssValidationScripts.h"
#include "ProjectRuntime.h"

#include <cstdio>
#include <string_view>

namespace
{
    struct ModuleState
    {
        DSMHostServiceTableV2 services{};
    };

    ModuleState g_state{};

    bool HasArgument(const DSMHostServiceTableV2& services, std::string_view expected)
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

    const char* FindArgumentValue(const DSMHostServiceTableV2& services, std::string_view expected)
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

    int32_t RegisterModule(const DSMHostServiceTableV2* services, void** moduleState)
    {
        if (services == nullptr || moduleState == nullptr ||
            services->structSize < sizeof(DSMHostServiceTableV2) ||
            services->abiMajor != DSM_PROJECT_MODULE_ABI_MAJOR ||
            services->projectFile == nullptr)
        {
            return 1;
        }
        g_state = {};
        g_state.services = *services;
        if (!DSM::RenderLabValidation::RegisterDlssValidationScripts())
        {
            g_state = {};
            return 2;
        }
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
        const DSM::BuiltInRenderPipeline pipeline = HasArgument(services, "--deferred")
            ? DSM::BuiltInRenderPipeline::Deferred
            : DSM::BuiltInRenderPipeline::Forward;
        if (!DSM::Runtime::SelectBuiltInRenderPipeline(pipeline) ||
            !DSM::Runtime::LoadProject(services.projectFile))
        {
            return 3;
        }
        if (const char* scene = FindArgumentValue(services, "--scene");
            scene != nullptr && !DSM::Runtime::LoadScene(scene))
        {
            return 4;
        }
        return 0;
    }

    int32_t ShutdownModule(void*)
    {
        return DSM::Runtime::UnloadProjectModule("renderlab.runtime") ? 0 : 5;
    }

    int32_t ValidateProject(void*)
    {
        char summary[512]{};
        const bool result = DSM::Runtime::ValidateLoadedProject(summary, sizeof(summary));
        if (result && summary[0] != '\0')
        {
            std::printf("%s\n", summary);
        }
        if (!result)
        {
            return 1;
        }
        return DSM::RenderLabValidation::ValidateDlssValidationComponent() ? 0 : 2;
    }

    const DSMProjectModuleApiV2 g_api{
        sizeof(DSMProjectModuleApiV2),
        DSM_PROJECT_MODULE_ABI_MAJOR,
        DSM_PROJECT_MODULE_ABI_MINOR,
        "renderlab.runtime",
        "development",
        &RegisterModule,
        &StartupModule,
        &ShutdownModule,
        &ValidateProject
    };
}

extern "C" DSM_PROJECT_MODULE_API const DSMProjectModuleApiV2*
DSM_ProjectModule_GetApi(uint32_t)
{
    return &g_api;
}
