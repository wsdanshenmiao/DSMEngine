#pragma once

#include <stdint.h>

#if defined(_WIN32)
#if defined(DSM_PLUGIN_BUILD)
#define DSM_PLUGIN_EXPORT __declspec(dllexport)
#else
#define DSM_PLUGIN_EXPORT __declspec(dllimport)
#endif
#elif defined(__GNUC__)
#define DSM_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define DSM_PLUGIN_EXPORT
#endif

#define DSM_PLUGIN_ABI_MAJOR 2u
#define DSM_PLUGIN_ABI_MINOR 0u

#define DSM_PLUGIN_HOST_RUNTIME 0x1u
#define DSM_PLUGIN_HOST_EDITOR 0x2u

#define DSM_PLUGIN_SERVICE_VERSION(major, minor) \
    (((uint32_t)(major) << 16u) | ((uint32_t)(minor) & 0xffffu))

#define DSM_PLUGIN_SERVICE_LOG_V1 "dsm.log.v1"
#define DSM_PLUGIN_SERVICE_EDITOR_UI_V1 "dsm.editor.ui.v1"
#define DSM_PLUGIN_SERVICE_EDITOR_COMMANDS_V1 "dsm.editor.commands.v1"
#define DSM_PLUGIN_SERVICE_EDITOR_CAPABILITIES_V1 "dsm.editor.capabilities.v1"

#define DSM_PLUGIN_OK 0
#define DSM_PLUGIN_ERROR_INVALID_ARGUMENT 1
#define DSM_PLUGIN_ERROR_NOT_FOUND 2
#define DSM_PLUGIN_ERROR_HOST_UNAVAILABLE 3
#define DSM_PLUGIN_ERROR_VERSION_UNSUPPORTED 4
#define DSM_PLUGIN_ERROR_ALREADY_REGISTERED 5
#define DSM_PLUGIN_ERROR_NOT_OWNED 6

typedef enum DSMPluginLoadPhase
{
    DSM_PLUGIN_PHASE_ENGINE = 0,
    DSM_PLUGIN_PHASE_PROJECT = 1,
    DSM_PLUGIN_PHASE_EDITOR = 2
} DSMPluginLoadPhase;

typedef struct DSMPluginTokenV2
{
    uint64_t value;
} DSMPluginTokenV2;

typedef struct DSMEditorUiServiceV1 DSMEditorUiServiceV1;

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*DSMPluginPanelDrawFn)(
    void* userData,
    const DSMEditorUiServiceV1* ui);
typedef void (*DSMPluginCommandFn)(void* userData);

typedef struct DSMEditorUiContextV2
{
    uint32_t structSize;
    void* hostContext;
    void (*text)(void* hostContext, const char* value);
    int32_t (*button)(void* hostContext, const char* label);
} DSMEditorUiContextV2;

typedef struct DSMPluginLogServiceV1
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    void* serviceContext;
    void (*write)(void* serviceContext, uint32_t level, const char* message);
} DSMPluginLogServiceV1;

struct DSMEditorUiServiceV1
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    void* serviceContext;
    void (*text)(void* serviceContext, const char* value);
    int32_t (*button)(void* serviceContext, const char* label);
    int32_t (*registerPanel)(
        void* serviceContext,
        const char* panelId,
        const char* title,
        DSMPluginPanelDrawFn draw,
        void* userData,
        DSMPluginTokenV2* outToken);
    int32_t (*unregisterPanel)(void* serviceContext, DSMPluginTokenV2 token);
};

typedef struct DSMPluginEditorCommandsServiceV1
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    void* serviceContext;
    int32_t (*registerCommand)(
        void* serviceContext,
        const char* commandId,
        const char* title,
        DSMPluginCommandFn execute,
        void* userData,
        DSMPluginTokenV2* outToken);
    int32_t (*unregisterCommand)(void* serviceContext, DSMPluginTokenV2 token);
} DSMPluginEditorCommandsServiceV1;

typedef struct DSMPluginEditorCapabilitiesServiceV1
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    void* serviceContext;
    int32_t (*registerCapability)(
        void* serviceContext,
        const char* capabilityId,
        DSMPluginTokenV2* outToken);
    int32_t (*unregisterCapability)(void* serviceContext, DSMPluginTokenV2 token);
} DSMPluginEditorCapabilitiesServiceV1;

typedef struct DSMPluginContextV2
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    void* hostContext;
    int32_t (*queryService)(
        void* hostContext,
        const char* serviceId,
        uint32_t minimumVersion,
        void* outService,
        uint32_t outServiceSize);
} DSMPluginContextV2;

typedef struct DSMPluginApiV2
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    const char* id;
    const char* version;
    uint32_t hostsMask;
    DSMPluginLoadPhase loadPhase;
    int32_t (*registerPlugin)(const DSMPluginContextV2* context, void** moduleState);
    int32_t (*startup)(void* moduleState);
    int32_t (*shutdown)(void* moduleState);
} DSMPluginApiV2;

typedef struct DSMPluginPanelInfoV2
{
    uint32_t structSize;
    const char* title;
    DSMPluginPanelDrawFn draw;
    void* userData;
} DSMPluginPanelInfoV2;

typedef struct DSMPluginCommandInfoV2
{
    uint32_t structSize;
    const char* title;
    DSMPluginCommandFn execute;
    void* userData;
} DSMPluginCommandInfoV2;

DSM_PLUGIN_EXPORT const DSMPluginApiV2* DSM_GetPluginApi(uint32_t hostAbiVersion);

#ifdef __cplusplus
}
#endif
