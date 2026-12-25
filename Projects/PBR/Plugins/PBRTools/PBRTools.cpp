#include "DSM/PluginApi/DSMPluginApi.h"

#include <cstdio>

namespace
{
    struct PluginState
    {
        DSMPluginLogServiceV1 logService{};
        DSMEditorUiServiceV1 uiService{};
        DSMPluginEditorCommandsServiceV1 commandService{};
        DSMPluginEditorCapabilitiesServiceV1 capabilityService{};
        DSMPluginTokenV2 panelToken{};
        DSMPluginTokenV2 commandToken{};
        DSMPluginTokenV2 capabilityToken{};
        int32_t bounces = 0;
    };

    PluginState g_state{};

    void DrawPbrToolsPanel(void* userData, const DSMEditorUiServiceV1* ui)
    {
        auto* state = static_cast<PluginState*>(userData);
        if (state == nullptr || ui == nullptr || ui->text == nullptr)
        {
            return;
        }
        ui->text(ui->serviceContext, "PBR Tools");
        ui->text(ui->serviceContext, "Project-specific Editor extension loaded through the plugin SDK.");
        if (ui->button != nullptr && ui->button(ui->serviceContext, "Run PBR Diagnostics"))
        {
            ++state->bounces;
        }
        char message[96]{};
        std::snprintf(message, sizeof(message), "Diagnostics invocations: %d", state->bounces);
        ui->text(ui->serviceContext, message);
    }

    void ExecutePbrCommand(void* userData)
    {
        auto* state = static_cast<PluginState*>(userData);
        if (state != nullptr && state->logService.write != nullptr)
        {
            state->logService.write(
                state->logService.serviceContext,
                1,
                "PBRTools command executed");
        }
    }

    int32_t RegisterPlugin(const DSMPluginContextV2* context, void** moduleState)
    {
        if (context == nullptr || moduleState == nullptr ||
            context->structSize < sizeof(DSMPluginContextV2) ||
            context->abiMajor != DSM_PLUGIN_ABI_MAJOR ||
            context->queryService == nullptr)
        {
            return 1;
        }
        g_state = {};
        if (context->queryService(
                context->hostContext,
                DSM_PLUGIN_SERVICE_LOG_V1,
                DSM_PLUGIN_SERVICE_VERSION(1, 0),
                &g_state.logService,
                sizeof(g_state.logService)) != DSM_PLUGIN_OK ||
            context->queryService(
                context->hostContext,
                DSM_PLUGIN_SERVICE_EDITOR_UI_V1,
                DSM_PLUGIN_SERVICE_VERSION(1, 0),
                &g_state.uiService,
                sizeof(g_state.uiService)) != DSM_PLUGIN_OK ||
            context->queryService(
                context->hostContext,
                DSM_PLUGIN_SERVICE_EDITOR_COMMANDS_V1,
                DSM_PLUGIN_SERVICE_VERSION(1, 0),
                &g_state.commandService,
                sizeof(g_state.commandService)) != DSM_PLUGIN_OK ||
            context->queryService(
                context->hostContext,
                DSM_PLUGIN_SERVICE_EDITOR_CAPABILITIES_V1,
                DSM_PLUGIN_SERVICE_VERSION(1, 0),
                &g_state.capabilityService,
                sizeof(g_state.capabilityService)) != DSM_PLUGIN_OK ||
            g_state.uiService.registerPanel == nullptr ||
            g_state.uiService.unregisterPanel == nullptr ||
            g_state.commandService.registerCommand == nullptr ||
            g_state.commandService.unregisterCommand == nullptr ||
            g_state.capabilityService.registerCapability == nullptr ||
            g_state.capabilityService.unregisterCapability == nullptr)
        {
            return 2;
        }

        if (g_state.uiService.registerPanel(
                g_state.uiService.serviceContext,
                "pbr.tools",
                "PBR Tools",
                &DrawPbrToolsPanel,
                &g_state,
                &g_state.panelToken) != DSM_PLUGIN_OK)
        {
            return 3;
        }
        if (g_state.commandService.registerCommand(
                g_state.commandService.serviceContext,
                "pbr.tools.command",
                "PBR Tools Command",
                &ExecutePbrCommand,
                &g_state,
                &g_state.commandToken) != DSM_PLUGIN_OK)
        {
            (void)g_state.uiService.unregisterPanel(
                g_state.uiService.serviceContext,
                g_state.panelToken);
            g_state.panelToken = {};
            return 4;
        }
        if (g_state.capabilityService.registerCapability(
                g_state.capabilityService.serviceContext,
                "pbr.tools.panel",
                &g_state.capabilityToken) != DSM_PLUGIN_OK)
        {
            (void)g_state.commandService.unregisterCommand(
                g_state.commandService.serviceContext,
                g_state.commandToken);
            (void)g_state.uiService.unregisterPanel(
                g_state.uiService.serviceContext,
                g_state.panelToken);
            g_state.commandToken = {};
            g_state.panelToken = {};
            return 5;
        }
        *moduleState = &g_state;
        return DSM_PLUGIN_OK;
    }

    int32_t StartupPlugin(void*)
    {
        return DSM_PLUGIN_OK;
    }

    int32_t ShutdownPlugin(void* moduleState)
    {
        auto* state = static_cast<PluginState*>(moduleState);
        if (state == nullptr)
        {
            return DSM_PLUGIN_OK;
        }
        if (state->capabilityToken.value != 0)
        {
            (void)state->capabilityService.unregisterCapability(
                state->capabilityService.serviceContext,
                state->capabilityToken);
            state->capabilityToken = {};
        }
        if (state->commandToken.value != 0)
        {
            (void)state->commandService.unregisterCommand(
                state->commandService.serviceContext,
                state->commandToken);
            state->commandToken = {};
        }
        if (state->panelToken.value != 0)
        {
            (void)state->uiService.unregisterPanel(
                state->uiService.serviceContext,
                state->panelToken);
            state->panelToken = {};
        }
        return DSM_PLUGIN_OK;
    }

    const DSMPluginApiV2 g_api{
        sizeof(DSMPluginApiV2),
        DSM_PLUGIN_ABI_MAJOR,
        DSM_PLUGIN_ABI_MINOR,
        "pbr.editor-tools",
        "1.0.0",
        DSM_PLUGIN_HOST_EDITOR,
        DSM_PLUGIN_PHASE_EDITOR,
        &RegisterPlugin,
        &StartupPlugin,
        &ShutdownPlugin
    };
}

extern "C" DSM_PLUGIN_EXPORT const DSMPluginApiV2* DSM_GetPluginApi(uint32_t)
{
    return &g_api;
}
