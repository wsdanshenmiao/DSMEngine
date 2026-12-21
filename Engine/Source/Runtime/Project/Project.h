#pragma once
#ifndef __SCENEMANAGER_H__
#define __SCENEMANAGER_H__

#include "DSM/Engine/DSMEngineRuntimeApi.h"
#include "Runtime/Core/Utils/Singleton.h"

#include <array>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <filesystem>

namespace DSM {
    class Scene;

    class DSM_RUNTIME_API Project : public Singleton<Project>
    {
    public:
        static Project& GetInstance();

        void NewProject();
        bool LoadProject(const std::string& filepath);
        void SaveProject(const std::string& filepath);

        void NewScene();
        void LoadScene(const std::string& filepath);
        void SaveScene(const std::string& filepath);

        bool IsProjectOpen() const { return !m_FilePath.empty(); }

        const std::string& GetProjectName() const { return m_Name; }
        const std::string& GetProjectId() const { return m_ProjectId; }
        const std::string& GetFilePath() const { return m_FilePath; }
        const std::string& GetSceneFilePath() const { return m_SceneFilePath; }
        const std::string& GetStartupTarget() const { return m_StartupTarget; }
        const std::string& GetRuntimeModuleId() const { return m_RuntimeModuleId; }
        const std::string& GetRuntimeModuleTarget() const { return m_RuntimeModuleTarget; }
        const std::vector<std::string>& GetEditorPluginIds() const { return m_EditorPluginIds; }
        std::shared_ptr<Scene> GetScene() const;
        void BindScene(std::shared_ptr<Scene>* target);

        std::filesystem::path GetProjectRoot() const;
        std::filesystem::path GetContentDirectory() const;
        std::filesystem::path GetIntermediateDirectory() const;
        std::filesystem::path GetSavedDirectory() const;
        std::filesystem::path ResolveProjectPath(const std::filesystem::path& path) const;
        std::filesystem::path ResolveAssetPath(const std::filesystem::path& path) const;
        std::string MakeProjectRelativePath(const std::filesystem::path& path) const;
        void SetProjectName(const std::string& name) { m_Name = name; }
        void SetProjectId(const std::string& projectId) { m_ProjectId = projectId; }
        void SetFilePath(const std::string& filepath) { m_FilePath = filepath; }
        void SetSceneFilePath(const std::string& sceneFilePath) { m_SceneFilePath = sceneFilePath; }
        void SetStartupTarget(const std::string& target) { m_StartupTarget = target; }
        void SetRuntimeModuleId(const std::string& moduleId) { m_RuntimeModuleId = moduleId; }
        void SetRuntimeModuleTarget(const std::string& moduleTarget) { m_RuntimeModuleTarget = moduleTarget; }
        void SetEditorPluginIds(std::vector<std::string> pluginIds) { m_EditorPluginIds = std::move(pluginIds); }

    private:
        void SetActiveScene(std::shared_ptr<Scene> scene);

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
        std::shared_ptr<Scene>* m_SceneBinding{nullptr};
    };
}


#endif
