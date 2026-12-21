#include "DSM/PluginApi/DSMPluginApi.h"

#include <cstdio>

namespace
{
    struct PluginState
    {
        DSMPluginHostServicesV1 services{};
        DSMPluginTokenV1 panelToken{};
        DSMPluginTokenV1 commandToken{};
        DSMPluginTokenV1 capabilityToken{};
        int32_t clicks = 0;
    };

    PluginState g_state{};

    void DrawSamplePanel(void* userData, const DSMEditorUiContextV1* ui)
    {
        auto* state = static_cast<PluginState*>(userData);
        if (state == nullptr || ui == nullptr || ui->text == nullptr)
        {
            return;
        }
        ui->text(ui->hostContext, "Sample Plugin is active through the C ABI service table.");
        if (ui->button != nullptr && ui->button(ui->hostContext, "Increment"))
        {
            ++state->clicks;
        }
        char message[96]{};
        std::snprintf(message, sizeof(message), "Button clicks: %d", state->clicks);
        ui->text(ui->hostContext, message);
    }

    void ExecuteSampleCommand(void* userData)
    {
        auto* state = static_cast<PluginState*>(userData);
        if (state != nullptr && state->services.log != nullptr)
        {
            state->services.log(state->services.hostContext, 1, "SamplePlugin command executed");
        }
    }

    int32_t RegisterPlugin(const DSMPluginHostServicesV1* services, void** moduleState)
    {
        if (services == nullptr || moduleState == nullptr ||
            services->structSize < sizeof(DSMPluginHostServicesV1) ||
            services->registerPanel == nullptr ||
            services->registerCommand == nullptr ||
            services->registerCapability == nullptr)
        {
            return 1;
        }
        g_state = {};
        g_state.services = *services;
        if (services->registerPanel(
                services->hostContext,
                "sample.panel",
                "Sample Plugin",
                &DrawSamplePanel,
                &g_state,
                &g_state.panelToken) != 0)
        {
            return 2;
        }
        if (services->registerCommand(
                services->hostContext,
                "sample.command",
                "Sample Plugin Command",
                &ExecuteSampleCommand,
                &g_state,
                &g_state.commandToken) != 0)
        {
            (void)services->unregisterPanel(services->hostContext, g_state.panelToken);
            g_state.panelToken = {};
            return 3;
        }
        if (services->registerCapability(
                services->hostContext,
                "dsm.sample.panel",
                &g_state.capabilityToken) != 0)
        {
            (void)services->unregisterCommand(services->hostContext, g_state.commandToken);
            (void)services->unregisterPanel(services->hostContext, g_state.panelToken);
            g_state.commandToken = {};
            g_state.panelToken = {};
            return 4;
        }
        *moduleState = &g_state;
        return 0;
    }

    int32_t StartupPlugin(void*)
    {
        return 0;
    }

    int32_t ShutdownPlugin(void* moduleState)
    {
        auto* state = static_cast<PluginState*>(moduleState);
        if (state == nullptr)
        {
            return 0;
        }
        if (state->capabilityToken.value != 0 &&
            state->services.unregisterCapability != nullptr)
        {
            (void)state->services.unregisterCapability(
                state->services.hostContext,
                state->capabilityToken);
            state->capabilityToken = {};
        }
        if (state->commandToken.value != 0 &&
            state->services.unregisterCommand != nullptr)
        {
            (void)state->services.unregisterCommand(
                state->services.hostContext,
                state->commandToken);
            state->commandToken = {};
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
    }

    const DSMPluginApiV1 g_api{
        sizeof(DSMPluginApiV1),
        DSM_PLUGIN_ABI_MAJOR,
        DSM_PLUGIN_ABI_MINOR,
        "dsm.sample-plugin",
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
