#pragma once
// RenderCore 内部源码依赖集合，供 ShaderCache 和 ShaderCompiler 协作使用。
#ifndef __RENDER_SHADER_DEPENDENCY_H__
#define __RENDER_SHADER_DEPENDENCY_H__

#include "Shader/Detail/ShaderCacheKey.h"
#include "Shader/ShaderTypes.h"

#include <expected>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace DSM::ShaderCacheDetail {
    struct ShaderSourceFile
    {
        std::string virtualPath{};
        std::filesystem::path physicalPath{};
        std::vector<uint8_t> bytes{};
        StableHash128 contentHash{};
    };

    class ShaderSourceSet
    {
    public:
        // 同一虚拟路径在一次编译中只能对应一份内容。
        std::expected<const ShaderSourceFile*, std::string> AddFile(ShaderSourceFile file);
        [[nodiscard]] const ShaderSourceFile* Find(std::string_view virtualPath) const noexcept;
        [[nodiscard]] ShaderDependencyList BuildDependencyList() const;
        [[nodiscard]] size_t Size() const noexcept { return m_Files.size(); }

    private:
        std::map<std::string, ShaderSourceFile, std::less<>> m_Files{};
    };

    struct ShaderCompilationResult
    {
        ShaderByteCode byteCode;
        ShaderDependencyList dependencies{};
    };

    [[nodiscard]] StableHash128 ComputeSourceContentHash(std::span<const uint8_t> bytes);

    [[nodiscard]] std::expected<ShaderSourceFile, std::string>
    LoadShaderSourceFile(std::string_view canonicalVirtualPath);
}

#endif // !__RENDER_SHADER_DEPENDENCY_H__
