#pragma once
#ifndef __CONTENT_PATHS_H__
#define __CONTENT_PATHS_H__

#include "Runtime/Core/VirtualFileSystem/VirtualFileSystem.h"
#include "DSM/Engine/DSMEngineRuntimeApi.h"

#include <filesystem>
#include <string_view>

namespace DSM::ContentPaths
{
    DSM_RUNTIME_API void Initialize(const std::filesystem::path& startPath = {});
    DSM_RUNTIME_API void SetProjectRoot(const std::filesystem::path& projectRoot);
    DSM_RUNTIME_API void ClearProjectRoot();

    DSM_RUNTIME_API const std::filesystem::path& GetRepositoryRoot() noexcept;
    DSM_RUNTIME_API const std::filesystem::path& GetProjectRoot() noexcept;
    // 项目上下文代次。项目根、挂载或配置来源发生有效变化时递增。
    DSM_RUNTIME_API uint64_t GetProjectGeneration() noexcept;
    DSM_RUNTIME_API std::filesystem::path GetEngineContentRoot();
    DSM_RUNTIME_API std::filesystem::path GetEngineShaderRoot();
    DSM_RUNTIME_API std::filesystem::path GetProjectContentRoot();
    DSM_RUNTIME_API std::filesystem::path GetProjectShaderRoot();

    // 引擎级派生数据（shader 缓存等）的根目录，语义对应 UE 的 DDC 根
    // （%LOCALAPPDATA%/UnrealEngine/Common/DerivedDataCache）。
    // 返回 %LOCALAPPDATA%/DSMEngine；环境变量缺失时返回空路径，调用方应退化为不落盘。
    DSM_RUNTIME_API std::filesystem::path GetUserDerivedDataRoot();

    enum class ShaderOrigin
    {
        Engine,
        Project
    };

    // 按解析后的物理路径判定 shader 来源。空路径或无法归类时返回 Engine，
    // 与 ResolveShader 对裸文件名回退 /EngineShaders/ 的行为一致。
    DSM_RUNTIME_API ShaderOrigin ClassifyShaderFile(const std::filesystem::path& resolvedShaderPath);

    DSM_RUNTIME_API VirtualFileSystem& GetFileSystem() noexcept;

    DSM_RUNTIME_API std::expected<std::filesystem::path, PathError>
        ResolveVirtualForRead(std::string_view virtualPath);
    DSM_RUNTIME_API std::expected<std::filesystem::path, PathError>
        ResolveVirtualForWrite(std::string_view virtualPath);
    DSM_RUNTIME_API std::expected<VirtualPath, PathError>
        ToVirtualPath(const std::filesystem::path& physicalPath);

    // 仅用于内部加载流程：虚拟路径走 VFS，绝对物理路径用于解析模型内部相对依赖。
    DSM_RUNTIME_API std::filesystem::path ResolveContent(const std::filesystem::path& path);
    DSM_RUNTIME_API std::filesystem::path ResolveShader(const std::filesystem::path& path);
    DSM_RUNTIME_API std::filesystem::path ResolveEngineContent(const std::filesystem::path& path);
}

#endif
