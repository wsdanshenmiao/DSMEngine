#pragma once
// RenderCore 内部 DXC 编译实现，外部调用统一经 ShaderCache。
#ifndef __RENDER_SHADER_COMPILER_H__
#define __RENDER_SHADER_COMPILER_H__

#include "GraphicsCommon.h"
#include "Shader/Detail/ShaderDependency.h"
#include "Shader/ShaderTypes.h"

#include <dxcapi.h>

#include <expected>
#include <string>

namespace DSM {
    class ShaderCompiler
    {
    public:
        ShaderCompiler();
        ~ShaderCompiler() = default;

        ShaderCompiler(const ShaderCompiler&) = delete;
        ShaderCompiler(ShaderCompiler&&) = delete;
        ShaderCompiler& operator=(const ShaderCompiler&) = delete;
        ShaderCompiler& operator=(ShaderCompiler&&) = delete;

        std::expected<ShaderByteCode, ShaderCompileError>
        Compile(
            const ShaderCompileDesc& desc,
            const ShaderCompilerOptions& options);

        // 仅 ShaderCache 使用：主文件由调用方提供，include 读取过程同步记录真实依赖。
        std::expected<ShaderCacheDetail::ShaderCompilationResult, ShaderCompileError>
        CompileTracked(
            const ShaderCompileDesc& canonicalDesc,
            const ShaderCompilerOptions& options,
            std::string_view mainVirtualPath,
            ShaderCacheDetail::ShaderSourceSet& sources);

        [[nodiscard]] std::string GetVersion() const;
        [[nodiscard]] static ShaderCompilerOptions GetDefaultOptions() noexcept;

    private:
        RefPtr<IDxcUtils> m_DxcUtils{};
        RefPtr<IDxcCompiler3> m_DxcCompiler{};
        std::string m_InitializationError{};
    };
}

#endif // !__RENDER_SHADER_COMPILER_H__
