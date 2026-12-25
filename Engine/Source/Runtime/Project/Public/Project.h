#pragma once
#ifndef __SCENEMANAGER_H__
#define __SCENEMANAGER_H__

#include "DSM/Engine/ModuleExport.h"
#include "Scene.h"
#include "Utils/Singleton.h"

#include <array>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <filesystem>

namespace DSM {
    class Project : public Singleton<Project>
    {
    public:
        DSM_PROJECT_API static Project& GetInstance();

        DSM_PROJECT_API void NewProject();
        DSM_PROJECT_API bool LoadProject(const std::string& filepath);
        DSM_PROJECT_API void SaveProject(const std::string& filepath);

        DSM_PROJECT_API void NewScene();
        DSM_PROJECT_API void LoadScene(const std::string& filepath);
        DSM_PROJECT_API void SaveScene(const std::string& filepath);

        bool IsProjectOpen() const { return !m_FilePath.empty(); }

        const std::string& GetProjectName() const { return m_Name; }
        const std::string& GetProjectId() const { return m_ProjectId; }
        const std::string& GetFilePath() const { return m_FilePath; }
        const std::string& GetSceneFilePath() const { return m_SceneFilePath; }
        const std::string& GetStartupTarget() const { return m_StartupTarget; }
        const std::string& GetRuntimeModuleId() const { return m_RuntimeModuleId; }
        const std::string& GetRuntimeModuleTarget() const { return m_RuntimeModuleTarget; }
        const std::vector<std::string>& GetEditorPluginIds() const { return m_EditorPluginIds; }
        Scene GetScene() const;

        DSM_PROJECT_API std::filesystem::path GetProjectRoot() const;
        DSM_PROJECT_API std::filesystem::path GetContentDirectory() const;
        DSM_PROJECT_API std::filesystem::path GetIntermediateDirectory() const;
        DSM_PROJECT_API std::filesystem::path GetSavedDirectory() const;
        DSM_PROJECT_API std::filesystem::path ResolveProjectPath(const std::filesystem::path& path) const;
        DSM_PROJECT_API std::filesystem::path ResolveAssetPath(const std::filesystem::path& path) const;
        DSM_PROJECT_API std::string MakeProjectRelativePath(const std::filesystem::path& path) const;
        void SetProjectName(const std::string& name) { m_Name = name; }
        void SetProjectId(const std::string& projectId) { m_ProjectId = projectId; }
        void SetFilePath(const std::string& filepath) { m_FilePath = filepath; }
        void SetSceneFilePath(const std::string& sceneFilePath) { m_SceneFilePath = sceneFilePath; }
        void SetStartupTarget(const std::string& target) { m_StartupTarget = target; }
        void SetRuntimeModuleId(const std::string& moduleId) { m_RuntimeModuleId = moduleId; }
        void SetRuntimeModuleTarget(const std::string& moduleTarget) { m_RuntimeModuleTarget = moduleTarget; }
        void SetEditorPluginIds(std::vector<std::string> pluginIds) { m_EditorPluginIds = std::move(pluginIds); }

    private:
        void ActivateScene(Scene scene);

    public:
        inline static constexpr const char* s_SceneFileExtension = ".dsmscene";
        inline static constexpr const char* s_ProjectFileExtension = ".dsmproj";
        inline static constexpr const char* s_ContentFolderName = "Content";
        inline static constexpr const char* s_IntermediateFolderName = "Intermediate";
        inline static constexpr const char* s_SavedFolderName = "Saved";
        inline static constexpr const char* s_ContentBrowserDragDropPayload = "CONTENT_BROWSER_ITEM";
        inline static const std::set<std::string_view> s_ModelFileExtensions = {
            ".3d",
            ".3ds",
            ".3mf",
            ".ac",
            ".ac3d",
            ".acc",
            ".amf",
            ".ase",
            ".ask",
            ".assbin",
            ".b3d",
            ".blend",
            ".bvh",
            ".cob",
            ".dae",
            ".dxf",
            ".enff",
            ".fbx",
            ".gltf",
            ".glb",
            ".hmp",
            ".ifc",
            ".iqm",
            ".irr",
            ".irrmesh",
            ".lwo",
            ".lws",
            ".lxo",
            ".md2",
            ".md3",
            ".md5anim",
            ".md5camera",
            ".md5mesh",
            ".mdc",
            ".mdl",
            ".mesh",
            ".mesh.xml",
            ".mot",
            ".ms3d",
            ".ndo",
            ".nff",
            ".obj",
            ".off",
            ".ogex",
            ".pk3",
            ".ply",
            ".pmx",
            ".prj",
            ".q3o",
            ".q3s",
            ".raw",
            ".scn",
            ".sib",
            ".smd",
            ".stl",
            ".ter",
            ".uc",
            ".vta",
            ".x",
            ".x3d",
            ".xgl",
            ".zgl",
        };

        inline static const std::set<std::string_view> s_TextureFileExtensions = {
            ".bmp",
            ".dds",
            ".gif",
            ".hdr",
            ".jpg",
            ".jpeg",
            ".pic",
            ".png",
            ".pnm",
            ".ppm",
            ".pgm",
            ".psd",
            ".tga",
        };

    private:
        std::string m_Name{};
        std::string m_ProjectId{};
        std::string m_FilePath{};
        std::string m_SceneFilePath{};
        std::string m_StartupTarget{"PBR"};
        std::string m_RuntimeModuleId{"pbr.runtime"};
        std::string m_RuntimeModuleTarget{"PBRModule"};
        std::vector<std::string> m_EditorPluginIds{};
    };
}


#endif
