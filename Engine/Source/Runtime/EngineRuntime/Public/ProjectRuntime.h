#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "World.h"

#include <cstdint>

namespace DSM
{
    enum class BuiltInRenderPipeline : uint32_t
    {
        Forward = 0,
        Deferred = 1
    };

    struct ProjectRenderPipelineCallbacksV1
    {
        uint32_t structSize = sizeof(ProjectRenderPipelineCallbacksV1);
        void* userData = nullptr;
        bool (*initialize)(void* userData) = nullptr;
        bool (*renderFrame)(void* userData, float deltaTime) = nullptr;
        void (*shutdown)(void* userData) = nullptr;
    };

    namespace Runtime
    {
        DSM_RUNTIME_API bool LoadProject(const char* projectFile);
        DSM_RUNTIME_API bool LoadScene(const char* sceneVirtualPath);
        DSM_RUNTIME_API bool ValidateLoadedProject(char* summary, uint32_t capacity);

        DSM_RUNTIME_API bool SelectBuiltInRenderPipeline(BuiltInRenderPipeline pipeline);
        DSM_RUNTIME_API bool RegisterRenderPipeline(
            const char* pipelineId,
            const ProjectRenderPipelineCallbacksV1* callbacks);
        DSM_RUNTIME_API bool UnregisterRenderPipeline(const char* pipelineId);
        DSM_RUNTIME_API bool SelectRenderPipeline(const char* pipelineId);

        DSM_RUNTIME_API World GetActiveWorld() noexcept;
        DSM_RUNTIME_API bool NewScene();
        DSM_RUNTIME_API bool SaveProject(const char* projectFile);
        DSM_RUNTIME_API bool SaveScene(const char* sceneVirtualPath);
        DSM_RUNTIME_API bool UnloadProjectModule(const char* ownerModuleId);
        DSM_RUNTIME_API bool VerifySceneRoundTrip();
    }
}
