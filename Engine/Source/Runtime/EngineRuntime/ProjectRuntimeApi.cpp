#include "DSM/Runtime/ProjectRuntimeApi.h"

#include "Runtime/EngineRuntime/DSMEngine.h"
#include "Runtime/Project/Project.h"
#include "Runtime/Scene/Scene.h"
#include "Runtime/Render/Renderer/ForwardRenderer/ForwardRenderPipeline.h"
#include "Runtime/Render/Renderer/DeferredRenderer/DeferredRenderPipeline.h"

#include <cstdio>
#include <memory>
#include <string>

extern "C" int32_t DSM_RuntimeLoadProject(const char* projectFile)
{
    if (projectFile == nullptr || projectFile[0] == '\0')
    {
        return 1;
    }
    return DSM::Project::GetInstance().LoadProject(projectFile) ? 0 : 2;
}

extern "C" int32_t DSM_RuntimeSetBuiltInPipeline(uint32_t pipeline)
{
    auto renderer = DSM::DSMEngine::sm_GlobalContext.renderer;
    if (renderer == nullptr)
    {
        return 1;
    }
    if (pipeline == DSM_PROJECT_PIPELINE_DEFERRED)
    {
        renderer->SetRenderPipeline(std::make_unique<DSM::DeferredRenderPipeline>());
        return 0;
    }
    renderer->SetRenderPipeline(std::make_unique<DSM::ForwardRenderPipeline>());
    return 0;
}

extern "C" int32_t DSM_RuntimeLoadScene(const char* sceneVirtualPath)
{
    if (sceneVirtualPath == nullptr || sceneVirtualPath[0] == '\0')
    {
        return 1;
    }
    auto& project = DSM::Project::GetInstance();
    project.LoadScene(sceneVirtualPath);
    const auto scene = project.GetScene();
    return scene != nullptr && scene->GetSceneFilePath() == sceneVirtualPath ? 0 : 2;
}

extern "C" int32_t DSM_RuntimeHasLoadedProject()
{
    return DSM::Project::GetInstance().IsProjectOpen() ? 1 : 0;
}

extern "C" int32_t DSM_RuntimeHasLoadedScene()
{
    return DSM::Project::GetInstance().GetScene() != nullptr ? 1 : 0;
}

extern "C" int32_t DSM_RuntimeValidateLoadedProject(char* summary, uint32_t capacity)
{
    const auto& project = DSM::Project::GetInstance();
    const auto scene = project.GetScene();
    if (!project.IsProjectOpen() || scene == nullptr)
    {
        return 1;
    }
    const std::string text = "项目验证通过: projectId=" + project.GetProjectId() +
        "，对象=" + std::to_string(scene->GetAllObjects().size()) +
        "，场景=" + project.GetSceneFilePath();
    if (summary != nullptr && capacity > 0)
    {
        std::snprintf(summary, capacity, "%s", text.c_str());
    }
    return 0;
}
