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

#define DSM_PLUGIN_ABI_MAJOR 1u
#define DSM_PLUGIN_ABI_MINOR 0u

#define DSM_PLUGIN_HOST_RUNTIME 0x1u
#define DSM_PLUGIN_HOST_EDITOR 0x2u

typedef enum DSMPluginLoadPhase
{
    DSM_PLUGIN_PHASE_ENGINE = 0,
    DSM_PLUGIN_PHASE_PROJECT = 1,
    DSM_PLUGIN_PHASE_EDITOR = 2
} DSMPluginLoadPhase;

typedef struct DSMPluginTokenV1
{
    uint64_t value;
} DSMPluginTokenV1;

typedef struct DSMEditorUiContextV1 DSMEditorUiContextV1;

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*DSMPluginPanelDrawFn)(void* userData, const DSMEditorUiContextV1* ui);
typedef void (*DSMPluginCommandFn)(void* userData);

struct DSMEditorUiContextV1
{
    uint32_t structSize;
    void* hostContext;
    void (*text)(void* hostContext, const char* value);
    int32_t (*button)(void* hostContext, const char* label);
    int32_t (*checkbox)(void* hostContext, const char* label, int32_t* value);
};

typedef struct DSMPluginHostServicesV1
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    uint32_t hostMask;
    void* hostContext;
    void (*log)(void* hostContext, uint32_t level, const char* message);
    int32_t (*registerPanel)(
        void* hostContext,
        const char* panelId,
        const char* title,
        DSMPluginPanelDrawFn draw,
        void* userData,
        DSMPluginTokenV1* outToken);
    int32_t (*unregisterPanel)(void* hostContext, DSMPluginTokenV1 token);
    int32_t (*registerCommand)(
        void* hostContext,
        const char* commandId,
        const char* title,
        DSMPluginCommandFn execute,
        void* userData,
        DSMPluginTokenV1* outToken);
    int32_t (*unregisterCommand)(void* hostContext, DSMPluginTokenV1 token);
    int32_t (*registerCapability)(
        void* hostContext,
        const char* capabilityId,
        DSMPluginTokenV1* outToken);
    int32_t (*unregisterCapability)(void* hostContext, DSMPluginTokenV1 token);
} DSMPluginHostServicesV1;

typedef struct DSMPluginApiV1
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    const char* id;
    const char* version;
    uint32_t hostsMask;
    DSMPluginLoadPhase loadPhase;
    int32_t (*registerPlugin)(const DSMPluginHostServicesV1* services, void** moduleState);
    int32_t (*startup)(void* moduleState);
    int32_t (*shutdown)(void* moduleState);
} DSMPluginApiV1;

typedef struct DSMPluginPanelInfoV1
{
    uint32_t structSize;
    const char* id;
    const char* title;
    const char* pluginId;
    DSMPluginPanelDrawFn draw;
    void* userData;
} DSMPluginPanelInfoV1;

typedef struct DSMPluginCommandInfoV1
{
    uint32_t structSize;
    const char* id;
    const char* title;
    const char* pluginId;
    DSMPluginCommandFn execute;
    void* userData;
} DSMPluginCommandInfoV1;

DSM_PLUGIN_EXPORT const DSMPluginApiV1* DSM_GetPluginApi(uint32_t hostAbiVersion);

#ifdef __cplusplus
}
#endif
