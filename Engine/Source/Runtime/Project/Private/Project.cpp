#include "Project.h"

#include "ContentPaths.h"
#include "Macro.h"
#include "Serializer/Serializer.h"

#include <chrono>
#include <filesystem>

namespace DSM
{
    namespace
    {
        std::filesystem::path AbsolutePath(const std::filesystem::path& path)
        {
            std::error_code error;
            const auto absolute = std::filesystem::absolute(path, error);
            return (error ? path : absolute).lexically_normal();
        }

        bool IsVirtualPath(const std::filesystem::path& path)
        {
            return !path.empty() && path.generic_string().starts_with("/");
        }

        std::string ToVirtualPath(const std::filesystem::path& path)
        {
            if(IsVirtualPath(path))
            {
                return path.generic_string();
            }
            if(auto virtualPath = ContentPaths::ToVirtualPath(AbsolutePath(path)))
            {
                return virtualPath->ToString();
            }
            return {};
        }

        bool IsProjectVirtualPath(std::string_view value)
        {
            auto parsed = VirtualPath::Parse(value);
            return parsed.has_value() && parsed->IsProjectPath();
        }
    }

    Project& Project::GetInstance()
    {
        static Project instance;
        return instance;
    }

    std::filesystem::path Project::GetProjectRoot() const
    {
        return m_FilePath.empty()
            ? std::filesystem::path{}
            : AbsolutePath(m_FilePath).parent_path();
    }

    std::filesystem::path Project::GetContentDirectory() const
    {
        return GetProjectRoot() / s_ContentFolderName;
    }

    std::filesystem::path Project::GetIntermediateDirectory() const
    {
        return GetProjectRoot() / s_IntermediateFolderName;
    }

    std::filesystem::path Project::GetSavedDirectory() const
    {
        return GetProjectRoot() / s_SavedFolderName;
    }

    std::filesystem::path Project::ResolveProjectPath(
        const std::filesystem::path& path) const
    {
        if(path.empty())
        {
            return {};
        }
        if(IsVirtualPath(path))
        {
            auto resolved =
                ContentPaths::ResolveVirtualForRead(path.generic_string());
            return resolved ? *resolved : std::filesystem::path{};
        }
        if(path.is_absolute())
        {
            return path.lexically_normal();
        }
        return (GetProjectRoot() / path).lexically_normal();
    }

    std::filesystem::path Project::ResolveAssetPath(
        const std::filesystem::path& path) const
    {
        if(path.empty())
        {
            return {};
        }
        if(IsVirtualPath(path))
        {
            auto resolved =
                ContentPaths::ResolveVirtualForRead(path.generic_string());
            return resolved ? *resolved : std::filesystem::path{};
        }
        if(path.is_absolute())
        {
            return path.lexically_normal();
        }
        auto resolved = ContentPaths::ResolveVirtualForRead(
            "/Game/" + path.generic_string());
        return resolved ? *resolved : std::filesystem::path{};
    }

    std::string Project::MakeProjectRelativePath(
        const std::filesystem::path& path) const
    {
        return ToVirtualPath(path);
    }

    void Project::NewProject(World world)
    {
        NewScene(world);
    }

    bool Project::LoadProject(
        const std::string& filepath,
        World world)
    {
        if(filepath.empty())
        {
            return false;
        }

        const auto projectPath = AbsolutePath(filepath);
        if(projectPath.extension() != s_ProjectFileExtension)
        {
            DSM_CORE_WARN(
                "Could not load file {}, is not a project file",
                filepath);
            return false;
        }

        Project loadedProject{};
        if(!Serializer::DeserializeFromFile(
               projectPath.string(),
               loadedProject))
        {
            return false;
        }
        loadedProject.m_FilePath = projectPath.string();
        if(!loadedProject.m_SceneFilePath.empty() &&
            !IsProjectVirtualPath(loadedProject.m_SceneFilePath))
        {
            DSM_CORE_WARN(
                "项目启动场景必须使用 /Game/ 虚拟路径: {}",
                loadedProject.m_SceneFilePath);
            return false;
        }

        const auto previousRoot = ContentPaths::GetProjectRoot();
        ContentPaths::SetProjectRoot(projectPath.parent_path());

        bool sceneLoaded = true;
        if(!loadedProject.m_SceneFilePath.empty())
        {
            const auto scenePath =
                loadedProject.ResolveProjectPath(loadedProject.m_SceneFilePath);
            sceneLoaded = !scenePath.empty() &&
                Serializer::DeserializeSceneFromFile(
                    scenePath.string(),
                    world);
            if(!sceneLoaded)
            {
                DSM_CORE_WARN(
                    "Could not load scene file {}",
                    loadedProject.m_SceneFilePath);
            }
        }
        else
        {
            Serializer::ClearWorld(world);
        }

        if(!sceneLoaded)
        {
            ContentPaths::SetProjectRoot(previousRoot);
            return false;
        }

        m_Name = std::move(loadedProject.m_Name);
        m_ProjectId = std::move(loadedProject.m_ProjectId);
        m_FilePath = std::move(loadedProject.m_FilePath);
        m_SceneFilePath = std::move(loadedProject.m_SceneFilePath);
        m_StartupTarget = std::move(loadedProject.m_StartupTarget);
        m_RuntimeModuleId = std::move(loadedProject.m_RuntimeModuleId);
        m_RuntimeModuleTarget =
            std::move(loadedProject.m_RuntimeModuleTarget);
        return true;
    }

    void Project::SaveProject(
        const std::string& filepath,
        World world)
    {
        if(filepath.empty())
        {
            return;
        }
        const auto projectPath = AbsolutePath(filepath);
        if(projectPath.extension() != s_ProjectFileExtension)
        {
            return;
        }

        m_FilePath = projectPath.string();
        ContentPaths::SetProjectRoot(projectPath.parent_path());

        if(m_SceneFilePath.empty())
        {
            m_SceneFilePath = "/Game/Scenes/Untitled.dsmscene";
        }
        if(world.IsValid() && !m_SceneFilePath.empty())
        {
            (void)SaveScene(m_SceneFilePath, world);
        }

        std::filesystem::create_directories(projectPath.parent_path());
        (void)Serializer::SerializeToFile(projectPath.string(), *this);
    }

    void Project::NewScene(World world)
    {
        Serializer::ClearWorld(world);
        m_SceneFilePath.clear();
    }

    bool Project::LoadScene(
        const std::string& filepath,
        World world)
    {
        if(filepath.empty() || m_FilePath.empty())
        {
            return false;
        }

        const auto physicalPath = AbsolutePath(filepath);
        const auto sceneVirtualPath = IsVirtualPath(filepath)
            ? filepath
            : ToVirtualPath(physicalPath);
        if(!IsProjectVirtualPath(sceneVirtualPath) ||
            std::filesystem::path(sceneVirtualPath).extension() !=
                s_SceneFileExtension)
        {
            DSM_CORE_WARN(
                "Could not load file {}, is not a scene file",
                filepath);
            return false;
        }

        const auto scenePath = ResolveProjectPath(sceneVirtualPath);
        if(scenePath.empty() ||
            !Serializer::DeserializeSceneFromFile(
                scenePath.string(),
                world))
        {
            DSM_CORE_WARN(
                "Could not load scene file {}",
                sceneVirtualPath);
            return false;
        }

        m_SceneFilePath = sceneVirtualPath;
        return true;
    }

    bool Project::SaveScene(
        const std::string& filepath,
        World world)
    {
        if(filepath.empty() || !world.IsValid())
        {
            return false;
        }

        const auto virtualPath = IsVirtualPath(filepath)
            ? filepath
            : ToVirtualPath(filepath);
        if(!IsProjectVirtualPath(virtualPath) ||
            std::filesystem::path(virtualPath).extension() !=
                s_SceneFileExtension)
        {
            return false;
        }

        auto physicalPath = ContentPaths::ResolveVirtualForWrite(virtualPath);
        if(!physicalPath)
        {
            DSM_CORE_WARN("场景保存路径不可写: {}", virtualPath);
            return false;
        }
        std::filesystem::create_directories(physicalPath->parent_path());
        if(!Serializer::SerializeSceneToFile(
               physicalPath->string(),
               world,
               virtualPath))
        {
            return false;
        }
        m_SceneFilePath = virtualPath;
        return true;
    }

    bool Project::RoundTripScene(
        World world,
        std::string_view virtualScenePath)
    {
        if(!world.IsValid())
        {
            return false;
        }
        std::error_code error{};
        const auto tempDirectory = std::filesystem::temp_directory_path(error);
        if(error)
        {
            return false;
        }
        const auto stamp = std::chrono::steady_clock::now()
                               .time_since_epoch()
                               .count();
        const auto temporary = tempDirectory /
            ("dsm-scene-roundtrip-" + std::to_string(stamp) + ".dsmscene");
        const bool saved = Serializer::SerializeSceneToFile(
            temporary.string(),
            world,
            virtualScenePath);
        const bool loaded = saved &&
            Serializer::DeserializeSceneFromFile(
                temporary.string(),
                world);
        std::filesystem::remove(temporary, error);
        return saved && loaded;
    }
}
