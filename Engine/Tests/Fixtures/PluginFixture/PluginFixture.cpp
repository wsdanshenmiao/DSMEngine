#include "DSM/PluginApi/DSMPluginApi.h"

#include <cstring>

#ifndef DSM_CONTRACT_PLUGIN_ID
#error "DSM_CONTRACT_PLUGIN_ID must be defined"
#endif

#ifndef DSM_CONTRACT_MODE
#error "DSM_CONTRACT_MODE must be defined"
#endif

namespace
{
    struct FixtureState
    {
        DSMPluginHostServicesV1 services{};
        DSMPluginTokenV1 panelToken{};
        DSMPluginTokenV1 capabilityToken{};
        int32_t calls = 0;
    };

    FixtureState g_state{};

    void DrawPanel(void* userData, const DSMEditorUiContextV1* ui)
    {
        auto* state = static_cast<FixtureState*>(userData);
        if (state != nullptr)
        {
            ++state->calls;
        }
        if (ui != nullptr && ui->text != nullptr)
        {
            ui->text(ui->hostContext, "contract fixture");
        }
    }

    int32_t RegisterPlugin(const DSMPluginHostServicesV1* services, void** moduleState)
    {
        if (services == nullptr || moduleState == nullptr ||
            services->registerPanel == nullptr)
        {
            return 1;
        }
        g_state = {};
        g_state.services = *services;
        *moduleState = &g_state;

#if DSM_CONTRACT_MODE == 1
        return services->registerPanel(
            services->hostContext,
            "contract.fail.panel",
            "Contract Failure",
            &DrawPanel,
            &g_state,
            &g_state.panelToken) == 0 ? 11 : 12;
#else
        if (services->registerPanel(
                services->hostContext,
                DSM_CONTRACT_PLUGIN_ID ".panel",
                "Contract Fixture",
                &DrawPanel,
                &g_state,
                &g_state.panelToken) != 0)
        {
            return 2;
        }
        if (services->registerCapability != nullptr)
        {
            (void)services->registerCapability(
                services->hostContext,
                DSM_CONTRACT_PLUGIN_ID ".panel",
                &g_state.capabilityToken);
        }
        return 0;
#endif
    }

    int32_t StartupPlugin(void*)
    {
#if DSM_CONTRACT_MODE == 2
        return 21;
#else
        return 0;
#endif
    }

    int32_t ShutdownPlugin(void* moduleState)
    {
        auto* state = static_cast<FixtureState*>(moduleState);
        if (state == nullptr)
        {
            return 0;
        }
#if DSM_CONTRACT_MODE == 3
        // 故意不归还令牌，用于验证宿主拒绝卸载。
        return 0;
#else
        if (state->capabilityToken.value != 0 &&
            state->services.unregisterCapability != nullptr)
        {
            (void)state->services.unregisterCapability(
                state->services.hostContext,
                state->capabilityToken);
            state->capabilityToken = {};
        }
        if (state->panelToken.value != 0 &&
            state->services.unregisterPanel != nullptr)
        {
            (void)state->services.unregisterPanel(
                state->services.hostContext,
                state->panelToken);
            state->panelToken = {};
        }
        return 0;
#endif
    }

    const DSMPluginApiV1 g_api{
        sizeof(DSMPluginApiV1),
        DSM_PLUGIN_ABI_MAJOR,
        DSM_PLUGIN_ABI_MINOR,
        DSM_CONTRACT_PLUGIN_ID,
        "1.0.0",
        DSM_PLUGIN_HOST_EDITOR,
        DSM_PLUGIN_PHASE_EDITOR,
        &RegisterPlugin,
        &StartupPlugin,
        &ShutdownPlugin
    };
}

extern "C" DSM_PLUGIN_EXPORT const DSMPluginApiV1* DSM_GetPluginApi(uint32_t)
{
    return &g_api;
}
