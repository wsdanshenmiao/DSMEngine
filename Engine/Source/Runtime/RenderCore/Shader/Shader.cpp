#include "Runtime/RenderCore/Shader/Shader.h"

#include "Runtime/Core/ContentPaths.h"
#include "Runtime/Core/Macro.h"

namespace DSM {
    std::mutex Shader::sm_CacheMutex{};
    std::unordered_map<std::string, std::shared_ptr<Shader>> Shader::sm_Shaders{};

    std::shared_ptr<Shader> Shader::Find(const std::string& filePath)
    {
        const auto resolvedPath = ContentPaths::ResolveShader(filePath);
        if (resolvedPath.empty()) {
            DSM_CORE_ERROR("Shader 虚拟路径无法解析: {}", filePath);
            return nullptr;
        }

        std::string shaderKey = resolvedPath.string();
        if (const auto virtualPath = ContentPaths::ToVirtualPath(resolvedPath); virtualPath) {
            shaderKey = virtualPath->ToString();
        }

        std::lock_guard lock{ sm_CacheMutex };
        if (auto iterator = sm_Shaders.find(shaderKey); iterator != sm_Shaders.end()) {
            return iterator->second;
        }
        auto shader = std::shared_ptr<Shader>(new Shader(shaderKey));
        sm_Shaders[shaderKey] = shader;
        return shader;
    }

    void Shader::ClearCache() noexcept
    {
        std::lock_guard lock{ sm_CacheMutex };
        sm_Shaders.clear();
    }
}
