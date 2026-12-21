#pragma once
#ifndef __RENDER_SHADER_COMPILER_H__
#define __RENDER_SHADER_COMPILER_H__

#include "Runtime/Graphics/GraphicsCommon.h"
#include "Runtime/RenderCore/Shader/ShaderTypes.h"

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

        [[nodiscard]] std::string GetVersion() const;
        [[nodiscard]] static ShaderCompilerOptions GetDefaultOptions() noexcept;

    private:
        RefPtr<IDxcUtils> m_DxcUtils{};
        RefPtr<IDxcCompiler3> m_DxcCompiler{};
        std::string m_InitializationError{};
    };
}

#endif // !__RENDER_SHADER_COMPILER_H__
