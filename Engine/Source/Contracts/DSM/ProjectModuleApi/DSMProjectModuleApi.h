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

#define DSM_PROJECT_MODULE_ABI_MAJOR 2u
#define DSM_PROJECT_MODULE_ABI_MINOR 0u

#ifdef __cplusplus
extern "C" {
#endif

// Host 与项目模块按 ABI 共享这些结构；已发布版本内只能追加字段并递增 minor，
// 禁止重排或改变既有槽位语义。
typedef struct DSMHostServiceTableV2
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    const char* projectFile;
    int32_t argc;
    const char* const* argv;
} DSMHostServiceTableV2;

typedef struct DSMProjectModuleApiV2
{
    uint32_t structSize;
    uint32_t abiMajor;
    uint32_t abiMinor;
    const char* id;
    const char* engineBuildId;
    int32_t (*registerModule)(const DSMHostServiceTableV2* hostServices, void** moduleState);
    int32_t (*startup)(void* moduleState);
    int32_t (*shutdown)(void* moduleState);
    int32_t (*validateProject)(void* moduleState);
} DSMProjectModuleApiV2;

DSM_PROJECT_MODULE_API const DSMProjectModuleApiV2*
    DSM_ProjectModule_GetApi(uint32_t hostAbiVersion);

#ifdef __cplusplus
}
#endif
