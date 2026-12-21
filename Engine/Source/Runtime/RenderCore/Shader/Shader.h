#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __RENDER_SHADER_ASSET_H__
#define __RENDER_SHADER_ASSET_H__

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace DSM {
    // 材质引用的 shader 文件身份。它不再负责 DXC 编译或 GPU shader 缓存；
    // 编译入口统一为 ShaderCache。
    class DSM_RUNTIME_API Shader
    {
    public:
        [[nodiscard]] const std::string& GetFilePath() const noexcept { return m_FilePath; }

        static std::shared_ptr<Shader> Find(const std::string& filePath);
        static void ClearCache() noexcept;

    private:
        explicit Shader(std::string filePath)
            : m_FilePath(std::move(filePath)) {}

        static std::mutex sm_CacheMutex;
        static std::unordered_map<std::string, std::shared_ptr<Shader>> sm_Shaders;

        std::string m_FilePath{};
    };
}

#endif // !__RENDER_SHADER_ASSET_H__
