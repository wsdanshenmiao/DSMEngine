#include "ProjectRuntime.h"
#include "ComponentRuntimeLifecycle.h"

#include "DSMEngine.h"
#include "Project.h"
#include "RuntimeWorlds.h"
#include "ComponentSchemaInstaller.h"
#include "Renderer/CommonPass/RenderResource.h"
#include "Renderer/ForwardRenderer/ForwardRenderPipeline.h"
#include "Renderer/DeferredRenderer/DeferredRenderPipeline.h"

#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace DSM::Runtime
{
    namespace
    {
        struct RegisteredPipeline
        {
            std::string id{};
            ProjectRenderPipelineCallbacksV1 callbacks{};
        };

        std::mutex g_PipelineMutex{};
        std::unordered_map<std::string, RegisteredPipeline> g_Pipelines{};
        std::string g_SelectedPipeline{};

        class ProjectPipelineAdapter final : public IRenderPipeline
        {
        public:
            ProjectPipelineAdapter(
                std::string id,
                ProjectRenderPipelineCallbacksV1 callbacks)
                : m_Id(std::move(id)), m_Callbacks(callbacks)
            {
            }

            ~ProjectPipelineAdapter() override
            {
                if (m_Initialized && m_Callbacks.shutdown != nullptr) {
                    m_Callbacks.shutdown(m_Callbacks.userData);
                }
            }

            bool Initialize()
            {
                if (m_Callbacks.initialize != nullptr) {
                    m_Initialized = m_Callbacks.initialize(m_Callbacks.userData);
                }
                else {
                    m_Initialized = true;
                }
                return m_Initialized;
            }

            FrameGraphOutput Render(GraphicsRenderer&, float deltaTime) override
            {
                if (m_Callbacks.renderFrame != nullptr) {
                    (void)m_Callbacks.renderFrame(m_Callbacks.userData, deltaTime);
                }
                return {};
            }

            void RenderUI(GraphicsRenderer&) override {}
            void OnResizeFrameBuffer(GraphicsRenderer&, uint32_t, uint32_t) override {}
            void OnResizeRenderTexture(GraphicsRenderer&, uint32_t, uint32_t) override {}

            const std::string& GetId() const noexcept { return m_Id; }

        private:
            std::string m_Id{};
            ProjectRenderPipelineCallbacksV1 m_Callbacks{};
            bool m_Initialized = false;
        };

        GraphicsRenderer* GetRenderer() noexcept
        {
            return DSMEngine::sm_GlobalContext.renderer.get();
        }

        bool ActivateBuiltIn(BuiltInRenderPipeline pipeline)
        {
            GraphicsRenderer* renderer = GetRenderer();
            if (renderer == nullptr) {
                return false;
            }
            if (renderer->GetDevice() != nullptr) {
                renderer->GetDevice()->WaitForIdle();
            }
            renderer->ResetRenderPipeline();
            {
                std::lock_guard lock(g_PipelineMutex);
                g_SelectedPipeline = pipeline == BuiltInRenderPipeline::Deferred
                    ? "deferred"
                    : "forward";
            }
            if (pipeline == BuiltInRenderPipeline::Deferred) {
                renderer->SetRenderPipeline(
                    std::make_unique<DeferredRenderPipeline>(*renderer));
            }
            else {
                renderer->SetRenderPipeline(
                    std::make_unique<ForwardRenderPipeline>(*renderer));
            }
            return true;
        }
    }

    bool LoadProject(const char* projectFile)
    {
        if (projectFile == nullptr || projectFile[0] == '\0') {
            return false;
        }
        const World world = Detail::GetActiveRuntimeWorld();
        if (!Project::GetInstance().LoadProject(projectFile, world)) {
            return false;
        }
        RenderResource::GetInstance().InvalidateExtractionIdentity();
        return true;
    }

    bool LoadScene(const char* sceneVirtualPath)
    {
        if (sceneVirtualPath == nullptr || sceneVirtualPath[0] == '\0') {
            return false;
        }
        auto& project = Project::GetInstance();
        const World world = Detail::GetActiveRuntimeWorld();
        if (!project.LoadScene(sceneVirtualPath, world)) {
            return false;
        }
        RenderResource::GetInstance().InvalidateExtractionIdentity();
        return project.GetSceneFilePath() == sceneVirtualPath;
    }

    bool ValidateLoadedProject(char* summary, uint32_t capacity)
    {
        const auto& project = Project::GetInstance();
        const World world = Detail::GetActiveRuntimeWorld();
        if (!project.IsProjectOpen() || !world.IsValid()) {
            return false;
        }
        const std::string text = "项目验证通过: projectId=" + project.GetProjectId() +
            "，对象=" + std::to_string(world.GetEntityCount()) +
            "，场景=" + project.GetSceneFilePath();
        if (summary != nullptr && capacity > 0) {
            std::snprintf(summary, capacity, "%s", text.c_str());
        }
        return true;
    }

    bool SelectBuiltInRenderPipeline(BuiltInRenderPipeline pipeline)
    {
        if (pipeline != BuiltInRenderPipeline::Forward &&
            pipeline != BuiltInRenderPipeline::Deferred) {
            return false;
        }
        return ActivateBuiltIn(pipeline);
    }

    bool RegisterRenderPipeline(
        const char* pipelineId,
        const ProjectRenderPipelineCallbacksV1* callbacks)
    {
        if (pipelineId == nullptr || pipelineId[0] == '\0' ||
            callbacks == nullptr ||
            callbacks->structSize < sizeof(ProjectRenderPipelineCallbacksV1) ||
            callbacks->renderFrame == nullptr) {
            return false;
        }
        const std::string id{pipelineId};
        if (id == "forward" || id == "deferred") {
            return false;
        }
        std::lock_guard lock(g_PipelineMutex);
        g_Pipelines[id] = RegisteredPipeline{id, *callbacks};
        return true;
    }

    bool UnregisterRenderPipeline(const char* pipelineId)
    {
        if (pipelineId == nullptr || pipelineId[0] == '\0') {
            return false;
        }
        std::lock_guard lock(g_PipelineMutex);
        const std::string id{pipelineId};
        if (g_SelectedPipeline == id) {
            return false;
        }
        return g_Pipelines.erase(id) > 0;
    }

    bool SelectRenderPipeline(const char* pipelineId)
    {
        if (pipelineId == nullptr || pipelineId[0] == '\0') {
            return false;
        }
        const std::string id{pipelineId};
        if (id == "forward") {
            return ActivateBuiltIn(BuiltInRenderPipeline::Forward);
        }
        if (id == "deferred") {
            return ActivateBuiltIn(BuiltInRenderPipeline::Deferred);
        }

        ProjectRenderPipelineCallbacksV1 callbacks{};
        {
            std::lock_guard lock(g_PipelineMutex);
            const auto found = g_Pipelines.find(id);
            if (found == g_Pipelines.end()) {
                return false;
            }
            callbacks = found->second.callbacks;
        }

        GraphicsRenderer* renderer = GetRenderer();
        if (renderer == nullptr) {
            return false;
        }
        auto adapter = std::make_unique<ProjectPipelineAdapter>(id, callbacks);
        if (!adapter->Initialize()) {
            return false;
        }
        renderer->SetRenderPipeline(std::move(adapter));
        std::lock_guard lock(g_PipelineMutex);
        g_SelectedPipeline = id;
        return true;
    }

    World GetActiveWorld() noexcept
    {
        return Detail::GetActiveRuntimeWorld();
    }

    bool NewScene()
    {
        Project::GetInstance().NewScene(Detail::GetActiveRuntimeWorld());
        RenderResource::GetInstance().InvalidateExtractionIdentity();
        return true;
    }

    bool SaveProject(const char* projectFile)
    {
        if (projectFile == nullptr || projectFile[0] == '\0') {
            return false;
        }
        auto& project = Project::GetInstance();
        project.SaveProject(projectFile, Detail::GetActiveRuntimeWorld());
        return project.IsProjectOpen();
    }

    bool SaveScene(const char* sceneVirtualPath)
    {
        if (sceneVirtualPath == nullptr || sceneVirtualPath[0] == '\0') {
            return false;
        }
        return Project::GetInstance().SaveScene(
            sceneVirtualPath,
            Detail::GetActiveRuntimeWorld());
    }

    bool UnloadProjectModule(const char* ownerModuleId)
    {
        return ownerModuleId != nullptr &&
            Detail::UnloadRuntimeModule(ownerModuleId);
    }

    bool VerifySceneRoundTrip()
    {
        auto& project = Project::GetInstance();
        return project.RoundTripScene(
            Detail::GetActiveRuntimeWorld(),
            project.GetSceneFilePath());
    }

    ComponentRegistration::ComponentOwnerActivationOutcome
    ActivateComponentOwner(std::string_view ownerModuleId)
    {
        return Detail::ComponentSchemaInstaller::Get().ActivateOwner(
            ownerModuleId);
    }

    ModuleUnloadResult RemoveComponentOwner(std::string_view ownerModuleId)
    {
        return Detail::ComponentSchemaInstaller::Get().RemoveOwner(
            ownerModuleId);
    }
}
