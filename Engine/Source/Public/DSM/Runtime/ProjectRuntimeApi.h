#pragma once

#include "DSM/Engine/DSMEngineRuntimeApi.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum DSMProjectPipeline
{
    DSM_PROJECT_PIPELINE_FORWARD = 0,
    DSM_PROJECT_PIPELINE_DEFERRED = 1
};

DSM_RUNTIME_API int32_t DSM_RuntimeLoadProject(const char* projectFile);
DSM_RUNTIME_API int32_t DSM_RuntimeSetBuiltInPipeline(uint32_t pipeline);
DSM_RUNTIME_API int32_t DSM_RuntimeLoadScene(const char* sceneVirtualPath);
DSM_RUNTIME_API int32_t DSM_RuntimeHasLoadedProject();
DSM_RUNTIME_API int32_t DSM_RuntimeHasLoadedScene();
DSM_RUNTIME_API int32_t DSM_RuntimeValidateLoadedProject(char* summary, uint32_t capacity);

#ifdef __cplusplus
}
#endif
