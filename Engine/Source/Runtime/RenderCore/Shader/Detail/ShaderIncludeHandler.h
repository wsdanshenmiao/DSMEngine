#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __RENDER_SHADER_INCLUDE_HANDLER_H__
#define __RENDER_SHADER_INCLUDE_HANDLER_H__

#include "Runtime/Graphics/GraphicsCommon.h"

#include <dxcapi.h>

#include <expected>
#include <filesystem>
#include <string_view>

namespace DSM::ShaderCacheDetail {
    // 返回 canonical virtual path 及其物理路径；裸相对路径和越权虚拟根都会被拒绝。
    DSM_RUNTIME_API std::expected<std::filesystem::path, std::string> ResolveShaderInclude(
        std::string_view requestedPath,
        const std::filesystem::path& mainFile);

    DSM_RUNTIME_API RefPtr<IDxcIncludeHandler> CreateShaderIncludeHandler(
        IDxcUtils* utils,
        const std::filesystem::path& mainFile);
}

#endif // !__RENDER_SHADER_INCLUDE_HANDLER_H__
