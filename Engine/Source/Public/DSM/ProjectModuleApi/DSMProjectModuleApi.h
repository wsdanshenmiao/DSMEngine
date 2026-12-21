#pragma once

#include <stdint.h>

#if defined(_WIN32)
#if defined(DSM_PROJECT_MODULE_BUILD)
#define DSM_PROJECT_MODULE_API __declspec(dllexport)
#else
#define DSM_PROJECT_MODULE_API __declspec(dllimport)
#endif
#elif defined(__GNUC__)
#define DSM_PROJECT_MODULE_API __attribute__((visibility("default")))
#else
#define DSM_PROJECT_MODULE_API
#endif

#define DSM_PROJECT_MODULE_ABI_MAJOR 1u
#define DSM_PROJECT_MODULE_ABI_MINOR 0u
#define DSM_PROJECT_VALIDATE_RUNTIME 0x1u
#define DSM_PROJECT_VALIDATE_PROJECT 0x2u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct DSMHostServiceTableV1
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    void* context;
    void* engine;
    const char* projectFile;
    const char* runtimeManifest;
    int32_t argc;
    const char* const* argv;
    uint32_t validationFlags;
    void (*log)(void* context, uint32_t level, const char* message);
} DSMHostServiceTableV1;

typedef struct DSMProjectModuleApiV1
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    const char* id;
    const char* engineBuildId;
    int32_t (*registerModule)(const DSMHostServiceTableV1* hostServices, void** moduleState);
    int32_t (*startup)(void* moduleState);
    int32_t (*shutdown)(void* moduleState);
    int32_t (*validateProject)(void* moduleState);
} DSMProjectModuleApiV1;

DSM_PROJECT_MODULE_API const DSMProjectModuleApiV1*
DSM_ProjectModule_GetApi(uint32_t hostAbiVersion);

#ifdef __cplusplus
}
#endif
