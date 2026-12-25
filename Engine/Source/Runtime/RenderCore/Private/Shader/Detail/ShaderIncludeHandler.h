#pragma once
// RenderCore 内部 DXC include 解析接口。
#ifndef __RENDER_SHADER_INCLUDE_HANDLER_H__
#define __RENDER_SHADER_INCLUDE_HANDLER_H__

#include "GraphicsCommon.h"

#include <dxcapi.h>

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace DSM::ShaderCacheDetail {
    class ShaderSourceSet;

    struct ShaderResolvedInclude
    {
        std::string virtualPath{};
        std::filesystem::path physicalPath{};
    };

    [[nodiscard]] bool IsAllowedShaderDependency(
        std::string_view canonicalDependencyVirtualPath,
        std::string_view canonicalMainVirtualPath) noexcept;

    // 返回 canonical virtual path 及其物理路径；裸相对路径和越权虚拟根都会被拒绝。
    [[nodiscard]] std::expected<ShaderResolvedInclude, std::string>
    ResolveShaderInclude(
        std::string_view requestedPath,
        std::string_view mainVirtualPath);

    [[nodiscard]] RefPtr<IDxcIncludeHandler> CreateShaderIncludeHandler(
        IDxcUtils* utils,
        std::string_view mainVirtualPath,
        ShaderSourceSet* sources);
}

#endif // !__RENDER_SHADER_INCLUDE_HANDLER_H__
