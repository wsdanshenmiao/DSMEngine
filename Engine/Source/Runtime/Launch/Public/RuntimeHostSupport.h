#pragma once

#include "DSM/ProjectModuleApi/DSMProjectModuleApi.h"

#include <windows.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace DSM::HostSupport
{
    inline constexpr std::string_view kEngineBuildId = "development";

    struct ProjectHostInfo
    {
        std::string projectId;
        std::string displayName;
        std::filesystem::path projectRoot;
        std::filesystem::path contentRoot;
        std::vector<std::string> runtimeModuleIds;
        std::vector<std::string> runtimePluginIds;
        std::vector<std::string> editorPluginIds;
    };

    struct RuntimeManifestModule
    {
        std::string id;
        std::string entry;
        std::filesystem::path modulePath;
    };

    bool ReadProjectDescriptor(
        const std::filesystem::path& projectFile,
        ProjectHostInfo& result,
        std::string& error);

    bool ReadRuntimeManifest(
        const std::filesystem::path& manifestFile,
        const ProjectHostInfo& project,
        std::vector<RuntimeManifestModule>& result,
        std::string& error);

    bool ResolvePathWithin(
        const std::filesystem::path& root,
        const std::filesystem::path& relative,
        std::filesystem::path& result,
        std::string& error);

    class ProjectModuleSession
    {
    public:
        ProjectModuleSession() = default;
        ProjectModuleSession(const ProjectModuleSession&) = delete;
        ProjectModuleSession& operator=(const ProjectModuleSession&) = delete;
        ~ProjectModuleSession();

        bool Load(
            const std::vector<RuntimeManifestModule>& modules,
            std::string& error);

        bool Start(
            const DSMHostServiceTableV2& services,
            std::string& error);

        bool Stop(std::string& error);
        bool ValidateProject(std::string& error);

        std::vector<std::string> GetIds() const;

    private:
        struct LoadedModule
        {
            std::string id;
            HMODULE handle = nullptr;
            const DSMProjectModuleApiV2* api = nullptr;
            void* state = nullptr;
            bool registered = false;
            bool started = false;
        };

        void RollbackRegistered(LoadedModule* failed = nullptr);
        void FreeLoaded();

        std::vector<LoadedModule> m_Modules{};
        bool m_KeepLoaded = false;
    };
}
